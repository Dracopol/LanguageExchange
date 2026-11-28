#pragma once

#include "CoreMinimal.h"

class FInternetAddr;
class FSocket;

namespace LanguageExchange::Multiplayer
{
	// The viewer's end of the remote view's video (see VideoProtocol.h): asks the host for video and puts the pieces
	// back together. Non-blocking: call TryReceiveFrame every frame.
	class FVideoReceiver
	{
	public:
		// Setup
		~FVideoReceiver();

		// Functions

		// The host's video address (its IP address and video port)
		bool Start(const TSharedRef<FInternetAddr>& InHostAddress);
		void Stop();

		// Keeps asking the host for video; true when a whole new frame has arrived
		bool TryReceiveFrame(TArray<uint8>& OutJpeg, uint32& OutFrameNumber);

		// Frames given up because a piece was missing, since the last call
		int32 TakeIncompleteFrameCount();

	private:
		// Functions
		void StartFrame(uint32 InFrameNumber, int32 InPieceCount);

		// State
		FSocket* Socket = nullptr;
		TSharedPtr<FInternetAddr> HostAddress;
		double NextHelloSeconds = 0.0;

		// The frame being put together: its pieces in order, a piece's place given by its index
		bool bHasFrame = false;
		uint32 FrameNumber = 0;
		int32 PieceCount = 0;
		int32 ReceivedPieceCount = 0;
		int32 LastPieceSizeBytes = 0;
		TArray<bool> IsPieceReceived;
		TArray<uint8> FrameBytes;
		bool bHasCompletedFrame = false;
		uint32 LastCompletedFrameNumber = 0;
		int32 IncompleteFrameCount = 0;
	};
}
