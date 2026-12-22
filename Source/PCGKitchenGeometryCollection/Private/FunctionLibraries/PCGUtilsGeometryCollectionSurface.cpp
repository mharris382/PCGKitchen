// Copyright Max Harris

#include "FunctionLibraries/PCGUtilsGeometryCollectionSurface.h"

#include "Data/PCGUtilsGeometryCollectionPieceMesh.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "Distance/DistPoint3Triangle3.h"
#include "FunctionLibraries/PCGUtilsGeometryCollectionHelpers.h"
#include "FunctionLibraries/PCGUtilsGeometryCollectionHierarchy.h"
#include "GeometryCollection/GeometryCollection.h"
#include "Algo/Sort.h"
#include "Async/ParallelFor.h"

namespace PCGUtilsGeometryCollectionSurface
{
	namespace
	{
		using namespace UE::Geometry;

		/** The named layer, or null when this mesh does not carry one. */
		const FDynamicMeshPolygroupAttribute* FindLayer(const FDynamicMesh3& InMesh, FName InLayerName)
		{
			if (!InMesh.HasAttributes())
			{
				return nullptr;
			}

			const FDynamicMeshAttributeSet* Attributes = InMesh.Attributes();
			for (int32 Index = 0; Index < Attributes->NumPolygroupLayers(); ++Index)
			{
				const FDynamicMeshPolygroupAttribute* Layer = Attributes->GetPolygroupLayer(Index);
				if (Layer && Layer->GetName() == InLayerName)
				{
					return Layer;
				}
			}
			return nullptr;
		}

		const FDynamicMeshPolygroupAttribute* FindInternalLayer(const FDynamicMesh3& InMesh)
		{
			return FindLayer(InMesh, PCGUtilsGeometryCollectionPieceMesh::InternalFacePolygroupLayerName());
		}

		/**
		 * True when every incident triangle is interior, which is what makes the classification
		 * exterior-biased: one original-surface triangle is enough to call the element exterior.
		 *
		 * An element with no incident triangles is not interior - there is no cut surface it belongs to.
		 */
		template<typename EnumerateTrianglesType>
		bool AllIncidentTrianglesInterior(
			const FDynamicMesh3& InMesh,
			const FDynamicMeshPolygroupAttribute* InInternalLayer,
			EnumerateTrianglesType&& EnumerateTriangles)
		{
			if (!InInternalLayer)
			{
				return false;
			}

			bool bAnyTriangle = false;
			bool bAllInterior = true;
			EnumerateTriangles([&](int32 TriangleID)
			{
				bAnyTriangle = true;
				bAllInterior &= (InInternalLayer->GetValue(TriangleID) == 2);
			});
			return bAnyTriangle && bAllInterior;
		}
	}

	bool HasClassification(const UE::Geometry::FDynamicMesh3& InMesh)
	{
		return FindInternalLayer(InMesh) != nullptr;
	}

	bool IsInteriorTriangle(const UE::Geometry::FDynamicMesh3& InMesh, int32 InTriangleID)
	{
		const FDynamicMeshPolygroupAttribute* Layer = FindInternalLayer(InMesh);
		// The engine's encoding: 1 is an original surface, 2 is a fracture cut.
		return Layer && InMesh.IsTriangle(InTriangleID) && Layer->GetValue(InTriangleID) == 2;
	}

	bool IsInteriorVertex(const UE::Geometry::FDynamicMesh3& InMesh, int32 InVertexID)
	{
		if (!InMesh.IsVertex(InVertexID))
		{
			return false;
		}

		const FDynamicMeshPolygroupAttribute* Layer = FindInternalLayer(InMesh);
		return AllIncidentTrianglesInterior(InMesh, Layer, [&](auto&& Visit)
		{
			for (const int32 TriangleID : InMesh.VtxTrianglesItr(InVertexID))
			{
				Visit(TriangleID);
			}
		});
	}

	bool IsInteriorEdge(const UE::Geometry::FDynamicMesh3& InMesh, int32 InEdgeID)
	{
		if (!InMesh.IsEdge(InEdgeID))
		{
			return false;
		}

		const FDynamicMeshPolygroupAttribute* Layer = FindInternalLayer(InMesh);
		const FIndex2i EdgeTriangles = InMesh.GetEdgeT(InEdgeID);
		return AllIncidentTrianglesInterior(InMesh, Layer, [&](auto&& Visit)
		{
			if (EdgeTriangles.A != FDynamicMesh3::InvalidID) { Visit(EdgeTriangles.A); }
			if (EdgeTriangles.B != FDynamicMesh3::InvalidID) { Visit(EdgeTriangles.B); }
		});
	}

	bool IsVisibleTriangle(const UE::Geometry::FDynamicMesh3& InMesh, int32 InTriangleID)
	{
		const FDynamicMeshPolygroupAttribute* Layer =
			FindLayer(InMesh, PCGUtilsGeometryCollectionPieceMesh::VisibleFacePolygroupLayerName());
		if (!Layer || !InMesh.IsTriangle(InTriangleID))
		{
			// No layer means nothing ever marked this mesh's faces hidden, so they are all visible.
			return InMesh.IsTriangle(InTriangleID);
		}
		return Layer->GetValue(InTriangleID) == 2;
	}

	bool TriangleMatchesTarget(
		const UE::Geometry::FDynamicMesh3& InMesh, int32 InTriangleID,
		EPCGUtilsGeometryCollectionSurfaceTarget InTarget)
	{
		switch (InTarget)
		{
		case EPCGUtilsGeometryCollectionSurfaceTarget::Interior:
			return IsInteriorTriangle(InMesh, InTriangleID);
		case EPCGUtilsGeometryCollectionSurfaceTarget::Exterior:
			return InMesh.IsTriangle(InTriangleID) && !IsInteriorTriangle(InMesh, InTriangleID);
		default:
			return InMesh.IsTriangle(InTriangleID);
		}
	}

	bool VertexMatchesTarget(
		const UE::Geometry::FDynamicMesh3& InMesh, int32 InVertexID,
		EPCGUtilsGeometryCollectionSurfaceTarget InTarget)
	{
		switch (InTarget)
		{
		case EPCGUtilsGeometryCollectionSurfaceTarget::Interior:
			return IsInteriorVertex(InMesh, InVertexID);
		case EPCGUtilsGeometryCollectionSurfaceTarget::Exterior:
			return InMesh.IsVertex(InVertexID) && !IsInteriorVertex(InMesh, InVertexID);
		default:
			return InMesh.IsVertex(InVertexID);
		}
	}

	bool EdgeMatchesTarget(
		const UE::Geometry::FDynamicMesh3& InMesh, int32 InEdgeID,
		EPCGUtilsGeometryCollectionSurfaceTarget InTarget)
	{
		switch (InTarget)
		{
		case EPCGUtilsGeometryCollectionSurfaceTarget::Interior:
			return IsInteriorEdge(InMesh, InEdgeID);
		case EPCGUtilsGeometryCollectionSurfaceTarget::Exterior:
			return InMesh.IsEdge(InEdgeID) && !IsInteriorEdge(InMesh, InEdgeID);
		default:
			return InMesh.IsEdge(InEdgeID);
		}
	}

	FSurfaceCounts MeasureSurface(const UE::Geometry::FDynamicMesh3& InMesh)
	{
		FSurfaceCounts Counts;
		const FDynamicMeshPolygroupAttribute* Layer = FindInternalLayer(InMesh);

		for (const int32 TriangleID : InMesh.TriangleIndicesItr())
		{
			const bool bInterior = Layer && Layer->GetValue(TriangleID) == 2;
			(bInterior ? Counts.InteriorTriangles : Counts.ExteriorTriangles) += 1;

			FVector3d A, B, C;
			InMesh.GetTriVertices(TriangleID, A, B, C);
			const double Area = 0.5 * FVector3d::CrossProduct(B - A, C - A).Size();

			(bInterior ? Counts.InteriorArea : Counts.ExteriorArea) += Area;
		}

		return Counts;
	}

	namespace ExposureLocal
	{
		/** One visible piece face in collection space. */
		struct FExposureFace
		{
			FVector3d A, B, C;
			FVector3d Normal;
			int32 Bone = INDEX_NONE;
			int32 Face = INDEX_NONE;
		};

		/** Barycentric weights of the seven samples: centroid, towards each corner, towards each edge midpoint. */
		const FVector3d SampleWeights[7] = {
			FVector3d(1.0 / 3.0, 1.0 / 3.0, 1.0 / 3.0),
			FVector3d(2.0 / 3.0, 1.0 / 6.0, 1.0 / 6.0),
			FVector3d(1.0 / 6.0, 2.0 / 3.0, 1.0 / 6.0),
			FVector3d(1.0 / 6.0, 1.0 / 6.0, 2.0 / 3.0),
			FVector3d(5.0 / 12.0, 5.0 / 12.0, 1.0 / 6.0),
			FVector3d(1.0 / 6.0, 5.0 / 12.0, 5.0 / 12.0),
			FVector3d(5.0 / 12.0, 1.0 / 6.0, 5.0 / 12.0)};

		FIntVector CellOf(const FVector3d& P, double InvCellSize)
		{
			return FIntVector(
				FMath::FloorToInt32(P.X * InvCellSize),
				FMath::FloorToInt32(P.Y * InvCellSize),
				FMath::FloorToInt32(P.Z * InvCellSize));
		}
	}

	namespace ExposureLocal
	{
		/** Up to seven (bone, samples) pairs for one face, written by that face's own iteration only. */
		struct FCovererScratch
		{
			int32 Bones[7];
			uint8 Counts[7];
			uint8 Num = 0;
		};

		/**
		 * The one implementation of the exposure test. bTrackCoverers false is ComputeFaceExposure exactly (a sample stops at
		 * the first covering face); true also finds each sample's nearest covering face and records its bone. Which samples
		 * are covered does not depend on bTrackCoverers, so the exposure results are the same either way.
		 */
		template <bool bTrackCoverers>
		void RunExposureKernel(
			const FGeometryCollection& InCollection,
			const FExposureSettings& InSettings,
			TConstArrayView<int32> InBones,
			TArray<EFaceExposure>& OutFaces,
			TArray<uint8>* OutCovered,
			TArray<FCovererScratch>* OutScratch,
			bool bSingleThreaded = false)
		{
			const int32 NumFaces = InCollection.NumElements(FGeometryCollection::FacesGroup);
			OutFaces.Init(EFaceExposure::NotEvaluated, NumFaces);
			if constexpr (bTrackCoverers)
			{
				OutCovered->Init(0, NumFaces);
				OutScratch->SetNum(NumFaces);
			}

			const int32 NumBones = InCollection.NumElements(FGeometryCollection::TransformGroup);
			TBitArray<> Requested(InBones.IsEmpty(), NumBones);
			for (const int32 Bone : InBones)
			{
				if (Bone >= 0 && Bone < NumBones)
				{
					Requested[Bone] = true;
				}
			}

			TArray<FTransform> Globals;
			PCGUtilsGeometryCollectionHelpers::ComputeGlobalTransforms(InCollection, Globals);

			// --- Every visible, non-degenerate face of every piece, in collection space ----------------------------
			TArray<FExposureFace> Faces;
			TArray<int32> Candidates;
			double SizeSum = 0.0;
			FBox Bounds(ForceInit);
			for (int32 Bone = 0; Bone < NumBones; ++Bone)
			{
				if (!PCGUtilsGeometryCollectionHierarchy::IsPiece(InCollection, Bone))
				{
					continue;
				}
				const int32 Geometry = InCollection.TransformToGeometryIndex[Bone];
				if (!InCollection.FaceStart.IsValidIndex(Geometry))
				{
					continue;
				}
				const FTransform& ToCollection = Globals.IsValidIndex(Bone) ? Globals[Bone] : FTransform::Identity;
				const int32 FaceStart = InCollection.FaceStart[Geometry];
				const int32 FaceEnd = FaceStart + InCollection.FaceCount[Geometry];
				for (int32 Face = FaceStart; Face < FaceEnd; ++Face)
				{
					if (!InCollection.Visible[Face])
					{
						continue;
					}
					const FIntVector& Corners = InCollection.Indices[Face];
					FExposureFace Entry;
					Entry.A = ToCollection.TransformPosition(FVector3d(InCollection.Vertex[Corners.X]));
					Entry.B = ToCollection.TransformPosition(FVector3d(InCollection.Vertex[Corners.Y]));
					Entry.C = ToCollection.TransformPosition(FVector3d(InCollection.Vertex[Corners.Z]));
					const FVector3d Cross = FVector3d::CrossProduct(Entry.B - Entry.A, Entry.C - Entry.A);
					const double CrossLength = Cross.Length();
					if (CrossLength <= UE_DOUBLE_SMALL_NUMBER)
					{
						continue; // Degenerate: has no facing, so it neither covers nor is tested.
					}
					Entry.Normal = Cross / CrossLength;
					Entry.Bone = Bone;
					Entry.Face = Face;

					FBox FaceBox(ForceInit);
					FaceBox += Entry.A;
					FaceBox += Entry.B;
					FaceBox += Entry.C;
					SizeSum += FaceBox.GetSize().GetMax();
					Bounds += FaceBox;

					if (Requested[Bone])
					{
						Candidates.Add(Faces.Num());
					}
					Faces.Add(Entry);
				}
			}
			if (Faces.IsEmpty() || Candidates.IsEmpty())
			{
				return;
			}

			// --- Uniform grid of occluders ---------------------------------------------------------------------------
			const double Tolerance = FMath::Max(0.0, InSettings.DistanceTolerance);
			const double MeanSize = SizeSum / Faces.Num();
			// The bounds term keeps a collection of a few huge faces from making millions of cells per face.
			const double CellSize = FMath::Max3(MeanSize, Bounds.GetSize().GetMax() / 128.0, FMath::Max(4.0 * Tolerance, 1.0e-3));
			const double InvCellSize = 1.0 / CellSize;

			TMap<FIntVector, TArray<int32>> Cells;
			for (int32 Index = 0; Index < Faces.Num(); ++Index)
			{
				const FExposureFace& Entry = Faces[Index];
				FBox FaceBox(ForceInit);
				FaceBox += Entry.A;
				FaceBox += Entry.B;
				FaceBox += Entry.C;
				FaceBox = FaceBox.ExpandBy(Tolerance);
				const FIntVector Min = CellOf(FaceBox.Min, InvCellSize);
				const FIntVector Max = CellOf(FaceBox.Max, InvCellSize);
				for (int32 X = Min.X; X <= Max.X; ++X)
				{
					for (int32 Y = Min.Y; Y <= Max.Y; ++Y)
					{
						for (int32 Z = Min.Z; Z <= Max.Z; ++Z)
						{
							Cells.FindOrAdd(FIntVector(X, Y, Z)).Add(Index);
						}
					}
				}
			}

			// --- Test each candidate face; each iteration writes only its own result ----------------------------------
			const double CosTolerance = FMath::Cos(FMath::DegreesToRadians(FMath::Clamp(InSettings.NormalToleranceDegrees, 0.0, 90.0)));
			const double ToleranceSquared = Tolerance * Tolerance;
			const double Threshold = FMath::Clamp(InSettings.CoverageThreshold, 0.0, 1.0);
			constexpr int32 NumSamples = UE_ARRAY_COUNT(SampleWeights);

			ParallelFor(Candidates.Num(), [&](int32 CandidateIndex)
			{
				const FExposureFace& Self = Faces[Candidates[CandidateIndex]];
				int32 NumCovered = 0;
				for (int32 Sample = 0; Sample < NumSamples; ++Sample)
				{
					const FVector3d& W = SampleWeights[Sample];
					const FVector3d Point = Self.A * W.X + Self.B * W.Y + Self.C * W.Z;
					const TArray<int32>* Cell = Cells.Find(CellOf(Point, InvCellSize));
					if (!Cell)
					{
						continue;
					}
					int32 Nearest = INDEX_NONE;
					double NearestSquared = 0.0;
					for (const int32 OtherIndex : *Cell)
					{
						const FExposureFace& Other = Faces[OtherIndex];
						if (Other.Bone == Self.Bone || FVector3d::DotProduct(Self.Normal, Other.Normal) > -CosTolerance)
						{
							continue;
						}
						UE::Geometry::FDistPoint3Triangle3d Distance(Point, UE::Geometry::FTriangle3d(Other.A, Other.B, Other.C));
						const double Squared = Distance.GetSquared();
						if (Squared <= ToleranceSquared)
						{
							if constexpr (!bTrackCoverers)
							{
								Nearest = OtherIndex;
								break;
							}
							else
							{
								const FExposureFace* Best = Nearest != INDEX_NONE ? &Faces[Nearest] : nullptr;
								if (!Best || Squared < NearestSquared
									|| (Squared == NearestSquared && (Other.Bone < Best->Bone || (Other.Bone == Best->Bone && Other.Face < Best->Face))))
								{
									Nearest = OtherIndex;
									NearestSquared = Squared;
								}
							}
						}
					}
					if (Nearest == INDEX_NONE)
					{
						continue;
					}
					++NumCovered;
					if constexpr (bTrackCoverers)
					{
						FCovererScratch& Scratch = (*OutScratch)[Self.Face];
						const int32 CovererBone = Faces[Nearest].Bone;
						int32 Slot = 0;
						while (Slot < Scratch.Num && Scratch.Bones[Slot] != CovererBone) { ++Slot; }
						if (Slot == Scratch.Num)
						{
							Scratch.Bones[Slot] = CovererBone;
							Scratch.Counts[Slot] = 0;
							++Scratch.Num;
						}
						++Scratch.Counts[Slot];
					}
				}
				const double Fraction = static_cast<double>(NumCovered) / NumSamples;
				OutFaces[Self.Face] = (NumCovered > 0 && Fraction >= Threshold) ? EFaceExposure::Covered : EFaceExposure::Exposed;
				if constexpr (bTrackCoverers)
				{
					(*OutCovered)[Self.Face] = static_cast<uint8>(NumCovered);
				}
			}, bSingleThreaded ? EParallelForFlags::ForceSingleThread : EParallelForFlags::None);
		}
	}

	void ComputeFaceExposure(
		const FGeometryCollection& InCollection,
		const FExposureSettings& InSettings,
		TConstArrayView<int32> InBones,
		TArray<EFaceExposure>& OutFaces)
	{
		ExposureLocal::RunExposureKernel<false>(InCollection, InSettings, InBones, OutFaces, nullptr, nullptr);
	}

	void ComputeFaceCoverage(
		const FGeometryCollection& InCollection,
		const FExposureSettings& InSettings,
		TConstArrayView<int32> InBones,
		FFaceCoverage& OutCoverage,
		bool bInSingleThreaded)
	{
		TArray<ExposureLocal::FCovererScratch> Scratch;
		ExposureLocal::RunExposureKernel<true>(InCollection, InSettings, InBones, OutCoverage.Exposure, &OutCoverage.CoveredSamples, &Scratch,
			bInSingleThreaded);

		// Compacted serially, in face order, each face's coverers sorted by bone.
		const int32 NumFaces = OutCoverage.Exposure.Num();
		OutCoverage.CovererStart.SetNumUninitialized(NumFaces + 1);
		OutCoverage.Coverers.Reset();
		for (int32 Face = 0; Face < NumFaces; ++Face)
		{
			OutCoverage.CovererStart[Face] = OutCoverage.Coverers.Num();
			const ExposureLocal::FCovererScratch& Entry = Scratch[Face];
			const int32 First = OutCoverage.Coverers.Num();
			for (int32 Slot = 0; Slot < Entry.Num; ++Slot)
			{
				OutCoverage.Coverers.Add({Entry.Bones[Slot], Entry.Counts[Slot]});
			}
			Algo::Sort(MakeArrayView(OutCoverage.Coverers.GetData() + First, Entry.Num),
				[](const FFaceCoverer& A, const FFaceCoverer& B) { return A.Bone < B.Bone; });
		}
		OutCoverage.CovererStart[NumFaces] = OutCoverage.Coverers.Num();
	}

	FReclassifyResult ReclassifyFaces(
		FGeometryCollection& InOutCollection,
		const FExposureSettings& InSettings,
		EPCGUtilsGeometryCollectionReclassifyMode InMode,
		TConstArrayView<int32> InBones)
	{
		TArray<EFaceExposure> Exposure;
		ComputeFaceExposure(InOutCollection, InSettings, InBones, Exposure);

		FReclassifyResult Result;
		for (int32 Face = 0; Face < Exposure.Num(); ++Face)
		{
			if (Exposure[Face] == EFaceExposure::NotEvaluated)
			{
				continue;
			}
			++Result.NumEvaluated;
			const bool bCovered = Exposure[Face] == EFaceExposure::Covered;
			(bCovered ? Result.NumCovered : Result.NumExposed) += 1;

			const bool bInterior = InOutCollection.Internal[Face];
			if (bInterior && !bCovered && InMode != EPCGUtilsGeometryCollectionReclassifyMode::CoveredOnly)
			{
				InOutCollection.Internal[Face] = false;
				++Result.NumBecameExterior;
			}
			else if (!bInterior && bCovered && InMode != EPCGUtilsGeometryCollectionReclassifyMode::ExposedOnly)
			{
				InOutCollection.Internal[Face] = true;
				++Result.NumBecameInterior;
			}
		}
		return Result;
	}
}
