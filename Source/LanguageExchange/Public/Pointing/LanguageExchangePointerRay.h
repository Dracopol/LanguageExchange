#pragma once

#include "CoreMinimal.h"
#include "Engine/NetSerialization.h"
#include "LanguageExchangePointerRay.generated.h"

// One hand's pointing beam as its player sees it, in world space; shared with the other players so they see it too
USTRUCT()
struct FLanguageExchangePointerRay
{
	GENERATED_BODY()

	// Off while the hand isn't tracked (no controller in it, or the hand isn't seen)
	UPROPERTY()
	bool bIsPointing = false;

	UPROPERTY()
	FVector_NetQuantize10 Origin = FVector_NetQuantize10(0.0, 0.0, 0.0);

	UPROPERTY()
	FVector_NetQuantizeNormal Direction = FVector_NetQuantizeNormal(1.0, 0.0, 0.0);

	UPROPERTY()
	float LengthCentimeters = 0.0f;

	// Ends on a shown object or a real surface (drawn with a dot there), rather than in the air
	UPROPERTY()
	bool bHasEnd = false;
};
