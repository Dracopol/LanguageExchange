#include "Multiplayer/VideoSender.h"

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

	FVideoSender::~FVideoSender()
	{
		Stop();
	}

	bool FVideoSender::Start(const int32 Port)
	{
		Stop();

		ISocketSubsystem* const SocketSubsystem = GetSocketSubsystem();
		Socket = SocketSubsystem->CreateSocket(NAME_DGram, TEXT("LanguageExchange video sender"),
			FNetworkProtocolTypes::IPv4);
		if (Socket == nullptr)
		{
			UE_LOG(LogLanguageExchange, Warning, TEXT("Remote view: could not create the video socket"));
			return false;
		}
		Socket->SetNonBlocking(true);
		int32 ActualSizeBytes = 0;
		Socket->SetSendBufferSize(VideoProtocol::SocketBufferSizeBytes, ActualSizeBytes);

		const TSharedRef<FInternetAddr> BindAddress = SocketSubsystem->CreateInternetAddr(FNetworkProtocolTypes::IPv4);
		BindAddress->SetAnyAddress();
		BindAddress->SetPort(Port);
		if (!Socket->Bind(*BindAddress))
		{
			UE_LOG(LogLanguageExchange, Warning, TEXT("Remote view: could not open the video port %d"), Port);
			Stop();
			return false;
		}
		UE_LOG(LogLanguageExchange, Log, TEXT("Remote view: video port %d open"), Port);
		return true;
	}

	void FVideoSender::Stop()
	{
		if (Socket != nullptr)
		{
			Socket->Close();
			GetSocketSubsystem()->DestroySocket(Socket);
			Socket = nullptr;
		}
		Viewers.Reset();
	}

	void FVideoSender::ReceiveHellos()
	{
		if (Socket == nullptr)
		{
			return;
		}

		const double NowSeconds = FPlatformTime::Seconds();
		const int32 HelloSizeBytes = FCStringAnsi::Strlen(VideoProtocol::HelloMessage);
		uint32 PendingSizeBytes = 0;
		while (Socket->HasPendingData(PendingSizeBytes))
		{
			uint8 Buffer[64];
			int32 BytesRead = 0;
			const TSharedRef<FInternetAddr> Sender = GetSocketSubsystem()->CreateInternetAddr();
			if (!Socket->RecvFrom(Buffer, UE_ARRAY_COUNT(Buffer), BytesRead, *Sender))
			{
				break;
			}
			if (BytesRead != HelloSizeBytes || FMemory::Memcmp(Buffer, VideoProtocol::HelloMessage, BytesRead) != 0)
			{
				continue;
			}

			FVideoViewer* const KnownViewer =
				Viewers.FindByPredicate([&Sender](const FVideoViewer& Viewer) { return *Viewer.Address == *Sender; });
			if (KnownViewer != nullptr)
			{
				KnownViewer->LastHelloSeconds = NowSeconds;
			}
			else
			{
				Viewers.Add(FVideoViewer{ Sender, NowSeconds });
				UE_LOG(LogLanguageExchange, Log, TEXT("Remote view: streaming to %s"), *Sender->ToString(true));
			}
		}

		for (int32 Index = Viewers.Num() - 1; Index >= 0; --Index)
		{
			if (NowSeconds - Viewers[Index].LastHelloSeconds > VideoProtocol::ViewerTimeoutSeconds)
			{
				UE_LOG(LogLanguageExchange, Log, TEXT("Remote view: %s stopped watching"),
					*Viewers[Index].Address->ToString(true));
				Viewers.RemoveAtSwap(Index);
			}
		}
	}

	void FVideoSender::SendFrame(const uint32 FrameNumber, const TConstArrayView<uint8> Jpeg)
	{
		using namespace VideoProtocol;

		const int32 PieceCount = FMath::DivideAndRoundUp(Jpeg.Num(), MaximumPiecePayloadBytes);
		if (Socket == nullptr || PieceCount <= 0 || PieceCount > MAX_uint16)
		{
			return;
		}

		for (int32 PieceIndex = 0; PieceIndex < PieceCount; ++PieceIndex)
		{
			const int32 Offset = PieceIndex * MaximumPiecePayloadBytes;
			const int32 PayloadBytes = FMath::Min(MaximumPiecePayloadBytes, Jpeg.Num() - Offset);
			const uint16 Index16 = static_cast<uint16>(PieceIndex);
			const uint16 Count16 = static_cast<uint16>(PieceCount);

			PieceBuffer.SetNumUninitialized(PieceHeaderSizeBytes + PayloadBytes);
			FMemory::Memcpy(&PieceBuffer[0], &PieceMagic, sizeof(PieceMagic));
			FMemory::Memcpy(&PieceBuffer[4], &FrameNumber, sizeof(FrameNumber));
			FMemory::Memcpy(&PieceBuffer[8], &Index16, sizeof(Index16));
			FMemory::Memcpy(&PieceBuffer[10], &Count16, sizeof(Count16));
			FMemory::Memcpy(&PieceBuffer[PieceHeaderSizeBytes], &Jpeg[Offset], PayloadBytes);

			for (const FVideoViewer& Viewer : Viewers)
			{
				int32 BytesSent = 0;
				Socket->SendTo(PieceBuffer.GetData(), PieceBuffer.Num(), BytesSent, *Viewer.Address);
			}
		}
	}
}
