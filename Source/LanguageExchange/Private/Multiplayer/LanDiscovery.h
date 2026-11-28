#pragma once

#include "CoreMinimal.h"

class FInternetAddr;
class FSocket;

namespace LanguageExchange::Multiplayer
{
	// Lets a joining player find the host on the local network without typing an address. Over UDP, the joiner sends
	// a search message as a broadcast and to every address of its /24 subnet (some routers drop broadcasts); the host
	// answers. Non-blocking: call AnswerSearches or TryFindHost every frame.
	class FLanDiscovery
	{
	public:
		// Setup
		~FLanDiscovery();

		// Functions

		// This device's address on the local network, if it has one
		static TOptional<FString> FindLocalAddress();

		bool StartAnswering();
		bool StartSearching();
		void Stop();

		// Replies to every player that is searching for a host
		void AnswerSearches();

		// Keeps searching; true once a host has replied
		bool TryFindHost(FString& OutHostAddress);

	private:
		// Functions
		bool Open(int32 Port);
		void SendSearchMessages();
		void Send(TConstArrayView<uint8> Message, const FInternetAddr& Destination);
		bool TryReceive(TConstArrayView<uint8> ExpectedMessage, TSharedPtr<FInternetAddr>& OutSender);

		// State
		FSocket* Socket = nullptr;
		uint32 SubnetAddress = 0;
		int32 NextHostNumber = 0;
		double NextSearchSeconds = 0.0;
	};
}
