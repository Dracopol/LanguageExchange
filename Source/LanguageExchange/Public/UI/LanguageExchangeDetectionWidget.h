#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Styling/SlateBrush.h"
#include "UI/LanguageExchangeCameraView.h"
#include "LanguageExchangeDetectionWidget.generated.h"

// A camera image with a box and name around each detected object, and a status line: the full-screen 2D overlay on
// PC (the local detection) and the remote viewer's screen (the host's video). Draws everything itself, so it needs no
// Widget Blueprint.
UCLASS()
class ULanguageExchangeDetectionWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	// Functions
	void SetView(const TScriptInterface<ILanguageExchangeCameraView>& InView);

protected:
	// Setup
	virtual void NativeConstruct() override;

	// Functions
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
		const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId,
		const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	// Functions
	void PaintBox(FSlateWindowElementList& OutDrawElements, const FGeometry& AllottedGeometry, int32 LayerId,
		const FBox2D& Bounds, const FLinearColor& Color) const;
	void PaintLabel(FSlateWindowElementList& OutDrawElements, const FGeometry& AllottedGeometry, int32 LayerId,
		const FText& Text, const FVector2D& TopLeft, const FLinearColor& BackgroundColor) const;
	FVector2D MeasureLabel(const FText& Text) const;
	FSlateFontInfo GetLabelFont() const;

	// Settings
	UPROPERTY(EditDefaultsOnly, Category = "LanguageExchange|UI")
	FLinearColor BoxColor = FLinearColor(0.0f, 0.8f, 0.0f);

	// For the detection the player points at
	UPROPERTY(EditDefaultsOnly, Category = "LanguageExchange|UI")
	FLinearColor HighlightedBoxColor = FLinearColor(1.0f, 0.8f, 0.1f);

	UPROPERTY(EditDefaultsOnly, Category = "LanguageExchange|UI", meta = (ClampMin = "1"))
	float BoxThickness = 3.0f;

	UPROPERTY(EditDefaultsOnly, Category = "LanguageExchange|UI", meta = (ClampMin = "6"))
	int32 LabelFontSize = 20;

	// State
	TWeakInterfacePtr<ILanguageExchangeCameraView> View;

	// Points at the view's current texture; updated while painting, since the texture can appear or change later
	mutable FSlateBrush CameraBrush;
};
