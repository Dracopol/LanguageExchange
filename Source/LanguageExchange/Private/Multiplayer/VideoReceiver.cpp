#include "Multiplayer/VideoReceiver.h"

#include "IPAddress.h"
#include "LanguageExchange.h"
#include "Multiplayer/VideoProtocol.h"
#include "Sockets.h"
#include "SocketSubsystem.h"

namespace LanguageExchange::Multiplayer
{
	namespace
	{
		ISocketSubsystem* GetSocketSubsystem()
		{
			return ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
		}
	}

	FVideoReceiver::~FVideoReceiver()
	{
		Stop();
	}

	bool FVideoReceiver::Start(const TSharedRef<FInternetAddr>& InHostAddress)
	{
		Stop();

		ISocketSubsystem* const SocketSubsystem = GetSocketSubsystem();
		Socket = SocketSubsystem->CreateSocket(NAME_DGram, TEXT("LanguageExchange video receiver"),
			FNetworkProtocolTypes::IPv4);
		if (Socket == nullptr)
		{
			UE_LOG(LogLanguageExchange, Warning, TEXT("Remote view: could not create the video socket"));
			return false;
		}
		Socket->SetNonBlocking(true);
		int32 ActualSizeBytes = 0;
		Socket->SetReceiveBufferSize(VideoProtocol::SocketBufferSizeBytes, ActualSizeBytes);

		// Any free port; the host answers to wherever the hello came from
		const TSharedRef<FInternetAddr> BindAddress = SocketSubsystem->CreateInternetAddr(FNetworkProtocolTypes::IPv4);
		BindAddress->SetAnyAddress();
		BindAddress->SetPort(0);
		if (!Socket->Bind(*BindAddress))
		{
			UE_LOG(LogLanguageExchange, Warning, TEXT("Remote view: could not open a video socket"));
			Stop();
			return false;
		}

		HostAddress = InHostAddress;
		NextHelloSeconds = 0.0;
		UE_LOG(LogLanguageExchange, Log, TEXT("Remote view: asking %s for video"), *HostAddress->ToString(true));
		return true;
	}

	void FVideoReceiver::Stop()
	{
		if (Socket != nullptr)
		{
			Socket->Close();
			GetSocketSubsystem()->DestroySocket(Socket);
			Socket = nullptr;
		}
		bHasFrame = false;
	}

	bool FVideoReceiver::TryReceiveFrame(TArray<uint8>& OutJpeg, uint32& OutFrameNumber)
	{
		using namespace VideoProtocol;

		if (Socket == nullptr)
		{
			return false;
		}

		const double NowSeconds = FPlatformTime::Seconds();
		if (NowSeconds >= NextHelloSeconds)
		{
			NextHelloSeconds = NowSeconds + HelloIntervalSeconds;
			int32 BytesSent = 0;
			Socket->SendTo(reinterpret_cast<const uint8*>(HelloMessage), FCStringAnsi::Strlen(HelloMessage), BytesSent,
				*HostAddress);
		}

		const TSharedRef<FInternetAddr> Sender = GetSocketSubsystem()->CreateInternetAddr();
		uint32 PendingSizeBytes = 0;
		while (Socket->HasPendingData(PendingSizeBytes))
		{
			uint8 Buffer[PieceHeaderSizeBytes + MaximumPiecePayloadBytes];
			int32 BytesRead = 0;
			if (!Socket->RecvFrom(Buffer, UE_ARRAY_COUNT(Buffer), BytesRead, *Sender))
			{
				break;
			}

			uint32 Magic = 0;
			uint32 PieceFrameNumber = 0;
			uint16 PieceIndex = 0;
			uint16 PiecesInFrame = 0;
			if (BytesRead <= PieceHeaderSizeBytes)
			{
				continue;
			}
			FMemory::Memcpy(&Magic, &Buffer[0], sizeof(Magic));
			FMemory::Memcpy(&PieceFrameNumber, &Buffer[4], sizeof(PieceFrameNumber));
			FMemory::Memcpy(&PieceIndex, &Buffer[8], sizeof(PieceIndex));
			FMemory::Memcpy(&PiecesInFrame, &Buffer[10], sizeof(PiecesInFrame));
			if (Magic != PieceMagic || PiecesInFrame == 0 || PieceIndex >= PiecesInFrame)
			{
				continue;
			}

			// Older frames are done or given up; a newer one replaces the one being put together
			if (bHasCompletedFrame && PieceFrameNumber <= LastCompletedFrameNumber)
			{
				continue;
			}
			if (!bHasFrame || PieceFrameNumber > FrameNumber)
			{
				if (bHasFrame)
				{
					++IncompleteFrameCount;
				}
				StartFrame(PieceFrameNumber, PiecesInFrame);
			}
			else if (PieceFrameNumber < FrameNumber || PiecesInFrame != PieceCount)
			{
				continue;
			}

			if (IsPieceReceived[PieceIndex])
			{
				continue;
			}
			const int32 PayloadBytes = BytesRead - PieceHeaderSizeBytes;
			FMemory::Memcpy(&FrameBytes[PieceIndex * MaximumPiecePayloadBytes], &Buffer[PieceHeaderSizeBytes],
				PayloadBytes);
			if (PieceIndex == PieceCount - 1)
			{
				LastPieceSizeBytes = PayloadBytes;
			}
			IsPieceReceived[PieceIndex] = true;
			++ReceivedPieceCount;

			if (ReceivedPieceCount == PieceCount)
			{
				const int32 FrameSizeBytes = (PieceCount - 1) * MaximumPiecePayloadBytes + LastPieceSizeBytes;
				OutJpeg = TArray<uint8>(FrameBytes.GetData(), FrameSizeBytes);
				OutFrameNumber = FrameNumber;
				bHasFrame = false;
				bHasCompletedFrame = true;
				LastCompletedFrameNumber = FrameNumber;
				return true;
			}
		}
		return false;
	}

	int32 FVideoReceiver::TakeIncompleteFrameCount()
	{
		const int32 Count = IncompleteFrameCount;
		IncompleteFrameCount = 0;
		return Count;
	}

	void FVideoReceiver::StartFrame(const uint32 InFrameNumber, const int32 InPieceCount)
	{
		bHasFrame = true;
		FrameNumber = InFrameNumber;
		PieceCount = InPieceCount;
		ReceivedPieceCount = 0;
		LastPieceSizeBytes = 0;
		IsPieceReceived.Init(false, InPieceCount);
		FrameBytes.SetNumUninitialized(InPieceCount * VideoProtocol::MaximumPiecePayloadBytes);
	}
}
