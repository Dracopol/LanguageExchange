#pragma once

#include "CoreMinimal.h"
#include "Engine/NetSerialization.h"
#include "Pointing/LanguageExchangePointerRay.h"
#include "LanguageExchangePlayerPresence.generated.h"

// What the other players see of a player: where their head is and where they point, in world space
USTRUCT()
struct FLanguageExchangePlayerPresence
{
	GENERATED_BODY()

	// Set by the player's machine, so the first presence differs from the default and gets replicated even when the
	// rest happens to match it (e.g. a player without a headset, whose head stays at the origin)
	UPROPERTY()
	bool bIsKnown = false;

	UPROPERTY()
	FVector_NetQuantize10 HeadLocation = FVector_NetQuantize10(0.0, 0.0, 0.0);

	UPROPERTY()
	FLanguageExchangePointerRay LeftPointer;

	UPROPERTY()
	FLanguageExchangePointerRay RightPointer;

	// Remote view: where the viewer points on the screen, normalised to the image (0..1, top left at 0), and which of
	// the host's video frames was showing; that frame's camera pose turns the point into a ray in the host's room
	UPROPERTY()
	bool bIsPointingAtScreen = false;

	UPROPERTY()
	FVector2D ScreenPoint = FVector2D::ZeroVector;

	UPROPERTY()
	uint32 ScreenFrameNumber = 0;
};
