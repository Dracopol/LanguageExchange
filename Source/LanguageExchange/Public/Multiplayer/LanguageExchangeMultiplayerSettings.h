#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "LanguageExchangeMultiplayerSettings.generated.h"

// Project Settings > LanguageExchange > Multiplayer
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Multiplayer"))
class ULanguageExchangeMultiplayerSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	// Functions
	virtual FName GetCategoryName() const override { return TEXT("LanguageExchange"); }

	bool IsRemoteView() const { return bIsRemoteView; }
	float GetVideoFramesPerSecond() const { return VideoFramesPerSecond; }
	FIntPoint GetVideoSizePixels() const { return VideoSizePixels; }
	int32 GetVideoJpegQuality() const { return VideoJpegQuality; }
	int32 GetVideoPort() const { return VideoPort; }
	float GetScreenWidthCentimeters() const { return ScreenWidthCentimeters; }
	float GetScreenDistanceCentimeters() const { return ScreenDistanceCentimeters; }
	FIntPoint GetScreenSizePixels() const { return ScreenSizePixels; }

private:
	// Settings

	// On: the host is the room (passthrough, detection) and streams its camera; the joining player is a viewer who
	// sees it on a floating screen in a dark space. Off: both players share one room (each sees the other's head and
	// beams).
	UPROPERTY(Config, EditDefaultsOnly, Category = "LanguageExchange|Multiplayer")
	bool bIsRemoteView = true;

	UPROPERTY(Config, EditDefaultsOnly, Category = "LanguageExchange|Multiplayer|Video",
		meta = (ClampMin = "1", ClampMax = "30"))
	float VideoFramesPerSecond = 10.0f;

	// The camera image is scaled to this size before it is sent
	UPROPERTY(Config, EditDefaultsOnly, Category = "LanguageExchange|Multiplayer|Video")
	FIntPoint VideoSizePixels = FIntPoint(640, 480);

	UPROPERTY(Config, EditDefaultsOnly, Category = "LanguageExchange|Multiplayer|Video",
		meta = (ClampMin = "10", ClampMax = "100"))
	int32 VideoJpegQuality = 70;

	// UDP port the host sends the video from (the viewer asks for it there)
	UPROPERTY(Config, EditDefaultsOnly, Category = "LanguageExchange|Multiplayer|Video")
	int32 VideoPort = 47811;

	UPROPERTY(Config, EditDefaultsOnly, Category = "LanguageExchange|Multiplayer|Viewer",
		meta = (ClampMin = "10", Units = "cm"))
	float ScreenWidthCentimeters = 160.0f;

	UPROPERTY(Config, EditDefaultsOnly, Category = "LanguageExchange|Multiplayer|Viewer",
		meta = (ClampMin = "30", Units = "cm"))
	float ScreenDistanceCentimeters = 150.0f;

	// Resolution of the screen widget (image, boxes and names are drawn into it)
	UPROPERTY(Config, EditDefaultsOnly, Category = "LanguageExchange|Multiplayer|Viewer")
	FIntPoint ScreenSizePixels = FIntPoint(1280, 960);
};
