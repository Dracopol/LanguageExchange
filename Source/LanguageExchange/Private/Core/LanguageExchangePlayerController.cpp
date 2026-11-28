#include "Core/LanguageExchangePlayerController.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HeadMountedDisplayFunctionLibrary.h"
#include "LanguageExchange.h"
#include "MRUtilityKitSubsystem.h"
#include "Detection/LanguageExchangeObjectDetectionSubsystem.h"
#include "Multiplayer/LanguageExchangeMultiplayerSettings.h"
#include "Multiplayer/LanguageExchangeSessionSubsystem.h"
#include "OculusXRPassthroughSubsystem.h"
#include "Pointing/LanguageExchangePointer.h"
#include "UI/LanguageExchangeDetectionLabels.h"
#include "UI/LanguageExchangeDetectionWidget.h"

ALanguageExchangePlayerController::ALanguageExchangePlayerController()
{
	DetectionWidgetClass = ULanguageExchangeDetectionWidget::StaticClass();
	DetectionLabelsClass = ALanguageExchangeDetectionLabels::StaticClass();
	PointerClass = ALanguageExchangePointer::StaticClass();
}

void ALanguageExchangePlayerController::BeginPlay()
{
	Super::BeginPlay();

	// A listen server also has the other players' controllers; only the local player gets set up
	if (!IsLocalController())
	{
		return;
	}

	// A remote viewer sits in a dark space and watches the host's room on a screen (ALanguageExchangeRemoteView)
	if (GetNetMode() == NM_Client && GetDefault<ULanguageExchangeMultiplayerSettings>()->IsRemoteView())
	{
		StartRemoteViewer();
		return;
	}

	// A 2D overlay isn't visible in the headset (on Quest, Slate draws it into the left eye's image and blanks the
	// scene there), so in VR the detections are shown as labels in the room instead
	if (UHeadMountedDisplayFunctionLibrary::IsHeadMountedDisplayEnabled())
	{
		StartMixedReality();

		if (DetectionLabelsClass != nullptr)
		{
			DetectionLabels = GetWorld()->SpawnActor<ALanguageExchangeDetectionLabels>(DetectionLabelsClass);
		}

		// Owned by this controller, whose camera the beams face
		if (PointerClass != nullptr)
		{
			FActorSpawnParameters SpawnParameters;
			SpawnParameters.Owner = this;
			Pointer = GetWorld()->SpawnActor<ALanguageExchangePointer>(PointerClass, SpawnParameters);
			Pointer->SetDetectionLabels(DetectionLabels);
		}
	}
	else
	{
		UE_LOG(LogLanguageExchange, Log, TEXT("No headset active; skipping passthrough"));
		if (DetectionWidgetClass != nullptr)
		{
			DetectionWidget = CreateWidget<ULanguageExchangeDetectionWidget>(this, DetectionWidgetClass);
			DetectionWidget->SetView(GetWorld()->GetSubsystem<ULanguageExchangeObjectDetectionSubsystem>());
			DetectionWidget->AddToViewport();
		}
	}
}

void ALanguageExchangePlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (IsValid(DetectionWidget))
	{
		DetectionWidget->RemoveFromParent();
		DetectionWidget = nullptr;
	}

	if (IsValid(Pointer))
	{
		Pointer->Destroy();
		Pointer = nullptr;
	}

	if (IsValid(DetectionLabels))
	{
		DetectionLabels->Destroy();
		DetectionLabels = nullptr;
	}

	if (IsLocalController() && UHeadMountedDisplayFunctionLibrary::IsHeadMountedDisplayEnabled())
	{
		StopDepthSensing();
	}

	Super::EndPlay(EndPlayReason);
}

void ALanguageExchangePlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();

	// Action mappings from DefaultInput.ini: OpenXR builds its controller actions from them while the project has no
	// Enhanced Input mapping contexts
	InputComponent->BindAction(TEXT("Primary"), IE_Pressed, this, &ThisClass::HandlePrimaryPress);
	InputComponent->BindAction(TEXT("Secondary"), IE_Pressed, this, &ThisClass::HandleSecondaryPress);
}

void ALanguageExchangePlayerController::HandlePrimaryPress()
{
	GetGameInstance()->GetSubsystem<ULanguageExchangeSessionSubsystem>()->PressPrimaryButton();
}

void ALanguageExchangePlayerController::HandleSecondaryPress()
{
	GetGameInstance()->GetSubsystem<ULanguageExchangeSessionSubsystem>()->PressSecondaryButton();
}

void ALanguageExchangePlayerController::StartRemoteViewer()
{
	// The passthrough layer outlives levels, so it's still on from before joining
	if (UOculusXRPassthroughSubsystem* const PassthroughSubsystem =
		UOculusXRPassthroughSubsystem::GetPassthroughSubsystem(GetWorld()))
	{
		PassthroughSubsystem->DestroyPersistentPassthrough();
	}
	UE_LOG(LogLanguageExchange, Log, TEXT("Remote viewer: dark space, watching the host's camera"));

	// For pointing at the screen; the remote view registers itself with it once it has arrived
	if (PointerClass != nullptr)
	{
		FActorSpawnParameters SpawnParameters;
		SpawnParameters.Owner = this;
		Pointer = GetWorld()->SpawnActor<ALanguageExchangePointer>(PointerClass, SpawnParameters);
		Pointer->SetTracesSurfaces(false);
	}
}

void ALanguageExchangePlayerController::StartMixedReality() const
{
	// Standing experience: Z = 0 is the real floor, so virtual content can sit on real tables and floors
	UHeadMountedDisplayFunctionLibrary::SetTrackingOrigin(EHMDTrackingOrigin::LocalFloor);
	StartPassthrough();
	StartDepthSensing();
}

void ALanguageExchangePlayerController::StartPassthrough() const
{
	// The subsystem only exists when "Passthrough Enabled" is on in Project Settings > Plugins > Meta XR
	UOculusXRPassthroughSubsystem* const PassthroughSubsystem =
		UOculusXRPassthroughSubsystem::GetPassthroughSubsystem(GetWorld());
	if (!IsValid(PassthroughSubsystem))
	{
		UE_LOG(LogLanguageExchange, Warning,
			TEXT("Passthrough isn't available; enable it in Project Settings > Plugins > Meta XR"));
		return;
	}

	// Default parameters: a visible full-view passthrough layer behind everything we render (underlay)
	PassthroughSubsystem->InitializePersistentPassthrough(FOculusXRPersistentPassthroughParameters(),
		FOculusXRPassthrough_LayerResumed_Single());
	UE_LOG(LogLanguageExchange, Log, TEXT("Passthrough started"));
}

void ALanguageExchangePlayerController::StartDepthSensing() const
{
	// MRUK's environment raycaster, used for object distances and pointing. Takes a few frames to get ready; until
	// then, and if it fails, its users check its status and fall back (MRUK logs a failure).
	UMRUKSubsystem* const MixedRealitySubsystem = GetGameInstance()->GetSubsystem<UMRUKSubsystem>();
	if (ensureMsgf(IsValid(MixedRealitySubsystem), TEXT("Depth sensing needs MRUK's subsystem")))
	{
		MixedRealitySubsystem->CreateEnvironmentRaycaster();
	}
}

void ALanguageExchangePlayerController::StopDepthSensing() const
{
	// On PC (Link), MRUK's native calls crash once play has ended (the XR session is already gone); there, MRUK's own
	// cleanup releases the raycaster
#if PLATFORM_ANDROID
	if (UMRUKSubsystem* const MixedRealitySubsystem = GetGameInstance()->GetSubsystem<UMRUKSubsystem>())
	{
		MixedRealitySubsystem->DestroyEnvironmentRaycaster();
	}
#endif
}
