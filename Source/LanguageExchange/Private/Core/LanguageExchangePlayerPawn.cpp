#include "Core/LanguageExchangePlayerPawn.h"

#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/WidgetComponent.h"
#include "Engine/GameInstance.h"
#include "Kismet/GameplayStatics.h"
#include "LanguageExchange.h"
#include "Multiplayer/LanguageExchangeMultiplayerSettings.h"
#include "Multiplayer/LanguageExchangeSessionSubsystem.h"
#include "Net/UnrealNetwork.h"
#include "Pointing/LanguageExchangeBeamComponent.h"
#include "TimerManager.h"
#include "UI/LanguageExchangeFillWidget.h"
#include "UI/LanguageExchangeLabelWidget.h"

namespace LanguageExchange::Core
{
	namespace
	{
		// Resolution of the dot above another player's head
		constexpr int32 HeadDotSizePixels = 64;

		// The status line: its resolution, its width in the room, and where it floats relative to the eyes (ahead and
		// a bit down)
		const FIntPoint StatusSizePixels(1024, 96);
		constexpr double StatusWidthCentimeters = 24.0;
		const FVector StatusOffsetCentimeters(60.0, 0.0, -15.0);
		constexpr float StatusRefreshSeconds = 0.25f;
	}
}

ALanguageExchangePlayerPawn::ALanguageExchangePlayerPawn()
{
	using namespace LanguageExchange::Core;

	PrimaryActorTick.bCanEverTick = false;

	// The pawn stays at the tracking origin; what moves (head, hands) is shared as the presence
	bReplicates = true;
	SetReplicatingMovement(false);

	TrackingOriginComponent = CreateDefaultSubobject<USceneComponent>(TEXT("TrackingOrigin"));
	SetRootComponent(TrackingOriginComponent);

	CameraComponent = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	CameraComponent->SetupAttachment(TrackingOriginComponent);
	CameraComponent->bLockToHmd = true;

	RemoteLeftBeamComponent = CreateDefaultSubobject<ULanguageExchangeBeamComponent>(TEXT("RemoteLeftBeam"));
	RemoteLeftBeamComponent->SetupAttachment(TrackingOriginComponent);
	RemoteLeftBeamComponent->SetColors(RemoteBeamColor, RemoteDotColor);

	RemoteRightBeamComponent = CreateDefaultSubobject<ULanguageExchangeBeamComponent>(TEXT("RemoteRightBeam"));
	RemoteRightBeamComponent->SetupAttachment(TrackingOriginComponent);
	RemoteRightBeamComponent->SetColors(RemoteBeamColor, RemoteDotColor);

	// Placed in the room when the player's presence arrives
	RemoteHeadComponent = CreateDefaultSubobject<UWidgetComponent>(TEXT("RemoteHead"));
	RemoteHeadComponent->SetupAttachment(TrackingOriginComponent);
	RemoteHeadComponent->SetAbsolute(true, true, true);
	RemoteHeadComponent->SetWidgetSpace(EWidgetSpace::World);
	RemoteHeadComponent->SetWidgetClass(ULanguageExchangeFillWidget::StaticClass());
	RemoteHeadComponent->SetDrawSize(FVector2D(HeadDotSizePixels, HeadDotSizePixels));
	RemoteHeadComponent->SetPivot(FVector2D(0.5, 0.5));
	RemoteHeadComponent->SetBlendMode(EWidgetBlendMode::Transparent);
	RemoteHeadComponent->SetTwoSided(true);
	RemoteHeadComponent->SetVisibility(false);

	// Follows the head; turned to face the eyes (widgets face along their X axis)
	StatusComponent = CreateDefaultSubobject<UWidgetComponent>(TEXT("Status"));
	StatusComponent->SetupAttachment(CameraComponent);
	StatusComponent->SetRelativeLocationAndRotation(StatusOffsetCentimeters, FRotator(0.0, 180.0, 0.0));
	StatusComponent->SetRelativeScale3D(FVector(StatusWidthCentimeters / StatusSizePixels.X));
	StatusComponent->SetWidgetSpace(EWidgetSpace::World);
	StatusComponent->SetWidgetClass(ULanguageExchangeLabelWidget::StaticClass());
	StatusComponent->SetDrawSize(FVector2D(StatusSizePixels));
	StatusComponent->SetBlendMode(EWidgetBlendMode::Transparent);
	StatusComponent->SetVisibility(false);
}

void ALanguageExchangePlayerPawn::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	// The player's own machine has the live values
	DOREPLIFETIME_CONDITION(ThisClass, Presence, COND_SkipOwner);
}

void ALanguageExchangePlayerPawn::SetLocalPointerRays(const FLanguageExchangePointerRay& LeftRay,
	const FLanguageExchangePointerRay& RightRay)
{
	LocalLeftPointerRay = LeftRay;
	LocalRightPointerRay = RightRay;
}

void ALanguageExchangePlayerPawn::SetLocalScreenPointer(const bool bIsPointing, const FVector2D& ImagePoint,
	const uint32 FrameNumber)
{
	bIsLocalScreenPointing = bIsPointing;
	LocalScreenPoint = ImagePoint;
	LocalScreenFrameNumber = FrameNumber;
}

void ALanguageExchangePlayerPawn::MoveHeadTo(const FVector& HeadLocation, const FVector& LookTarget)
{
	// The camera's relative transform is the head in tracking space; the pawn is the tracking origin. Turn the pawn
	// so the head looks along the wanted direction, then shift it so the head lands on the wanted place.
	const FTransform HeadInTracking = CameraComponent->GetRelativeTransform();
	const double WantedYawDegrees = (LookTarget - HeadLocation).Rotation().Yaw;
	const FQuat PawnRotation(FRotator(0.0, WantedYawDegrees - HeadInTracking.Rotator().Yaw, 0.0));
	const FVector HeadOffset = PawnRotation.RotateVector(
		FVector(HeadInTracking.GetLocation().X, HeadInTracking.GetLocation().Y, 0.0));
	SetActorLocationAndRotation(FVector(HeadLocation.X - HeadOffset.X, HeadLocation.Y - HeadOffset.Y, 0.0),
		PawnRotation);
	UE_LOG(LogLanguageExchange, Log, TEXT("Recentered: head at %s, looking towards %s"),
		*HeadLocation.ToCompactString(), *LookTarget.ToCompactString());
}

void ALanguageExchangePlayerPawn::BeginPlay()
{
	Super::BeginPlay();

	RemoteHeadComponent->InitWidget();
	if (ULanguageExchangeFillWidget* const FillWidget =
		Cast<ULanguageExchangeFillWidget>(RemoteHeadComponent->GetUserWidgetObject()))
	{
		FillWidget->SetFill(RemoteDotColor, true);
	}

	// Runs for every player's pawn; only the locally controlled one sends (which pawn that is can change after
	// BeginPlay, when the controller arrives on a client)
	GetWorldTimerManager().SetTimer(PresenceTimerHandle, this, &ThisClass::HandlePresenceTimer,
		PresenceSendIntervalSeconds, true);
	GetWorldTimerManager().SetTimer(StatusTimerHandle, this, &ThisClass::HandleStatusTimer,
		LanguageExchange::Core::StatusRefreshSeconds, true);
}

void ALanguageExchangePlayerPawn::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearAllTimersForObject(this);

	Super::EndPlay(EndPlayReason);
}

void ALanguageExchangePlayerPawn::HandlePresenceReplication()
{
	ShowRemotePresence();
}

void ALanguageExchangePlayerPawn::HandlePresenceTimer()
{
	if (!IsLocallyControlled())
	{
		return;
	}

	FLanguageExchangePlayerPresence NewPresence;
	NewPresence.bIsKnown = true;
	NewPresence.HeadLocation = CameraComponent->GetComponentLocation();
	NewPresence.LeftPointer = LocalLeftPointerRay;
	NewPresence.RightPointer = LocalRightPointerRay;
	NewPresence.bIsPointingAtScreen = bIsLocalScreenPointing;
	NewPresence.ScreenPoint = LocalScreenPoint;
	NewPresence.ScreenFrameNumber = LocalScreenFrameNumber;
	ServerSetPresence(NewPresence);
}

void ALanguageExchangePlayerPawn::HandleStatusTimer()
{
	const ULanguageExchangeSessionSubsystem* const SessionSubsystem =
		GetGameInstance()->GetSubsystem<ULanguageExchangeSessionSubsystem>();
	ULanguageExchangeLabelWidget* const StatusWidget =
		Cast<ULanguageExchangeLabelWidget>(StatusComponent->GetUserWidgetObject());
	const bool bShowsStatus = IsLocallyControlled() && IsValid(SessionSubsystem) && IsValid(StatusWidget);
	StatusComponent->SetVisibility(bShowsStatus);
	if (bShowsStatus)
	{
		StatusWidget->SetLabel(SessionSubsystem->GetStatusText(), FLinearColor::White);
	}
}

void ALanguageExchangePlayerPawn::ServerSetPresence_Implementation(const FLanguageExchangePlayerPresence& NewPresence)
{
	Presence = NewPresence;

	// Replication notifications only run on clients, so a listen server shows the other players here
	if (!IsLocallyControlled())
	{
		ShowRemotePresence();
	}
}

void ALanguageExchangePlayerPawn::ShowRemotePresence()
{
	// In remote view the players are in different rooms, so positions in one mean nothing in the other
	if (GetDefault<ULanguageExchangeMultiplayerSettings>()->IsRemoteView())
	{
		return;
	}

	if (!bHasShownRemotePresence)
	{
		UE_LOG(LogLanguageExchange, Log, TEXT("Showing another player (head at %s)"),
			*Presence.HeadLocation.ToCompactString());
		bHasShownRemotePresence = true;
	}

	// Facing this machine's player
	const APlayerCameraManager* const CameraManager = UGameplayStatics::GetPlayerCameraManager(this, 0);
	const FVector ViewLocation = IsValid(CameraManager) ? CameraManager->GetCameraLocation() : FVector::ZeroVector;

	RemoteLeftBeamComponent->ShowBeam(Presence.LeftPointer, ViewLocation);
	RemoteRightBeamComponent->ShowBeam(Presence.RightPointer, ViewLocation);

	const FVector HeadDotLocation = Presence.HeadLocation + FVector::UpVector * RemoteHeadDotHeightCentimeters;
	RemoteHeadComponent->SetWorldLocationAndRotation(HeadDotLocation,
		FRotationMatrix::MakeFromX(ViewLocation - HeadDotLocation).ToQuat());
	RemoteHeadComponent->SetWorldScale3D(
		FVector(RemoteHeadDotSizeCentimeters / LanguageExchange::Core::HeadDotSizePixels));
	RemoteHeadComponent->SetVisibility(true);
}
