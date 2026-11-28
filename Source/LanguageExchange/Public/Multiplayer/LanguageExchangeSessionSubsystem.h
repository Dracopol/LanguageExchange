#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineBaseTypes.h"
#include "Multiplayer/LanguageExchangeSessionState.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"
#include "LanguageExchangeSessionSubsystem.generated.h"

namespace LanguageExchange::Multiplayer
{
	class FLanDiscovery;
}

class UNetDriver;

DECLARE_MULTICAST_DELEGATE(FOnRecenter);

// Hosting and joining a session on the local network, with the controller's A and B buttons (H and J on a keyboard):
// in the idle state A hosts (the current level starts listening; other players find it through LAN discovery) and B
// searches for a host and joins it. While connected, A recenters: the host stands 1.5 m on one side of the origin and
// the guest on the other, facing each other, which roughly lines the two rooms up until shared spatial anchors do it
// properly; in remote view (see ULanguageExchangeMultiplayerSettings), A brings the viewer's screen in front of them
// instead. The command line option -LanRole=host or -LanRole=join starts hosting or joining right away (for tests).
// A game instance subsystem, so it lasts through the level change when joining.
UCLASS()
class ULanguageExchangeSessionSubsystem : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()

public:
	// Events

	// The local player recentered (A while connected)
	FOnRecenter OnRecenter;

	// Setup
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// Update
	virtual void Tick(float DeltaSeconds) override;
	virtual ETickableTickType GetTickableTickType() const override;
	virtual bool IsTickable() const override;
	virtual TStatId GetStatId() const override;

	// Functions
	void PressPrimaryButton();
	void PressSecondaryButton();

	// One line for the status display
	FText GetStatusText() const;

private:
	// Event handlers
	void HandleNetworkFailure(UWorld* World, UNetDriver* NetDriver, ENetworkFailure::Type FailureType,
		const FString& ErrorText);
	void HandleTravelFailure(UWorld* World, ETravelFailure::Type FailureType, const FString& ErrorText);

	// Functions
	void StartHosting();
	void StartSearching();
	void Connect(const FString& Address);
	void EnterState(ELanguageExchangeSessionState NewState);
	bool TryRecenterLocalPlayer() const;
	void ApplyCommandLineRole();
	void RefreshLocalAddress();
	int32 GetPlayerCount() const;

	// State
	ELanguageExchangeSessionState State = ELanguageExchangeSessionState::Idle;
	// Shared rather than unique: generated code destroys the subsystem where FLanDiscovery isn't defined
	TSharedPtr<LanguageExchange::Multiplayer::FLanDiscovery> Discovery;

	// Why the last session ended, shown in the idle status
	FString Notice;
	FString LocalAddress;
	FString HostAddress;
	double NextAddressRefreshSeconds = 0.0;
	int32 LastPlayerCount = 0;
	bool bHasAppliedCommandLineRole = false;
	bool bIsRecenterPending = false;
	FDelegateHandle NetworkFailureHandle;
	FDelegateHandle TravelFailureHandle;
};
