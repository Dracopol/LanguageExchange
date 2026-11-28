#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "LanguageExchangePlayerController.generated.h"

class ALanguageExchangeDetectionLabels;
class ALanguageExchangePointer;
class ULanguageExchangeDetectionWidget;

// The local player's session: with a headset, mixed reality (passthrough, depth sensing), detection labels in the room
// and pointing; without one, the 2D detection overlay (webcam test on PC). Each machine only sets up its own player.
UCLASS()
class ALanguageExchangePlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	// Setup
	ALanguageExchangePlayerController();

	// Functions

	// Null when not spawned (e.g. without a headset, or the labels for a remote viewer)
	ALanguageExchangeDetectionLabels* GetDetectionLabels() const { return DetectionLabels; }
	ALanguageExchangePointer* GetPointer() const { return Pointer; }

protected:
	// Setup
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void SetupInputComponent() override;

private:
	// Event handlers

	// A on the right controller (H on a keyboard), B (J): hosting and joining (see ULanguageExchangeSessionSubsystem)
	void HandlePrimaryPress();
	void HandleSecondaryPress();

	// Functions
	void StartRemoteViewer();
	void StartMixedReality() const;
	void StartPassthrough() const;
	void StartDepthSensing() const;
	void StopDepthSensing() const;

	// Settings
	UPROPERTY(EditDefaultsOnly, Category = "LanguageExchange|UI")
	TSubclassOf<ULanguageExchangeDetectionWidget> DetectionWidgetClass;

	// Spawned when a headset is active
	UPROPERTY(EditDefaultsOnly, Category = "LanguageExchange|UI")
	TSubclassOf<ALanguageExchangeDetectionLabels> DetectionLabelsClass;

	// Spawned when a headset is active
	UPROPERTY(EditDefaultsOnly, Category = "LanguageExchange|Pointing")
	TSubclassOf<ALanguageExchangePointer> PointerClass;

	// State
	UPROPERTY()
	TObjectPtr<ULanguageExchangeDetectionWidget> DetectionWidget;

	UPROPERTY()
	TObjectPtr<ALanguageExchangeDetectionLabels> DetectionLabels;

	UPROPERTY()
	TObjectPtr<ALanguageExchangePointer> Pointer;
};
