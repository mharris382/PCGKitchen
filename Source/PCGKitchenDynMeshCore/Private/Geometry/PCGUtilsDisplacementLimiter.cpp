// Copyright Max Harris

#include "Geometry/PCGUtilsDisplacementLimiter.h"

#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAABBTree3.h"
#include "Spatial/SpatialInterfaces.h"

namespace PCGUtilsDisplacementLimiterPrivate
{
	using namespace UE::Geometry;

	/** Symmetric 3x3 eigenvectors by cyclic Jacobi rotations; enough for principal axes of a point cloud. */
	void LimiterEigenVectors(double (&A)[3][3], FVector3d (&OutAxes)[3])
	{
		double V[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
		for (int32 Sweep = 0; Sweep < 32; ++Sweep)
		{
			const double Off = FMath::Abs(A[0][1]) + FMath::Abs(A[0][2]) + FMath::Abs(A[1][2]);
			if (Off < 1.e-15) { break; }
			for (int32 P = 0; P < 2; ++P)
			{
				for (int32 Q = P + 1; Q < 3; ++Q)
				{
					if (FMath::Abs(A[P][Q]) < 1.e-300) { continue; }
					const double Theta = (A[Q][Q] - A[P][P]) / (2.0 * A[P][Q]);
					const double T = (Theta >= 0.0 ? 1.0 : -1.0) / (FMath::Abs(Theta) + FMath::Sqrt(Theta * Theta + 1.0));
					const double C = 1.0 / FMath::Sqrt(T * T + 1.0);
					const double S = T * C;
					for (int32 K = 0; K < 3; ++K)
					{
						const double AKP = A[K][P], AKQ = A[K][Q];
						A[K][P] = C * AKP - S * AKQ;
						A[K][Q] = S * AKP + C * AKQ;
					}
					for (int32 K = 0; K < 3; ++K)
					{
						const double APK = A[P][K], AQK = A[Q][K];
						A[P][K] = C * APK - S * AQK;
						A[Q][K] = S * APK + C * AQK;
					}
					for (int32 K = 0; K < 3; ++K)
					{
						const double VKP = V[K][P], VKQ = V[K][Q];
						V[K][P] = C * VKP - S * VKQ;
						V[K][Q] = S * VKP + C * VKQ;
					}
				}
			}
		}
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			OutAxes[Axis] = FVector3d(V[0][Axis], V[1][Axis], V[2][Axis]);
			if (!OutAxes[Axis].Normalize()) { OutAxes[Axis] = FVector3d::Zero(); }
		}
	}

	int32 LimiterFind(TArray<int32>& Parent, int32 X)
	{
		while (Parent[X] != X)
		{
			Parent[X] = Parent[Parent[X]];
			X = Parent[X];
		}
		return X;
	}

	void LimiterUnion(TArray<int32>& Parent, int32 A, int32 B)
	{
		A = LimiterFind(Parent, A);
		B = LimiterFind(Parent, B);
		if (A == B) { return; }
		// The lower index is the representative, so the result does not depend on the order pairs are met.
		if (A < B) { Parent[B] = A; }
		else { Parent[A] = B; }
	}

	struct FEdgeConstraint
	{
		int32 A = INDEX_NONE;
		int32 B = INDEX_NONE;
		double Length = 0.0;
		FVector3d Direction = FVector3d::Zero();
		double Target = 0.0;
	};

	struct FTriangleConstraint
	{
		int32 TriangleID = INDEX_NONE;
		FIndex3i Corners;
		FVector3d Normal = FVector3d::Zero();
		double Targets[3] = {0.0, 0.0, 0.0};
	};

	struct FThicknessConstraint
	{
		int32 Vertex = INDEX_NONE;
		FIndex3i HitCorners;
		/** The vertex's offset direction, and what the gap may close by. */
		FVector3d Direction = FVector3d::Zero();
		double Allowance = 0.0;
	};

	constexpr double LimiterEpsilon = 1.e-9;
}

double PCGUtilsDisplacementLimiter::MeasureWidth(TConstArrayView<FVector3d> Points)
{
	using namespace PCGUtilsDisplacementLimiterPrivate;
	if (Points.IsEmpty()) { return 0.0; }

	FVector3d Mean = FVector3d::Zero();
	for (const FVector3d& Point : Points) { Mean += Point; }
	Mean /= static_cast<double>(Points.Num());
	double Covariance[3][3] = {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}};
	for (const FVector3d& Point : Points)
	{
		const FVector3d D = Point - Mean;
		for (int32 Row = 0; Row < 3; ++Row)
		{
			for (int32 Column = 0; Column < 3; ++Column) { Covariance[Row][Column] += D[Row] * D[Column]; }
		}
	}
	FVector3d Principal[3];
	LimiterEigenVectors(Covariance, Principal);

	const double R2 = UE_DOUBLE_INV_SQRT_2;
	const double R3 = 1.0 / FMath::Sqrt(3.0);
	const FVector3d Directions[16] = {
		Principal[0], Principal[1], Principal[2],
		FVector3d::UnitX(), FVector3d::UnitY(), FVector3d::UnitZ(),
		FVector3d(R2, R2, 0), FVector3d(R2, -R2, 0), FVector3d(R2, 0, R2), FVector3d(R2, 0, -R2), FVector3d(0, R2, R2), FVector3d(0, R2, -R2),
		FVector3d(R3, R3, R3), FVector3d(R3, R3, -R3), FVector3d(R3, -R3, R3), FVector3d(-R3, R3, R3)};
	double Width = TNumericLimits<double>::Max();
	for (const FVector3d& Direction : Directions)
	{
		if (Direction.IsZero()) { continue; }
		double Min = TNumericLimits<double>::Max();
		double Max = -TNumericLimits<double>::Max();
		for (const FVector3d& Point : Points)
		{
			const double D = Point.Dot(Direction);
			Min = FMath::Min(Min, D);
			Max = FMath::Max(Max, D);
		}
		Width = FMath::Min(Width, Max - Min);
	}
	return Width;
}

void PCGUtilsDisplacementLimiter::Limit(const UE::Geometry::FDynamicMesh3& Mesh, TConstArrayView<int32> Roots,
	TConstArrayView<FVector3d> Offsets, const FSettings& Settings, FResult& Out)
{
	using namespace UE::Geometry;
	using namespace PCGUtilsDisplacementLimiterPrivate;

	const int32 MaxVertexID = Mesh.MaxVertexID();
	Out = FResult();
	Out.Positions.SetNumUninitialized(MaxVertexID);
	for (int32 VertexID = 0; VertexID < MaxVertexID; ++VertexID)
	{
		Out.Positions[VertexID] = Mesh.IsVertex(VertexID) ? Mesh.GetVertex(VertexID) : FVector3d::Zero();
	}
	if (!ensure(Roots.Num() >= MaxVertexID && Offsets.Num() >= MaxVertexID)) { return; }

	const bool bWeld = Settings.Mode == EMode::Weld;
	const double MinDistance = bWeld ? 0.0 : FMath::Max(Settings.MinEdgeDistance, 0.0);

	// Which vertices and groups move.
	TArray<bool> VertexMoves;
	VertexMoves.Init(false, MaxVertexID);
	TArray<double> Fraction;
	Fraction.Init(0.0, MaxVertexID);
	double LongestOffset = 0.0;
	for (const int32 VertexID : Mesh.VertexIndicesItr())
	{
		if (!Offsets[VertexID].IsZero())
		{
			VertexMoves[VertexID] = true;
			Fraction[Roots[VertexID]] = 1.0;
			LongestOffset = FMath::Max(LongestOffset, Offsets[VertexID].Length());
		}
	}
	// Clamp leaves a sliver alone (designer, 2026-12-21): an edge already shorter than Min Edge Distance does not move,
	// rather than holding back the whole offset around it. Not a limit, so it is not reported. Weld may still close it.
	if (!bWeld && MinDistance > 0.0)
	{
		for (const int32 EdgeID : Mesh.EdgeIndicesItr())
		{
			const FIndex2i Edge = Mesh.GetEdgeV(EdgeID);
			if (Roots[Edge.A] != Roots[Edge.B] && FVector3d::Distance(Mesh.GetVertex(Edge.A), Mesh.GetVertex(Edge.B)) < MinDistance)
			{
				Fraction[Roots[Edge.A]] = 0.0;
				Fraction[Roots[Edge.B]] = 0.0;
			}
		}
	}
	TArray<bool> GroupMoves;
	GroupMoves.Init(false, MaxVertexID);
	for (int32 VertexID = 0; VertexID < MaxVertexID; ++VertexID)
	{
		if (Fraction[VertexID] > 0.0 && !GroupMoves[VertexID]) { GroupMoves[VertexID] = true; ++Out.NumMoving; }
	}
	if (Out.NumMoving == 0) { return; }

	auto Displaced = [&](int32 VertexID, const TArray<double>& T, double Scale)
	{
		return Mesh.GetVertex(VertexID) + (Scale * T[Roots[VertexID]]) * Offsets[VertexID];
	};

	// Edges between two groups, at least one of which moves.
	TArray<FEdgeConstraint> EdgeConstraints;
	for (const int32 EdgeID : Mesh.EdgeIndicesItr())
	{
		const FIndex2i Edge = Mesh.GetEdgeV(EdgeID);
		if (Roots[Edge.A] == Roots[Edge.B] || (!VertexMoves[Edge.A] && !VertexMoves[Edge.B])) { continue; }
		FEdgeConstraint Constraint;
		Constraint.A = Edge.A;
		Constraint.B = Edge.B;
		Constraint.Direction = Mesh.GetVertex(Edge.B) - Mesh.GetVertex(Edge.A);
		Constraint.Length = Constraint.Direction.Length();
		if (Constraint.Length < 1.e-12) { continue; }
		Constraint.Direction /= Constraint.Length;
		Constraint.Target = FMath::Min(MinDistance, Constraint.Length);
		EdgeConstraints.Add(Constraint);
	}

	// Triangles whose corners do not all move together.
	TArray<FTriangleConstraint> TriangleConstraints;
	for (const int32 TriangleID : Mesh.TriangleIndicesItr())
	{
		const FIndex3i T = Mesh.GetTriangle(TriangleID);
		if (!VertexMoves[T.A] && !VertexMoves[T.B] && !VertexMoves[T.C]) { continue; }
		if (Roots[T.A] == Roots[T.B] && Roots[T.B] == Roots[T.C]) { continue; }
		const FVector3d P[3] = {Mesh.GetVertex(T.A), Mesh.GetVertex(T.B), Mesh.GetVertex(T.C)};
		const FVector3d Cross = (P[1] - P[0]).Cross(P[2] - P[0]);
		const double DoubleArea = Cross.Length();
		if (DoubleArea < 1.e-12) { continue; } // No area: it has no side to turn over.
		FTriangleConstraint Constraint;
		Constraint.TriangleID = TriangleID;
		Constraint.Corners = T;
		Constraint.Normal = Cross / DoubleArea;
		for (int32 Corner = 0; Corner < 3; ++Corner)
		{
			const double Opposite = (P[(Corner + 2) % 3] - P[(Corner + 1) % 3]).Length();
			const double Altitude = Opposite > 0.0 ? DoubleArea / Opposite : 0.0;
			// A sliver (already thinner than Min Edge Distance) must only not turn over.
			Constraint.Targets[Corner] = Altitude < MinDistance ? 0.0 : MinDistance;
		}
		TriangleConstraints.Add(Constraint);
	}

	// Each moving vertex, followed along its offset to the first face of another group it would reach.
	TArray<FThicknessConstraint> ThicknessConstraints;
	{
		FDynamicMeshAABBTree3 Tree(&Mesh, true);
		for (const int32 VertexID : Mesh.VertexIndicesItr())
		{
			if (!VertexMoves[VertexID]) { continue; }
			const FVector3d Offset = Offsets[VertexID];
			const double Length = Offset.Length();
			const FVector3d Direction = Offset / Length;
			const int32 Root = Roots[VertexID];
			IMeshSpatial::FQueryOptions Options;
			Options.MaxDistance = Length + LongestOffset + MinDistance + 1.e-6;
			const FVector3d Start = Mesh.GetVertex(VertexID);
			Options.TriangleFilterF = [&Mesh, &Roots, Root, Start](int32 TriangleID)
			{
				const FIndex3i T = Mesh.GetTriangle(TriangleID);
				if (Roots[T.A] == Root || Roots[T.B] == Root || Roots[T.C] == Root) { return false; }
				// A face whose plane the vertex lies in can only be grazed (a vertex sliding along a face it borders).
				const FVector3d Normal = Mesh.GetTriNormal(TriangleID);
				return FMath::Abs((Start - Mesh.GetVertex(T.A)).Dot(Normal)) > 1.e-6;
			};
			double HitDistance = 0.0;
			int32 HitTriangle = INDEX_NONE;
			FVector3d Barycentric;
			if (!Tree.FindNearestHitTriangle(FRay3d(Start, Direction), HitDistance, HitTriangle, Barycentric, Options)
				|| !Mesh.IsTriangle(HitTriangle))
			{
				continue;
			}
			FThicknessConstraint Constraint;
			Constraint.Vertex = VertexID;
			Constraint.HitCorners = Mesh.GetTriangle(HitTriangle);
			Constraint.Direction = Direction;
			// Already closer than Min Edge Distance: it must only not pass through.
			Constraint.Allowance = HitDistance < MinDistance ? HitDistance : HitDistance - MinDistance;
			ThicknessConstraints.Add(Constraint);
		}
	}

	// Each constraint: how far it is from holding at T scaled by Scale (positive: violated).
	auto EdgeExcess = [&](const FEdgeConstraint& C, const TArray<double>& T, double Scale)
	{
		const double Change = ((Scale * T[Roots[C.B]]) * Offsets[C.B] - (Scale * T[Roots[C.A]]) * Offsets[C.A]).Dot(C.Direction);
		return C.Target - (C.Length + Change);
	};
	auto TriangleHolds = [&](const FTriangleConstraint& C, const TArray<double>& T, double Scale)
	{
		const FVector3d P[3] = {Displaced(C.Corners.A, T, Scale), Displaced(C.Corners.B, T, Scale), Displaced(C.Corners.C, T, Scale)};
		const FVector3d Cross = (P[1] - P[0]).Cross(P[2] - P[0]);
		const double DoubleArea = Cross.Dot(C.Normal);
		if (!(DoubleArea > 0.0)) { return false; }
		for (int32 Corner = 0; Corner < 3; ++Corner)
		{
			const double Opposite = (P[(Corner + 2) % 3] - P[(Corner + 1) % 3]).Length();
			const double Altitude = Opposite > 0.0 ? Cross.Length() / Opposite : 0.0;
			if (Altitude < C.Targets[Corner] - LimiterEpsilon) { return false; }
		}
		return true;
	};
	auto ThicknessClosing = [&](const FThicknessConstraint& C, const TArray<double>& T)
	{
		double Closing = T[Roots[C.Vertex]] * Offsets[C.Vertex].Dot(C.Direction);
		double Towards = 0.0;
		for (int32 Corner = 0; Corner < 3; ++Corner)
		{
			const int32 V = C.HitCorners[Corner];
			Towards = FMath::Max(Towards, T[Roots[V]] * FMath::Max(0.0, -Offsets[V].Dot(C.Direction)));
		}
		return Closing + Towards;
	};
	auto Involved = [&](auto&& Visit, const FIndex3i& Corners) { for (int32 Corner = 0; Corner < 3; ++Corner) { Visit(Roots[Corners[Corner]]); } };

	// Jacobi rounds: every violated constraint proposes a common factor for its groups; each group takes the smallest.
	TArray<double> Proposed;
	for (int32 Round = 0; Round < 16; ++Round)
	{
		Proposed = Fraction;
		bool bAnyViolated = false;
		auto Propose = [&](int32 Root, double Scale) { if (GroupMoves[Root]) { Proposed[Root] = FMath::Min(Proposed[Root], Scale * Fraction[Root]); } };
		for (const FEdgeConstraint& C : EdgeConstraints)
		{
			if (EdgeExcess(C, Fraction, 1.0) <= LimiterEpsilon) { continue; }
			bAnyViolated = true;
			const double Change = (Fraction[Roots[C.B]] * Offsets[C.B] - Fraction[Roots[C.A]] * Offsets[C.A]).Dot(C.Direction);
			const double Scale = Change < 0.0 ? FMath::Clamp((C.Length - C.Target) / -Change, 0.0, 1.0) : 0.0;
			Propose(Roots[C.A], Scale);
			Propose(Roots[C.B], Scale);
		}
		for (const FTriangleConstraint& C : TriangleConstraints)
		{
			if (TriangleHolds(C, Fraction, 1.0)) { continue; }
			bAnyViolated = true;
			double Low = 0.0, High = 1.0;
			for (int32 Step = 0; Step < 20; ++Step)
			{
				const double Mid = 0.5 * (Low + High);
				(TriangleHolds(C, Fraction, Mid) ? Low : High) = Mid;
			}
			Involved([&](int32 Root) { Propose(Root, Low); }, C.Corners);
		}
		for (const FThicknessConstraint& C : ThicknessConstraints)
		{
			const double Closing = ThicknessClosing(C, Fraction);
			if (Closing <= C.Allowance + LimiterEpsilon) { continue; }
			bAnyViolated = true;
			const double Scale = FMath::Clamp(C.Allowance / Closing, 0.0, 1.0);
			Propose(Roots[C.Vertex], Scale);
			Involved([&](int32 Root) { Propose(Root, Scale); }, C.HitCorners);
		}
		if (!bAnyViolated) { break; }
		Fraction = Proposed;
	}

	// Whatever still does not hold stops: the original shape always does.
	for (int32 Pass = 0; Pass <= Out.NumMoving; ++Pass)
	{
		bool bAnyStopped = false;
		auto Stop = [&](int32 Root) { if (Fraction[Root] != 0.0) { Fraction[Root] = 0.0; bAnyStopped = true; } };
		for (const FEdgeConstraint& C : EdgeConstraints)
		{
			if (EdgeExcess(C, Fraction, 1.0) > LimiterEpsilon) { Stop(Roots[C.A]); Stop(Roots[C.B]); }
		}
		for (const FTriangleConstraint& C : TriangleConstraints)
		{
			if (!TriangleHolds(C, Fraction, 1.0)) { Involved(Stop, C.Corners); }
		}
		for (const FThicknessConstraint& C : ThicknessConstraints)
		{
			if (ThicknessClosing(C, Fraction) > C.Allowance + LimiterEpsilon) { Stop(Roots[C.Vertex]); Involved(Stop, C.HitCorners); }
		}
		if (!bAnyStopped) { break; }
	}

	for (int32 Root = 0; Root < MaxVertexID; ++Root)
	{
		if (!GroupMoves[Root]) { continue; }
		if (Fraction[Root] < 1.0)
		{
			++Out.NumShortened;
			Out.LeastFraction = FMath::Min(Out.LeastFraction, Fraction[Root]);
		}
	}
	for (const int32 VertexID : Mesh.VertexIndicesItr())
	{
		if (VertexMoves[VertexID]) { Out.Positions[VertexID] = Displaced(VertexID, Fraction, 1.0); }
	}
	if (!bWeld) { return; }

	// Weld: groups that met are snapped onto one point.
	TArray<int32> Parent;
	Parent.SetNumUninitialized(MaxVertexID);
	for (int32 Index = 0; Index < MaxVertexID; ++Index) { Parent[Index] = Index; }
	const double WeldTolerance = FMath::Max(Settings.WeldTolerance, 0.0);
	auto Met = [&](int32 A, int32 B)
	{
		return Roots[A] != Roots[B] && FVector3d::Distance(Out.Positions[A], Out.Positions[B]) <= WeldTolerance;
	};
	for (const FEdgeConstraint& C : EdgeConstraints)
	{
		if (Met(C.A, C.B)) { LimiterUnion(Parent, Roots[C.A], Roots[C.B]); }
	}
	for (const FThicknessConstraint& C : ThicknessConstraints)
	{
		for (int32 Corner = 0; Corner < 3; ++Corner)
		{
			if (Met(C.Vertex, C.HitCorners[Corner])) { LimiterUnion(Parent, Roots[C.Vertex], Roots[C.HitCorners[Corner]]); }
		}
	}
	TMap<int32, TArray<int32>> Clusters; // representative -> its roots, ascending
	for (int32 Root = 0; Root < MaxVertexID; ++Root)
	{
		if (Mesh.IsVertex(Root) && Roots[Root] == Root) { Clusters.FindOrAdd(LimiterFind(Parent, Root)).Add(Root); }
	}
	TArray<int32> ClusterOf;
	ClusterOf.Init(INDEX_NONE, MaxVertexID);
	TMap<int32, FVector3d> ClusterPoint;
	for (const TPair<int32, TArray<int32>>& Cluster : Clusters)
	{
		if (Cluster.Value.Num() < 2) { continue; }
		FVector3d Sum = FVector3d::Zero();
		for (const int32 Root : Cluster.Value) { Sum += Out.Positions[Root]; ClusterOf[Root] = Cluster.Key; }
		ClusterPoint.Add(Cluster.Key, Sum / static_cast<double>(Cluster.Value.Num()));
		Out.NumWelded += Cluster.Value.Num() - 1;
	}
	for (const int32 VertexID : Mesh.VertexIndicesItr())
	{
		const int32 Cluster = ClusterOf[Roots[VertexID]];
		if (Cluster != INDEX_NONE) { Out.Positions[VertexID] = ClusterPoint[Cluster]; }
	}

	// Islands (joined through groups) that moved and became too thin.
	TArray<int32> IslandParent;
	IslandParent.SetNumUninitialized(MaxVertexID);
	for (int32 Index = 0; Index < MaxVertexID; ++Index) { IslandParent[Index] = Index; }
	for (const int32 TriangleID : Mesh.TriangleIndicesItr())
	{
		const FIndex3i T = Mesh.GetTriangle(TriangleID);
		LimiterUnion(IslandParent, Roots[T.A], Roots[T.B]);
		LimiterUnion(IslandParent, Roots[T.A], Roots[T.C]);
	}
	TMap<int32, TArray<int32>> IslandVertices;
	for (const int32 VertexID : Mesh.VertexIndicesItr())
	{
		IslandVertices.FindOrAdd(LimiterFind(IslandParent, Roots[VertexID])).Add(VertexID);
	}
	IslandVertices.KeySort(TLess<int32>());
	const double MinIsland = FMath::Max(Settings.MinIslandSize, 0.0);
	TSet<int32> DeletedIslands;
	TArray<FVector3d> Points;
	for (TPair<int32, TArray<int32>>& Island : IslandVertices)
	{
		bool bMoved = false;
		for (const int32 VertexID : Island.Value) { bMoved |= Out.Positions[VertexID] != Mesh.GetVertex(VertexID); }
		if (!bMoved) { continue; }
		auto WidthAt = [&](double Scale)
		{
			Points.Reset(Island.Value.Num());
			for (const int32 VertexID : Island.Value)
			{
				const FVector3d Before = Mesh.GetVertex(VertexID);
				Points.Add(Scale == 1.0 ? Out.Positions[VertexID] : Before + Scale * (Out.Positions[VertexID] - Before));
			}
			return MeasureWidth(Points);
		};
		if (WidthAt(1.0) >= MinIsland) { continue; }
		if (WidthAt(0.0) < MinIsland)
		{
			// It was already thinner: leave it as it was.
			++Out.NumIslandsThin;
			for (const int32 VertexID : Island.Value) { Out.Positions[VertexID] = Mesh.GetVertex(VertexID); }
			continue;
		}
		if (Settings.ThinIslands == EThinIslands::Delete)
		{
			++Out.NumIslandsDeleted;
			DeletedIslands.Add(Island.Key);
			for (const int32 VertexID : Island.Value) { Out.Positions[VertexID] = Mesh.GetVertex(VertexID); }
			continue;
		}
		double Low = 0.0, High = 1.0;
		for (int32 Step = 0; Step < 12; ++Step)
		{
			const double Mid = 0.5 * (Low + High);
			(WidthAt(Mid) >= MinIsland ? Low : High) = Mid;
		}
		++Out.NumIslandsKept;
		for (const int32 VertexID : Island.Value)
		{
			const FVector3d Before = Mesh.GetVertex(VertexID);
			Out.Positions[VertexID] = Before + Low * (Out.Positions[VertexID] - Before);
		}
	}
	if (!DeletedIslands.IsEmpty())
	{
		for (const int32 TriangleID : Mesh.TriangleIndicesItr())
		{
			if (DeletedIslands.Contains(LimiterFind(IslandParent, Roots[Mesh.GetTriangle(TriangleID).A]))) { Out.DeletedTriangles.Add(TriangleID); }
		}
	}
}
