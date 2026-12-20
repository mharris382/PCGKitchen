#include "Components/PCGChildSplineComponent.h"

#include "Components/SplineComponent.h"
#include "GameFramework/Actor.h"
#include "PCGUtilsHelpers.h"
#include "Templates/Greater.h"

namespace
{
	ESplinePointType::Type ToSplinePointType(EPCGChildSplineEndpointTangentMode Mode)
	{
		switch (Mode)
		{
		case EPCGChildSplineEndpointTangentMode::Linear: return ESplinePointType::Linear;
		case EPCGChildSplineEndpointTangentMode::Free: return ESplinePointType::CurveCustomTangent;
		default: return ESplinePointType::Curve;
		}
	}

	uint32 HashVector(const FVector& Value)
	{
		return HashCombine(HashCombine(GetTypeHash(Value.X), GetTypeHash(Value.Y)), GetTypeHash(Value.Z));
	}

	float WrapNormalizedTime(float Value)
	{
		// Preserve the useful endpoint representation of 1.0 while allowing values outside
		// the normal UI range to wrap around a closed source spline.
		if (Value >= 0.0f && Value <= 1.0f)
		{
			return Value;
		}

		float Wrapped = FMath::Fmod(Value, 1.0f);
		if (Wrapped < 0.0f)
		{
			Wrapped += 1.0f;
		}
		return Wrapped;
	}
}

UPCGChildSplineComponent::UPCGChildSplineComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetClosedLoop(false, false);
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	bTickInEditor = true;
}

USplineComponent* UPCGChildSplineComponent::GetSourceSpline() const
{
	if (bCopyExternalSpline)
	{
		if (!ExternalSplineActor || ExternalSplineComponentTag.IsNone())
		{
			return nullptr;
		}

		TInlineComponentArray<USplineComponent*> SplineComponents(ExternalSplineActor);
		for (USplineComponent* SplineComponent : SplineComponents)
		{
			if (IsValid(SplineComponent)
				&& SplineComponent != this
				&& SplineComponent->ComponentHasTag(ExternalSplineComponentTag))
			{
				return SplineComponent;
			}
		}

		return nullptr;
	}

	return Cast<USplineComponent>(GetAttachParent());
}

void UPCGChildSplineComponent::OnRegister()
{
	Super::OnRegister();
	RefreshSpline();
}

uint32 UPCGChildSplineComponent::CalculateSourceHash() const
{
	const USplineComponent* Source = GetSourceSpline();
	if (!Source)
	{
		return 0;
	}

	uint32 Hash = GetTypeHash(Source->GetNumberOfSplinePoints());
	Hash = HashCombine(Hash, GetTypeHash(Source->IsClosedLoop()));
	Hash = HashCombine(Hash, HashVector(Source->GetComponentLocation()));
	Hash = HashCombine(Hash, HashVector(Source->GetComponentScale()));
	Hash = HashCombine(Hash, HashVector(Source->GetComponentRotation().Euler()));
	for (int32 Index = 0; Index < Source->GetNumberOfSplinePoints(); ++Index)
	{
		const FSplinePoint Point = Source->GetSplinePointAt(Index, ESplineCoordinateSpace::Local);
		Hash = HashCombine(Hash, HashVector(Point.Position));
		Hash = HashCombine(Hash, HashVector(Point.ArriveTangent));
		Hash = HashCombine(Hash, HashVector(Point.LeaveTangent));
		Hash = HashCombine(Hash, HashVector(Point.Rotation.Euler()));
		Hash = HashCombine(Hash, HashVector(Point.Scale));
		Hash = HashCombine(Hash, GetTypeHash(static_cast<uint8>(Point.Type)));
	}
	// Only varies when the tracked spline is on another actor: attached to it, moving either leaves the local points as they are.
	const FTransform SourceToLocal = GetSourceToLocal(*Source);
	Hash = HashCombine(Hash, HashVector(SourceToLocal.GetLocation()));
	Hash = HashCombine(Hash, HashVector(SourceToLocal.Rotator().Euler()));
	Hash = HashCombine(Hash, HashVector(SourceToLocal.GetScale3D()));
	return Hash;
}

FTransform UPCGChildSplineComponent::GetSourceToLocal(const USplineComponent& Source) const
{
	if (&Source == GetAttachParent())
	{
		return FTransform::Identity;
	}
	// On another actor: our relative transform offsets the path in the tracked spline's space. As a root component there
	// is nothing to be relative to, so the path lies on the tracked spline.
	const FTransform RelativeOffset = GetAttachParent() ? GetRelativeTransform() : FTransform::Identity;
	return (RelativeOffset * Source.GetComponentTransform()).GetRelativeTransform(GetComponentTransform());
}

int32 UPCGChildSplineComponent::GetFirstTrackedPointIndex() const
{
	return FMath::Clamp(PreservedFreeStartPointCount, 0, FMath::Max(0, GetNumberOfSplinePoints() - 1));
}

int32 UPCGChildSplineComponent::GetLastTrackedPointIndex() const
{
	return FMath::Max(GetFirstTrackedPointIndex(), GetNumberOfSplinePoints() - 1 - FMath::Max(0, PreservedFreeEndPointCount));
}

bool UPCGChildSplineComponent::IsFreePoint(int32 PointIndex) const
{
	return PointIndex >= 0 && PointIndex < GetNumberOfSplinePoints()
		&& (PointIndex < GetFirstTrackedPointIndex() || PointIndex > GetLastTrackedPointIndex());
}

int32 UPCGChildSplineComponent::FindInsertIndexForDrag(int32 PointIndex, const FVector& WorldDrag) const
{
	const int32 LastIndex = GetNumberOfSplinePoints() - 1;
	if (PointIndex < 0 || PointIndex > LastIndex)
	{
		return INDEX_NONE;
	}
	if (!IsFreePoint(PointIndex))
	{
		// A tracked end can only be extended outward; the tracked part is never split. The last point wins when a
		// single tracked point is both.
		return PointIndex == LastIndex ? LastIndex + 1 : PointIndex == 0 ? 0 : INDEX_NONE;
	}

	// Same feel as the engine's splines: go to the side dragged toward, and from an end point extend the path unless the
	// drag is within 60 degrees of its one neighbour.
	const FVector Location = GetLocationAtSplinePoint(PointIndex, ESplineCoordinateSpace::World);
	const FVector Drag = WorldDrag.GetSafeNormal();
	auto Toward = [this, &Location, &Drag](int32 Neighbour)
	{
		return FVector::DotProduct(Drag, (GetLocationAtSplinePoint(Neighbour, ESplineCoordinateSpace::World) - Location).GetSafeNormal());
	};
	constexpr double Cos60 = 0.5;
	bool bBefore;
	if (PointIndex == 0)
	{
		bBefore = LastIndex == 0 || Toward(1) <= Cos60;
	}
	else if (PointIndex == LastIndex)
	{
		bBefore = Toward(PointIndex - 1) > Cos60;
	}
	else
	{
		bBefore = Toward(PointIndex - 1) > Toward(PointIndex + 1);
	}
	return bBefore ? PointIndex : PointIndex + 1;
}

bool UPCGChildSplineComponent::InsertFreePoint(int32 InsertIndex, const FVector& WorldLocation)
{
	if (bRefreshingSpline || InsertIndex < 0 || InsertIndex > GetNumberOfSplinePoints())
	{
		return false;
	}
	const int32 FirstTracked = GetFirstTrackedPointIndex();
	const int32 LastTracked = GetLastTrackedPointIndex();
	const bool bStart = InsertIndex <= FirstTracked;
	if (!bStart && InsertIndex <= LastTracked)
	{
		return false;
	}

	AddSplinePointAtIndex(WorldLocation, InsertIndex, ESplineCoordinateSpace::World, false);
	SetSplinePointType(InsertIndex, ESplinePointType::Curve, false);
	PreservedFreeStartPointCount = FirstTracked + (bStart ? 1 : 0);
	PreservedFreeEndPointCount = GetNumberOfSplinePoints() - 1 - (LastTracked + (bStart ? 1 : 0));
	FreeStartPointCount = PreservedFreeStartPointCount;
	FreeEndingPointCount = PreservedFreeEndPointCount;
	UpdateSpline();
	bSplineHasBeenEdited = true;
	return true;
}

int32 UPCGChildSplineComponent::RemoveFreePoints(const TSet<int32>& PointIndices)
{
	if (bRefreshingSpline)
	{
		return 0;
	}
	const int32 FirstTracked = GetFirstTrackedPointIndex();
	int32 NumStart = FirstTracked;
	int32 NumEnd = GetNumberOfSplinePoints() - 1 - GetLastTrackedPointIndex();
	TArray<int32> ToRemove;
	for (const int32 PointIndex : PointIndices)
	{
		if (IsFreePoint(PointIndex))
		{
			ToRemove.Add(PointIndex);
			--(PointIndex < FirstTracked ? NumStart : NumEnd);
		}
	}
	if (ToRemove.IsEmpty())
	{
		return 0;
	}

	ToRemove.Sort(TGreater<int32>());
	for (const int32 PointIndex : ToRemove)
	{
		RemoveSplinePoint(PointIndex, false);
	}
	PreservedFreeStartPointCount = FreeStartPointCount = NumStart;
	PreservedFreeEndPointCount = FreeEndingPointCount = NumEnd;
	UpdateSpline();
	bSplineHasBeenEdited = true;
	return ToRemove.Num();
}

FSplinePoint UPCGChildSplineComponent::MakeNextFreePoint(const TArray<FSplinePoint>& Points, bool bAtStart) const
{
	const FSplinePoint& End = bAtStart ? Points[0] : Points.Last();
	FVector Direction = bAtStart ? -End.LeaveTangent : End.ArriveTangent;
	if (Direction.IsNearlyZero() && Points.Num() > 1)
	{
		// An extra point just added has no tangent until the spline is rebuilt, so continue the last stretch instead.
		Direction = End.Position - (bAtStart ? Points[1] : Points.Last(1)).Position;
	}
	Direction = Direction.GetSafeNormal();
	if (Direction.IsZero())
	{
		Direction = bAtStart ? -FVector::ForwardVector : FVector::ForwardVector;
	}
	// The distance is in world units, whatever the component's scale.
	const double WorldLength = GetComponentTransform().TransformVector(Direction).Size();
	const double Distance = NewPointDistance / (WorldLength > UE_KINDA_SMALL_NUMBER ? WorldLength : 1.0);
	return FSplinePoint(0.0f, End.Position + Direction * Distance, ESplinePointType::Curve);
}

void UPCGChildSplineComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	const uint32 CurrentHash = CalculateSourceHash();
	if (CurrentHash != 0 && CurrentHash != LastSourceHash)
	{
		RefreshSpline();
	}
}

void UPCGChildSplineComponent::RefreshSpline()
{
	if (bRefreshingSpline)
	{
		return;
	}
	TGuardValue<bool> RefreshGuard(bRefreshingSpline, true);

	USplineComponent* Source = GetSourceSpline();
	if (!Source || Source == this || Source->GetNumberOfSplinePoints() < 1)
	{
		LastSourceHash = 0;
		return;
	}

	const int32 NumSourcePoints = Source->GetNumberOfSplinePoints();
	const bool bSourceClosedLoop = Source->IsClosedLoop();
	const float MaxSourceKey = static_cast<float>(bSourceClosedLoop ? NumSourcePoints : FMath::Max(0, NumSourcePoints - 1));
	float StartTime = bSourceClosedLoop ? WrapNormalizedTime(CopySplineStartTime) : FMath::Clamp(CopySplineStartTime, 0.0f, 1.0f);
	float EndTime = bSourceClosedLoop ? WrapNormalizedTime(CopySplineEndTime) : FMath::Clamp(CopySplineEndTime, 0.0f, 1.0f);
	if (bSourceClosedLoop && EndTime < StartTime)
	{
		EndTime += 1.0f;
	}
	else if (!bSourceClosedLoop)
	{
		EndTime = FMath::Max(EndTime, StartTime);
	}
	const float LowKey = StartTime * MaxSourceKey;
	const float HighKey = EndTime * MaxSourceKey;

	TArray<float> SourceKeys;
	SourceKeys.Add(LowKey);
	for (int32 PointIndex = FMath::CeilToInt(LowKey); PointIndex < HighKey; ++PointIndex)
	{
		if (!FMath::IsNearlyEqual(static_cast<float>(PointIndex), LowKey))
		{
			SourceKeys.Add(static_cast<float>(PointIndex));
		}
	}
	if (!FMath::IsNearlyEqual(HighKey, LowKey))
	{
		SourceKeys.Add(HighKey);
	}
	TArray<FSplinePoint> CopiedPoints;
	CopiedPoints.Reserve(SourceKeys.Num());
	const FTransform SourceToLocal = GetSourceToLocal(*Source);
	for (int32 OutputIndex = 0; OutputIndex < SourceKeys.Num(); ++OutputIndex)
	{
		const float TraversalKey = SourceKeys[OutputIndex];
		// Closed-loop traversal keys are intentionally allowed to exceed MaxSourceKey so
		// point iteration remains monotonically forward across the seam. Spline sampling,
		// however, must restart at key zero after reaching the closing key.
		float SourceKey = TraversalKey;
		if (bSourceClosedLoop && SourceKey > MaxSourceKey)
		{
			SourceKey = FMath::Fmod(SourceKey, MaxSourceKey);
		}

		FTransform SourceTransform = Source->GetTransformAtSplineInputKey(SourceKey, ESplineCoordinateSpace::Local, true);
		SourceTransform.AddToTranslation(Offset);
		const FTransform LocalTransform = SourceTransform * SourceToLocal;
		const FVector LocalTangent = SourceToLocal.TransformVector(
			Source->GetTangentAtSplineInputKey(SourceKey, ESplineCoordinateSpace::Local));

		ESplinePointType::Type PointType = ESplinePointType::Curve;
		const bool bIsExactSourcePoint = FMath::IsNearlyEqual(SourceKey, FMath::RoundToFloat(SourceKey));
		if (bIsExactSourcePoint)
		{
			PointType = Source->GetSplinePointType(FMath::RoundToInt(SourceKey) % NumSourcePoints);
		}
		if (OutputIndex == 0)
		{
			PointType = ToSplinePointType(StartTangentMode);
		}
		else if (OutputIndex == SourceKeys.Num() - 1)
		{
			PointType = ToSplinePointType(EndTangentMode);
		}

		CopiedPoints.Emplace(static_cast<float>(OutputIndex), LocalTransform.GetLocation(), LocalTangent, LocalTangent,
			LocalTransform.Rotator(), LocalTransform.GetScale3D(), PointType);
	}

	FreeStartPointCount = FMath::Max(0, FreeStartPointCount);
	FreeEndingPointCount = FMath::Max(0, FreeEndingPointCount);
	const int32 ExistingCount = GetNumberOfSplinePoints();
	if (PreservedFreeStartPointCount == INDEX_NONE || PreservedFreeEndPointCount == INDEX_NONE)
	{
		// Not recorded: either new, or saved before this was. The counts describe the points only if they add up.
		const bool bMatches = ExistingCount == FreeStartPointCount + CopiedPoints.Num() + FreeEndingPointCount;
		PreservedFreeStartPointCount = bMatches ? FreeStartPointCount : 0;
		PreservedFreeEndPointCount = bMatches ? FreeEndingPointCount : 0;
	}

	// Keep the extra points next to the tracked part, so lowering a count drops the outermost ones.
	const int32 HeldStart = FMath::Min(PreservedFreeStartPointCount, ExistingCount);
	const int32 HeldEnd = FMath::Min(PreservedFreeEndPointCount, ExistingCount - HeldStart);
	const int32 KeptStart = FMath::Min(HeldStart, FreeStartPointCount);
	const int32 KeptEnd = FMath::Min(HeldEnd, FreeEndingPointCount);
	TArray<FSplinePoint> NewPoints;
	NewPoints.Reserve(FreeStartPointCount + CopiedPoints.Num() + FreeEndingPointCount);
	for (int32 Index = HeldStart - KeptStart; Index < HeldStart; ++Index)
	{
		NewPoints.Add(GetSplinePointAt(Index, ESplineCoordinateSpace::Local));
	}
	NewPoints.Append(CopiedPoints);
	for (int32 Index = ExistingCount - HeldEnd; Index < ExistingCount - HeldEnd + KeptEnd; ++Index)
	{
		NewPoints.Add(GetSplinePointAt(Index, ESplineCoordinateSpace::Local));
	}
	for (int32 Missing = FreeStartPointCount - KeptStart; Missing > 0; --Missing)
	{
		const FSplinePoint Point = MakeNextFreePoint(NewPoints, /*bAtStart=*/true);
		NewPoints.Insert(Point, 0);
	}
	for (int32 Missing = FreeEndingPointCount - KeptEnd; Missing > 0; --Missing)
	{
		const FSplinePoint Point = MakeNextFreePoint(NewPoints, /*bAtStart=*/false);
		NewPoints.Add(Point);
	}
	for (int32 Index = 0; Index < NewPoints.Num(); ++Index)
	{
		NewPoints[Index].InputKey = static_cast<float>(Index);
	}

	ClearSplinePoints(false);
	AddPoints(NewPoints, false);
	SetClosedLoop(false, false);
	UpdateSpline();
	PreservedFreeStartPointCount = FreeStartPointCount;
	PreservedFreeEndPointCount = FreeEndingPointCount;
	LastSourceHash = CalculateSourceHash();
	OnUpdatedSpline();
}

#if WITH_EDITOR
void UPCGChildSplineComponent::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	if (const USplineComponent* Source = GetSourceSpline(); Source && !Source->IsClosedLoop())
	{
		CopySplineStartTime = FMath::Clamp(CopySplineStartTime, 0.0f, 1.0f);
		CopySplineEndTime = FMath::Clamp(CopySplineEndTime, CopySplineStartTime, 1.0f);
	}
	Super::PostEditChangeProperty(PropertyChangedEvent);
	if (!bRefreshingSpline)
	{
		RefreshSpline();
	}
}

void UPCGChildSplineComponent::PostEditComponentMove(bool bFinished)
{
	Super::PostEditComponentMove(bFinished);
	RefreshSpline();
	// Moving this component offsets the path, so it counts as an edit of the path.
	if (bFinished && bRegeneratePCGOnSplineEdits)
	{
		UPCGUtilsHelpers::TryRefreshPCGGeneration(this, true);
	}
}
#endif
