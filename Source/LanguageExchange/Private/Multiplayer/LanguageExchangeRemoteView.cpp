#include "Multiplayer/LanguageExchangeRemoteView.h"

#include "Async/Async.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/WidgetComponent.h"
#include "Core/LanguageExchangePlayerController.h"
#include "Core/LanguageExchangePlayerPawn.h"
#include "Detection/LanguageExchangeObjectDetectionSubsystem.h"
#include "Engine/Canvas.h"
#include "Engine/GameInstance.h"
#include "Engine/NetConnection.h"
#include "Engine/NetDriver.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "IPAddress.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "LanguageExchange.h"
#include "Misc/CoreDelegates.h"
#include "Modules/ModuleManager.h"
#include "MRUtilityKitSubsystem.h"
#include "Multiplayer/LanguageExchangeMultiplayerSettings.h"
#include "Multiplayer/LanguageExchangeSessionSubsystem.h"
#include "Multiplayer/VideoFrameJob.h"
#include "Multiplayer/VideoReceiver.h"
#include "Multiplayer/VideoSender.h"
#include "Net/UnrealNetwork.h"
#include "Pointing/LanguageExchangePointer.h"
#include "RenderingThread.h"
#include "RHIGPUReadback.h"
#include "TextureResource.h"
#include "TimerManager.h"
#include "UI/LanguageExchangeDetectionLabels.h"
#include "UI/LanguageExchangeDetectionWidget.h"
#include "UI/LanguageExchangeFillWidget.h"

#define LOCTEXT_NAMESPACE "LanguageExchangeRemoteView"

using LanguageExchange::Multiplayer::FVideoFrameJob;
using LanguageExchange::Multiplayer::FVideoReceiver;
using LanguageExchange::Multiplayer::FVideoSender;

namespace LanguageExchange::Multiplayer
{
	namespace
	{
		constexpr double StatisticsIntervalSeconds = 5.0;
		constexpr double BytesPerKilobyte = 1024.0;

		// Meta's recenter is announced before it takes effect; the screen moves once it has
		constexpr float HeadsetRecenterDelaySeconds = 0.5f;

		// Camera poses kept for the partner's pointing: a few seconds of frames
		constexpr int32 MaximumFramePoseCount = 32;

		// How far outside a box (as a share of the image) the viewer's point still selects it
		constexpr double ScreenPointMargin = 0.01;

		constexpr int32 PartnerPointSizePixels = 64;
		constexpr double PartnerPointMaximumDistanceCentimeters = 500.0;

		// Render thread: copies the frame to the job once the GPU readback has finished
		void ReadPixelsIfReady(FVideoFrameJob& Job)
		{
			if (!Job.Readback->IsReady())
			{
				return;
			}

			int32 RowPitchInPixels = 0;
			const FColor* const Source = static_cast<const FColor*>(Job.Readback->Lock(RowPitchInPixels));
			if (Source != nullptr)
			{
				const FIntPoint Size = Job.SizePixels;
				Job.Pixels.SetNumUninitialized(Size.X * Size.Y);
				for (int32 Row = 0; Row < Size.Y; ++Row)
				{
					FMemory::Memcpy(&Job.Pixels[Row * Size.X], Source + Row * RowPitchInPixels,
						Size.X * sizeof(FColor));
				}
				Job.Readback->Unlock();
			}
			else
			{
				UE_LOG(LogLanguageExchange, Error, TEXT("Remote view: reading a video frame back from the GPU failed"));
			}
			Job.bArePixelsReady = true;
		}

		// Worker thread
		void EncodeJpeg(FVideoFrameJob& Job, IImageWrapperModule& ImageWrapperModule)
		{
			const double StartSeconds = FPlatformTime::Seconds();
			const TSharedPtr<IImageWrapper> ImageWrapper = ImageWrapperModule.CreateImageWrapper(EImageFormat::JPEG);
			const ERGBFormat PixelFormat = Job.bIsRedFirst ? ERGBFormat::RGBA : ERGBFormat::BGRA;
			if (ImageWrapper.IsValid() && ImageWrapper->SetRaw(Job.Pixels.GetData(), Job.Pixels.Num() * sizeof(FColor),
				Job.SizePixels.X, Job.SizePixels.Y, PixelFormat, 8))
			{
				Job.Jpeg = ImageWrapper->GetCompressed(Job.JpegQuality);
			}
			Job.EncodeMilliseconds = (FPlatformTime::Seconds() - StartSeconds) * 1000.0;
		}

		// Worker thread: blue-first pixels and the image size, or nothing (a zero size) if decoding failed
		TTuple<TArray64<uint8>, FIntPoint> DecodeJpeg(const TArray<uint8>& Jpeg,
			IImageWrapperModule& ImageWrapperModule)
		{
			TTuple<TArray64<uint8>, FIntPoint> Result(TArray64<uint8>(), FIntPoint::ZeroValue);
			const TSharedPtr<IImageWrapper> ImageWrapper = ImageWrapperModule.CreateImageWrapper(EImageFormat::JPEG);
			if (ImageWrapper.IsValid() && ImageWrapper->SetCompressed(Jpeg.GetData(), Jpeg.Num())
				&& ImageWrapper->GetRaw(ERGBFormat::BGRA, 8, Result.Get<0>()))
			{
				Result.Get<1>() = FIntPoint(ImageWrapper->GetWidth(), ImageWrapper->GetHeight());
			}
			return Result;
		}
	}
}

ALanguageExchangeRemoteView::ALanguageExchangeRemoteView()
{
	// Host: paces and collects the frames; viewer: receives them
	PrimaryActorTick.bCanEverTick = true;

	bReplicates = true;
	bAlwaysRelevant = true;

	RootSceneComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(RootSceneComponent);

	ScreenComponent = CreateDefaultSubobject<UWidgetComponent>(TEXT("Screen"));
	ScreenComponent->SetupAttachment(RootSceneComponent);
	ScreenComponent->SetAbsolute(true, true, true);
	ScreenComponent->SetWidgetSpace(EWidgetSpace::World);
	ScreenComponent->SetWidgetClass(ULanguageExchangeDetectionWidget::StaticClass());
	ScreenComponent->SetPivot(FVector2D(0.5, 0.5));
	ScreenComponent->SetBlendMode(EWidgetBlendMode::Transparent);
	ScreenComponent->SetVisibility(false);

	PartnerPointComponent = CreateDefaultSubobject<UWidgetComponent>(TEXT("PartnerPoint"));
	PartnerPointComponent->SetupAttachment(RootSceneComponent);
	PartnerPointComponent->SetAbsolute(true, true, true);
	PartnerPointComponent->SetWidgetSpace(EWidgetSpace::World);
	PartnerPointComponent->SetWidgetClass(ULanguageExchangeFillWidget::StaticClass());
	PartnerPointComponent->SetDrawSize(FVector2D(LanguageExchange::Multiplayer::PartnerPointSizePixels,
		LanguageExchange::Multiplayer::PartnerPointSizePixels));
	PartnerPointComponent->SetPivot(FVector2D(0.5, 0.5));
	PartnerPointComponent->SetBlendMode(EWidgetBlendMode::Transparent);
	PartnerPointComponent->SetTwoSided(true);
	PartnerPointComponent->SetVisibility(false);
}

void ALanguageExchangeRemoteView::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(ThisClass, RoomDetections);
}

void ALanguageExchangeRemoteView::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (HasAuthority())
	{
		TickRoom();
	}
	else
	{
		TickViewer();
	}
	LogStatisticsIfDue();
}

UTexture* ALanguageExchangeRemoteView::GetViewTexture() const
{
	return VideoTexture;
}

FIntPoint ALanguageExchangeRemoteView::GetViewSizePixels() const
{
	return IsValid(VideoTexture) ? FIntPoint(VideoTexture->GetSizeX(), VideoTexture->GetSizeY()) : FIntPoint::ZeroValue;
}

TConstArrayView<FLanguageExchangeDetection> ALanguageExchangeRemoteView::GetViewDetections() const
{
	return RoomDetections;
}

FText ALanguageExchangeRemoteView::GetViewStatusText() const
{
	if (!Receiver.IsValid())
	{
		return LOCTEXT("NoHost", "The host's address is unknown (see the log)");
	}
	if (!IsValid(VideoTexture))
	{
		return LOCTEXT("Waiting", "Waiting for the host's camera...");
	}
	return FText::GetEmpty();
}

int32 ALanguageExchangeRemoteView::GetViewHighlightedDetectionIndex() const
{
	return HighlightedDetectionIndex;
}

bool ALanguageExchangeRemoteView::TryFindScreenPoint(const FVector& RayOrigin, const FVector& RayDirection,
	FVector2D& OutImagePoint, double& OutDistanceCentimeters) const
{
	const FIntPoint VideoSizePixels = GetViewSizePixels();
	if (!ScreenComponent->IsVisible() || VideoSizePixels.X <= 0 || VideoSizePixels.Y <= 0)
	{
		return false;
	}

	// Where the ray meets the screen's plane (the screen faces along its X axis)
	const FVector ScreenNormal = ScreenComponent->GetForwardVector();
	const double Approach = FVector::DotProduct(RayDirection, ScreenNormal);
	if (FMath::Abs(Approach) < UE_KINDA_SMALL_NUMBER)
	{
		return false;
	}
	const double Distance =
		FVector::DotProduct(ScreenComponent->GetComponentLocation() - RayOrigin, ScreenNormal) / Approach;
	if (Distance <= 0.0)
	{
		return false;
	}

	// In widget pixels from the top left, then in the image, which the widget draws as large as fits and centred
	FVector2D WidgetPoint;
	ScreenComponent->GetLocalHitLocation(RayOrigin + RayDirection * Distance, WidgetPoint);
	const FVector2D WidgetSize = ScreenComponent->GetCurrentDrawSize();
	const FVector2D VideoSize(VideoSizePixels);
	const double Scale = FMath::Min(WidgetSize.X / VideoSize.X, WidgetSize.Y / VideoSize.Y);
	const FVector2D ImageSize = VideoSize * Scale;
	const FVector2D ImagePoint = (WidgetPoint - (WidgetSize - ImageSize) * 0.5) / ImageSize;
	if (ImagePoint.X < 0.0 || ImagePoint.X > 1.0 || ImagePoint.Y < 0.0 || ImagePoint.Y > 1.0)
	{
		return false;
	}
	OutImagePoint = ImagePoint;
	OutDistanceCentimeters = Distance;
	return true;
}

void ALanguageExchangeRemoteView::SetPointedScreenPoint(const TOptional<FVector2D>& ImagePoint)
{
	// The smallest box around the point, so a cup in front of a table's box wins
	HighlightedDetectionIndex = INDEX_NONE;
	double HighlightedArea = 0.0;
	for (int32 Index = 0; ImagePoint.IsSet() && Index < RoomDetections.Num(); ++Index)
	{
		const FBox2D& Bounds = RoomDetections[Index].NormalizedBounds;
		const double Area = Bounds.GetArea();
		if (Bounds.ExpandBy(LanguageExchange::Multiplayer::ScreenPointMargin).IsInside(ImagePoint.GetValue())
			&& (HighlightedDetectionIndex == INDEX_NONE || Area < HighlightedArea))
		{
			HighlightedDetectionIndex = Index;
			HighlightedArea = Area;
		}
	}

	// To the host, with the number of the frame the point was on
	if (ALanguageExchangePlayerPawn* const PlayerPawn = GetLocalPlayerPawn())
	{
		PlayerPawn->SetLocalScreenPointer(ImagePoint.IsSet(), ImagePoint.Get(FVector2D::ZeroVector),
			DisplayedFrameNumber);
	}
}

void ALanguageExchangeRemoteView::BeginPlay()
{
	Super::BeginPlay();

	// Loaded here, on the game thread; the worker threads that compress and decompress frames use it
	ImageWrapperModule = &FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	NextStatisticsSeconds = FPlatformTime::Seconds() + LanguageExchange::Multiplayer::StatisticsIntervalSeconds;

	if (HasAuthority())
	{
		StartRoom();
	}
	else
	{
		StartViewer();
	}
}

void ALanguageExchangeRemoteView::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (ULanguageExchangeObjectDetectionSubsystem* const DetectionSubsystem =
		GetWorld()->GetSubsystem<ULanguageExchangeObjectDetectionSubsystem>())
	{
		DetectionSubsystem->OnDetectionsChange.Remove(DetectionsChangeHandle);
	}
	if (ULanguageExchangeSessionSubsystem* const SessionSubsystem =
		GetGameInstance()->GetSubsystem<ULanguageExchangeSessionSubsystem>())
	{
		SessionSubsystem->OnRecenter.Remove(RecenterHandle);
	}
	FCoreDelegates::VRHeadsetRecenter.Remove(HeadsetRecenterHandle);
	GetWorldTimerManager().ClearAllTimersForObject(this);

	if (Sender.IsValid())
	{
		Sender->Stop();
	}
	if (Receiver.IsValid())
	{
		Receiver->Stop();
	}

	// Queued render commands still use the capture target
	if (CurrentFrame.IsValid())
	{
		FlushRenderingCommands();
		CurrentFrame.Reset();
	}

	Super::EndPlay(EndPlayReason);
}

void ALanguageExchangeRemoteView::HandleDetectionsChange(const TConstArrayView<FLanguageExchangeDetection> Detections)
{
	RoomDetections = TArray<FLanguageExchangeDetection>(Detections);
}

void ALanguageExchangeRemoteView::HandleRecenter()
{
	PlaceScreen();
}

void ALanguageExchangeRemoteView::HandleHeadsetRecenter()
{
	GetWorldTimerManager().SetTimer(HeadsetRecenterTimerHandle, this, &ThisClass::PlaceScreen,
		LanguageExchange::Multiplayer::HeadsetRecenterDelaySeconds, false);
}

void ALanguageExchangeRemoteView::StartRoom()
{
	PartnerPointComponent->InitWidget();
	if (ULanguageExchangeFillWidget* const FillWidget =
		Cast<ULanguageExchangeFillWidget>(PartnerPointComponent->GetUserWidgetObject()))
	{
		FillWidget->SetFill(PartnerPointColor, true);
	}

	if (ULanguageExchangeObjectDetectionSubsystem* const DetectionSubsystem =
		GetWorld()->GetSubsystem<ULanguageExchangeObjectDetectionSubsystem>())
	{
		DetectionsChangeHandle =
			DetectionSubsystem->OnDetectionsChange.AddUObject(this, &ThisClass::HandleDetectionsChange);
	}
}

void ALanguageExchangeRemoteView::TickRoom()
{
	// The video port opens once the level accepts players (the host pressed A)
	if (!Sender.IsValid())
	{
		if (GetNetMode() != NM_ListenServer)
		{
			return;
		}
		Sender = MakeShared<FVideoSender>();
		Sender->Start(GetDefault<ULanguageExchangeMultiplayerSettings>()->GetVideoPort());
	}
	Sender->ReceiveHellos();
	ShowPartnerPointing();

	// One frame at a time: captured, read back, compressed, sent
	if (bIsEncoding)
	{
		if (EncodeFuture.IsReady())
		{
			FinishEncoding();
		}
		return;
	}
	if (CurrentFrame.IsValid())
	{
		if (CurrentFrame->bArePixelsReady)
		{
			StartEncoding();
		}
		else
		{
			QueueReadbackPoll();
		}
		return;
	}
	if (Sender->HasViewers() && FPlatformTime::Seconds() >= NextCaptureSeconds)
	{
		StartFrameCapture();
	}
}

void ALanguageExchangeRemoteView::StartFrameCapture()
{
	const ULanguageExchangeObjectDetectionSubsystem* const DetectionSubsystem =
		GetWorld()->GetSubsystem<ULanguageExchangeObjectDetectionSubsystem>();
	UTexture* const CameraTexture = IsValid(DetectionSubsystem) ? DetectionSubsystem->GetCameraTexture() : nullptr;
	const FIntPoint CameraSizePixels =
		IsValid(DetectionSubsystem) ? DetectionSubsystem->GetCameraSizePixels() : FIntPoint::ZeroValue;
	if (!IsValid(CameraTexture) || CameraSizePixels.X <= 0 || CameraSizePixels.Y <= 0)
	{
		// No camera image yet
		return;
	}

	const ULanguageExchangeMultiplayerSettings* const Settings = GetDefault<ULanguageExchangeMultiplayerSettings>();
	NextCaptureSeconds = FPlatformTime::Seconds() + 1.0 / Settings->GetVideoFramesPerSecond();

	// The camera image, scaled to the video size
	const FIntPoint VideoSizePixels = Settings->GetVideoSizePixels();
	if (!IsValid(CaptureTarget) || CaptureTarget->SizeX != VideoSizePixels.X
		|| CaptureTarget->SizeY != VideoSizePixels.Y)
	{
		CaptureTarget = UKismetRenderingLibrary::CreateRenderTarget2D(this, VideoSizePixels.X, VideoSizePixels.Y,
			RTF_RGBA8_SRGB, FLinearColor::Black);
	}
	UCanvas* Canvas = nullptr;
	FVector2D CanvasSize;
	FDrawToRenderTargetContext DrawContext;
	UKismetRenderingLibrary::BeginDrawCanvasToRenderTarget(this, CaptureTarget, Canvas, CanvasSize, DrawContext);
	Canvas->K2_DrawTexture(CameraTexture, FVector2D::ZeroVector, CanvasSize, FVector2D::ZeroVector,
		FVector2D::UnitVector, FLinearColor::White, BLEND_Opaque);
	UKismetRenderingLibrary::EndDrawCanvasToRenderTarget(this, DrawContext);

	const TSharedRef<FVideoFrameJob> Job = MakeShared<FVideoFrameJob>();
	Job->FrameNumber = NextFrameNumber++;

	// The camera pose of this frame, which turns the viewer's point on it into a ray in the room
	FTransform CameraPose;
	if (DetectionSubsystem->TryGetCameraPose(CameraPose))
	{
		FramePoses.Add(MakeTuple(Job->FrameNumber, CameraPose));
		if (FramePoses.Num() > LanguageExchange::Multiplayer::MaximumFramePoseCount)
		{
			FramePoses.RemoveAt(0);
		}
	}

	Job->SizePixels = VideoSizePixels;
	Job->JpegQuality = Settings->GetVideoJpegQuality();
	Job->bIsRedFirst = CaptureTarget->GetFormat() == PF_R8G8B8A8;
	Job->Readback = MakeShared<FRHIGPUTextureReadback>(TEXT("LanguageExchangeVideoFrame"));

	FTextureRenderTargetResource* const TargetResource = CaptureTarget->GameThread_GetRenderTargetResource();
	ENQUEUE_RENDER_COMMAND(LanguageExchangeCopyVideoFrame)(
		[Job, TargetResource](FRHICommandListImmediate& RHICommandList)
		{
			FRHITexture* const Texture = TargetResource->GetRenderTargetTexture();
			RHICommandList.Transition(FRHITransitionInfo(Texture, ERHIAccess::Unknown, ERHIAccess::CopySrc));
			Job->Readback->EnqueueCopy(RHICommandList, Texture);
			RHICommandList.Transition(FRHITransitionInfo(Texture, ERHIAccess::CopySrc, ERHIAccess::SRVMask));
		});
	CurrentFrame = Job;
}

void ALanguageExchangeRemoteView::QueueReadbackPoll() const
{
	// One poll in flight at a time
	if (CurrentFrame->bIsReadbackPollQueued.exchange(true))
	{
		return;
	}

	ENQUEUE_RENDER_COMMAND(LanguageExchangeReadVideoFrame)(
		[Job = CurrentFrame.ToSharedRef()](FRHICommandListImmediate&)
		{
			LanguageExchange::Multiplayer::ReadPixelsIfReady(*Job);
			Job->bIsReadbackPollQueued = false;
		});
}

void ALanguageExchangeRemoteView::StartEncoding()
{
	if (CurrentFrame->Pixels.IsEmpty())
	{
		// The readback failed (already logged); the next frame tries again
		CurrentFrame.Reset();
		return;
	}

	// The thread pool rather than UE::Tasks (see the detection subsystem: UE::Tasks doesn't link on Android here)
	EncodeFuture = Async(EAsyncExecution::ThreadPool,
		[Job = CurrentFrame.ToSharedRef(), Module = ImageWrapperModule]()
		{
			LanguageExchange::Multiplayer::EncodeJpeg(*Job, *Module);
		});
	bIsEncoding = true;
}

void ALanguageExchangeRemoteView::FinishEncoding()
{
	bIsEncoding = false;
	const TSharedPtr<FVideoFrameJob> Job = MoveTemp(CurrentFrame);
	CurrentFrame.Reset();
	if (Job->Jpeg.IsEmpty())
	{
		UE_LOG(LogLanguageExchange, Warning, TEXT("Remote view: compressing a video frame failed"));
		return;
	}

	const TConstArrayView<uint8> Jpeg(Job->Jpeg.GetData(), static_cast<int32>(Job->Jpeg.Num()));
	Sender->SendFrame(Job->FrameNumber, Jpeg);
	++RecentFrameCount;
	RecentByteCount += Job->Jpeg.Num();
	RecentEncodeMilliseconds += Job->EncodeMilliseconds;
}

void ALanguageExchangeRemoteView::ShowPartnerPointing()
{
	// The first other player who points at the screen
	const ALanguageExchangePlayerPawn* PointingPawn = nullptr;
	if (const AGameStateBase* const GameState = GetWorld()->GetGameState())
	{
		for (const APlayerState* const PlayerState : GameState->PlayerArray)
		{
			const ALanguageExchangePlayerPawn* const PlayerPawn =
				IsValid(PlayerState) ? Cast<ALanguageExchangePlayerPawn>(PlayerState->GetPawn()) : nullptr;
			if (IsValid(PlayerPawn) && !PlayerPawn->IsLocallyControlled()
				&& PlayerPawn->GetPresence().bIsPointingAtScreen)
			{
				PointingPawn = PlayerPawn;
				break;
			}
		}
	}

	// The point on the screen becomes a ray from where the camera was for that frame; the partner points at the shown
	// object the ray passes through, else at the real surface it hits
	ALanguageExchangeDetectionLabels* const Labels = GetLocalDetectionLabels();
	TArray<int32, TInlineAllocator<1>> PointedLabelIds;
	TOptional<FVector> PointLocation;
	FString Description = TEXT("nothing");
	FVector Origin;
	FVector Direction;
	if (IsValid(PointingPawn) && TryGetPartnerRay(PointingPawn->GetPresence(), Origin, Direction))
	{
		int32 LabelId = INDEX_NONE;
		double Distance = 0.0;
		if (IsValid(Labels) && Labels->TryFindPointedLabel(Origin, Direction, LabelId, Distance))
		{
			PointedLabelIds.Add(LabelId);
			PointLocation = Origin + Direction * Distance;
			Labels->TryGetLabelClassName(LabelId, Description);
		}
		else if (const TOptional<double> SurfaceDistance = TraceSurfaceCentimeters(Origin, Direction))
		{
			PointLocation = Origin + Direction * SurfaceDistance.GetValue();
			Description = TEXT("a surface");
		}
		else
		{
			Description = TEXT("a spot without an object or depth");
		}
	}
	else if (IsValid(PointingPawn))
	{
		Description = TEXT("the screen, but the camera pose is unknown");
	}

	if (IsValid(Labels))
	{
		Labels->SetPartnerPointedLabels(PointedLabelIds);
	}
	ShowPartnerPoint(PointLocation);

	if (Description != LastPartnerPointingDescription)
	{
		LastPartnerPointingDescription = Description;
		UE_LOG(LogLanguageExchange, Log, TEXT("Remote view: the partner points at %s"), *Description);
	}
}

bool ALanguageExchangeRemoteView::TryGetPartnerRay(const FLanguageExchangePlayerPresence& PartnerPresence,
	FVector& OutOrigin, FVector& OutDirection) const
{
	// The pose of the frame the partner saw; if it's no longer kept, the latest one
	const TTuple<uint32, FTransform>* FramePose = FramePoses.FindByPredicate(
		[&PartnerPresence](const TTuple<uint32, FTransform>& Candidate)
		{
			return Candidate.Get<0>() == PartnerPresence.ScreenFrameNumber;
		});
	if (FramePose == nullptr && !FramePoses.IsEmpty())
	{
		FramePose = &FramePoses.Last();
	}

	const ULanguageExchangeObjectDetectionSubsystem* const DetectionSubsystem =
		GetWorld()->GetSubsystem<ULanguageExchangeObjectDetectionSubsystem>();
	return FramePose != nullptr && IsValid(DetectionSubsystem) && DetectionSubsystem->TryGetImageRay(
		PartnerPresence.ScreenPoint, FramePose->Get<1>(), OutOrigin, OutDirection);
}

TOptional<double> ALanguageExchangeRemoteView::TraceSurfaceCentimeters(const FVector& Origin,
	const FVector& Direction) const
{
	UMRUKSubsystem* const MixedRealitySubsystem = GetGameInstance()->GetSubsystem<UMRUKSubsystem>();
	if (!IsValid(MixedRealitySubsystem)
		|| MixedRealitySubsystem->EnvironmentRaycasterStatus() != EMRUKEnvironmentRaycasterStatus::Ready)
	{
		return {};
	}

	const FMRUKEnvironmentRaycastHit Hit = MixedRealitySubsystem->RaycastEnvironment(Origin, Direction,
		LanguageExchange::Multiplayer::PartnerPointMaximumDistanceCentimeters);
	if (Hit.status != EMRUKEnvironmentRaycastHitStatus::Hit)
	{
		return {};
	}
	return FVector::Distance(Origin, Hit.point);
}

void ALanguageExchangeRemoteView::ShowPartnerPoint(const TOptional<FVector>& PointLocation)
{
	PartnerPointComponent->SetVisibility(PointLocation.IsSet());
	if (!PointLocation.IsSet())
	{
		return;
	}

	// Faces the host's eyes and keeps its apparent size
	const APlayerCameraManager* const CameraManager = UGameplayStatics::GetPlayerCameraManager(this, 0);
	const FVector ViewLocation = IsValid(CameraManager) ? CameraManager->GetCameraLocation() : FVector::ZeroVector;
	const FVector ToView = ViewLocation - PointLocation.GetValue();
	PartnerPointComponent->SetWorldLocationAndRotation(PointLocation.GetValue(),
		FRotationMatrix::MakeFromX(ToView).ToQuat());
	const double SizeCentimeters = PartnerPointSizeAtOneMeterCentimeters * ToView.Size() / 100.0;
	PartnerPointComponent->SetWorldScale3D(
		FVector(SizeCentimeters / LanguageExchange::Multiplayer::PartnerPointSizePixels));
}

void ALanguageExchangeRemoteView::StartViewer()
{
	const ULanguageExchangeMultiplayerSettings* const Settings = GetDefault<ULanguageExchangeMultiplayerSettings>();

	if (ULanguageExchangeSessionSubsystem* const SessionSubsystem =
		GetGameInstance()->GetSubsystem<ULanguageExchangeSessionSubsystem>())
	{
		RecenterHandle = SessionSubsystem->OnRecenter.AddUObject(this, &ThisClass::HandleRecenter);
	}
	HeadsetRecenterHandle = FCoreDelegates::VRHeadsetRecenter.AddUObject(this, &ThisClass::HandleHeadsetRecenter);

	// The screen, with a status line until the first frame arrives
	ScreenComponent->SetDrawSize(FVector2D(Settings->GetScreenSizePixels()));
	const FIntPoint ScreenSizePixels = Settings->GetScreenSizePixels();
	ScreenComponent->SetWorldScale3D(FVector(Settings->GetScreenWidthCentimeters() / ScreenSizePixels.X));
	ScreenComponent->InitWidget();
	if (ULanguageExchangeDetectionWidget* const ScreenWidget =
		Cast<ULanguageExchangeDetectionWidget>(ScreenComponent->GetUserWidgetObject()))
	{
		ScreenWidget->SetView(TScriptInterface<ILanguageExchangeCameraView>(this));
	}

	// The video comes from the address this client is connected to, at the video port
	UNetDriver* const NetDriver = GetWorld()->GetNetDriver();
	UNetConnection* const ServerConnection = IsValid(NetDriver) ? NetDriver->ServerConnection.Get() : nullptr;
	const TSharedPtr<const FInternetAddr> ServerAddress =
		IsValid(ServerConnection) ? ServerConnection->GetRemoteAddr() : nullptr;
	if (!ServerAddress.IsValid())
	{
		UE_LOG(LogLanguageExchange, Warning, TEXT("Remote view: no connection to a host, so no video"));
		return;
	}
	const TSharedRef<FInternetAddr> VideoAddress = ServerAddress->Clone();
	VideoAddress->SetPort(Settings->GetVideoPort());
	Receiver = MakeShared<FVideoReceiver>();
	Receiver->Start(VideoAddress);
}

void ALanguageExchangeRemoteView::TickViewer()
{
	// Until the first image, the screen (with its waiting message) follows the view; right after joining, the camera
	// isn't at the head yet, so placing it once would put it on the floor
	if (!IsValid(VideoTexture))
	{
		PlaceScreen();
	}

	// The local pointer comes with the player controller, which may arrive after this
	if (!bIsRegisteredWithPointer)
	{
		bIsRegisteredWithPointer = TryRegisterWithLocalPointer();
	}

	if (bIsDecoding)
	{
		if (DecodeFuture.IsReady())
		{
			FinishDecoding();
		}
		return;
	}

	TArray<uint8> Jpeg;
	uint32 FrameNumber = 0;
	if (Receiver.IsValid() && Receiver->TryReceiveFrame(Jpeg, FrameNumber))
	{
		DecodingFrameNumber = FrameNumber;
		StartDecoding(MoveTemp(Jpeg));
	}
}

void ALanguageExchangeRemoteView::StartDecoding(TArray<uint8>&& Jpeg)
{
	++RecentFrameCount;
	RecentByteCount += Jpeg.Num();

	DecodeFuture = Async(EAsyncExecution::ThreadPool,
		[Jpeg = MoveTemp(Jpeg), Module = ImageWrapperModule]()
		{
			return LanguageExchange::Multiplayer::DecodeJpeg(Jpeg, *Module);
		});
	bIsDecoding = true;
}

void ALanguageExchangeRemoteView::FinishDecoding()
{
	bIsDecoding = false;
	TTuple<TArray64<uint8>, FIntPoint> Decoded = DecodeFuture.Consume();
	const FIntPoint SizePixels = Decoded.Get<1>();
	if (SizePixels.X <= 0 || SizePixels.Y <= 0 || Decoded.Get<0>().Num() != int64(SizePixels.X) * SizePixels.Y * 4)
	{
		UE_LOG(LogLanguageExchange, Warning, TEXT("Remote view: decoding a video frame failed"));
		return;
	}

	if (!IsValid(VideoTexture) || VideoTexture->GetSizeX() != SizePixels.X || VideoTexture->GetSizeY() != SizePixels.Y)
	{
		VideoTexture = UTexture2D::CreateTransient(SizePixels.X, SizePixels.Y, PF_B8G8R8A8);
		VideoTexture->UpdateResource();
		VideoTextureRegion = FUpdateTextureRegion2D(0, 0, 0, 0, SizePixels.X, SizePixels.Y);
		UE_LOG(LogLanguageExchange, Log, TEXT("Remote view: first video frame, %d x %d"), SizePixels.X, SizePixels.Y);
	}

	// The cleanup function holds the pixels until the render thread has copied them
	const TSharedRef<TArray64<uint8>> Pixels = MakeShared<TArray64<uint8>>(MoveTemp(Decoded.Get<0>()));
	VideoTexture->UpdateTextureRegions(0, 1, &VideoTextureRegion, SizePixels.X * 4, 4, Pixels->GetData(),
		[Pixels](uint8*, const FUpdateTextureRegion2D*) {});
	DisplayedFrameNumber = DecodingFrameNumber;
}

void ALanguageExchangeRemoteView::PlaceScreen()
{
	// Where the player looks (up, down and sideways), facing them, with level edges (no tilt to the side)
	const APlayerCameraManager* const CameraManager = UGameplayStatics::GetPlayerCameraManager(this, 0);
	if (!IsValid(CameraManager))
	{
		return;
	}
	const FVector ViewLocation = CameraManager->GetCameraLocation();
	const FVector ViewDirection = CameraManager->GetCameraRotation().Vector();
	const FVector ScreenLocation = ViewLocation
		+ ViewDirection * GetDefault<ULanguageExchangeMultiplayerSettings>()->GetScreenDistanceCentimeters();
	ScreenComponent->SetWorldLocationAndRotation(ScreenLocation,
		FRotationMatrix::MakeFromXZ(-ViewDirection, FVector::UpVector).ToQuat());
	ScreenComponent->SetVisibility(true);
}

bool ALanguageExchangeRemoteView::TryRegisterWithLocalPointer()
{
	const ALanguageExchangePlayerController* const PlayerController =
		Cast<ALanguageExchangePlayerController>(GetGameInstance()->GetFirstLocalPlayerController());
	ALanguageExchangePointer* const Pointer = IsValid(PlayerController) ? PlayerController->GetPointer() : nullptr;
	if (!IsValid(Pointer))
	{
		return false;
	}
	Pointer->SetRemoteView(this);
	return true;
}

void ALanguageExchangeRemoteView::LogStatisticsIfDue()
{
	using namespace LanguageExchange::Multiplayer;

	const double NowSeconds = FPlatformTime::Seconds();
	if (NowSeconds < NextStatisticsSeconds)
	{
		return;
	}
	NextStatisticsSeconds = NowSeconds + StatisticsIntervalSeconds;

	const double FramesPerSecond = RecentFrameCount / StatisticsIntervalSeconds;
	const double KilobytesPerFrame = RecentFrameCount > 0 ? RecentByteCount / BytesPerKilobyte / RecentFrameCount : 0.0;
	if (HasAuthority() && RecentFrameCount > 0)
	{
		UE_LOG(LogLanguageExchange, Log,
			TEXT("Remote view: sent %.1f frames per second, %.1f KB each, compressing %.1f ms"), FramesPerSecond,
			KilobytesPerFrame, RecentEncodeMilliseconds / RecentFrameCount);
	}
	else if (!HasAuthority() && Receiver.IsValid())
	{
		UE_LOG(LogLanguageExchange, Log,
			TEXT("Remote view: received %.1f frames per second, %.1f KB each, %d incomplete"), FramesPerSecond,
			KilobytesPerFrame, Receiver->TakeIncompleteFrameCount());
	}
	RecentFrameCount = 0;
	RecentByteCount = 0;
	RecentEncodeMilliseconds = 0.0;
}

ALanguageExchangeDetectionLabels* ALanguageExchangeRemoteView::GetLocalDetectionLabels() const
{
	const ALanguageExchangePlayerController* const PlayerController =
		Cast<ALanguageExchangePlayerController>(GetGameInstance()->GetFirstLocalPlayerController());
	return IsValid(PlayerController) ? PlayerController->GetDetectionLabels() : nullptr;
}

ALanguageExchangePlayerPawn* ALanguageExchangeRemoteView::GetLocalPlayerPawn() const
{
	const APlayerController* const PlayerController = GetGameInstance()->GetFirstLocalPlayerController();
	return IsValid(PlayerController) ? Cast<ALanguageExchangePlayerPawn>(PlayerController->GetPawn()) : nullptr;
}

#undef LOCTEXT_NAMESPACE
