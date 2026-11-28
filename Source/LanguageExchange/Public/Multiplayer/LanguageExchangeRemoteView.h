#pragma once

#include "CoreMinimal.h"
#include "Async/Future.h"
#include "Detection/LanguageExchangeDetection.h"
#include "GameFramework/Actor.h"
#include "RHITypes.h"
#include "UI/LanguageExchangeCameraView.h"
#include "LanguageExchangeRemoteView.generated.h"

class ALanguageExchangeDetectionLabels;
class ALanguageExchangePlayerPawn;
class IImageWrapperModule;
class UTexture2D;
class UTextureRenderTarget2D;
class UWidgetComponent;

namespace LanguageExchange::Multiplayer
{
	class FVideoReceiver;
	class FVideoSender;
	struct FVideoFrameJob;
}

struct FLanguageExchangePlayerPresence;

// The remote view (see ULanguageExchangeMultiplayerSettings): spawned by the game mode on the host and replicated to
// the viewer. On the host (the room) it streams the camera image, scaled and compressed as JPEG, over UDP to the
// viewers that ask for it, and replicates the detections. On the viewer it shows both on a floating screen: it
// follows the view until the first image arrives, then stays put; A (or Meta's own recenter, holding the Meta button)
// brings it back to where the player looks.
// Pointing: the viewer's beams end on the screen, and the box under the point turns yellow there. The point and the
// number of the frame on the screen go to the host with the viewer's presence; the host turns them into a ray from
// where its camera was for that frame, shows a blue dot where the ray meets a shown object or a real surface, and
// shows that object's label in the partner's colour.
UCLASS()
class ALanguageExchangeRemoteView : public AActor, public ILanguageExchangeCameraView
{
	GENERATED_BODY()

public:
	// Setup
	ALanguageExchangeRemoteView();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// Update
	virtual void Tick(float DeltaSeconds) override;

	// Functions

	// The host's video and detections, for the viewer's screen
	virtual UTexture* GetViewTexture() const override;
	virtual FIntPoint GetViewSizePixels() const override;
	virtual TConstArrayView<FLanguageExchangeDetection> GetViewDetections() const override;
	virtual FText GetViewStatusText() const override;
	virtual int32 GetViewHighlightedDetectionIndex() const override;

	// Viewer: where a ray from the local player hits the screen, as a point of the image (0..1, top left at 0), and
	// the distance along the ray
	bool TryFindScreenPoint(const FVector& RayOrigin, const FVector& RayDirection, FVector2D& OutImagePoint,
		double& OutDistanceCentimeters) const;

	// Viewer: where the local player points on the screen this frame (unset: nowhere); highlighted on the screen and
	// sent to the host with the player's presence
	void SetPointedScreenPoint(const TOptional<FVector2D>& ImagePoint);

protected:
	// Setup
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	// Event handlers
	void HandleDetectionsChange(TConstArrayView<FLanguageExchangeDetection> Detections);
	void HandleRecenter();
	void HandleHeadsetRecenter();

	// Functions
	void StartRoom();
	void TickRoom();
	void StartFrameCapture();
	void QueueReadbackPoll() const;
	void StartEncoding();
	void FinishEncoding();
	void ShowPartnerPointing();
	bool TryGetPartnerRay(const FLanguageExchangePlayerPresence& PartnerPresence, FVector& OutOrigin,
		FVector& OutDirection) const;
	TOptional<double> TraceSurfaceCentimeters(const FVector& Origin, const FVector& Direction) const;
	void ShowPartnerPoint(const TOptional<FVector>& PointLocation);
	void StartViewer();
	void TickViewer();
	void StartDecoding(TArray<uint8>&& Jpeg);
	void FinishDecoding();
	void PlaceScreen();
	bool TryRegisterWithLocalPointer();
	void LogStatisticsIfDue();
	ALanguageExchangeDetectionLabels* GetLocalDetectionLabels() const;
	ALanguageExchangePlayerPawn* GetLocalPlayerPawn() const;

	// Components
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<USceneComponent> RootSceneComponent;

	// The viewer's screen; hidden on the host
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UWidgetComponent> ScreenComponent;

	// The dot where the partner points, in the host's room
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UWidgetComponent> PartnerPointComponent;

	// Settings
	UPROPERTY(EditDefaultsOnly, Category = "LanguageExchange|Multiplayer")
	FLinearColor PartnerPointColor = FLinearColor(0.3f, 0.75f, 1.0f, 0.95f);

	// The partner's dot at 1 m from the host's eyes; scaled with distance so it always looks the same size
	UPROPERTY(EditDefaultsOnly, Category = "LanguageExchange|Multiplayer", meta = (ClampMin = "0.1", Units = "cm"))
	float PartnerPointSizeAtOneMeterCentimeters = 2.0f;

	// State

	// The host's latest detections; bounds are normalised to the camera image
	UPROPERTY(Replicated)
	TArray<FLanguageExchangeDetection> RoomDetections;

	IImageWrapperModule* ImageWrapperModule = nullptr;

	// Host: the camera image scaled to the video size, the frame on its way, and the stream
	UPROPERTY()
	TObjectPtr<UTextureRenderTarget2D> CaptureTarget;

	TSharedPtr<LanguageExchange::Multiplayer::FVideoSender> Sender;
	TSharedPtr<LanguageExchange::Multiplayer::FVideoFrameJob> CurrentFrame;
	TFuture<void> EncodeFuture;
	bool bIsEncoding = false;
	double NextCaptureSeconds = 0.0;
	uint32 NextFrameNumber = 0;
	FDelegateHandle DetectionsChangeHandle;

	// Host: the camera pose of each recent frame, oldest first, and what the partner pointed at last (for the log)
	TArray<TTuple<uint32, FTransform>> FramePoses;
	FString LastPartnerPointingDescription;

	// Viewer: the stream, and the latest frame as a texture (null until the first frame)
	UPROPERTY()
	TObjectPtr<UTexture2D> VideoTexture;

	TSharedPtr<LanguageExchange::Multiplayer::FVideoReceiver> Receiver;
	TFuture<TTuple<TArray64<uint8>, FIntPoint>> DecodeFuture;
	bool bIsDecoding = false;
	FUpdateTextureRegion2D VideoTextureRegion;
	uint32 DecodingFrameNumber = 0;
	uint32 DisplayedFrameNumber = 0;
	int32 HighlightedDetectionIndex = INDEX_NONE;
	bool bIsRegisteredWithPointer = false;
	FDelegateHandle RecenterHandle;
	FDelegateHandle HeadsetRecenterHandle;
	FTimerHandle HeadsetRecenterTimerHandle;

	// For the statistics logged every few seconds
	int32 RecentFrameCount = 0;
	int64 RecentByteCount = 0;
	double RecentEncodeMilliseconds = 0.0;
	double NextStatisticsSeconds = 0.0;
};
