// Copyright Max Harris

#include "Geometry/PCGUtilsDynMeshPlanarFitting.h"

#include "DynamicMesh/DynamicMesh3.h"

#define LOCTEXT_NAMESPACE "PCGUtilsDynMeshPlanarFitting"

namespace PCGUtilsDynMeshPlanarFitting
{
	PCGUtilsPlanarFitting::FSpan MeasureMesh(const UE::Geometry::FDynamicMesh3& Mesh, const FVector& Normal, FVector& OutCentre)
	{
		PCGUtilsPlanarFitting::FSpan Span;
		FBox Box(ForceInit);
		for (const int32 VertexID : Mesh.VertexIndicesItr())
		{
			const FVector Position = Mesh.GetVertex(VertexID);
			Box += Position;
			Span.Add(FVector::DotProduct(Position, Normal));
		}
		OutCentre = Box.IsValid ? Box.GetCenter() : FVector::ZeroVector;
		return Span;
	}

	bool ResolvePlane(const UE::Geometry::FDynamicMesh3& Mesh, const FPCGUtilsPlanarPlacementDetails& Placement,
		FTransform& OutPlane, FText& OutError)
	{
		FVector Normal;
		if (!PCGUtilsPlanarFitting::ValidateAxis(Placement.Axis, LOCTEXT("Axis", "Axis"), OutError))
		{
			return false;
		}
		PCGUtilsPlanarFitting::NormalizeAxis(Placement.Axis, Normal);
		FVector Centre;
		const PCGUtilsPlanarFitting::FSpan Span = MeasureMesh(Mesh, Normal, Centre);
		if (!PCGUtilsPlanarFitting::ValidateSpan(Span, LOCTEXT("Mesh", "The mesh"), OutError))
		{
			return false;
		}
		OutPlane = PCGUtilsPlanarFitting::MakePlaneFrame(Normal, PCGUtilsPlanarFitting::ResolveDistance(Span, Placement.Start), Centre);
		return true;
	}

	bool ResolvePlanes(const UE::Geometry::FDynamicMesh3& Mesh, const FPCGUtilsPlanarRangeDetails& Range, int32 Count,
		TArray<FTransform>& OutPlanes, FText& OutError)
	{
		FVector Normal;
		if (!PCGUtilsPlanarFitting::ValidateAxis(Range.Axis, LOCTEXT("Axis", "Axis"), OutError))
		{
			return false;
		}
		PCGUtilsPlanarFitting::NormalizeAxis(Range.Axis, Normal);
		FVector Centre;
		const PCGUtilsPlanarFitting::FSpan Span = MeasureMesh(Mesh, Normal, Centre);
		if (!PCGUtilsPlanarFitting::ValidateSpan(Span, LOCTEXT("Mesh", "The mesh"), OutError))
		{
			return false;
		}
		double Start = 0.0, End = 0.0;
		PCGUtilsPlanarFitting::ResolveRange(Span, Range.Start, Range.End, Start, End);
		if (Count > 1 && !PCGUtilsPlanarFitting::ValidateRange(Start, End, OutError))
		{
			return false;
		}
		OutPlanes.Reset(Count);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			OutPlanes.Add(PCGUtilsPlanarFitting::MakePlaneFrame(Normal, PCGUtilsPlanarFitting::Interpolate(Start, End, Index, Count), Centre));
		}
		return true;
	}
}

#undef LOCTEXT_NAMESPACE
