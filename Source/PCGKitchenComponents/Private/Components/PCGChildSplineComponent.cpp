#include "Components/PCGChildSplineComponent.h"

#include "Components/SplineComponent.h"
#include "GameFramework/Actor.h"
#include "PCGUtilsHelpers.h"
#include "Templates/Greater.h"
#include "Types/PCGUtilsDynMeshInlineTransform.h"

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

	/** How one tangent (arrive or leave) is taken: kept automatic, copied, or only its direction or length copied. */
	enum class ETangentPart : uint8 { Automatic, Full, Direction, Magnitude };

	void SplitTangentCopy(EPCGChildSplineTangentCopy Mode, ETangentPart& OutArrive, ETangentPart& OutLeave)
	{
		using E = EPCGChildSplineTangentCopy;
		OutArrive = OutLeave = ETangentPart::Automatic;
		switch (Mode)
		{
		case E::Both: OutArrive = OutLeave = ETangentPart::Full; break;
		case E::Arrive: OutArrive = ETangentPart::Full; break;
		case E::Leave: OutLeave = ETangentPart::Full; break;
		case E::BothDirection: OutArrive = OutLeave = ETangentPart::Direction; break;
		case E::BothMagnitude: OutArrive = OutLeave = ETangentPart::Magnitude; break;
		case E::ArriveDirection: OutArrive = ETangentPart::Direction; break;
		case E::ArriveMagnitude: OutArrive = ETangentPart::Magnitude; break;
		case E::LeaveDirection: OutLeave = ETangentPart::Direction; break;
		case E::LeaveMagnitude: OutLeave = ETangentPart::Magnitude; break;
		default: break;
		}
	}

	FVector ComposeTangent(const FVector& Source, const FVector& Automatic, ETangentPart Part)
	{
		switch (Part)
		{
		case ETangentPart::Full: return Source;
		case ETangentPart::Direction: return Source.IsNearlyZero() ? Automatic : Source.GetSafeNormal() * Automatic.Size();
		case ETangentPart::Magnitude: return Automatic.IsNearlyZero() ? Source : Automatic.GetSafeNormal() * Source.Size();
		default: return Automatic;
		}
	}

	bool HasCurveTangents(ESplinePointType::Type Type)
	{
		return Type == ESplinePointType::Curve || Type == ESplinePointType::CurveClamped || Type == ESplinePointType::CurveCustomTangent;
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
	// The tracked spline's tangents at each copied point, in local space and per unit of this spline's input key, and
	// whether the point takes them (false: Linear / Constant points and Automatic or Linear endpoints).
	TArray<FVector> SourceArrive, SourceLeave;
	TArray<bool> TakesTangents;
	const FTransform SourceToLocal = GetSourceToLocal(*Source);
	const auto HasAxis = [](int32 Mask, EPCGUtilsElementAxisFlags Axis) { return (Mask & static_cast<int32>(Axis)) != 0; };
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

		FVector Location = LocalTransform.GetLocation();
		if (!HasAxis(CopyPositionAxes, EPCGUtilsElementAxisFlags::X)) { Location.X = Offset.X; }
		if (!HasAxis(CopyPositionAxes, EPCGUtilsElementAxisFlags::Y)) { Location.Y = Offset.Y; }
		if (!HasAxis(CopyPositionAxes, EPCGUtilsElementAxisFlags::Z)) { Location.Z = Offset.Z; }
		FRotator Rotation = LocalTransform.Rotator();
		if (!HasAxis(CopyRotationAxes, EPCGUtilsElementAxisFlags::X)) { Rotation.Roll = 0.0; }
		if (!HasAxis(CopyRotationAxes, EPCGUtilsElementAxisFlags::Y)) { Rotation.Pitch = 0.0; }
		if (!HasAxis(CopyRotationAxes, EPCGUtilsElementAxisFlags::Z)) { Rotation.Yaw = 0.0; }
		FVector Scale = LocalTransform.GetScale3D();
		if (!HasAxis(CopyScaleAxes, EPCGUtilsElementAxisFlags::X)) { Scale.X = 1.0; }
		if (!HasAxis(CopyScaleAxes, EPCGUtilsElementAxisFlags::Y)) { Scale.Y = 1.0; }
		if (!HasAxis(CopyScaleAxes, EPCGUtilsElementAxisFlags::Z)) { Scale.Z = 1.0; }

		// A tracked point that is one of the source's own points has its own arrive and leave tangents; one between them
		// (only the two ends can be) has the curve's derivative on both sides.
		ESplinePointType::Type PointType = ESplinePointType::Curve;
		FVector Arrive, Leave;
		const bool bIsExactSourcePoint = FMath::IsNearlyEqual(SourceKey, FMath::RoundToFloat(SourceKey));
		if (bIsExactSourcePoint)
		{
			const int32 SourceIndex = FMath::RoundToInt(SourceKey) % NumSourcePoints;
			PointType = Source->GetSplinePointType(SourceIndex);
			Arrive = Source->GetArriveTangentAtSplinePoint(SourceIndex, ESplineCoordinateSpace::Local);
			Leave = Source->GetLeaveTangentAtSplinePoint(SourceIndex, ESplineCoordinateSpace::Local);
		}
		else
		{
			Arrive = Leave = Source->GetTangentAtSplineInputKey(SourceKey, ESplineCoordinateSpace::Local);
		}
		// Each segment of this spline spans part of one source segment, one input key here against Span keys there, so
		// the tangents on either side shrink by that span to give the same curve.
		const float SpanBefore = OutputIndex > 0 ? SourceKeys[OutputIndex] - SourceKeys[OutputIndex - 1] : 1.0f;
		const float SpanAfter = OutputIndex + 1 < SourceKeys.Num() ? SourceKeys[OutputIndex + 1] - SourceKeys[OutputIndex] : 1.0f;
		Arrive = SourceToLocal.TransformVector(Arrive) * SpanBefore;
		Leave = SourceToLocal.TransformVector(Leave) * SpanAfter;

		bool bTakesTangents = HasCurveTangents(PointType);
		const bool bFirst = OutputIndex == 0;
		const bool bLast = OutputIndex == SourceKeys.Num() - 1;
		if (bFirst || bLast)
		{
			const EPCGChildSplineEndpointTangentMode EndMode = bFirst ? StartTangentMode : EndTangentMode;
			PointType = ToSplinePointType(EndMode);
			bTakesTangents = EndMode == EPCGChildSplineEndpointTangentMode::Free;
		}

		CopiedPoints.Emplace(static_cast<float>(OutputIndex), Location, Arrive, Leave, Rotation, Scale,
			bTakesTangents ? ESplinePointType::Curve : PointType);
		SourceArrive.Add(Arrive);
		SourceLeave.Add(Leave);
		TakesTangents.Add(bTakesTangents);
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

	// The tracked points were added with automatic tangents; now give them the copied ones. Direction Only and Magnitude
	// Only mix in the automatic tangent the point just got. A Free endpoint always gets custom tangents (the copied ones,
	// or with None the automatic ones, to edit from).
	ETangentPart ArrivePart, LeavePart;
	SplitTangentCopy(CopyTangents, ArrivePart, LeavePart);
	const int32 FirstCopied = FreeStartPointCount;
	bool bSetTangents = false;
	for (int32 Index = 0; Index < CopiedPoints.Num(); ++Index)
	{
		const bool bFreeEnd = (Index == 0 && StartTangentMode == EPCGChildSplineEndpointTangentMode::Free) ||
			(Index == CopiedPoints.Num() - 1 && EndTangentMode == EPCGChildSplineEndpointTangentMode::Free);
		if (!TakesTangents[Index] || (!bFreeEnd && ArrivePart == ETangentPart::Automatic && LeavePart == ETangentPart::Automatic))
		{
			continue;
		}
		const int32 PointIndex = FirstCopied + Index;
		const FVector AutoArrive = GetArriveTangentAtSplinePoint(PointIndex, ESplineCoordinateSpace::Local);
		const FVector AutoLeave = GetLeaveTangentAtSplinePoint(PointIndex, ESplineCoordinateSpace::Local);
		SetTangentsAtSplinePoint(PointIndex, ComposeTangent(SourceArrive[Index], AutoArrive, ArrivePart),
			ComposeTangent(SourceLeave[Index], AutoLeave, LeavePart), ESplineCoordinateSpace::Local, false);
		bSetTangents = true;
	}
	if (bSetTangents)
	{
		UpdateSpline();
	}
	PreservedFreeStartPointCount = FreeStartPointCount;
	PreservedFreeEndPointCount = FreeEndingPointCount;
	LastSourceHash = CalculateSourceHash();
	OnUpdatedSpline();
}

#if WITH_EDITOR
bool UPCGChildSplineComponent::CanEditChange(const FProperty* InProperty) const
{
	if (!Super::CanEditChange(InProperty) || !InProperty)
	{
		return false;
	}
	// Templates (Blueprint defaults) have no parent yet, so their settings stay editable.
	if (IsTemplate() || InProperty->GetOwnerClass() != UPCGChildSplineComponent::StaticClass())
	{
		return true;
	}
	const FName Name = InProperty->GetFName();
	if (Name == GET_MEMBER_NAME_CHECKED(UPCGChildSplineComponent, bCopyExternalSpline) ||
		Name == GET_MEMBER_NAME_CHECKED(UPCGChildSplineComponent, ExternalSplineActor) ||
		Name == GET_MEMBER_NAME_CHECKED(UPCGChildSplineComponent, ExternalSplineComponentTag))
	{
		return true;
	}
	return GetSourceSpline() != nullptr;
}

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
