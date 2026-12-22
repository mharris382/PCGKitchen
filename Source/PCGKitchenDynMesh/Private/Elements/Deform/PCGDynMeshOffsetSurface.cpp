// Copyright Max Harris

#include "Elements/Deform/PCGDynMeshOffsetSurface.h"
#include "Elements/Deform/PCGDynMeshOffsetSurfaceContacts.h"
#include "PCGUtilsCustomVersion.h"
#include "PCGUtilsSettingsBase.h"

#include "Data/PCGDynamicMeshData.h"
#include "Data/PCGDynamicMeshSelectionData.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "DynamicMesh/MeshNormals.h"
#include "Distance/DistPoint3Triangle3.h"
#include "Geometry/PCGUtilsDisplacementLimiter.h"
#include "GeometryScript/GeometryScriptSelectionTypes.h"
#include "PCGContext.h"
#include "UDynamicMesh.h"
#include "Utils/PCGLogErrors.h"
#include "PCGUtilsDynMesh.h"

#define LOCTEXT_NAMESPACE "PCGDynMeshOffsetSurface"

namespace PCGDynMeshOffsetSurfaceInfo
{
	/** What the chosen settings did, as they should: the output log, never the graph (warnings are for real problems). */
	inline void Log(const FText& Message, FPCGContext*) { UE_LOG(LogPCGUtilsDynMesh, Log, TEXT("%s"), *Message.ToString()); }
}

namespace PCGDynMeshOffsetSurfacePrivate
{
	/** Union-find over vertex IDs: coincident vertices end up sharing one root. */
	struct FOffsetSurfaceVertexGroups
	{
		TArray<int32> Parent;

		explicit FOffsetSurfaceVertexGroups(int32 Num)
		{
			Parent.SetNumUninitialized(Num);
			for (int32 Index = 0; Index < Num; ++Index) { Parent[Index] = Index; }
		}

		int32 Find(int32 Index)
		{
			while (Parent[Index] != Index)
			{
				Parent[Index] = Parent[Parent[Index]];
				Index = Parent[Index];
			}
			return Index;
		}

		void Join(int32 A, int32 B)
		{
			A = Find(A);
			B = Find(B);
			if (A != B) { Parent[FMath::Max(A, B)] = FMath::Min(A, B); }
		}
	};

	/** Each vertex's group root: itself, or (bJoinCoincident) the lowest vertex ID within Tolerance of it, transitively. */
	TArray<int32> OffsetSurfaceGroupRoots(const UE::Geometry::FDynamicMesh3& Mesh, bool bJoinCoincident, double Tolerance)
	{
		const int32 MaxVertexID = Mesh.MaxVertexID();
		FOffsetSurfaceVertexGroups Groups(MaxVertexID);
		if (bJoinCoincident)
		{
			// Cells at least as wide as the tolerance, so every coincident pair is in the same or a neighbouring cell.
			// A floor keeps cell coordinates inside int32 for large meshes; distances are still checked exactly.
			const double CellSize = FMath::Max(Tolerance, 0.01);
			const double ToleranceSquared = Tolerance * Tolerance;
			auto CellOf = [CellSize](const FVector3d& P)
			{
				auto Axis = [CellSize](double V)
				{
					return static_cast<int32>(FMath::Clamp(FMath::FloorToDouble(V / CellSize), -2.0e9, 2.0e9));
				};
				return FIntVector(Axis(P.X), Axis(P.Y), Axis(P.Z));
			};
			TMap<FIntVector, TArray<int32>> Cells;
			for (const int32 VertexID : Mesh.VertexIndicesItr())
			{
				const FVector3d Position = Mesh.GetVertex(VertexID);
				const FIntVector Cell = CellOf(Position);
				for (int32 DX = -1; DX <= 1; ++DX)
				{
					for (int32 DY = -1; DY <= 1; ++DY)
					{
						for (int32 DZ = -1; DZ <= 1; ++DZ)
						{
							const TArray<int32>* Others = Cells.Find(Cell + FIntVector(DX, DY, DZ));
							if (!Others) { continue; }
							for (const int32 Other : *Others)
							{
								if (FVector3d::DistSquared(Position, Mesh.GetVertex(Other)) <= ToleranceSquared)
								{
									Groups.Join(VertexID, Other);
								}
							}
						}
					}
				}
				Cells.FindOrAdd(Cell).Add(VertexID);
			}
		}
		TArray<int32> Roots;
		Roots.SetNumUninitialized(MaxVertexID);
		for (int32 VertexID = 0; VertexID < MaxVertexID; ++VertexID)
		{
			Roots[VertexID] = Groups.Find(VertexID);
		}
		return Roots;
	}

	/**
	 * Per group root, the unit-Amount offset direction: the angle-weighted average of the face normals around the
	 * group, unit length (Vertex Normals) or lengthened so each of those faces moves one unit along its own normal
	 * (Parallel Faces; the engine's SelectionTriNormalsAngleWeightedAdjusted formula from FOffsetMeshRegion, over every
	 * face of every vertex in the group). Zero where the faces cancel out or there are none.
	 */
	TArray<FVector3d> OffsetSurfaceGroupVectors(const UE::Geometry::FDynamicMesh3& Mesh, const TArray<int32>& Roots,
		bool bParallelFaces, double MaxCornerStretch)
	{
		using namespace UE::Geometry;
		const int32 MaxVertexID = Mesh.MaxVertexID();
		TArray<FVector3d> Average;
		Average.Init(FVector3d::Zero(), MaxVertexID);
		for (const int32 TriangleID : Mesh.TriangleIndicesItr())
		{
			const FVector3d Normal = Mesh.GetTriNormal(TriangleID);
			if (Normal.SquaredLength() < 0.5) { continue; } // Degenerate: no direction to contribute.
			const FIndex3i Triangle = Mesh.GetTriangle(TriangleID);
			for (int32 Corner = 0; Corner < 3; ++Corner)
			{
				Average[Roots[Triangle[Corner]]] += Mesh.GetTriInternalAngleR(TriangleID, Corner) * Normal;
			}
		}
		for (FVector3d& Vector : Average)
		{
			if (!Vector.Normalize()) { Vector = FVector3d::Zero(); }
		}
		if (!bParallelFaces)
		{
			return Average;
		}

		// Each face needs the vector lengthened by 1 / cos(angle between the face normal and the vector) to land in its
		// offset plane; the faces' needs are averaged by corner angle, and each is capped at Max Corner Stretch.
		const double MinCos = FMath::Max(UE_DOUBLE_SMALL_NUMBER, 1.0 / FMath::Max(1.0, MaxCornerStretch));
		TArray<double> AngleSum;
		TArray<double> Stretch;
		AngleSum.Init(0.0, MaxVertexID);
		Stretch.Init(0.0, MaxVertexID);
		for (const int32 TriangleID : Mesh.TriangleIndicesItr())
		{
			const FVector3d Normal = Mesh.GetTriNormal(TriangleID);
			if (Normal.SquaredLength() < 0.5) { continue; }
			const FIndex3i Triangle = Mesh.GetTriangle(TriangleID);
			for (int32 Corner = 0; Corner < 3; ++Corner)
			{
				const int32 Root = Roots[Triangle[Corner]];
				const double Angle = Mesh.GetTriInternalAngleR(TriangleID, Corner);
				const double Cos = FMath::Max(MinCos, Normal.Dot(Average[Root]));
				AngleSum[Root] += Angle;
				Stretch[Root] += Angle / Cos;
			}
		}
		for (int32 Root = 0; Root < MaxVertexID; ++Root)
		{
			if (AngleSum[Root] > 0.0)
			{
				Average[Root] *= Stretch[Root] / AngleSum[Root];
			}
		}
		return Average;
	}

	/**
	 * The offset of one group: its unit vector with each axis kept only if the side it faces on that axis is in
	 * Directions, then times Amount and the axis's Amount Scale.
	 */
	FVector3d OffsetSurfaceMaskedOffset(const FVector3d& Unit, int32 Directions, double Amount, const FVector& Scale)
	{
		FVector3d Result = FVector3d::Zero();
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			const double Component = Unit[Axis];
			if (Component == 0.0) { continue; }
			const int32 Bit = 1 << (Axis * 2 + (Component > 0.0 ? 0 : 1));
			if (Directions & Bit)
			{
				Result[Axis] = Component * Amount * Scale[Axis];
			}
		}
		return Result;
	}

	/**
	 * How far a face with this normal goes along it: Amount, times the share of the normal that lies on axes whose
	 * Direction is on, times those axes' scale. On a face square to an axis that is what OffsetSurfaceMaskedOffset gives.
	 */
	double OffsetSurfaceFaceDistance(const FVector3d& Normal, int32 Directions, double Amount, const FVector& Scale)
	{
		return Normal.Dot(OffsetSurfaceMaskedOffset(Normal, Directions, Amount, Scale));
	}

	/**
	 * The three axes of a symmetric 3x3 matrix and their strengths, by Jacobi rotations (which always settle, and a
	 * handful of sweeps is plenty at this size).
	 */
	void OffsetSurfaceEigen(double (&M)[3][3], FVector3d (&OutAxes)[3], double (&OutStrengths)[3])
	{
		double V[3][3] = {{1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}};
		for (int32 Sweep = 0; Sweep < 12; ++Sweep)
		{
			for (int32 P = 0; P < 2; ++P)
			{
				for (int32 Q = P + 1; Q < 3; ++Q)
				{
					if (FMath::Abs(M[P][Q]) < 1.e-15) { continue; }
					const double Angle = 0.5 * FMath::Atan2(2.0 * M[P][Q], M[P][P] - M[Q][Q]);
					const double C = FMath::Cos(Angle);
					const double S = FMath::Sin(Angle);
					for (int32 K = 0; K < 3; ++K)
					{
						const double A = M[K][P], B = M[K][Q];
						M[K][P] = C * A + S * B;
						M[K][Q] = C * B - S * A;
					}
					for (int32 K = 0; K < 3; ++K)
					{
						const double A = M[P][K], B = M[Q][K];
						M[P][K] = C * A + S * B;
						M[Q][K] = C * B - S * A;
					}
					for (int32 K = 0; K < 3; ++K)
					{
						const double A = V[K][P], B = V[K][Q];
						V[K][P] = C * A + S * B;
						V[K][Q] = C * B - S * A;
					}
				}
			}
		}
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			OutAxes[Axis] = FVector3d(V[0][Axis], V[1][Axis], V[2][Axis]);
			OutStrengths[Axis] = M[Axis][Axis];
		}
	}

	/**
	 * The shortest move that stays in the plane of every kept face and puts each moving face its own distance away (as
	 * near as it can where they disagree, by corner angle). Without kept faces that is the exact form of Parallel Faces,
	 * whose average falls a little short at a corner of unequal faces.
	 */
	FVector3d OffsetSurfaceSolveRim(const FOffsetSurfaceRim& Rim, double ToleranceRadians, double MaxCornerStretch)
	{
		// Faces of one plane first: a flat cut face is many triangles, and a noisy one many slightly different ones.
		TArray<FOffsetSurfaceRim::FFace, TInlineAllocator<8>> Planes;
		const double CosTolerance = FMath::Cos(ToleranceRadians);
		for (const FOffsetSurfaceRim::FFace& Face : Rim.Kept)
		{
			FOffsetSurfaceRim::FFace* Plane = Planes.FindByPredicate([&](const FOffsetSurfaceRim::FFace& Other)
			{
				return Other.Normal.GetSafeNormal().Dot(Face.Normal) >= CosTolerance;
			});
			if (!Plane) { Plane = &Planes.AddDefaulted_GetRef(); Plane->Normal = FVector3d::Zero(); }
			Plane->Normal += Face.Normal * Face.Angle;
			Plane->Angle += Face.Angle;
		}
		Planes.Sort([](const FOffsetSurfaceRim::FFace& A, const FOffsetSurfaceRim::FFace& B) { return A.Angle > B.Angle; });

		TArray<FVector3d, TInlineAllocator<3>> Blocked;
		const double SinTolerance = FMath::Sin(ToleranceRadians);
		for (const FOffsetSurfaceRim::FFace& Plane : Planes)
		{
			FVector3d Rest = Plane.Normal.GetSafeNormal();
			for (const FVector3d& Direction : Blocked) { Rest -= Direction * Rest.Dot(Direction); }
			if (Rest.Length() > SinTolerance && Rest.Normalize()) { Blocked.Add(Rest); }
			if (Blocked.Num() == 3) { return FVector3d::Zero(); }
		}

		// Weighted least squares over the moving faces, seen only in the directions that are still free.
		double M[3][3] = {};
		FVector3d Right = FVector3d::Zero();
		double Total = 0.0, Farthest = 0.0;
		for (const FOffsetSurfaceRim::FFace& Face : Rim.Moving)
		{
			FVector3d Free = Face.Normal;
			for (const FVector3d& Direction : Blocked) { Free -= Direction * Free.Dot(Direction); }
			const double Distance = Face.Target;
			for (int32 Row = 0; Row < 3; ++Row)
			{
				for (int32 Column = 0; Column < 3; ++Column) { M[Row][Column] += Face.Angle * Free[Row] * Free[Column]; }
			}
			Right += Free * (Face.Angle * Distance);
			Total += Face.Angle;
			Farthest = FMath::Max(Farthest, FMath::Abs(Distance));
		}

		// Solved along the matrix's own axes, leaving out those the faces say next to nothing about: there a tiny
		// disagreement between almost parallel faces would become a huge sideways move.
		const double Smallest = Total * FMath::Square(FMath::Sin(0.5 * ToleranceRadians));
		FVector3d Axes[3];
		double Strengths[3];
		OffsetSurfaceEigen(M, Axes, Strengths);
		FVector3d Result = FVector3d::Zero();
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			if (Strengths[Axis] > FMath::Max(Smallest, UE_DOUBLE_SMALL_NUMBER))
			{
				Result += Axes[Axis] * (Axes[Axis].Dot(Right) / Strengths[Axis]);
			}
		}
		const double Longest = Farthest * MaxCornerStretch;
		const double Length = Result.Length();
		return Length > Longest && Length > 0.0 ? Result * (Longest / Length) : Result;
	}

	/** Faces that turned inside out, over the pieces of one input. */
	struct FOffsetSurfaceReport final : public FPCGUtilsDynMeshIslandReport
	{
		/** Faces turned inside out, and the meshes or pieces they were on. */
		int32 Flipped = 0;
		int32 Meshes = 0;
		/** What Limit did: vertices shortened and on how many meshes or pieces; the smallest fraction any got, and where. */
		int32 Shortened = 0;
		int32 MeshesShortened = 0;
		double LeastFraction = 1.0;
		FText LeastLabel;
		/** Weld: islands kept at Min Island Size, already thinner and left alone, deleted; pieces removed whole. */
		int32 IslandsKept = 0;
		int32 IslandsThin = 0;
		int32 IslandsDeleted = 0;
		int32 PiecesPruned = 0;

		bool HasAnything() const
		{
			return Flipped > 0 || Shortened > 0 || IslandsKept > 0 || IslandsThin > 0 || IslandsDeleted > 0 || PiecesPruned > 0;
		}

		virtual void Merge(const FPCGUtilsDynMeshIslandReport& InOther) override
		{
			const FOffsetSurfaceReport& Other = static_cast<const FOffsetSurfaceReport&>(InOther);
			Flipped += Other.Flipped;
			Meshes += Other.Meshes;
			// Strictly smaller, so the first piece wins a tie and the message does not depend on thread timing.
			if (Other.Shortened > 0 && (Shortened == 0 || Other.LeastFraction < LeastFraction))
			{
				LeastFraction = Other.LeastFraction;
				LeastLabel = Other.LeastLabel;
			}
			Shortened += Other.Shortened;
			MeshesShortened += Other.MeshesShortened;
			IslandsKept += Other.IslandsKept;
			IslandsThin += Other.IslandsThin;
			IslandsDeleted += Other.IslandsDeleted;
			PiecesPruned += Other.PiecesPruned;
		}
	};

	constexpr int32 OffsetSurfacePreset = 0;
	constexpr int32 OffsetOriginalSurfacePreset = 1;

	const TCHAR* OffsetSurfaceAxisName(int32 Axis)
	{
		return Axis == 0 ? TEXT("X") : (Axis == 1 ? TEXT("Y") : TEXT("Z"));
	}
}

UPCGDynMeshOffsetSurfaceSettings::UPCGDynMeshOffsetSurfaceSettings()
	: Amount(10.0, TEXT("OffsetAmount"))
	, AmountScale(FVector(1.0), TEXT("AmountScale"))
{
}

#if WITH_EDITOR
TArray<FPCGPreConfiguredSettingsInfo> UPCGDynMeshOffsetSurfaceSettings::GetPreconfiguredInfo() const
{
	return PCGUtilsPaletteSearch::WithClassKeywords(this, {
		{ PCGDynMeshOffsetSurfacePrivate::OffsetSurfacePreset, LOCTEXT("PresetLabel", "DynMesh | Offset Surface"),
			LOCTEXT("PresetTooltip", "Grows or shrinks a DynMesh, or every piece of a Geometry Collection, by moving its surface.") },
		{ PCGDynMeshOffsetSurfacePrivate::OffsetOriginalSurfacePreset, LOCTEXT("OriginalPresetLabel", "DynMesh | Offset Original Surface"),
			LOCTEXT("OriginalPresetTooltip", "Moves only the original surface of fractured pieces, and keeps the cut faces in their planes: the fronts of the bricks in a wall.") },
	});
}
#endif

void UPCGDynMeshOffsetSurfaceSettings::ApplyPreconfiguredSettings(const FPCGPreConfiguredSettingsInfo& PreconfiguredInfo)
{
	Super::ApplyPreconfiguredSettings(PreconfiguredInfo);
	if (PreconfiguredInfo.PreconfiguredIndex == PCGDynMeshOffsetSurfacePrivate::OffsetOriginalSurfacePreset)
	{
		Surface = EPCGUtilsDynMeshOffsetSurfaceFaces::OriginalSurface;
		UnmovedFaces = EPCGUtilsDynMeshOffsetUnmovedFaces::KeepTheirPlanes;
	}
}

#if WITH_EDITOR
FText UPCGDynMeshOffsetSurfaceSettings::GetDefaultNodeTitle() const
{
	return LOCTEXT("NodeTitle", "DynMesh | Offset Surface");
}

FText UPCGDynMeshOffsetSurfaceSettings::GetNodeTooltipText() const
{
	return LOCTEXT("NodeTooltip",
		"Grows (positive Amount) or shrinks (negative) a DynMesh by moving every vertex along its outward normal, keeping "
		"its topology. Parallel Faces keeps faces parallel and corners square, so a box grown by 10 is a box 20 bigger; "
		"Vertex Normals moves each vertex along its normal. Directions and Amount Scale limit or scale the offset per "
		"axis of the mesh's own (actor-local) space, as in Voxel | Offset Surface. Amount and Amount Scale are constants "
		"or read per input from @Data. With a DynMesh Selection or Selector, only the selected vertices move. Also takes a "
		"Geometry Collection and offsets each piece, with Amount read per bone in @Data mode; Surface limits it to the "
		"original surface or the cut faces, and Unmoved Faces set to Keep Their Planes stops the others from tilting.");
}
#endif

FPCGElementPtr UPCGDynMeshOffsetSurfaceSettings::CreateElement() const
{
	return MakeShared<FPCGDynMeshOffsetSurfaceElement>();
}

TSharedPtr<const FPCGUtilsDynMeshProcessOperation> UPCGDynMeshOffsetSurfaceSettings::CreateProcessOperation(
	FPCGContext* InContext) const
{
	TSharedPtr<FPCGUtilsDynMeshOffsetSurfaceOperation> Operation = MakeShared<FPCGUtilsDynMeshOffsetSurfaceOperation>();
	Operation->Amount = Amount;
	Operation->AmountScale = AmountScale;
	Operation->Directions = Directions;
	Operation->Mode = Mode;
	Operation->Surface = Surface;
	Operation->InternalFacesLayerName = InternalFacesLayerName;
	Operation->UnmovedFaces = UnmovedFaces;
	Operation->PlaneTolerance = PlaneTolerance;
	Operation->MaxCornerStretch = MaxCornerStretch;
	Operation->bTreatCoincidentAsOne = bTreatCoincidentAsOne;
	Operation->CoincidentTolerance = CoincidentTolerance;
	Operation->bRecomputeNormals = bRecomputeNormals;
	Operation->Limit = Limit;
	Operation->MinEdgeDistance = MinEdgeDistance;
	Operation->ThinIslands = ThinIslands;
	Operation->MinIslandSize = MinIslandSize;
	Operation->bWarnWhenLimited = bWarnWhenLimited;
	Operation->PieceContacts = PieceContacts;
	Operation->ContactSeams = ContactSeams;
	Operation->bAllowPieceOverlap = bAllowPieceOverlap;
	Operation->NeighbourGrowth = NeighbourGrowth;
	Operation->ContactDistanceTolerance = ContactDistanceTolerance;
	Operation->ContactNormalTolerance = ContactNormalTolerance;
	Operation->ContactCoverageThreshold = ContactCoverageThreshold;
	return Operation;
}

void UPCGDynMeshOffsetSurfaceSettings::Serialize(FArchive& Ar)
{
	Ar.UsingCustomVersion(FPCGUtilsCustomVersion::GUID);
	// Before the saved properties are read: older saves have no value for these, and get what the node did then. Only for
	// real loads of saved data: duplication and undo carry current values.
	if (Ar.IsLoading() && Ar.IsPersistent() && !Ar.IsTransacting() &&
		!Ar.HasAnyPortFlags(PPF_Duplicate | PPF_DuplicateForPIE) && !HasAnyFlags(RF_ClassDefaultObject) &&
		Ar.CustomVer(FPCGUtilsCustomVersion::GUID) < FPCGUtilsCustomVersion::OffsetSurfaceContactsAndLimits)
	{
		ApplyContactsAndLimitsLegacyLoadDefaults();
	}
	Super::Serialize(Ar);
}

void UPCGDynMeshOffsetSurfaceSettings::ApplyContactsAndLimitsLegacyLoadDefaults()
{
	Limit = EPCGUtilsDynMeshOffsetLimit::None;
	PieceContacts = EPCGUtilsDynMeshOffsetPieceContacts::MoveAll;
	bAllowPieceOverlap = true;
}

void FPCGUtilsDynMeshOffsetSurfaceOperation::LogIslandReport(
	const FPCGUtilsDynMeshProcessInvocation& Invocation, const FPCGUtilsDynMeshIslandReport& InReport) const
{
	const PCGDynMeshOffsetSurfacePrivate::FOffsetSurfaceReport& Report =
		static_cast<const PCGDynMeshOffsetSurfacePrivate::FOffsetSurfaceReport&>(InReport);
	const FText Input = FText::AsNumber(Invocation.InputIndex);
	if (Report.Flipped > 0 && Limit == EPCGUtilsDynMeshOffsetLimit::None)
	{
		PCGLog::LogWarningOnGraph(FText::Format(LOCTEXT("InsideOut",
			"Offset Surface (input {0}): {1} faces turned inside out, on {2} {2}|plural(one=mesh or piece,other=meshes or pieces). The offset is larger than the mesh is thick there, or than a hollow is wide; use a smaller Amount."),
			Input, FText::AsNumber(Report.Flipped), Report.Meshes), Invocation.Context);
	}
	else if (Report.Flipped > 0)
	{
		// Clamp and Weld check every face they move, so this is the limiter missing a case.
		PCGLog::LogWarningOnGraph(FText::Format(LOCTEXT("InsideOutDespiteLimit",
			"Offset Surface (input {0}): {1} faces are still inside out, on {2} {2}|plural(one=mesh or piece,other=meshes or pieces), although Limit is {3}. This is a bug in the limit; please report it with the graph."),
			Input, FText::AsNumber(Report.Flipped), Report.Meshes,
			StaticEnum<EPCGUtilsDynMeshOffsetLimit>()->GetDisplayNameTextByValue(static_cast<int64>(Limit))), Invocation.Context);
	}
	if (bWarnWhenLimited && Report.Shortened > 0)
	{
		FNumberFormattingOptions Percent;
		Percent.MaximumFractionalDigits = 1;
		const FText Where = Report.LeastLabel.IsEmpty() ? FText::GetEmpty()
			: FText::Format(LOCTEXT("LimitedWhere", " ({0})"), Report.LeastLabel);
		PCGLog::LogWarningOnGraph(FText::Format(LOCTEXT("Limited",
			"Offset Surface (input {0}): {1} shortened {2} {2}|plural(one=vertex,other=vertices) on {3} {3}|plural(one=mesh or piece,other=meshes or pieces); the least any moved was {4}% of its offset{5}."),
			Input, StaticEnum<EPCGUtilsDynMeshOffsetLimit>()->GetDisplayNameTextByValue(static_cast<int64>(Limit)),
			FText::AsNumber(Report.Shortened), FText::AsNumber(Report.MeshesShortened),
			FText::AsNumber(Report.LeastFraction * 100.0, &Percent), Where), Invocation.Context);
	}
	if (Report.IslandsKept > 0)
	{
		PCGDynMeshOffsetSurfaceInfo::Log(FText::Format(LOCTEXT("IslandsKept",
			"Offset Surface (input {0}): Weld kept {1} {1}|plural(one=island,other=islands) at Min Island Size ({2}) rather than let {1}|plural(one=it,other=them) get thinner."),
			Input, FText::AsNumber(Report.IslandsKept), FText::AsNumber(MinIslandSize)), Invocation.Context);
	}
	if (Report.IslandsThin > 0)
	{
		PCGDynMeshOffsetSurfaceInfo::Log(FText::Format(LOCTEXT("IslandsThin",
			"Offset Surface (input {0}): {1} {1}|plural(one=island was,other=islands were) already thinner than Min Island Size ({2}); Weld left {1}|plural(one=it,other=them) unchanged."),
			Input, FText::AsNumber(Report.IslandsThin), FText::AsNumber(MinIslandSize)), Invocation.Context);
	}
	if (Report.IslandsDeleted > 0)
	{
		PCGDynMeshOffsetSurfaceInfo::Log(FText::Format(LOCTEXT("IslandsDeleted",
			"Offset Surface (input {0}): Weld deleted {1} {1}|plural(one=island,other=islands) that would have been thinner than Min Island Size ({2}), and removed {3} {3}|plural(one=piece,other=pieces) left with nothing."),
			Input, FText::AsNumber(Report.IslandsDeleted), FText::AsNumber(MinIslandSize), FText::AsNumber(Report.PiecesPruned)), Invocation.Context);
	}
}

bool FPCGUtilsDynMeshOffsetSurfaceOperation::Execute(
	const FPCGUtilsDynMeshProcessInvocation& Invocation,
	FPCGUtilsDynMeshProcessOutcome& OutOutcome) const
{
	using namespace UE::Geometry;
	using namespace PCGDynMeshOffsetSurfacePrivate;

	// Only vertex positions change, so a selection that was valid on the way in is still valid on the way out.
	OutOutcome.SelectionOutcome = EPCGUtilsDynMeshProcessSelectionOutcome::Preserve;

	UDynamicMesh* TargetMesh = Invocation.MeshData ? Invocation.MeshData->GetMutableDynamicMesh() : nullptr;
	if (!TargetMesh)
	{
		PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("NoMesh",
			"Offset Surface (input {0}): the input has no DynMesh to offset."), FText::AsNumber(Invocation.InputIndex)),
			Invocation.Context);
		return false;
	}

	// The operation is shared across inputs, so per-input values are resolved into locals.
	const UPCGDynamicMeshData* Source = Invocation.SourceMeshData ? Invocation.SourceMeshData : Invocation.MeshData;
	double AmountValue = 0.0;
	FVector ScaleValue = FVector::OneVector;
	FText Error;
	if (!Amount.TryReadDataValue(Source, AmountValue, Error, LOCTEXT("AmountLabel", "Amount"), Invocation.InputIndex)
		|| !AmountScale.TryReadDataValue(Source, ScaleValue, Error, LOCTEXT("AmountScaleLabel", "Amount Scale"), Invocation.InputIndex))
	{
		PCGLog::LogErrorOnGraph(Error, Invocation.Context);
		return false;
	}

	if (!FMath::IsFinite(AmountValue))
	{
		PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("AmountNotFinite",
			"Offset Surface (input {0}): Amount is {1}; it must be a finite number."),
			FText::AsNumber(Invocation.InputIndex), FText::FromString(FString::SanitizeFloat(AmountValue))), Invocation.Context);
		return false;
	}
	for (int32 Axis = 0; Axis < 3; ++Axis)
	{
		if (!FMath::IsFinite(ScaleValue[Axis]))
		{
			PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("ScaleNotFinite",
				"Offset Surface (input {0}): Amount Scale {1} is {2}; each axis must be a finite number."),
				FText::AsNumber(Invocation.InputIndex), FText::FromString(OffsetSurfaceAxisName(Axis)),
				FText::FromString(FString::SanitizeFloat(ScaleValue[Axis]))), Invocation.Context);
			return false;
		}
	}
	const bool bParallelFaces = Mode == EPCGUtilsDynMeshOffsetMode::ParallelFaces;
	if (bParallelFaces && !(MaxCornerStretch >= 1.0))
	{
		PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("StretchTooSmall",
			"Offset Surface: Max Corner Stretch is {0}; it must be 1 or more."),
			FText::FromString(FString::SanitizeFloat(MaxCornerStretch))), Invocation.Context);
		return false;
	}
	const bool bKeepPlanes = bParallelFaces && UnmovedFaces == EPCGUtilsDynMeshOffsetUnmovedFaces::KeepTheirPlanes;
	if (bKeepPlanes && !(PlaneTolerance > 0.0 && PlaneTolerance < 90.0))
	{
		PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("PlaneToleranceRange",
			"Offset Surface: Plane Tolerance is {0}; it must be above 0 and below 90 degrees."),
			FText::FromString(FString::SanitizeFloat(PlaneTolerance))), Invocation.Context);
		return false;
	}
	if (bTreatCoincidentAsOne && !(CoincidentTolerance >= 0.0))
	{
		PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("ToleranceNegative",
			"Offset Surface: Coincident Tolerance is {0}; it must be 0 or more."),
			FText::FromString(FString::SanitizeFloat(CoincidentTolerance))), Invocation.Context);
		return false;
	}
	// A GC's pieces have these checked once for the whole input, by PreparePieceSet.
	if (Invocation.PieceIndex == INDEX_NONE)
	{
		if (Limit == EPCGUtilsDynMeshOffsetLimit::Clamp && !(MinEdgeDistance >= 0.0 && FMath::IsFinite(MinEdgeDistance)))
		{
			PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("MinEdgeDistanceRange",
				"Offset Surface (input {0}): Min Edge Distance is {1}; with Limit Clamp it must be 0 or more and finite."),
				FText::AsNumber(Invocation.InputIndex), FText::FromString(FString::SanitizeFloat(MinEdgeDistance))), Invocation.Context);
			return false;
		}
		if (Limit == EPCGUtilsDynMeshOffsetLimit::Weld && !(MinIslandSize >= 0.0 && FMath::IsFinite(MinIslandSize)))
		{
			PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("MinIslandSizeRange",
				"Offset Surface (input {0}): Min Island Size is {1}; with Limit Weld it must be 0 or more and finite."),
				FText::AsNumber(Invocation.InputIndex), FText::FromString(FString::SanitizeFloat(MinIslandSize))), Invocation.Context);
			return false;
		}
	}

	// Which faces a fracture made. Looked up before anything returns early, so a missing layer is always reported.
	int32 LayerIndex = INDEX_NONE;
	if (Surface != EPCGUtilsDynMeshOffsetSurfaceFaces::All)
	{
		if (InternalFacesLayerName.IsNone())
		{
			PCGLog::LogErrorOnGraph(LOCTEXT("NoLayerName",
				"Offset Surface: Surface is not All, but Internal Faces Layer Name is None; name the PolyGroup layer that marks the cut faces."),
				Invocation.Context);
			return false;
		}
		const FDynamicMesh3& Mesh = *TargetMesh->GetMeshPtr();
		for (int32 Index = 0; Mesh.HasAttributes() && Index < Mesh.Attributes()->NumPolygroupLayers(); ++Index)
		{
			if (Mesh.Attributes()->GetPolygroupLayer(Index)->GetName() == InternalFacesLayerName) { LayerIndex = Index; break; }
		}
		if (LayerIndex == INDEX_NONE)
		{
			PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("NoLayer",
				"Offset Surface (input {0}): Surface is not All, but the mesh has no PolyGroup layer '{1}', which says which faces a fracture made. Turn on Tag Internal Faces on GC | To DynMesh, wire the GC itself, or set Surface to All."),
				FText::AsNumber(Invocation.InputIndex), FText::FromName(InternalFacesLayerName)), Invocation.Context);
			return false;
		}
	}

	// A GC piece: what the whole input worked out before any piece ran (contacts, every piece's own amount).
	const FOffsetSurfacePieceSet* PieceSet = Invocation.PieceSet && Invocation.PieceIndex != INDEX_NONE
		? static_cast<const FOffsetSurfacePieceSet*>(Invocation.PieceSet.Get()) : nullptr;
	if (PieceSet && PieceSet->bInvalid)
	{
		return false; // Logged once for the input by PreparePieceSet.
	}

	const int32 DirectionMask = Directions & static_cast<int32>(EPCGUtilsDynMeshOffsetDirections::All);
	if (AmountValue == 0.0 || DirectionMask == 0 || ScaleValue.IsZero())
	{
		return true; // Nothing moves.
	}

	const bool bContacts = PieceSet && PieceSet->bHasContacts && PieceSet->Contacts.IsValidIndex(Invocation.PieceIndex);
	FOffsetSurfaceContactInputs ContactInputs;
	ContactInputs.PieceSet = PieceSet;
	ContactInputs.PieceIndex = Invocation.PieceIndex;
	ContactInputs.Directions = DirectionMask;
	ContactInputs.Amount = AmountValue;
	ContactInputs.Scale = ScaleValue;
	ContactInputs.bHoldUnselected = PieceContacts == EPCGUtilsDynMeshOffsetPieceContacts::HoldUnselected;
	ContactInputs.bAllowOverlap = bAllowPieceOverlap;
	ContactInputs.NeighbourGrowth = NeighbourGrowth;
	const bool bPinSeams = ContactSeams == EPCGUtilsDynMeshOffsetContactSeams::Pin;
	const double ContactToleranceRadians = FMath::DegreesToRadians(FMath::Clamp(PlaneTolerance, 0.1, 89.0));

	FGeometryScriptMeshSelection Selection;
	if (Invocation.SelectionData)
	{
		Selection.SetSelection(Invocation.SelectionData->GetSelection());
	}
	const bool bHasSelection = Invocation.SelectionData != nullptr;
	// On a piece with contacts, the corners of a seam always move as one: welded pieces still split a corner where the
	// collection had a non-manifold vertex, and a seam must not tear there.
	const bool bJoinCoincident = bTreatCoincidentAsOne || bContacts;
	const double Tolerance = bContacts ? FMath::Max(bTreatCoincidentAsOne ? CoincidentTolerance : 0.0, 1.e-4) : CoincidentTolerance;
	const double Stretch = MaxCornerStretch;
	const bool bRecompute = bRecomputeNormals;
	const int32 WantedFaces = Surface == EPCGUtilsDynMeshOffsetSurfaceFaces::CutFaces ? 2 : 1;
	const double ToleranceRadians = FMath::DegreesToRadians(PlaneTolerance);
	const EPCGUtilsDynMeshOffsetLimit LimitMode = Limit;
	PCGUtilsDisplacementLimiter::FSettings LimiterSettings;
	LimiterSettings.Mode = Limit == EPCGUtilsDynMeshOffsetLimit::Weld ? PCGUtilsDisplacementLimiter::EMode::Weld : PCGUtilsDisplacementLimiter::EMode::Clamp;
	LimiterSettings.MinEdgeDistance = MinEdgeDistance;
	LimiterSettings.WeldTolerance = FMath::Max(CoincidentTolerance, 0.0);
	LimiterSettings.ThinIslands = ThinIslands == EPCGUtilsDynMeshOffsetThinIslands::Delete
		? PCGUtilsDisplacementLimiter::EThinIslands::Delete : PCGUtilsDisplacementLimiter::EThinIslands::KeepAtMinimumSize;
	LimiterSettings.MinIslandSize = MinIslandSize;
	PCGUtilsDisplacementLimiter::FResult Limited;
	const bool bPiece = Invocation.PieceIndex != INDEX_NONE;
	bool bRemovedTriangles = false;
	int32 NumFlipped = 0;

	TargetMesh->EditMesh([&](FDynamicMesh3& Mesh)
	{
		const int32 MaxVertexID = Mesh.MaxVertexID();
		const TArray<int32> Roots = OffsetSurfaceGroupRoots(Mesh, bJoinCoincident, Tolerance);

		// Which groups move: all of them, or those with a selected vertex (a coincident group moves as one so split
		// vertices never separate; without joining, each vertex is its own group).
		TArray<bool> RootMoves;
		RootMoves.Init(!bHasSelection, MaxVertexID);
		if (bHasSelection)
		{
			bool bAny = false;
			Selection.ProcessByVertexID(Mesh, [&RootMoves, &Roots, &bAny, MaxVertexID](int32 VertexID)
			{
				if (VertexID >= 0 && VertexID < MaxVertexID)
				{
					RootMoves[Roots[VertexID]] = true;
					bAny = true;
				}
			}, false);
			if (!bAny) { return; }
		}

		// Which faces move. Follow moves vertices, so there a face only says which of them may; Keep Their Planes needs to
		// know the faces themselves.
		const FDynamicMeshPolygroupAttribute* Layer = LayerIndex != INDEX_NONE ? Mesh.Attributes()->GetPolygroupLayer(LayerIndex) : nullptr;
		TArray<bool> FaceMoves;
		if (Layer || (bKeepPlanes && bHasSelection))
		{
			FaceMoves.Init(false, Mesh.MaxTriangleID());
			const EGeometryScriptMeshSelectionType SelectionType = Selection.GetSelectionType();
			const bool bFaceSelection = SelectionType == EGeometryScriptMeshSelectionType::Triangles || SelectionType == EGeometryScriptMeshSelectionType::Polygroups;
			if (bKeepPlanes && bHasSelection && bFaceSelection)
			{
				Selection.ProcessByTriangleID(Mesh, [&FaceMoves](int32 TriangleID) { FaceMoves[TriangleID] = true; }, false);
			}
			else
			{
				for (const int32 TriangleID : Mesh.TriangleIndicesItr())
				{
					const FIndex3i Triangle = Mesh.GetTriangle(TriangleID);
					FaceMoves[TriangleID] = !bKeepPlanes || (RootMoves[Roots[Triangle.A]] && RootMoves[Roots[Triangle.B]] && RootMoves[Roots[Triangle.C]]);
				}
			}
			TArray<bool> TouchesMovingFace;
			TouchesMovingFace.Init(false, MaxVertexID);
			for (const int32 TriangleID : Mesh.TriangleIndicesItr())
			{
				FaceMoves[TriangleID] = FaceMoves[TriangleID] && (!Layer || Layer->GetValue(TriangleID) == WantedFaces);
				if (FaceMoves[TriangleID])
				{
					const FIndex3i Triangle = Mesh.GetTriangle(TriangleID);
					for (int32 Corner = 0; Corner < 3; ++Corner) { TouchesMovingFace[Roots[Triangle[Corner]]] = true; }
				}
			}
			for (int32 Root = 0; Root < MaxVertexID; ++Root)
			{
				RootMoves[Root] = RootMoves[Root] && TouchesMovingFace[Root];
			}
		}

		const TArray<FVector3d> Unit = OffsetSurfaceGroupVectors(Mesh, Roots, bParallelFaces, Stretch);

		// Keep Their Planes solves every moving group from the faces around it.
		TMap<int32, FOffsetSurfaceRim> Rims;
		if (bKeepPlanes)
		{
			for (const int32 TriangleID : Mesh.TriangleIndicesItr())
			{
				const FVector3d Normal = Mesh.GetTriNormal(TriangleID);
				if (Normal.SquaredLength() < 0.5) { continue; } // Degenerate: it has no plane.
				const FIndex3i Triangle = Mesh.GetTriangle(TriangleID);
				for (int32 Corner = 0; Corner < 3; ++Corner)
				{
					const int32 Root = Roots[Triangle[Corner]];
					if (!RootMoves[Root]) { continue; }
					FOffsetSurfaceRim& Rim = Rims.FindOrAdd(Root);
					(FaceMoves.IsEmpty() || FaceMoves[TriangleID] ? Rim.Moving : Rim.Kept).Add({Normal, Mesh.GetTriInternalAngleR(TriangleID, Corner),
						OffsetSurfaceFaceDistance(Normal, DirectionMask, AmountValue, ScaleValue)});
				}
			}
		}

		// Offsets come from the original shape only, so the order vertices move in does not matter.
		TMap<int32, FVector3d> RimOffsets;
		for (const TPair<int32, FOffsetSurfaceRim>& Rim : Rims)
		{
			RimOffsets.Add(Rim.Key, OffsetSurfaceSolveRim(Rim.Value, ToleranceRadians, Stretch));
		}

		// GC pieces: faces held by a contact (Fixed: in their plane; Held: by their own distance). Only groups that touch
		// such a face are solved again; every other group keeps the result above, bit for bit.
		TMap<int32, FVector3d> ContactOffsets;
		FOffsetSurfaceFaceRules FaceRules;
		if (bContacts)
		{
			OffsetSurfaceComputeFaceRules(Mesh, ContactInputs, FaceRules);
		}
		if (FaceRules.bAnyChanged)
		{
			TArray<bool> Touched;
			Touched.Init(false, MaxVertexID);
			for (const int32 TriangleID : Mesh.TriangleIndicesItr())
			{
				if (FaceRules.Rules[TriangleID] == EOffsetSurfaceFaceRule::Free) { continue; }
				const FIndex3i Triangle = Mesh.GetTriangle(TriangleID);
				for (int32 Corner = 0; Corner < 3; ++Corner) { Touched[Roots[Triangle[Corner]]] = true; }
			}
			struct FContactRim
			{
				FOffsetSurfaceRim Solve;       // Parallel Faces: Kept = fixed planes, Moving = the rest with their targets
				FOffsetSurfaceRim Block;       // Vertex Normals: Kept = fixed, Moving = held
				int32 NumFixed = 0;
				int32 NumMoving = 0;
			};
			TMap<int32, FContactRim> ContactRims;
			for (const int32 TriangleID : Mesh.TriangleIndicesItr())
			{
				const FVector3d Normal = Mesh.GetTriNormal(TriangleID);
				if (Normal.SquaredLength() < 0.5) { continue; }
				// Keep Their Planes: a face that Surface or the selection keeps still stays, contact or not.
				const bool bFaceMoves = !bKeepPlanes || FaceMoves.IsEmpty() || FaceMoves[TriangleID];
				EOffsetSurfaceFaceRule Rule = FaceRules.Rules[TriangleID];
				if (Rule == EOffsetSurfaceFaceRule::Held && !bFaceMoves) { Rule = EOffsetSurfaceFaceRule::Free; }
				const FIndex3i Triangle = Mesh.GetTriangle(TriangleID);
				for (int32 Corner = 0; Corner < 3; ++Corner)
				{
					const int32 Root = Roots[Triangle[Corner]];
					if (!Touched[Root] || !RootMoves[Root]) { continue; }
					FContactRim& Rim = ContactRims.FindOrAdd(Root);
					const double Angle = Mesh.GetTriInternalAngleR(TriangleID, Corner);
					if (Rule == EOffsetSurfaceFaceRule::Fixed)
					{
						Rim.Solve.Kept.Add({Normal, Angle, 0.0});
						Rim.Block.Kept.Add({Normal, Angle, 0.0});
						++Rim.NumFixed;
					}
					else if (Rule == EOffsetSurfaceFaceRule::Held)
					{
						Rim.Solve.Moving.Add({Normal, Angle, FaceRules.Targets[TriangleID]});
						Rim.Block.Moving.Add({Normal, Angle, FaceRules.Targets[TriangleID]});
						++Rim.NumMoving;
					}
					else if (bFaceMoves)
					{
						// Follow: every other face moves the rim. Keep Their Planes: the faces that move.
						Rim.Solve.Moving.Add({Normal, Angle, OffsetSurfaceFaceDistance(Normal, DirectionMask, AmountValue, ScaleValue)});
						++Rim.NumMoving;
					}
					else
					{
						Rim.Solve.Kept.Add({Normal, Angle, 0.0});
					}
				}
			}
			for (const TPair<int32, FContactRim>& Rim : ContactRims)
			{
				FVector3d Offset = FVector3d::Zero();
				// A vertex whose faces all stay does not move; with Pin, neither does one on a seam.
				if (Rim.Value.NumMoving > 0 && !(bPinSeams && Rim.Value.NumFixed > 0))
				{
					Offset = bParallelFaces
						? OffsetSurfaceSolveRim(Rim.Value.Solve, ContactToleranceRadians, Stretch)
						: OffsetSurfaceBlockVertexNormal(OffsetSurfaceMaskedOffset(Unit[Rim.Key], DirectionMask, AmountValue, ScaleValue),
							Rim.Value.Block, ContactToleranceRadians);
				}
				ContactOffsets.Add(Rim.Key, Offset);
			}
		}
		// Every group's offset, from the original shape only, so the order vertices move in does not matter.
		TArray<FVector3d> GroupOffsets;
		GroupOffsets.Init(FVector3d::Zero(), MaxVertexID);
		bool bAnyOffset = false;
		for (const int32 VertexID : Mesh.VertexIndicesItr())
		{
			const int32 Root = Roots[VertexID];
			if (Root != VertexID || !RootMoves[Root]) { continue; } // Each group once, through its root.
			const FVector3d* ContactOffset = ContactOffsets.Find(Root);
			const FVector3d* RimOffset = RimOffsets.Find(Root);
			GroupOffsets[Root] = ContactOffset ? *ContactOffset
				: (RimOffset ? *RimOffset : OffsetSurfaceMaskedOffset(Unit[Root], DirectionMask, AmountValue, ScaleValue));
			bAnyOffset |= !GroupOffsets[Root].IsZero();
		}
		if (!bAnyOffset)
		{
			return;
		}

		// Growing pieces that may not overlap: no group passes the plane of a held contact face further than that face
		// itself moves, which stops the corners next to a contact growing into the neighbour beside it.
		if (bContacts && !bAllowPieceOverlap && AmountValue > 0.0 && FaceRules.bAnyChanged)
		{
			struct FGuardFace
			{
				int32 TriangleID;
				FVector3d Point;
				FVector3d Normal;
				double Allowed;
				FAxisAlignedBox3d Bounds;
			};
			TArray<FGuardFace> GuardFaces;
			for (const int32 TriangleID : Mesh.TriangleIndicesItr())
			{
				if (FaceRules.Rules[TriangleID] == EOffsetSurfaceFaceRule::Free) { continue; }
				const FVector3d Normal = Mesh.GetTriNormal(TriangleID);
				if (Normal.SquaredLength() < 0.5) { continue; }
				FGuardFace& Face = GuardFaces.AddDefaulted_GetRef();
				Face.TriangleID = TriangleID;
				Face.Point = Mesh.GetTriCentroid(TriangleID);
				Face.Normal = Normal;
				Face.Allowed = FaceRules.Rules[TriangleID] == EOffsetSurfaceFaceRule::Fixed ? 0.0 : FMath::Max(0.0, FaceRules.Targets[TriangleID]);
				Face.Bounds = Mesh.GetTriBounds(TriangleID);
			}
			const double Reach = FMath::Abs(AmountValue) * ScaleValue.GetAbsMax() * FMath::Max(Stretch, 1.0);
			for (int32 Root = 0; Root < MaxVertexID; ++Root)
			{
				if (GroupOffsets[Root].IsZero()) { continue; }
				const FVector3d Position = Mesh.GetVertex(Root);
				FVector3d& Offset = GroupOffsets[Root];
				for (const FGuardFace& Face : GuardFaces)
				{
					if (Face.Bounds.DistanceSquared(Position) > Reach * Reach) { continue; }
					const FIndex3i Triangle = Mesh.GetTriangle(Face.TriangleID);
					if (Roots[Triangle.A] == Root || Roots[Triangle.B] == Root || Roots[Triangle.C] == Root) { continue; } // Its own rim solved it.
					FVector3d A, B, C;
					Mesh.GetTriVertices(Face.TriangleID, A, B, C);
					if (FDistPoint3Triangle3d(Position, FTriangle3d(A, B, C)).GetSquared() > Reach * Reach) { continue; }
					const double Excess = (Position + Offset - Face.Point).Dot(Face.Normal) - Face.Allowed;
					if (Excess > 0.0) { Offset -= Excess * Face.Normal; }
				}
			}
		}

		// Where every vertex ends up: as offset, or as Limit allows.
		const bool bLimit = LimitMode != EPCGUtilsDynMeshOffsetLimit::None;
		if (bLimit)
		{
			TArray<FVector3d> VertexOffsets;
			VertexOffsets.Init(FVector3d::Zero(), MaxVertexID);
			for (const int32 VertexID : Mesh.VertexIndicesItr()) { VertexOffsets[VertexID] = GroupOffsets[Roots[VertexID]]; }
			PCGUtilsDisplacementLimiter::Limit(Mesh, Roots, VertexOffsets, LimiterSettings, Limited);
		}
		TArray<TPair<int32, FVector3d>> Moves;
		TSet<int32> AffectedSet;
		for (const int32 VertexID : Mesh.VertexIndicesItr())
		{
			const FVector3d& Offset = GroupOffsets[Roots[VertexID]];
			if (Offset.IsZero()) { continue; }
			const FVector3d Position = bLimit ? Limited.Positions[VertexID] : Mesh.GetVertex(VertexID) + Offset;
			if (bLimit && Position == Mesh.GetVertex(VertexID)) { continue; }
			Moves.Emplace(VertexID, Position);
			for (const int32 TriangleID : Mesh.VtxTrianglesItr(VertexID)) { AffectedSet.Add(TriangleID); }
		}
		if (Moves.IsEmpty() && Limited.DeletedTriangles.IsEmpty())
		{
			return;
		}
		TArray<int32> Affected = AffectedSet.Array();
		TArray<FVector3d> NormalsBefore;
		NormalsBefore.Reserve(Affected.Num());
		for (const int32 TriangleID : Affected) { NormalsBefore.Add(Mesh.GetTriNormal(TriangleID)); }
		for (const TPair<int32, FVector3d>& Move : Moves)
		{
			Mesh.SetVertex(Move.Key, Move.Value);
		}
		for (int32 Index = 0; Index < Affected.Num(); ++Index)
		{
			// A face with no area has a zero normal, and is not inside out.
			NumFlipped += Mesh.GetTriNormal(Affected[Index]).Dot(NormalsBefore[Index]) < -UE_DOUBLE_KINDA_SMALL_NUMBER ? 1 : 0;
		}

		// Weld, Delete: a GC piece hides what it lost, or goes whole; a plain mesh loses the triangles.
		if (!Limited.DeletedTriangles.IsEmpty())
		{
			if (bPiece)
			{
				if (Limited.DeletedTriangles.Num() == Mesh.TriangleCount()) { OutOutcome.bRemovePiece = true; }
				else { OutOutcome.HidePieceTriangles = Limited.DeletedTriangles; }
			}
			else
			{
				for (const int32 TriangleID : Limited.DeletedTriangles) { Mesh.RemoveTriangle(TriangleID, /*bRemoveIsolatedVertices=*/true, /*bPreserveManifold=*/false); }
				Affected.RemoveAll([&Mesh](int32 TriangleID) { return !Mesh.IsTriangle(TriangleID); });
				bRemovedTriangles = true;
			}
		}

		if (!bRecompute)
		{
			return;
		}
		if (Mesh.HasAttributes() && Mesh.Attributes()->PrimaryNormals())
		{
			// Recomputes the overlay's element normals in place, so its hard edges (split elements) stay hard.
			FMeshNormals::RecomputeOverlayTriNormals(Mesh, Affected, /*bWeightByArea=*/true, /*bWeightByAngle=*/true);
		}
		if (Mesh.HasVertexNormals())
		{
			FMeshNormals::QuickComputeVertexNormalsForTriangles(Mesh, Affected);
		}
	});

	if (bRemovedTriangles)
	{
		// Triangles are gone, so an incoming selection no longer names the same elements.
		OutOutcome.SelectionOutcome = EPCGUtilsDynMeshProcessSelectionOutcome::Clear;
	}

	const TSharedRef<FOffsetSurfaceReport> Report = MakeShared<FOffsetSurfaceReport>();
	Report->Flipped = NumFlipped;
	Report->Meshes = NumFlipped > 0 ? 1 : 0;
	Report->Shortened = Limited.NumShortened;
	Report->MeshesShortened = Limited.NumShortened > 0 ? 1 : 0;
	Report->LeastFraction = Limited.LeastFraction;
	if (PieceSet && PieceSet->Labels.IsValidIndex(Invocation.PieceIndex)) { Report->LeastLabel = PieceSet->Labels[Invocation.PieceIndex]; }
	Report->IslandsKept = Limited.NumIslandsKept;
	Report->IslandsThin = Limited.NumIslandsThin;
	Report->IslandsDeleted = Limited.NumIslandsDeleted;
	Report->PiecesPruned = OutOutcome.bRemovePiece ? 1 : 0;
	if (Report->HasAnything())
	{
		// One of several runs for one input (a GC's pieces): the base adds the reports up and logs them once.
		if (Invocation.bIsIsland) { OutOutcome.IslandReport = Report; }
		else { LogIslandReport(Invocation, *Report); }
	}
	return true;
}

#undef LOCTEXT_NAMESPACE
