// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "Details/PCGUtilsInputShorthands.h"
#include "Factories/PCGUtilsDynMeshPainterFactory.h"
#include "Utils/PCGLogErrors.h"

/**
 * A scalar Painter whose Prepare works out one value for every vertex of the whole mesh, so Evaluate is a lookup
 * (Painter | Curvature, Painter | Ambient Occlusion, Painter | Thickness).
 */
class FPCGUtilsPainterVertexValuesOperation : public FPCGUtilsDynMeshPainterOperation
{
public:
	virtual EPCGUtilsDynMeshPainterValueType GetOutputType() const override
	{
		return EPCGUtilsDynMeshPainterValueType::Scalar;
	}

	/** A sample that is not a vertex of the mesh has no surface around it, so it gets ValueWithoutVertex. */
	virtual FPCGUtilsDynMeshPainterValue Evaluate(const FPCGUtilsDynMeshPainterSample& Sample) const override
	{
		return FPCGUtilsDynMeshPainterValue::MakeScalar(
			Values.IsValidIndex(Sample.VertexID) ? Values[Sample.VertexID] : ValueWithoutVertex);
	}

protected:
	/** Sizes Values for Mesh and returns its vertex IDs, for a ParallelFor. */
	TArray<int32> InitializeValues(const UE::Geometry::FDynamicMesh3& Mesh, float InValueWithoutVertex)
	{
		ValueWithoutVertex = InValueWithoutVertex;
		Values.Init(InValueWithoutVertex, Mesh.MaxVertexID());
		TArray<int32> VertexIDs;
		VertexIDs.Reserve(Mesh.VertexCount());
		for (const int32 VertexID : Mesh.VertexIndicesItr())
		{
			VertexIDs.Add(VertexID);
		}
		return VertexIDs;
	}

	/** Reads a length for this target from a shorthand. False, with the exact reason on the graph, when it cannot be used. */
	bool ReadLength(const FPCGUtilsInputShorthandDoubleAbs& Setting, const FText& Label, bool bZeroAllowed,
		const FPCGUtilsDynMeshPainterEvaluationContext& InPainterContext, double& OutValue) const
	{
		FText Error;
		if (!Setting.TryReadDataValue(InPainterContext.MeshData, OutValue, Error, Label, InPainterContext.DataSetIndex))
		{
			PCGLog::LogErrorOnGraph(Error, Context);
			return false;
		}
		if (!FMath::IsFinite(OutValue))
		{
			PCGLog::LogErrorOnGraph(FText::Format(NSLOCTEXT("PCGUtilsPainterVertexValues", "NonFinite",
				"{0} (input {1}) is not a finite number."), Label, FText::AsNumber(InPainterContext.DataSetIndex)), Context);
			return false;
		}
		// A constant is clamped by the UI, but an override pin can still deliver a negative value.
		if (OutValue < 0.0)
		{
			PCGLog::LogErrorOnGraph(FText::Format(NSLOCTEXT("PCGUtilsPainterVertexValues", "Negative",
				"{0} (input {1}) is {2}; it must not be negative."), Label,
				FText::AsNumber(InPainterContext.DataSetIndex), FText::AsNumber(OutValue)), Context);
			return false;
		}
		if (OutValue == 0.0 && !bZeroAllowed)
		{
			PCGLog::LogErrorOnGraph(FText::Format(NSLOCTEXT("PCGUtilsPainterVertexValues", "Zero",
				"{0} (input {1}) is 0; it must be greater than 0."), Label,
				FText::AsNumber(InPainterContext.DataSetIndex)), Context);
			return false;
		}
		return true;
	}

	TArray<float> Values;
	float ValueWithoutVertex = 0.0f;
};
