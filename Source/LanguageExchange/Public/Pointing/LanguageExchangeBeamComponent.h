#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "LanguageExchangeBeamComponent.generated.h"

struct FLanguageExchangePointerRay;
class UWidgetComponent;

// A pointing beam drawn in the room: a thin strip from the hand along the ray, turned around the ray to face the
// viewer, with a dot where it ends on something. Draws through two world-space widget components, created at
// BeginPlay.
UCLASS(ClassGroup = "LanguageExchange", meta = (BlueprintSpawnableComponent))
class ULanguageExchangeBeamComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	// Functions

	// Hidden when the ray isn't pointing
	void ShowBeam(const FLanguageExchangePointerRay& Ray, const FVector& ViewLocation);
	void HideBeam();

	// Call before BeginPlay (e.g. in the owner's constructor)
	void SetColors(const FLinearColor& InBeamColor, const FLinearColor& InEndColor);

protected:
	// Setup
	virtual void BeginPlay() override;

private:
	// Functions
	UWidgetComponent* CreateFillComponent(const FIntPoint& SizePixels, const FVector2D& Pivot,
		const FLinearColor& Color, bool bIsRound);

	// Components
	UPROPERTY()
	TObjectPtr<UWidgetComponent> StripComponent;

	UPROPERTY()
	TObjectPtr<UWidgetComponent> EndComponent;

	// Settings
	UPROPERTY(EditDefaultsOnly, Category = "LanguageExchange|Pointing", meta = (ClampMin = "0.01", Units = "cm"))
	float WidthCentimeters = 0.3f;

	// Dot size at 1 m from the eyes; scaled with distance so the dot always looks the same size
	UPROPERTY(EditDefaultsOnly, Category = "LanguageExchange|Pointing", meta = (ClampMin = "0.1", Units = "cm"))
	float EndSizeAtOneMeterCentimeters = 1.2f;

	UPROPERTY(EditDefaultsOnly, Category = "LanguageExchange|Pointing")
	FLinearColor BeamColor = FLinearColor(1.0f, 1.0f, 1.0f, 0.5f);

	UPROPERTY(EditDefaultsOnly, Category = "LanguageExchange|Pointing")
	FLinearColor EndColor = FLinearColor(1.0f, 1.0f, 1.0f, 0.9f);

	// Resolutions of the strip and dot widgets, which are stretched to their size in the room
	UPROPERTY(EditDefaultsOnly, Category = "LanguageExchange|Pointing")
	FIntPoint StripSizePixels = FIntPoint(8, 256);

	UPROPERTY(EditDefaultsOnly, Category = "LanguageExchange|Pointing")
	FIntPoint EndSizePixels = FIntPoint(64, 64);
};
