// Copyright Max Harris
#pragma once

#include "CoreMinimal.h"

namespace UE::Geometry { class FDynamicMesh3; }

/**
 * Shortens a displacement of mesh vertices so the mesh does not cross itself (2026-12-21; written for DynMesh | Offset
 * Surface, usable by any node that moves vertices along precomputed offsets).
 *
 * Vertices are moved in groups (vertices sharing a root, as Offset Surface's coincident groups); every group gets one
 * fraction t of its offset, from 0 to 1. Three kinds of constraint decide t, each with a minimum distance m:
 *  - an edge between two groups keeps at least min(m, its length) along its original direction,
 *  - a triangle does not turn over, and keeps each altitude at least min(m, its original altitude),
 *  - a vertex, followed along its offset into the mesh, stays at least min(m, h) short of the first face it would reach
 *    at distance h, counting that face's own movement towards it.
 * A violated constraint shortens every group in it by one common factor; the shortenings are applied together
 * (Jacobi), at most 16 rounds, then checked: any constraint still violated stops its groups entirely (t = 0), and that is
 * repeated until none is. The original shape satisfies every constraint, so this always ends.
 *
 * Weld uses m = 0, so surfaces may meet, then snaps together groups joined by an edge or a thickness pair that ended
 * within WeldTolerance (each to the mean of their positions, in ascending group order; topology is unchanged). Each
 * connected island that moved and is now thinner than MinIslandSize is then kept at that size, deleted, or (when it was
 * already thinner before) left as it was. Width is the smallest extent over 16 directions (the 3 principal axes, the 3
 * coordinate axes, 6 face diagonals and 4 body diagonals). Deterministic, and single-threaded.
 */
namespace PCGUtilsDisplacementLimiter
{
	enum class EMode : uint8
	{
		/** Keep every surface at least MinEdgeDistance apart. */
		Clamp,
		/** Let surfaces meet, and join what met. */
		Weld,
	};

	enum class EThinIslands : uint8
	{
		/** Shorten the island's displacement until it is MinIslandSize wide. */
		KeepAtMinimumSize,
		/** Remove the island's triangles. */
		Delete,
	};

	struct FSettings
	{
		EMode Mode = EMode::Clamp;
		/** Clamp: the distance m. 0 or more. */
		double MinEdgeDistance = 0.1;
		/** Weld: groups ending this close are joined. */
		double WeldTolerance = 0.01;
		/** Weld: what to do with an island thinner than MinIslandSize. */
		EThinIslands ThinIslands = EThinIslands::KeepAtMinimumSize;
		/** Weld: the narrowest an island that moved may become. 0 or more. */
		double MinIslandSize = 0.5;
	};

	struct FResult
	{
		/** By vertex ID: where every vertex ends up (its own position when it does not move). */
		TArray<FVector3d> Positions;
		/** Groups with a non-zero offset, and those that got less than all of it. */
		int32 NumMoving = 0;
		int32 NumShortened = 0;
		/** The smallest fraction any moving group got (1 when none was shortened). */
		double LeastFraction = 1.0;
		/** Weld: groups snapped onto another. */
		int32 NumWelded = 0;
		/** Weld: islands kept at MinIslandSize, already thinner and left unchanged, and deleted. */
		int32 NumIslandsKept = 0;
		int32 NumIslandsThin = 0;
		int32 NumIslandsDeleted = 0;
		/** Weld, Delete: the triangles of the deleted islands, ascending. Their vertices keep their positions. */
		TArray<int32> DeletedTriangles;
	};

	/**
	 * Limits Offsets (by vertex ID) on Mesh. Roots (by vertex ID) names each vertex's group; a vertex that is its own root
	 * is a group of one. Vertices of a group should share their offset. Settings must be valid (finite, 0 or more).
	 */
	PCGKITCHENDYNMESHCORE_API void Limit(const UE::Geometry::FDynamicMesh3& Mesh, TConstArrayView<int32> Roots,
		TConstArrayView<FVector3d> Offsets, const FSettings& Settings, FResult& Out);

	/** The width Limit measures an island with: the smallest extent of Points over its 16 directions. 0 when empty. */
	PCGKITCHENDYNMESHCORE_API double MeasureWidth(TConstArrayView<FVector3d> Points);
}
