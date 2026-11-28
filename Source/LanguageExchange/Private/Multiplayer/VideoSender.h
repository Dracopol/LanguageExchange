#pragma once

#include "CoreMinimal.h"

class FInternetAddr;
class FSocket;

namespace LanguageExchange::Multiplayer
{
	// A viewer the host streams to, and when it last asked
	struct FVideoViewer
	{
		TSharedRef<FInternetAddr> Address;
		double LastHelloSeconds = 0.0;
	};

	// The host's end of the remote view's video (see VideoProtocol.h). Non-blocking: call ReceiveHellos every frame.
	class FVideoSender
	{
	public:
		// Setup
		~FVideoSender();

		// Functions
		bool Start(int32 Port);
		void Stop();

		// Notes the viewers that asked for video and forgets the ones that stopped asking
		void ReceiveHellos();
		bool HasViewers() const { return !Viewers.IsEmpty(); }
		void SendFrame(uint32 FrameNumber, TConstArrayView<uint8> Jpeg);

	private:
		// State
		FSocket* Socket = nullptr;
		TArray<FVideoViewer> Viewers;
		TArray<uint8> PieceBuffer;
	};
}
