#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "LanguageExchangeGameMode.generated.h"

class ALanguageExchangeRemoteView;

UCLASS()
class ALanguageExchangeGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	// Setup
	ALanguageExchangeGameMode();

protected:
	// Setup
	virtual void BeginPlay() override;

private:
	// Settings

	// Spawned on the host in remote view (see ULanguageExchangeMultiplayerSettings); replicates to the viewer
	UPROPERTY(EditDefaultsOnly, Category = "LanguageExchange|Multiplayer")
	TSubclassOf<ALanguageExchangeRemoteView> RemoteViewClass;
};
