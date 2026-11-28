#include "Pointing/LanguageExchangePointer.h"

#include "Camera/PlayerCameraManager.h"
#include "Core/LanguageExchangePlayerPawn.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HeadMountedDisplayFunctionLibrary.h"
#include "HeadMountedDisplayTypes.h"
#include "IXRTrackingSystem.h"
#include "MRUtilityKitSubsystem.h"
#include "Multiplayer/LanguageExchangeRemoteView.h"
#include "OculusXRInputFunctionLibrary.h"
#include "Pointing/LanguageExchangeBeamComponent.h"
#include "UI/LanguageExchangeDetectionLabels.h"

ALanguageExchangePointer::ALanguageExchangePointer()
{
	// Follows the hands every frame
	PrimaryActorTick.bCanEverTick = true;

	RootSceneComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(RootSceneComponent);

	LeftBeamComponent = CreateDefaultSubobject<ULanguageExchangeBeamComponent>(TEXT("LeftBeam"));
	LeftBeamComponent->SetupAttachment(RootSceneComponent);

	RightBeamComponent = CreateDefaultSubobject<ULanguageExchangeBeamComponent>(TEXT("RightBeam"));
	RightBeamComponent->SetupAttachment(RootSceneComponent);
}

void ALanguageExchangePointer::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	ALanguageExchangeDetectionLabels* const Labels = DetectionLabels.Get();
	ALanguageExchangeRemoteView* const View = RemoteView.Get();
	TArray<int32, TInlineAllocator<2>> PointedLabelIds;
	// If both hands point at the screen, the right one counts (it's computed last)
	TOptional<FVector2D> ScreenPoint;
	const FLanguageExchangePointerRay LeftRay =
		ComputePointerRay(EControllerHand::Left, Labels, View, PointedLabelIds, ScreenPoint);
	const FLanguageExchangePointerRay RightRay =
		ComputePointerRay(EControllerHand::Right, Labels, View, PointedLabelIds, ScreenPoint);

	const FVector ViewLocation = GetViewLocation();
	LeftBeamComponent->ShowBeam(LeftRay, ViewLocation);
	RightBeamComponent->ShowBeam(RightRay, ViewLocation);

	if (Labels != nullptr)
	{
		Labels->SetPointedLabels(PointedLabelIds);
	}
	if (View != nullptr)
	{
		View->SetPointedScreenPoint(ScreenPoint);
	}

	// Shared with the other players
	if (ALanguageExchangePlayerPawn* const PlayerPawn = GetPlayerPawn())
	{
		PlayerPawn->SetLocalPointerRays(LeftRay, RightRay);
	}
}

void ALanguageExchangePointer::SetDetectionLabels(ALanguageExchangeDetectionLabels* const InDetectionLabels)
{
	DetectionLabels = InDetectionLabels;
}

void ALanguageExchangePointer::SetRemoteView(ALanguageExchangeRemoteView* const InRemoteView)
{
	RemoteView = InRemoteView;
}

void ALanguageExchangePointer::SetTracesSurfaces(const bool bInTracesSurfaces)
{
	bTracesSurfaces = bInTracesSurfaces;
}

FLanguageExchangePointerRay ALanguageExchangePointer::ComputePointerRay(const EControllerHand Hand,
	const ALanguageExchangeDetectionLabels* const Labels, const ALanguageExchangeRemoteView* const View,
	TArray<int32, TInlineAllocator<2>>& OutPointedLabelIds, TOptional<FVector2D>& OutScreenPoint) const
{
	FLanguageExchangePointerRay Ray;
	FVector Origin;
	FVector Direction;
	if (!TryGetPointerRay(Hand, Origin, Direction))
	{
		return Ray;
	}
	Ray.bIsPointing = true;
	Ray.Origin = Origin;
	Ray.Direction = Direction;

	// The beam ends on the shown object it points at, else on the remote view's screen, else on the real surface it
	// hits, else in the air
	int32 PointedLabelId = INDEX_NONE;
	double ObjectDistance = 0.0;
	FVector2D ScreenPoint;
	double ScreenDistance = 0.0;
	if (Labels != nullptr && Labels->TryFindPointedLabel(Origin, Direction, PointedLabelId, ObjectDistance))
	{
		OutPointedLabelIds.Add(PointedLabelId);
		Ray.LengthCentimeters = static_cast<float>(ObjectDistance);
		Ray.bHasEnd = true;
	}
	else if (View != nullptr && View->TryFindScreenPoint(Origin, Direction, ScreenPoint, ScreenDistance))
	{
		OutScreenPoint = ScreenPoint;
		Ray.LengthCentimeters = static_cast<float>(ScreenDistance);
		Ray.bHasEnd = true;
	}
	else if (const TOptional<double> SurfaceDistance = TraceSurfaceCentimeters(Origin, Direction))
	{
		Ray.LengthCentimeters = static_cast<float>(SurfaceDistance.GetValue());
		Ray.bHasEnd = true;
	}
	else
	{
		Ray.LengthCentimeters = UnendedBeamLengthCentimeters;
	}
	return Ray;
}

bool ALanguageExchangePointer::TryGetPointerRay(const EControllerHand Hand, FVector& OutOrigin,
	FVector& OutDirection) const
{
	// A controller in this hand: its aim pose
	FXRMotionControllerState ControllerState;
	UHeadMountedDisplayFunctionLibrary::GetMotionControllerState(GetWorld(), EXRSpaceType::UnrealWorldSpace, Hand,
		EXRControllerPoseType::Aim, ControllerState);
	if (ControllerState.bValid && ControllerState.TrackingStatus == ETrackingStatus::Tracked)
	{
		OutOrigin = ControllerState.ControllerLocation;
		OutDirection = ControllerState.ControllerRotation.GetForwardVector();
		return true;
	}

	// Else the tracked hand: Meta's pointing pose (from the shoulder through the hand), in tracking space
	const EOculusXRHandType HandType =
		Hand == EControllerHand::Left ? EOculusXRHandType::HandLeft : EOculusXRHandType::HandRight;
	if (!GEngine->XRSystem.IsValid() || !UOculusXRInputFunctionLibrary::IsPointerPoseValid(HandType))
	{
		return false;
	}
	const FTransform PointerPose =
		UOculusXRInputFunctionLibrary::GetPointerPose(HandType) * GEngine->XRSystem->GetTrackingToWorldTransform();
	OutOrigin = PointerPose.GetLocation();
	OutDirection = PointerPose.GetUnitAxis(EAxis::X);
	return true;
}

TOptional<double> ALanguageExchangePointer::TraceSurfaceCentimeters(const FVector& Origin,
	const FVector& Direction) const
{
	UMRUKSubsystem* const MixedRealitySubsystem = GetMixedRealitySubsystem();
	if (!bTracesSurfaces || !IsValid(MixedRealitySubsystem)
		|| MixedRealitySubsystem->EnvironmentRaycasterStatus() != EMRUKEnvironmentRaycasterStatus::Ready)
	{
		return {};
	}

	const FMRUKEnvironmentRaycastHit Hit =
		MixedRealitySubsystem->RaycastEnvironment(Origin, Direction, MaximumBeamLengthCentimeters);
	if (Hit.status != EMRUKEnvironmentRaycastHitStatus::Hit)
	{
		return {};
	}
	return FVector::Distance(Origin, Hit.point);
}

FVector ALanguageExchangePointer::GetViewLocation() const
{
	// The owner is the local player controller, which spawns the pointer
	const APlayerController* const PlayerController = Cast<APlayerController>(GetOwner());
	if (!ensureMsgf(IsValid(PlayerController) && IsValid(PlayerController->PlayerCameraManager),
		TEXT("The pointer needs the player controller as its owner")))
	{
		return GetActorLocation();
	}
	return PlayerController->PlayerCameraManager->GetCameraLocation();
}

ALanguageExchangePlayerPawn* ALanguageExchangePointer::GetPlayerPawn() const
{
	const APlayerController* const PlayerController = Cast<APlayerController>(GetOwner());
	return IsValid(PlayerController) ? Cast<ALanguageExchangePlayerPawn>(PlayerController->GetPawn()) : nullptr;
}

UMRUKSubsystem* ALanguageExchangePointer::GetMixedRealitySubsystem() const
{
	const UGameInstance* const GameInstance = GetGameInstance();
	return IsValid(GameInstance) ? GameInstance->GetSubsystem<UMRUKSubsystem>() : nullptr;
}
