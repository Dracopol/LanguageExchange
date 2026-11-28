#pragma once

#include "CoreMinimal.h"
#include <atomic>

class FRHIGPUTextureReadback;

namespace LanguageExchange::Multiplayer
{
	// One camera frame on its way to the viewer: read back from the GPU (render thread), then compressed (worker
	// thread). Shared between the threads, so it outlives the remote view if that goes away first.
	struct FVideoFrameJob
	{
		uint32 FrameNumber = 0;
		FIntPoint SizePixels = FIntPoint::ZeroValue;
		int32 JpegQuality = 70;

		// The render target stores red first on some platforms (e.g. Vulkan on Android), blue first on others
		bool bIsRedFirst = false;

		TSharedPtr<FRHIGPUTextureReadback> Readback;
		TArray<FColor> Pixels;
		std::atomic<bool> bArePixelsReady = false;
		std::atomic<bool> bIsReadbackPollQueued = false;

		TArray64<uint8> Jpeg;
		double EncodeMilliseconds = 0.0;
	};
}
