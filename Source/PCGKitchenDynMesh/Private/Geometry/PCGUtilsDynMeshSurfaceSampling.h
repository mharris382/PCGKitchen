// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"
#include "Details/PCGUtilsCurveControls.h"
#include "Spatial/SegmentTree3.h"
#include "Spatial/SparseDynamicOctree3.h"

namespace UE::Geometry { class FDynamicMesh3; }

/** Surface sampling pieces the engine's FMeshSurfacePointSampling does not have. Used by DynMesh | Sample. */
namespace PCGUtilsDynMeshSurfaceSampling
{
	/** One accepted sample of SampleVariableRadius. */
	struct FVariableRadiusSample
	{
		int32 TriangleID = INDEX_NONE;
		FVector3d Position = FVector3d::ZeroVector;
		FVector3d Barycentric = FVector3d::ZeroVector;
		/** The radius this sample was accepted with. */
		double Radius = 0.0;
	};

	struct FVariableRadiusOptions
	{
		double RadiusMin = 10.0;
		double RadiusMax = 10.0;
		/** Candidates per disc, as FMeshSurfacePointSampling::SubSampleDensity. */
		double SubSampleDensity = 10.0;
		/** 0 or less: no limit. */
		int32 MaxSamples = 0;
		int32 RandomSeed = 0;
		/** Safety limit on the number of candidates (the engine sampler's own limit). */
		int64 MaxCandidates = 50000000;
	};

	/**
	 * Poisson sampling where every position has its own radius. CornerAlphas holds, per triangle ID, the 0..1 position in
	 * the radius range at the triangle's three corners; a candidate's radius is Lerp(RadiusMin, RadiusMax, interpolated
	 * alpha). Give three equal values for one radius per triangle.
	 *
	 * Rejection rule: two samples conflict when they are closer than the SUM of their radii, that is twice their average.
	 * This is the engine sampler's convention (spacing is at least twice the radius), so RadiusMin == RadiusMax gives
	 * the single radius mode's least spacing, and any two samples are at least 2 x RadiusMin apart.
	 *
	 * Accepted samples are held in a hash grid whose cell is twice the largest radius on the mesh, the farthest two samples
	 * can conflict. Each triangle gets candidates for its own smallest radius, drawn in a seeded random order. A sample is
	 * never shrunk to fit. Deterministic for a mesh and options.
	 */
	void SampleVariableRadius(const UE::Geometry::FDynamicMesh3& Mesh, TConstArrayView<FVector3f> CornerAlphas,
		const FVariableRadiusOptions& Options, TArray<FVariableRadiusSample>& OutSamples);

	/** How FSelectionFalloff turns the position in the falloff band into a density. */
	struct FSelectionFalloffOptions
	{
		/** Width of the band inside the boundary, in the mesh's units. */
		double Distance = 0.0;
		/** Constant mode: the density everywhere in the band. Unset: Shape gives the density. */
		TOptional<double> ConstantDensity;
		/** The density from the boundary (T = 0) to Distance (T = 1). */
		FPCGUtilsCurveControlsResolved Shape;
		/** Scale Distance by the slope of the direction from the boundary to the position. */
		bool bVaryByAngle = false;
		double UpScale = 1.0;
		double DownScale = 1.0;
		/** Also fade from the mesh's own open edges, where the selection touches them. */
		bool bIncludeOpenEdges = false;
	};

	/**
	 * Density of a selection near its boundary: 1 outside the band, less inside it. Distance is Euclidean, in the mesh's
	 * units, to the nearest boundary edge. With bVaryByAngle every place where the boundary is locally nearest to the position
	 * has its own reach, set by the direction from there to the position, and the relatively closest one decides.
	 * Build once, then GetDensity is const and safe from several threads.
	 */
	class FSelectionFalloff
	{
	public:
		/** LocalToWorld is only used for the world up direction. */
		void Build(const UE::Geometry::FDynamicMesh3& Mesh, TConstArrayView<int32> SelectedTriangles,
			const FTransform& LocalToWorld, const FSelectionFalloffOptions& InOptions);

		/** False when nothing is faded: no boundary, or no band. */
		bool IsActive() const { return bActive; }

		/** The 0..1 share of samples to keep at Position (mesh space). */
		double GetDensity(const FVector3d& Position) const;

	private:
		/** Distance to the boundary over the reach of the band there; 1 or more is outside the band. */
		double GetBandPosition(const FVector3d& Position) const;

		FSelectionFalloffOptions Options;
		FTransform ToWorld = FTransform::Identity;
		TArray<UE::Geometry::FSegment3d> Segments;
		/** bVaryByAngle only: the mesh vertices of each segment, and the other ends of the segments at each vertex. */
		TArray<UE::Geometry::FIndex2i> SegmentVertices;
		TMap<int32, TArray<FVector3d, TInlineAllocator<2>>> VertexNeighbors;
		/** Same reach everywhere: only the nearest edge matters. */
		UE::Geometry::FSegmentTree3 NearestTree;
		/** Reach depends on direction: every edge within the largest reach is compared. */
		UE::Geometry::FSparseDynamicOctree3 RangeTree;
		double MaxReach = 0.0;
		bool bActive = false;
	};
}
