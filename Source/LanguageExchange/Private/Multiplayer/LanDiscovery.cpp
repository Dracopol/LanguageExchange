#include "Multiplayer/LanDiscovery.h"

#include "IPAddress.h"
#include "LanguageExchange.h"
#include "Sockets.h"
#include "SocketSubsystem.h"

namespace LanguageExchange::Multiplayer
{
	namespace
	{
		constexpr int32 DiscoveryPort = 47810;
		constexpr int32 LastHostNumber = 254;
		constexpr int32 AddressesPerPoll = 8;
		constexpr double SearchIntervalSeconds = 1.0;
		constexpr int32 ReceiveBufferSizeBytes = 64;

		TConstArrayView<uint8> ToBytes(const ANSICHAR* const Message)
		{
			return TConstArrayView<uint8>(reinterpret_cast<const uint8*>(Message), FCStringAnsi::Strlen(Message));
		}

		const TConstArrayView<uint8> SearchMessage = ToBytes("LANGUAGEEXCHANGE_LAN_SEARCH");
		const TConstArrayView<uint8> HostMessage = ToBytes("LANGUAGEEXCHANGE_LAN_HOST");

		ISocketSubsystem* GetSocketSubsystem()
		{
			return ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
		}
	}

	FLanDiscovery::~FLanDiscovery()
	{
		Stop();
	}

	TOptional<FString> FLanDiscovery::FindLocalAddress()
	{
		bool bCanBindAll = false;
		const TSharedRef<FInternetAddr> Address = GetSocketSubsystem()->GetLocalHostAddr(*GLog, bCanBindAll);
		uint32 Ip = 0;
		Address->GetIp(Ip);
		if (Ip == 0 || (Ip >> 24) == 127)
		{
			return {};
		}
		return Address->ToString(false);
	}

	bool FLanDiscovery::StartAnswering()
	{
		return Open(DiscoveryPort);
	}

	bool FLanDiscovery::StartSearching()
	{
		NextHostNumber = LastHostNumber + 1;
		NextSearchSeconds = 0.0;
		return Open(0);
	}

	void FLanDiscovery::Stop()
	{
		if (Socket != nullptr)
		{
			Socket->Close();
			GetSocketSubsystem()->DestroySocket(Socket);
			Socket = nullptr;
		}
	}

	void FLanDiscovery::AnswerSearches()
	{
		if (Socket == nullptr)
		{
			return;
		}

		TSharedPtr<FInternetAddr> Sender;
		while (TryReceive(SearchMessage, Sender))
		{
			Send(HostMessage, *Sender);
		}
	}

	bool FLanDiscovery::TryFindHost(FString& OutHostAddress)
	{
		if (Socket == nullptr)
		{
			return false;
		}

		SendSearchMessages();

		TSharedPtr<FInternetAddr> Sender;
		if (!TryReceive(HostMessage, Sender))
		{
			return false;
		}
		OutHostAddress = Sender->ToString(false);
		return true;
	}

	bool FLanDiscovery::Open(const int32 Port)
	{
		Stop();

		ISocketSubsystem* const SocketSubsystem = GetSocketSubsystem();
		Socket = SocketSubsystem->CreateSocket(NAME_DGram, TEXT("LanguageExchange LAN discovery"),
			FNetworkProtocolTypes::IPv4);
		if (Socket == nullptr)
		{
			UE_LOG(LogLanguageExchange, Warning, TEXT("LAN discovery: could not create a socket"));
			return false;
		}
		Socket->SetNonBlocking(true);
		Socket->SetBroadcast(true);
		Socket->SetReuseAddr(true);

		const TSharedRef<FInternetAddr> BindAddress = SocketSubsystem->CreateInternetAddr(FNetworkProtocolTypes::IPv4);
		BindAddress->SetAnyAddress();
		BindAddress->SetPort(Port);
		if (!Socket->Bind(*BindAddress))
		{
			UE_LOG(LogLanguageExchange, Warning, TEXT("LAN discovery: could not open port %d"), Port);
			Stop();
			return false;
		}
		return true;
	}

	void FLanDiscovery::SendSearchMessages()
	{
		ISocketSubsystem* const SocketSubsystem = GetSocketSubsystem();

		// Each round starts with a broadcast, then goes through the subnet a few addresses per frame
		if (NextHostNumber > LastHostNumber)
		{
			const double NowSeconds = FPlatformTime::Seconds();
			if (NowSeconds < NextSearchSeconds)
			{
				return;
			}
			NextSearchSeconds = NowSeconds + SearchIntervalSeconds;
			NextHostNumber = 1;

			SubnetAddress = 0;
			bool bCanBindAll = false;
			SocketSubsystem->GetLocalHostAddr(*GLog, bCanBindAll)->GetIp(SubnetAddress);
			SubnetAddress &= 0xFFFFFF00;

			const TSharedRef<FInternetAddr> BroadcastAddress =
				SocketSubsystem->CreateInternetAddr(FNetworkProtocolTypes::IPv4);
			BroadcastAddress->SetBroadcastAddress();
			BroadcastAddress->SetPort(DiscoveryPort);
			Send(SearchMessage, *BroadcastAddress);
		}

		if (SubnetAddress == 0)
		{
			NextHostNumber = LastHostNumber + 1;
			return;
		}

		const TSharedRef<FInternetAddr> Address = SocketSubsystem->CreateInternetAddr(FNetworkProtocolTypes::IPv4);
		Address->SetPort(DiscoveryPort);
		for (int32 Count = 0; Count < AddressesPerPoll && NextHostNumber <= LastHostNumber; ++Count)
		{
			Address->SetIp(SubnetAddress | static_cast<uint32>(NextHostNumber));
			++NextHostNumber;
			Send(SearchMessage, *Address);
		}
	}

	void FLanDiscovery::Send(const TConstArrayView<uint8> Message, const FInternetAddr& Destination)
	{
		// Addresses without a device are expected while searching, so failures are ignored
		int32 BytesSent = 0;
		Socket->SendTo(Message.GetData(), Message.Num(), BytesSent, Destination);
	}

	bool FLanDiscovery::TryReceive(const TConstArrayView<uint8> ExpectedMessage, TSharedPtr<FInternetAddr>& OutSender)
	{
		uint32 PendingSizeBytes = 0;
		while (Socket->HasPendingData(PendingSizeBytes))
		{
			uint8 Buffer[ReceiveBufferSizeBytes];
			int32 BytesRead = 0;
			const TSharedRef<FInternetAddr> Sender = GetSocketSubsystem()->CreateInternetAddr();
			if (!Socket->RecvFrom(Buffer, ReceiveBufferSizeBytes, BytesRead, *Sender))
			{
				return false;
			}
			if (BytesRead == ExpectedMessage.Num()
				&& FMemory::Memcmp(Buffer, ExpectedMessage.GetData(), BytesRead) == 0)
			{
				OutSender = Sender;
				return true;
			}
		}
		return false;
	}
}
