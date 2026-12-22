// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"

#include "PCGUtilsGeometryCollectionSurface.generated.h"

struct FPCGUtilsGeometryCollectionPieceMeshView;
class FGeometryCollection;

namespace UE::Geometry { class FDynamicMesh3; }

/** Which way ReclassifyFaces may change a face's interior flag. */
UENUM()
enum class EPCGUtilsGeometryCollectionReclassifyMode : uint8
{
	/** Exposed faces become exterior and covered faces become interior: the surface as the geometry is now. */
	Both UMETA(DisplayName="Exposed And Covered"),

	/** Only interior faces that are now exposed become exterior. No exterior face becomes interior. */
	ExposedOnly UMETA(DisplayName="Exposed Only"),

	/** Only exterior faces that are now covered by another piece become interior. No interior face becomes exterior. */
	CoveredOnly UMETA(DisplayName="Covered Only")
};

/** Which surface of a fracture piece an operation should look at. */
UENUM()
enum class EPCGUtilsGeometryCollectionSurfaceTarget : uint8
{
	/** Every element, wherever it came from. */
	All UMETA(DisplayName="All"),

	/** Only surface inherited from the original mesh. */
	Exterior UMETA(DisplayName="Exterior Only"),

	/** Only surface a fracture cut created. */
	Interior UMETA(DisplayName="Interior Only")
};

/**
 * Interior/exterior classification of a piece mesh's elements.
 *
 * The Geometry Collection records this per *face*: AppendMeshToCollection marks the original mesh's faces
 * external, PlanarCut marks the faces it creates internal, and that flag round-trips through every later cut.
 * So a triangle's class is a fact rather than an inference, and this reads it from the view's PolyGroup layer.
 *
 * Vertices and edges have no such flag, because they can sit on the seam between the two. They are classified
 * by their incident triangles, and the rule is deliberately **exterior-biased**:
 *
 *     exterior if ANY incident triangle is exterior;  interior only if ALL of them are interior.
 *
 * A vertex on the rim of a cut therefore counts as exterior. That is the useful answer for the question these
 * classifications exist to serve - "does this element belong to a surface someone can see" - and it means
 * Exterior and Interior are complementary rather than overlapping.
 */
namespace PCGUtilsGeometryCollectionSurface
{
	/** False when the mesh carries no interior/exterior layer, in which case everything reads as exterior. */
	PCGKITCHENGEOMETRYCOLLECTION_API bool HasClassification(const UE::Geometry::FDynamicMesh3& InMesh);

	/** A fracture-generated face. False for an original surface, and for a triangle that does not exist. */
	PCGKITCHENGEOMETRYCOLLECTION_API bool IsInteriorTriangle(const UE::Geometry::FDynamicMesh3& InMesh, int32 InTriangleID);

	/** Interior only when every incident triangle is interior. */
	PCGKITCHENGEOMETRYCOLLECTION_API bool IsInteriorVertex(const UE::Geometry::FDynamicMesh3& InMesh, int32 InVertexID);

	/** Interior only when every incident triangle is interior. */
	PCGKITCHENGEOMETRYCOLLECTION_API bool IsInteriorEdge(const UE::Geometry::FDynamicMesh3& InMesh, int32 InEdgeID);

	/** Whether the collection considers this face visible. True when the mesh carries no visibility layer. */
	PCGKITCHENGEOMETRYCOLLECTION_API bool IsVisibleTriangle(const UE::Geometry::FDynamicMesh3& InMesh, int32 InTriangleID);

	/** Whether an element is eligible under a surface target, for the matching element domain. */
	PCGKITCHENGEOMETRYCOLLECTION_API bool TriangleMatchesTarget(
		const UE::Geometry::FDynamicMesh3& InMesh, int32 InTriangleID,
		EPCGUtilsGeometryCollectionSurfaceTarget InTarget);
	PCGKITCHENGEOMETRYCOLLECTION_API bool VertexMatchesTarget(
		const UE::Geometry::FDynamicMesh3& InMesh, int32 InVertexID,
		EPCGUtilsGeometryCollectionSurfaceTarget InTarget);
	PCGKITCHENGEOMETRYCOLLECTION_API bool EdgeMatchesTarget(
		const UE::Geometry::FDynamicMesh3& InMesh, int32 InEdgeID,
		EPCGUtilsGeometryCollectionSurfaceTarget InTarget);

	/** Per-piece surface totals, the same split GC Bones To Points reports, measured on a piece mesh. */
	struct FSurfaceCounts
	{
		int32 ExteriorTriangles = 0;
		int32 InteriorTriangles = 0;
		double ExteriorArea = 0.0;
		double InteriorArea = 0.0;

		bool IsExterior() const { return ExteriorTriangles > 0; }
		int32 TotalTriangles() const { return ExteriorTriangles + InteriorTriangles; }
		double TotalArea() const { return ExteriorArea + InteriorArea; }

		/** Fraction of the surface that was originally outside, in [0,1]. Scale-invariant. */
		double ExposureRatio() const
		{
			const double Total = TotalArea();
			return Total > UE_DOUBLE_SMALL_NUMBER ? ExteriorArea / Total : 0.0;
		}
	};

	/** Areas are in the mesh's own space, so a piece mesh reports them in bone-local space. */
	PCGKITCHENGEOMETRYCOLLECTION_API FSurfaceCounts MeasureSurface(const UE::Geometry::FDynamicMesh3& InMesh);

	// --- Re-evaluating the classification from the geometry ------------------------------------------------------
	//
	// Everything above READS the collection's per-face Internal flag. The flag is history: it says which faces a cut
	// made, not which faces can be seen now. After pruning, separating or moving pieces, a cut face whose neighbour is
	// gone is still flagged interior although nothing covers it. The functions below derive the flag from the current
	// geometry instead.
	//
	// THE EXPOSURE TEST. A face is COVERED when another piece has a face lying against it, facing the other way: the
	// two sides of one cut. Each face is sampled at seven points inside it (the centroid, three points towards the
	// corners, three towards the edge midpoints). A sample is covered when some visible face of ANOTHER piece
	//   - faces the opposite way, within Normal Tolerance (the angle between the two normals is at least
	//     180 - Normal Tolerance degrees), and
	//   - lies within Distance Tolerance of the sample (point-to-triangle distance, collection space).
	// A face is covered when at least Coverage Threshold of its samples are; otherwise it is EXPOSED. Sampling rather
	// than matching triangles one to one is what makes it work where the two sides are triangulated differently, or
	// where one big face is covered by the faces of several smaller pieces (a later fracture level).
	//
	// Only visible faces of pieces take part, as candidates and as coverers; a piece never covers itself. Positions
	// are in collection space through the bones' global transforms, so moved pieces are honoured: pieces exploded
	// apart cover nothing, and every face becomes exterior.
	//
	// Occluders go into a uniform grid hash (cell size from the mean face size, bounded so the grid stays small), built
	// once on the calling thread. Faces are then tested in parallel with ParallelFor, each writing only its own
	// result, so the outcome does not depend on thread scheduling.

	/** Tolerances of the exposure test. Distances are in collection space (centimetres for an ordinary collection). */
	struct FExposureSettings
	{
		/** Furthest a sample may be from a covering face. 0 accepts only exact contact. */
		double DistanceTolerance = 0.1;

		/** Largest angle, in degrees, by which two faces may miss facing exactly opposite ways. */
		double NormalToleranceDegrees = 10.0;

		/** Fraction of a face's samples that must be covered for the face to count as covered, in (0, 1]. */
		double CoverageThreshold = 0.5;
	};

	/** The result of the exposure test for one face. */
	enum class EFaceExposure : uint8
	{
		/** Not tested: hidden, degenerate, not on a piece, or not on a requested bone. */
		NotEvaluated,
		/** No other piece lies against it. */
		Exposed,
		/** Another piece lies against it, facing the other way. */
		Covered
	};

	/**
	 * Runs the exposure test.
	 *
	 * @param InBones   The pieces whose faces are tested. Empty tests every piece. Other bones in the list are ignored.
	 *                  Every piece of the collection can cover, whether listed or not.
	 * @param OutFaces  One entry per face of the collection (Faces group).
	 */
	PCGKITCHENGEOMETRYCOLLECTION_API void ComputeFaceExposure(
		const FGeometryCollection& InCollection,
		const FExposureSettings& InSettings,
		TConstArrayView<int32> InBones,
		TArray<EFaceExposure>& OutFaces);

	/** One piece covering a face: the bone, and how many of the face's seven samples it covers. */
	struct FFaceCoverer
	{
		int32 Bone = INDEX_NONE;
		uint8 Samples = 0;
	};

	/**
	 * The exposure test, plus WHO covers each face. Exposure is exactly what ComputeFaceExposure returns for the same
	 * arguments. A covered sample is credited to the nearest covering face (smallest point-to-triangle distance; on a
	 * tie the lower bone, then the lower face), so two pieces meeting at a face's edge split its samples between them
	 * by where each sample lies.
	 */
	struct FFaceCoverage
	{
		/** One entry per face of the collection, as ComputeFaceExposure. */
		TArray<EFaceExposure> Exposure;
		/** One entry per face: how many of its samples are covered by anyone (0 for faces not tested). */
		TArray<uint8> CoveredSamples;
		/** NumFaces + 1 entries: face F's coverers are Coverers[CovererStart[F] .. CovererStart[F + 1]). */
		TArray<int32> CovererStart;
		/** Every face's coverers, each face's sorted by bone. */
		TArray<FFaceCoverer> Coverers;

		TConstArrayView<FFaceCoverer> GetCoverers(int32 Face) const
		{
			return CovererStart.IsValidIndex(Face + 1)
				? TConstArrayView<FFaceCoverer>(Coverers.GetData() + CovererStart[Face], CovererStart[Face + 1] - CovererStart[Face])
				: TConstArrayView<FFaceCoverer>();
		}
	};

	/**
	 * ComputeFaceExposure, recording the coverers too. Same arguments; the result does not depend on the thread count
	 * (bInSingleThreaded runs the faces one after another, for tests that check exactly that).
	 */
	PCGKITCHENGEOMETRYCOLLECTION_API void ComputeFaceCoverage(
		const FGeometryCollection& InCollection,
		const FExposureSettings& InSettings,
		TConstArrayView<int32> InBones,
		FFaceCoverage& OutCoverage,
		bool bInSingleThreaded = false);

	/** What ReclassifyFaces changed. */
	struct FReclassifyResult
	{
		int32 NumEvaluated = 0;
		int32 NumExposed = 0;
		int32 NumCovered = 0;
		/** Interior faces that became exterior. */
		int32 NumBecameExterior = 0;
		/** Exterior faces that became interior. */
		int32 NumBecameInterior = 0;

		bool AnyChanged() const { return NumBecameExterior > 0 || NumBecameInterior > 0; }
	};

	/**
	 * Rewrites the Internal flag of the tested faces from the exposure test: exposed means exterior, covered means
	 * interior, limited by InMode. Faces that were not tested keep their flag. Materials are left alone (GC | Set
	 * Materials gives the faces of each class a material afterwards).
	 *
	 * InOutCollection must be a private mutable copy; publish it with bGeometryChanged when AnyChanged().
	 */
	PCGKITCHENGEOMETRYCOLLECTION_API FReclassifyResult ReclassifyFaces(
		FGeometryCollection& InOutCollection,
		const FExposureSettings& InSettings,
		EPCGUtilsGeometryCollectionReclassifyMode InMode,
		TConstArrayView<int32> InBones);
}
