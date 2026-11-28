#include "Multiplayer/LanguageExchangeSessionSubsystem.h"

#include "Core/LanguageExchangePlayerPawn.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "LanguageExchange.h"
#include "Misc/CommandLine.h"
#include "Multiplayer/LanDiscovery.h"
#include "Multiplayer/LanguageExchangeMultiplayerSettings.h"

#define LOCTEXT_NAMESPACE "LanguageExchangeSessionSubsystem"

namespace LanguageExchange::Multiplayer
{
	namespace
	{
		// Unreal's default game port
		constexpr int32 GamePort = 7777;
		constexpr int32 FullPlayerCount = 2;
		constexpr double StartDistanceCentimeters = 150.0;
		constexpr double AddressRefreshSeconds = 1.0;
	}
}

void ULanguageExchangeSessionSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	Discovery = MakeShared<LanguageExchange::Multiplayer::FLanDiscovery>();
	NetworkFailureHandle = GEngine->OnNetworkFailure().AddUObject(this, &ThisClass::HandleNetworkFailure);
	TravelFailureHandle = GEngine->OnTravelFailure().AddUObject(this, &ThisClass::HandleTravelFailure);
}

void ULanguageExchangeSessionSubsystem::Deinitialize()
{
	GEngine->OnNetworkFailure().Remove(NetworkFailureHandle);
	GEngine->OnTravelFailure().Remove(TravelFailureHandle);
	Discovery.Reset();

	Super::Deinitialize();
}

void ULanguageExchangeSessionSubsystem::Tick(const float DeltaSeconds)
{
	UWorld* const World = GetGameInstance()->GetWorld();
	if (!IsValid(World) || !World->IsGameWorld())
	{
		return;
	}

	if (!bHasAppliedCommandLineRole)
	{
		bHasAppliedCommandLineRole = true;
		ApplyCommandLineRole();
	}

	switch (State)
	{
	case ELanguageExchangeSessionState::Idle:
		break;
	case ELanguageExchangeSessionState::Searching:
		if (FString FoundAddress; Discovery->TryFindHost(FoundAddress))
		{
			Connect(FoundAddress);
		}
		break;
	case ELanguageExchangeSessionState::Connecting:
		// The client's world exists once the host's level has loaded
		if (World->GetNetMode() == NM_Client)
		{
			EnterState(ELanguageExchangeSessionState::Joined);
			bIsRecenterPending = true;
		}
		break;
	case ELanguageExchangeSessionState::Hosting:
		Discovery->AnswerSearches();
		break;
	case ELanguageExchangeSessionState::Joined:
		// After losing the host, the engine returns to the start level, playing alone
		if (World->GetNetMode() != NM_Client)
		{
			Notice = TEXT("The host left");
			EnterState(ELanguageExchangeSessionState::Idle);
		}
		break;
	default:
		checkNoEntry();
		break;
	}

	if (bIsRecenterPending && TryRecenterLocalPlayer())
	{
		bIsRecenterPending = false;
	}

	RefreshLocalAddress();

	const int32 PlayerCount = GetPlayerCount();
	if (PlayerCount != LastPlayerCount)
	{
		LastPlayerCount = PlayerCount;
		UE_LOG(LogLanguageExchange, Log, TEXT("Session: %d players"), PlayerCount);
	}
}

ETickableTickType ULanguageExchangeSessionSubsystem::GetTickableTickType() const
{
	// The class default object never ticks
	return IsTemplate() ? ETickableTickType::Never : ETickableTickType::Conditional;
}

bool ULanguageExchangeSessionSubsystem::IsTickable() const
{
	return Discovery.IsValid();
}

TStatId ULanguageExchangeSessionSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(ULanguageExchangeSessionSubsystem, STATGROUP_Tickables);
}

void ULanguageExchangeSessionSubsystem::PressPrimaryButton()
{
	switch (State)
	{
	case ELanguageExchangeSessionState::Idle:
	case ELanguageExchangeSessionState::Searching:
		StartHosting();
		break;
	case ELanguageExchangeSessionState::Connecting:
		break;
	case ELanguageExchangeSessionState::Hosting:
	case ELanguageExchangeSessionState::Joined:
		bIsRecenterPending = true;
		break;
	default:
		checkNoEntry();
		break;
	}
}

void ULanguageExchangeSessionSubsystem::PressSecondaryButton()
{
	if (State == ELanguageExchangeSessionState::Idle)
	{
		StartSearching();
	}
}

FText ULanguageExchangeSessionSubsystem::GetStatusText() const
{
	const FText Address = FText::FromString(LocalAddress.IsEmpty() ? TEXT("no network") : LocalAddress);
	switch (State)
	{
	case ELanguageExchangeSessionState::Idle:
	{
		const FText Prompt = FText::Format(LOCTEXT("Idle", "A: host  |  B: join  |  This headset: {0}"), Address);
		return Notice.IsEmpty() ? Prompt : FText::Format(LOCTEXT("IdleWithNotice", "{0}  |  {1}"),
			FText::FromString(Notice), Prompt);
	}
	case ELanguageExchangeSessionState::Searching:
		return LOCTEXT("Searching", "Searching for a host...  |  A: host instead");
	case ELanguageExchangeSessionState::Connecting:
		return FText::Format(LOCTEXT("Connecting", "Connecting to {0}..."), FText::FromString(HostAddress));
	case ELanguageExchangeSessionState::Hosting:
	case ELanguageExchangeSessionState::Joined:
		if (GetPlayerCount() < LanguageExchange::Multiplayer::FullPlayerCount)
		{
			return FText::Format(LOCTEXT("Waiting", "Hosting at {0}  |  Waiting for the other player"), Address);
		}
		if (!GetDefault<ULanguageExchangeMultiplayerSettings>()->IsRemoteView())
		{
			return FText::Format(LOCTEXT("Connected", "Connected: {0} players  |  A: recenter"), GetPlayerCount());
		}
		return State == ELanguageExchangeSessionState::Hosting
			? LOCTEXT("Streaming", "Connected  |  Your partner sees your camera")
			: LOCTEXT("Viewing", "Connected  |  A: recenter the screen");
	default:
		checkNoEntry();
		return FText::GetEmpty();
	}
}

void ULanguageExchangeSessionSubsystem::HandleNetworkFailure(UWorld* const World, UNetDriver* const NetDriver,
	const ENetworkFailure::Type FailureType, const FString& ErrorText)
{
	UE_LOG(LogLanguageExchange, Warning, TEXT("Session: network failure: %s"), *ErrorText);
	if (State == ELanguageExchangeSessionState::Connecting)
	{
		// Look for the host again
		StartSearching();
	}
	else if (State == ELanguageExchangeSessionState::Joined)
	{
		Notice = TEXT("The host left");
		EnterState(ELanguageExchangeSessionState::Idle);
	}
}

void ULanguageExchangeSessionSubsystem::HandleTravelFailure(UWorld* const World,
	const ETravelFailure::Type FailureType, const FString& ErrorText)
{
	UE_LOG(LogLanguageExchange, Warning, TEXT("Session: travel failure: %s"), *ErrorText);
	if (State == ELanguageExchangeSessionState::Connecting)
	{
		StartSearching();
	}
}

void ULanguageExchangeSessionSubsystem::StartHosting()
{
	using namespace LanguageExchange::Multiplayer;

	Discovery->Stop();
	Notice.Reset();

	// The level keeps running and starts accepting players
	UWorld* const World = GetGameInstance()->GetWorld();
	FURL ListenUrl;
	ListenUrl.Port = GamePort;
	if (!IsValid(World) || !World->Listen(ListenUrl))
	{
		Notice = TEXT("Could not start hosting");
		EnterState(ELanguageExchangeSessionState::Idle);
		return;
	}

	if (!Discovery->StartAnswering())
	{
		Notice = TEXT("Others can't find this host (discovery port busy)");
	}
	EnterState(ELanguageExchangeSessionState::Hosting);
	bIsRecenterPending = true;
}

void ULanguageExchangeSessionSubsystem::StartSearching()
{
	Notice.Reset();
	if (!Discovery->StartSearching())
	{
		Notice = TEXT("Could not search the network");
		EnterState(ELanguageExchangeSessionState::Idle);
		return;
	}
	EnterState(ELanguageExchangeSessionState::Searching);
}

void ULanguageExchangeSessionSubsystem::Connect(const FString& Address)
{
	Discovery->Stop();
	HostAddress = Address;
	UE_LOG(LogLanguageExchange, Log, TEXT("Session: found a host at %s"), *Address);

	APlayerController* const PlayerController = GetGameInstance()->GetFirstLocalPlayerController();
	if (!IsValid(PlayerController))
	{
		StartSearching();
		return;
	}
	PlayerController->ClientTravel(Address, TRAVEL_Absolute);
	EnterState(ELanguageExchangeSessionState::Connecting);
}

void ULanguageExchangeSessionSubsystem::EnterState(const ELanguageExchangeSessionState NewState)
{
	State = NewState;
	UE_LOG(LogLanguageExchange, Log, TEXT("Session: %s"), *UEnum::GetDisplayValueAsText(NewState).ToString());
}

bool ULanguageExchangeSessionSubsystem::TryRecenterLocalPlayer() const
{
	using namespace LanguageExchange::Multiplayer;

	// In remote view nobody shares a room; the viewer's screen comes in front of them instead (see OnRecenter)
	if (GetDefault<ULanguageExchangeMultiplayerSettings>()->IsRemoteView())
	{
		OnRecenter.Broadcast();
		return true;
	}

	const APlayerController* const PlayerController = GetGameInstance()->GetFirstLocalPlayerController();
	ALanguageExchangePlayerPawn* const PlayerPawn =
		IsValid(PlayerController) ? Cast<ALanguageExchangePlayerPawn>(PlayerController->GetPawn()) : nullptr;
	if (!IsValid(PlayerPawn))
	{
		return false;
	}

	// The host on one side of the origin, the guest on the other, facing each other
	const double Side = PlayerController->GetNetMode() == NM_Client ? 1.0 : -1.0;
	const FVector HeadLocation(Side * StartDistanceCentimeters, 0.0, 0.0);
	PlayerPawn->MoveHeadTo(HeadLocation, -HeadLocation);
	OnRecenter.Broadcast();
	return true;
}

void ULanguageExchangeSessionSubsystem::ApplyCommandLineRole()
{
	FString Role;
	if (!FParse::Value(FCommandLine::Get(), TEXT("-LanRole="), Role))
	{
		return;
	}

	if (Role == TEXT("host"))
	{
		StartHosting();
	}
	else if (Role == TEXT("join"))
	{
		StartSearching();
	}
	else
	{
		UE_LOG(LogLanguageExchange, Warning, TEXT("Session: unknown -LanRole=%s (use host or join)"), *Role);
	}
}

void ULanguageExchangeSessionSubsystem::RefreshLocalAddress()
{
	const double NowSeconds = FPlatformTime::Seconds();
	if (NowSeconds < NextAddressRefreshSeconds)
	{
		return;
	}
	NextAddressRefreshSeconds = NowSeconds + LanguageExchange::Multiplayer::AddressRefreshSeconds;
	LocalAddress = LanguageExchange::Multiplayer::FLanDiscovery::FindLocalAddress().Get(FString());
}

int32 ULanguageExchangeSessionSubsystem::GetPlayerCount() const
{
	const UWorld* const World = GetGameInstance()->GetWorld();
	const AGameStateBase* const GameState = IsValid(World) ? World->GetGameState() : nullptr;
	return IsValid(GameState) ? GameState->PlayerArray.Num() : 0;
}

#undef LOCTEXT_NAMESPACE
