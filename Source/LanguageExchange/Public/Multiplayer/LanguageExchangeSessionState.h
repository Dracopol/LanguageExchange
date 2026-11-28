#pragma once

#include "CoreMinimal.h"
#include "LanguageExchangeSessionState.generated.h"

// Where the local player is in hosting or joining a session on the local network
UENUM()
enum class ELanguageExchangeSessionState : uint8
{
	// Playing alone, ready to host or join
	Idle,
	// Looking for a host on the local network
	Searching,
	// Found a host, travelling to its session
	Connecting,
	Hosting,
	Joined,
};
