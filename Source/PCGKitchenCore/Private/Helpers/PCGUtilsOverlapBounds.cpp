// Copyright Max Harris

#include "Helpers/PCGUtilsOverlapBounds.h"

#include "Data/PCGSpatialData.h"
#include "PCGContext.h"
#include "PCGCrc.h"
#include "PCGElement.h"
#include "PCGGraphExecutionStateInterface.h"

namespace PCGUtilsOverlapBounds
{
	namespace
	{
		/** The pin every Get Actor Data node has (PCGDataFromActorConstants::BoundingShapeLabel, private to the engine). */
		const FName BoundingShapePin(TEXT("BoundingShape"));
	}

	FBox Resolve(const FPCGContext* Context)
	{
		if (!Context)
		{
			return FBox(ForceInit);
		}
		const TArray<FPCGTaggedData> Shapes = Context->InputData.GetInputsByPin(BoundingShapePin);
		if (const UPCGSpatialData* Shape = Shapes.IsEmpty() ? nullptr : Cast<UPCGSpatialData>(Shapes[0].Data))
		{
			return Shape->GetBounds();
		}
		const IPCGGraphExecutionSource* Source = Context->ExecutionSource.Get();
		return Source ? Source->GetExecutionState().GetBounds() : FBox(ForceInit);
	}

	bool Overlaps(const FBox& Bounds, const FBox& LocalBox, const FTransform& Transform)
	{
		if (!Bounds.IsValid || !LocalBox.IsValid)
		{
			return false;
		}
		const FVector Extent = Bounds.GetExtent();
		const FVector LocalExtent = LocalBox.GetExtent();
		const FVector Offset = Transform.TransformPosition(LocalBox.GetCenter()) - Bounds.GetCenter();
		const FVector Directions[3] = {
			Transform.TransformVectorNoScale(FVector::XAxisVector),
			Transform.TransformVectorNoScale(FVector::YAxisVector),
			Transform.TransformVectorNoScale(FVector::ZAxisVector) };
		const FVector Scale = Transform.GetScale3D().GetAbs();
		const FVector HalfEdges[3] = {
			Directions[0] * (LocalExtent.X * Scale.X),
			Directions[1] * (LocalExtent.Y * Scale.Y),
			Directions[2] * (LocalExtent.Z * Scale.Z) };

		// Separating axes: the box axes of both, and every pair's cross product.
		const auto Separates = [&](const FVector& Axis)
		{
			const double Reach = FMath::Abs(Axis.X) * Extent.X + FMath::Abs(Axis.Y) * Extent.Y + FMath::Abs(Axis.Z) * Extent.Z
				+ FMath::Abs(HalfEdges[0] | Axis) + FMath::Abs(HalfEdges[1] | Axis) + FMath::Abs(HalfEdges[2] | Axis);
			// The tolerance keeps boxes that only touch, and ignores the near-zero cross product of parallel edges.
			return FMath::Abs(Offset | Axis) > Reach + UE_KINDA_SMALL_NUMBER;
		};
		const FVector WorldAxes[3] = { FVector::XAxisVector, FVector::YAxisVector, FVector::ZAxisVector };
		for (int32 A = 0; A < 3; ++A)
		{
			if (Separates(WorldAxes[A]) || Separates(Directions[A]))
			{
				return false;
			}
		}
		for (const FVector& WorldAxis : WorldAxes)
		{
			for (const FVector& Direction : Directions)
			{
				const FVector Axis = WorldAxis ^ Direction;
				if (Axis.SizeSquared() > UE_KINDA_SMALL_NUMBER && Separates(Axis.GetUnsafeNormal()))
				{
					return false;
				}
			}
		}
		return true;
	}

	void CombineDependencies(const FPCGGetDependenciesCrcParams& Params, FPCGCrc& InOutCrc)
	{
		// Bounding Shape data is an input, so it is in the key already.
		if (!Params.ExecutionSource || (Params.InputData && !Params.InputData->GetInputsByPin(BoundingShapePin).IsEmpty()))
		{
			return;
		}
		const FBox Bounds = Params.ExecutionSource->GetExecutionState().GetBounds();
		InOutCrc.Combine(GetTypeHash(Bounds.Min));
		InOutCrc.Combine(GetTypeHash(Bounds.Max));
	}
}
