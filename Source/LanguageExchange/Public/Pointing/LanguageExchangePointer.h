#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "InputCoreTypes.h"
#include "Pointing/LanguageExchangePointerRay.h"
#include "LanguageExchangePointer.generated.h"

class ALanguageExchangeDetectionLabels;
class ALanguageExchangePlayerPawn;
class ALanguageExchangeRemoteView;
class ULanguageExchangeBeamComponent;
class UMRUKSubsystem;

// The local player's pointing: a beam from each hand (hand tracking) or controller, with a dot where it hits a shown
// object, the remote view's screen (for a viewer) or a real surface (the headset's depth sensing). The shown objects
// the beams point at are highlighted by the detection labels, the point on the screen by the remote view, and the
// beams are shared with the other players through the player's pawn. Spawned by the player controller when a headset
// is active, and for a remote viewer.
UCLASS()
class ALanguageExchangePointer : public AActor
{
	GENERATED_BODY()

public:
	// Setup
	ALanguageExchangePointer();

	// Update
	virtual void Tick(float DeltaSeconds) override;

	// Functions

	// The objects to point at
	void SetDetectionLabels(ALanguageExchangeDetectionLabels* InDetectionLabels);

	// The screen to point at (remote viewer)
	void SetRemoteView(ALanguageExchangeRemoteView* InRemoteView);

	// Off for a remote viewer: the real room around them isn't what they see
	void SetTracesSurfaces(bool bInTracesSurfaces);

private:
	// Functions
	FLanguageExchangePointerRay ComputePointerRay(EControllerHand Hand, const ALanguageExchangeDetectionLabels* Labels,
		const ALanguageExchangeRemoteView* View, TArray<int32, TInlineAllocator<2>>& OutPointedLabelIds,
		TOptional<FVector2D>& OutScreenPoint) const;
	bool TryGetPointerRay(EControllerHand Hand, FVector& OutOrigin, FVector& OutDirection) const;
	TOptional<double> TraceSurfaceCentimeters(const FVector& Origin, const FVector& Direction) const;
	FVector GetViewLocation() const;
	ALanguageExchangePlayerPawn* GetPlayerPawn() const;
	UMRUKSubsystem* GetMixedRealitySubsystem() const;

	// Components
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<USceneComponent> RootSceneComponent;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<ULanguageExchangeBeamComponent> LeftBeamComponent;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<ULanguageExchangeBeamComponent> RightBeamComponent;

	// Settings

	// How far the beam looks for a real surface to end on
	UPROPERTY(EditDefaultsOnly, Category = "LanguageExchange|Pointing", meta = (ClampMin = "10", Units = "cm"))
	float MaximumBeamLengthCentimeters = 400.0f;

	// When it hits nothing
	UPROPERTY(EditDefaultsOnly, Category = "LanguageExchange|Pointing", meta = (ClampMin = "1", Units = "cm"))
	float UnendedBeamLengthCentimeters = 100.0f;

	// State
	TWeakObjectPtr<ALanguageExchangeDetectionLabels> DetectionLabels;
	TWeakObjectPtr<ALanguageExchangeRemoteView> RemoteView;
	bool bTracesSurfaces = true;
};
