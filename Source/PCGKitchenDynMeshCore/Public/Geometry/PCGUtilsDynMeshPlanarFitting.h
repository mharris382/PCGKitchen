// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"
#include "Details/PCGUtilsPlanarFitting.h"

namespace UE::Geometry { class FDynamicMesh3; }

/**
 * Planar fitting (Details/PCGUtilsPlanarFitting.h) measured on a mesh: the span is the projection of its vertices, which
 * on a slanted axis is tighter than its box's corners - the same measure Painter | Linear Gradient uses, so a gradient and
 * a cut given the same numbers meet. Plain values and an FDynamicMesh3 only; safe on a worker thread.
 */
namespace PCGUtilsDynMeshPlanarFitting
{
	/** The mesh's vertices along Normal, and the centre of their box (the line the planes are placed on). */
	PCGKITCHENDYNMESHCORE_API PCGUtilsPlanarFitting::FSpan MeasureMesh(
		const UE::Geometry::FDynamicMesh3& Mesh, const FVector& Normal, FVector& OutCentre);

	/**
	 * The plane Placement puts on Mesh, in the mesh's coordinates: local Z along Axis. False, with OutError naming the
	 * failed invariant (zero Axis, or no vertices to measure), when it cannot be placed.
	 */
	PCGKITCHENDYNMESHCORE_API bool ResolvePlane(const UE::Geometry::FDynamicMesh3& Mesh, const FPCGUtilsPlanarPlacementDetails& Placement,
		FTransform& OutPlane, FText& OutError);

	/**
	 * Count planes of Range on Mesh, Start to End with both included (Start alone for one). False, with OutError, for a zero
	 * Axis, a mesh with no vertices, or (with more than one plane) a range whose Start and End are the same.
	 */
	PCGKITCHENDYNMESHCORE_API bool ResolvePlanes(const UE::Geometry::FDynamicMesh3& Mesh, const FPCGUtilsPlanarRangeDetails& Range,
		int32 Count, TArray<FTransform>& OutPlanes, FText& OutError);
}
