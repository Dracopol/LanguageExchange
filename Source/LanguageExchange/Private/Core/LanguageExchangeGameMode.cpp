#include "Core/LanguageExchangeGameMode.h"

#include "Core/LanguageExchangePlayerController.h"
#include "Core/LanguageExchangePlayerPawn.h"
#include "Engine/World.h"
#include "Multiplayer/LanguageExchangeMultiplayerSettings.h"
#include "Multiplayer/LanguageExchangeRemoteView.h"

ALanguageExchangeGameMode::ALanguageExchangeGameMode()
{
	PlayerControllerClass = ALanguageExchangePlayerController::StaticClass();
	DefaultPawnClass = ALanguageExchangePlayerPawn::StaticClass();
	RemoteViewClass = ALanguageExchangeRemoteView::StaticClass();
}

void ALanguageExchangeGameMode::BeginPlay()
{
	Super::BeginPlay();

	// The game mode only exists on the host (or when playing alone, before hosting)
	if (GetDefault<ULanguageExchangeMultiplayerSettings>()->IsRemoteView() && RemoteViewClass != nullptr)
	{
		GetWorld()->SpawnActor<ALanguageExchangeRemoteView>(RemoteViewClass);
	}
}
