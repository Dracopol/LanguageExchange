#include "Pointing/LanguageExchangeBeamComponent.h"

#include "Components/WidgetComponent.h"
#include "Pointing/LanguageExchangePointerRay.h"
#include "UI/LanguageExchangeFillWidget.h"

void ULanguageExchangeBeamComponent::ShowBeam(const FLanguageExchangePointerRay& Ray, const FVector& ViewLocation)
{
	if (!Ray.bIsPointing || !IsValid(StripComponent))
	{
		HideBeam();
		return;
	}

	// The strip runs up the widget (its pivot is the bottom edge) along the ray, turned around the ray to face the
	// eyes
	FVector TowardView = FVector::VectorPlaneProject(ViewLocation - Ray.Origin, Ray.Direction);
	if (TowardView.SizeSquared() < UE_KINDA_SMALL_NUMBER)
	{
		TowardView = FVector::VectorPlaneProject(FVector::UpVector, Ray.Direction);
	}
	StripComponent->SetWorldLocationAndRotation(Ray.Origin,
		FRotationMatrix::MakeFromXZ(TowardView, Ray.Direction).ToQuat());
	StripComponent->SetWorldScale3D(
		FVector(1.0, WidthCentimeters / StripSizePixels.X, Ray.LengthCentimeters / StripSizePixels.Y));
	StripComponent->SetVisibility(true);

	EndComponent->SetVisibility(Ray.bHasEnd);
	if (Ray.bHasEnd)
	{
		// Faces the eyes and keeps its apparent size
		const FVector EndLocation = Ray.Origin + Ray.Direction * Ray.LengthCentimeters;
		const FVector ToView = ViewLocation - EndLocation;
		EndComponent->SetWorldLocationAndRotation(EndLocation, FRotationMatrix::MakeFromX(ToView).ToQuat());
		const double EndSizeCentimeters = EndSizeAtOneMeterCentimeters * ToView.Size() / 100.0;
		EndComponent->SetWorldScale3D(FVector(EndSizeCentimeters / EndSizePixels.X));
	}
}

void ULanguageExchangeBeamComponent::HideBeam()
{
	if (IsValid(StripComponent))
	{
		StripComponent->SetVisibility(false);
		EndComponent->SetVisibility(false);
	}
}

void ULanguageExchangeBeamComponent::SetColors(const FLinearColor& InBeamColor, const FLinearColor& InEndColor)
{
	BeamColor = InBeamColor;
	EndColor = InEndColor;
}

void ULanguageExchangeBeamComponent::BeginPlay()
{
	Super::BeginPlay();

	StripComponent = CreateFillComponent(StripSizePixels, FVector2D(0.5, 1.0), BeamColor, false);
	EndComponent = CreateFillComponent(EndSizePixels, FVector2D(0.5, 0.5), EndColor, true);
}

UWidgetComponent* ULanguageExchangeBeamComponent::CreateFillComponent(const FIntPoint& SizePixels,
	const FVector2D& Pivot, const FLinearColor& Color, const bool bIsRound)
{
	// Placed in the room by ShowBeam; hidden until then
	UWidgetComponent* const Component = NewObject<UWidgetComponent>(GetOwner());
	Component->SetupAttachment(this);
	Component->SetAbsolute(true, true, true);
	Component->SetWidgetSpace(EWidgetSpace::World);
	Component->SetWidgetClass(ULanguageExchangeFillWidget::StaticClass());
	Component->SetDrawSize(FVector2D(SizePixels));
	Component->SetPivot(Pivot);
	Component->SetBlendMode(EWidgetBlendMode::Transparent);
	Component->SetTwoSided(true);
	Component->SetVisibility(false);
	Component->RegisterComponent();
	Component->InitWidget();
	if (ULanguageExchangeFillWidget* const FillWidget =
		Cast<ULanguageExchangeFillWidget>(Component->GetUserWidgetObject()))
	{
		FillWidget->SetFill(Color, bIsRound);
	}
	return Component;
}
