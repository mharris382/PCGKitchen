// Copyright Max Harris

#include "Geometry/PCGUtilsDynMeshSurfaceSampling.h"

#include "DynamicMesh/DynamicMesh3.h"
#include "Math/RandomStream.h"
#include "Spatial/PointHashGrid3.h"
#include "VectorUtil.h"

namespace PCGUtilsDynMeshSurfaceSampling
{
	using namespace UE::Geometry;

	void SampleVariableRadius(const FDynamicMesh3& Mesh, TConstArrayView<FVector3f> CornerAlphas,
		const FVariableRadiusOptions& Options, TArray<FVariableRadiusSample>& OutSamples)
	{
		check(CornerAlphas.Num() >= Mesh.MaxTriangleID());
		check(Options.RadiusMin > 0.0 && Options.RadiusMax >= Options.RadiusMin);

		// Candidates per triangle, for the smallest radius in it (radius is linear over a triangle, so a corner has it).
		TArray<double> Wanted;
		Wanted.Init(0.0, Mesh.MaxTriangleID());
		double TotalWanted = 0.0;
		double LargestRadius = Options.RadiusMin;
		for (const int32 TriangleID : Mesh.TriangleIndicesItr())
		{
			const FVector3f& Alphas = CornerAlphas[TriangleID];
			const double Smallest = FMath::Lerp(Options.RadiusMin, Options.RadiusMax, static_cast<double>(Alphas.GetMin()));
			LargestRadius = FMath::Max(LargestRadius,
				FMath::Lerp(Options.RadiusMin, Options.RadiusMax, static_cast<double>(Alphas.GetMax())));
			// As the engine sampler: density x discs that fit, x 2.
			Wanted[TriangleID] = 2.0 * Options.SubSampleDensity * Mesh.GetTriArea(TriangleID) / (UE_DOUBLE_PI * Smallest * Smallest);
			TotalWanted += Wanted[TriangleID];
		}
		const double Keep = TotalWanted > static_cast<double>(Options.MaxCandidates)
			? static_cast<double>(Options.MaxCandidates) / TotalWanted : 1.0;

		struct FCandidate
		{
			int32 TriangleID;
			FVector2f YZ;
		};
		TArray<FCandidate> Candidates;
		Candidates.Reserve(static_cast<int32>(FMath::Min(TotalWanted * Keep, static_cast<double>(Options.MaxCandidates))) + 2 * Mesh.TriangleCount());
		for (const int32 TriangleID : Mesh.TriangleIndicesItr())
		{
			// At least two candidates, so small triangles are not passed over (the engine sampler's rule).
			const int32 Count = FMath::Max(static_cast<int32>(Wanted[TriangleID] * Keep), 2);
			FRandomStream Stream(static_cast<int32>(HashCombineFast(GetTypeHash(Options.RandomSeed), GetTypeHash(TriangleID))));
			for (int32 Index = 0; Index < Count; ++Index)
			{
				const double R1 = Stream.GetFraction();
				const double R2 = Stream.GetFraction();
				const FVector3d Barycentric = VectorUtil::UniformSampleTriangleBarycentricCoords(R1, R2);
				Candidates.Add({TriangleID, FVector2f(static_cast<float>(Barycentric.Y), static_cast<float>(Barycentric.Z))});
			}
		}
		// Candidates are in triangle order; drawing them in that order would favour low triangle IDs.
		FRandomStream OrderStream(Options.RandomSeed);
		for (int32 Index = Candidates.Num() - 1; Index > 0; --Index)
		{
			Candidates.Swap(Index, OrderStream.RandRange(0, Index));
		}

		const int32 MaxSamples = Options.MaxSamples > 0 ? Options.MaxSamples : MAX_int32;
		const int32 FirstSample = OutSamples.Num();
		TPointHashGrid3d<int32> Accepted(2.0 * LargestRadius, INDEX_NONE);
		for (const FCandidate& Candidate : Candidates)
		{
			if (OutSamples.Num() - FirstSample >= MaxSamples)
			{
				break;
			}
			FVariableRadiusSample Sample;
			Sample.TriangleID = Candidate.TriangleID;
			Sample.Barycentric = FVector3d(1.0 - Candidate.YZ.X - Candidate.YZ.Y, Candidate.YZ.X, Candidate.YZ.Y);
			FVector3d A, B, C;
			Mesh.GetTriVertices(Candidate.TriangleID, A, B, C);
			Sample.Position = Sample.Barycentric.X * A + Sample.Barycentric.Y * B + Sample.Barycentric.Z * C;
			const double Alpha = FMath::Clamp(Sample.Barycentric.Dot(FVector3d(CornerAlphas[Candidate.TriangleID])), 0.0, 1.0);
			Sample.Radius = FMath::Lerp(Options.RadiusMin, Options.RadiusMax, Alpha);

			bool bFits = true;
			Accepted.EnumeratePointsInBall(Sample.Position, Sample.Radius + LargestRadius,
				[&OutSamples, &Sample](const int32& Other) { return FVector3d::DistSquared(OutSamples[Other].Position, Sample.Position); },
				[&OutSamples, &Sample, &bFits](int32 Other, double DistanceSquared)
				{
					bFits = DistanceSquared >= FMath::Square(Sample.Radius + OutSamples[Other].Radius);
					return bFits;
				});
			if (bFits)
			{
				Accepted.InsertPointUnsafe(OutSamples.Add(Sample), Sample.Position);
			}
		}
	}

	void FSelectionFalloff::Build(const FDynamicMesh3& Mesh, TConstArrayView<int32> SelectedTriangles,
		const FTransform& LocalToWorld, const FSelectionFalloffOptions& InOptions)
	{
		Options = InOptions;
		ToWorld = LocalToWorld;
		bActive = false;
		Segments.Reset();
		SegmentVertices.Reset();
		VertexNeighbors.Reset();
		MaxReach = Options.Distance * (Options.bVaryByAngle ? FMath::Max3(1.0, Options.UpScale, Options.DownScale) : 1.0);
		if (!(Options.Distance > 0.0))
		{
			return;
		}

		TBitArray<> Selected(false, Mesh.MaxTriangleID());
		for (const int32 TriangleID : SelectedTriangles)
		{
			if (Mesh.IsTriangle(TriangleID))
			{
				Selected[TriangleID] = true;
			}
		}
		for (const int32 EdgeID : Mesh.EdgeIndicesItr())
		{
			const FIndex2i Triangles = Mesh.GetEdgeT(EdgeID);
			const bool bOpen = Triangles.B == FDynamicMesh3::InvalidID;
			const bool bFirst = Selected[Triangles.A];
			const bool bBoundary = bOpen ? (Options.bIncludeOpenEdges && bFirst) : (bFirst != Selected[Triangles.B]);
			if (bBoundary)
			{
				FVector3d A, B;
				Mesh.GetEdgeV(EdgeID, A, B);
				Segments.Emplace(A, B);
				if (Options.bVaryByAngle)
				{
					const FIndex2i Vertices = Mesh.GetEdgeV(EdgeID);
					SegmentVertices.Add(Vertices);
					VertexNeighbors.FindOrAdd(Vertices.A).Add(B);
					VertexNeighbors.FindOrAdd(Vertices.B).Add(A);
				}
			}
		}
		if (Segments.IsEmpty())
		{
			return;
		}

		if (Options.bVaryByAngle)
		{
			FAxisAlignedBox3d Bounds = FAxisAlignedBox3d::Empty();
			for (const FSegment3d& Segment : Segments)
			{
				Bounds.Contain(Segment.GetBounds());
			}
			RangeTree.RootDimension = FMath::Max3(Bounds.MaxDim(), MaxReach, UE_DOUBLE_KINDA_SMALL_NUMBER);
			RangeTree.SetMaxTreeDepth(8);
			for (int32 Index = 0; Index < Segments.Num(); ++Index)
			{
				RangeTree.InsertObject(Index, Segments[Index].GetBounds());
			}
		}
		else
		{
			NearestTree.Build(Segments);
		}
		bActive = true;
	}

	double FSelectionFalloff::GetBandPosition(const FVector3d& Position) const
	{
		if (!Options.bVaryByAngle)
		{
			FSegmentTree3::FSegment Nearest;
			return NearestTree.FindNearestSegment(Position, Nearest)
				? FMath::Sqrt(Nearest.Segment.DistanceSquared(Position)) / Options.Distance : 1.0;
		}

		// Whether the boundary comes closer to Position when followed away from this vertex.
		auto IsCloserPastVertex = [this, &Position](int32 VertexID, const FVector3d& Vertex)
		{
			for (const FVector3d& Neighbor : VertexNeighbors.FindChecked(VertexID))
			{
				if ((Position - Vertex).Dot(Neighbor - Vertex) > 0.0)
				{
					return true;
				}
			}
			return false;
		};

		double Result = 1.0;
		TArray<int32> Nearby;
		RangeTree.RangeQuery(FAxisAlignedBox3d(Position, MaxReach), Nearby);
		for (const int32 Index : Nearby)
		{
			const FSegment3d& Segment = Segments[Index];
			const double Along = Segment.Project(Position);
			// Only points where the boundary is locally nearest count. Further along a straight boundary the direction is less
			// steep, so its reach would be nearer to the unscaled distance and hide a small Up or Down Scale.
			if ((Along <= -Segment.Extent && IsCloserPastVertex(SegmentVertices[Index].A, Segment.StartPoint()))
				|| (Along >= Segment.Extent && IsCloserPastVertex(SegmentVertices[Index].B, Segment.EndPoint())))
			{
				continue;
			}
			const FVector3d Offset = Position - Segment.NearestPoint(Position);
			const double Distance = Offset.Length();
			if (Distance <= UE_DOUBLE_SMALL_NUMBER)
			{
				return 0.0;
			}
			// The sine of the slope: 1 straight up, 0 level, -1 straight down.
			const double Rise = ToWorld.TransformVector(Offset).GetSafeNormal().Z;
			const double Reach = Options.Distance * FMath::Lerp(1.0, Rise >= 0.0 ? Options.UpScale : Options.DownScale, FMath::Abs(Rise));
			if (Reach > 0.0)
			{
				Result = FMath::Min(Result, Distance / Reach);
			}
		}
		return Result;
	}

	double FSelectionFalloff::GetDensity(const FVector3d& Position) const
	{
		if (!bActive)
		{
			return 1.0;
		}
		const double BandPosition = GetBandPosition(Position);
		if (BandPosition >= 1.0)
		{
			return 1.0;
		}
		return Options.ConstantDensity.IsSet() ? Options.ConstantDensity.GetValue()
			: FMath::Clamp(Options.Shape.Evaluate(BandPosition), 0.0, 1.0);
	}
}
