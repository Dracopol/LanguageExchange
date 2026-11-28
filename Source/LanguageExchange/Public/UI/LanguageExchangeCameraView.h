#pragma once

#include "CoreMinimal.h"
#include "Detection/LanguageExchangeDetection.h"
#include "UObject/Interface.h"
#include "LanguageExchangeCameraView.generated.h"

class UTexture;

UINTERFACE(meta = (CannotImplementInterfaceInBlueprint))
class ULanguageExchangeCameraView : public UInterface
{
	GENERATED_BODY()
};

// A camera image with the objects detected in it, as ULanguageExchangeDetectionWidget draws it: the local detection
// (the 2D overlay on PC) or the host's video on the remote viewer's screen
class ILanguageExchangeCameraView
{
	GENERATED_BODY()

public:
	// Functions

	// Null while there is no image yet
	virtual UTexture* GetViewTexture() const = 0;
	virtual FIntPoint GetViewSizePixels() const = 0;

	// Bounds are normalised to the image
	virtual TConstArrayView<FLanguageExchangeDetection> GetViewDetections() const = 0;

	// One line about what's going on (e.g. loading, waiting for video)
	virtual FText GetViewStatusText() const = 0;

	// The detection the player points at, drawn in another colour; INDEX_NONE for none
	virtual int32 GetViewHighlightedDetectionIndex() const { return INDEX_NONE; }
};
