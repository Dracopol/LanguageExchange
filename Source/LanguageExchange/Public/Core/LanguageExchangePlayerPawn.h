#pragma once

#include "CoreMinimal.h"
#include "Core/LanguageExchangePlayerPresence.h"
#include "GameFramework/Pawn.h"
#include "LanguageExchangePlayerPawn.generated.h"

class UCameraComponent;
class ULanguageExchangeBeamComponent;
class UWidgetComponent;

// A player in the shared room: a camera that follows the headset (for the local player), and the player's presence
// (head and pointing beams) shared with the other players, who see it as blue beams and a dot above the head.
// Without a headset (e.g. the webcam test on PC) it's a plain camera.
UCLASS()
class ALanguageExchangePlayerPawn : public APawn
{
	GENERATED_BODY()

public:
	// Setup
	ALanguageExchangePlayerPawn();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// Functions

	// The local player's beams (see ALanguageExchangePointer), sent with the presence
	void SetLocalPointerRays(const FLanguageExchangePointerRay& LeftRay, const FLanguageExchangePointerRay& RightRay);

	// Remote view: where the local viewer points on the host's screen (see ALanguageExchangeRemoteView), sent with the
	// presence
	void SetLocalScreenPointer(bool bIsPointing, const FVector2D& ImagePoint, uint32 FrameNumber);

	// As sent by the player's machine (on other machines: as last received)
	const FLanguageExchangePlayerPresence& GetPresence() const { return Presence; }

	// Moves the tracking origin so the head is at this place in the world (its height stays), looking towards the
	// target; everything the headset tracks moves along
	void MoveHeadTo(const FVector& HeadLocation, const FVector& LookTarget);

protected:
	// Setup
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	// Event handlers
	UFUNCTION()
	void HandlePresenceReplication();

	void HandlePresenceTimer();
	void HandleStatusTimer();

	// Functions
	UFUNCTION(Server, Unreliable)
	void ServerSetPresence(const FLanguageExchangePlayerPresence& NewPresence);

	void ShowRemotePresence();

	// Components

	// At floor level; the headset's tracking origin
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<USceneComponent> TrackingOriginComponent;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UCameraComponent> CameraComponent;

	// This player as the other players see it
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<ULanguageExchangeBeamComponent> RemoteLeftBeamComponent;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<ULanguageExchangeBeamComponent> RemoteRightBeamComponent;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UWidgetComponent> RemoteHeadComponent;

	// The session status (hosting, joining) for the local player, low in the view
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UWidgetComponent> StatusComponent;

	// Settings

	// How often the local player's presence is sent (30 times per second)
	UPROPERTY(EditDefaultsOnly, Category = "LanguageExchange|Multiplayer", meta = (ClampMin = "0.01", Units = "s"))
	float PresenceSendIntervalSeconds = 1.0f / 30.0f;

	UPROPERTY(EditDefaultsOnly, Category = "LanguageExchange|Multiplayer")
	FLinearColor RemoteBeamColor = FLinearColor(0.3f, 0.75f, 1.0f, 0.6f);

	// The beams' end dots and the dot above the head
	UPROPERTY(EditDefaultsOnly, Category = "LanguageExchange|Multiplayer")
	FLinearColor RemoteDotColor = FLinearColor(0.3f, 0.75f, 1.0f, 0.95f);

	UPROPERTY(EditDefaultsOnly, Category = "LanguageExchange|Multiplayer", meta = (ClampMin = "0.5", Units = "cm"))
	float RemoteHeadDotSizeCentimeters = 6.0f;

	// How far above the head (the centre between the eyes) the dot floats
	UPROPERTY(EditDefaultsOnly, Category = "LanguageExchange|Multiplayer", meta = (Units = "cm"))
	float RemoteHeadDotHeightCentimeters = 25.0f;

	// State

	// Sent by the player's own machine; the other machines show it
	UPROPERTY(ReplicatedUsing = HandlePresenceReplication)
	FLanguageExchangePlayerPresence Presence;

	FLanguageExchangePointerRay LocalLeftPointerRay;
	FLanguageExchangePointerRay LocalRightPointerRay;
	bool bIsLocalScreenPointing = false;
	FVector2D LocalScreenPoint = FVector2D::ZeroVector;
	uint32 LocalScreenFrameNumber = 0;
	FTimerHandle PresenceTimerHandle;
	FTimerHandle StatusTimerHandle;
	bool bHasShownRemotePresence = false;
};
