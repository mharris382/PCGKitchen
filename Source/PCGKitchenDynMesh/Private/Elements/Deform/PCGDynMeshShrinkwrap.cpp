// Copyright Max Harris

#include "Elements/Deform/PCGDynMeshShrinkwrap.h"

#include "Async/ParallelFor.h"
#include "Data/PCGDynamicMeshData.h"
#include "Data/PCGDynamicMeshSelectionData.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAABBTree3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "DynamicMesh/MeshNormals.h"
#include "Elements/PCGUtilsDynMeshSpaceHelpers.h"
#include "Factories/PCGUtilsDynMeshBuilderFactory.h"
#include "GameFramework/Actor.h"
#include "Intersection/IntrRay3Triangle3.h"
#include "MeshQueries.h"
#include "MeshTarget/PCGUtilsMeshTargetFunctions.h"
#include "PCGContext.h"
#include "PCGPin.h"
#include "Spatial/PointHashGrid3.h"
#include "UDynamicMesh.h"
#include "Utils/PCGLogErrors.h"

#define LOCTEXT_NAMESPACE "PCGDynMeshShrinkwrap"

const FName UPCGDynMeshShrinkwrapSettings::TargetPinLabel = TEXT("Target");

struct FPCGUtilsDynMeshShrinkwrapTarget
{
	/** The mesh the index was built on: the input data's own, or Converted. */
	const UE::Geometry::FDynamicMesh3* Mesh = nullptr;
	/** Set when the target had to be brought into another actor's space. */
	TUniquePtr<UE::Geometry::FDynamicMesh3> Converted;
	TUniquePtr<UE::Geometry::FDynamicMeshAABBTree3> Tree;
	/** The transform of the actor the target's coordinates are local to. */
	FTransform ActorTransform = FTransform::Identity;
};

namespace PCGDynMeshShrinkwrapInternal
{
	using namespace UE::Geometry;

	/** Value of a face inside the selected region in the region layer. */
	constexpr int32 RegionFace = 1;

	/** DynMesh data is local to its target actor. Without one the coordinates are taken as they are. */
	FTransform GetActorTransform(FPCGContext* Context, const UPCGDynamicMeshData* Data)
	{
		const AActor* Actor = Context ? Context->GetTargetActor(Data) : nullptr;
		return Actor ? Actor->GetActorTransform() : FTransform::Identity;
	}

	/** Target in DestinationActor's space, indexed again. */
	TSharedPtr<const FPCGUtilsDynMeshShrinkwrapTarget> ConvertTarget(const FPCGUtilsDynMeshShrinkwrapTarget& Target, const FTransform& DestinationActor)
	{
		TSharedPtr<FPCGUtilsDynMeshShrinkwrapTarget> Result = MakeShared<FPCGUtilsDynMeshShrinkwrapTarget>();
		Result->Converted = MakeUnique<FDynamicMesh3>(*Target.Mesh);
		PCGUtilsDynMeshSpaceHelpers::TransformMeshBetweenSpaces(*Result->Converted, Target.ActorTransform, DestinationActor);
		Result->Mesh = Result->Converted.Get();
		Result->Tree = MakeUnique<FDynamicMeshAABBTree3>(Result->Mesh, true);
		Result->ActorTransform = DestinationActor;
		return Result;
	}

	/** The average of the vertex's overlay normals, else its vertex normal, else the normal of the faces around it. */
	FVector3d GetProjectionNormal(const FDynamicMesh3& Mesh, int32 VertexID)
	{
		const FDynamicMeshNormalOverlay* Overlay = Mesh.HasAttributes() ? Mesh.Attributes()->PrimaryNormals() : nullptr;
		if (Overlay)
		{
			TArray<int> Elements;
			Overlay->GetVertexElements(VertexID, Elements);
			FVector3d Sum = FVector3d::Zero();
			for (const int ElementID : Elements) { Sum += FVector3d(Overlay->GetElement(ElementID)); }
			if (Normalize(Sum) > 0.0) { return Sum; }
		}
		if (Mesh.HasVertexNormals())
		{
			FVector3d Normal(Mesh.GetVertexNormal(VertexID));
			if (Normalize(Normal) > 0.0) { return Normal; }
		}
		return FMeshNormals::ComputeVertexNormal(Mesh, VertexID);
	}

	/** Gives vertices within Tolerance of each other the average of their normals. Normals is indexed by vertex ID. */
	void AverageCoincidentNormals(const FDynamicMesh3& Mesh, double Tolerance, TArray<FVector3d>& Normals)
	{
		const double Radius = FMath::Max(Tolerance, UE_DOUBLE_KINDA_SMALL_NUMBER);
		TPointHashGrid3d<int32> Grid(Radius * 2.0, INDEX_NONE);
		Grid.Reserve(Mesh.VertexCount());
		for (const int32 VertexID : Mesh.VertexIndicesItr()) { Grid.InsertPointUnsafe(VertexID, Mesh.GetVertex(VertexID)); }

		TArray<bool> Grouped;
		Grouped.Init(false, Mesh.MaxVertexID());
		TArray<int32> Group;
		for (const int32 VertexID : Mesh.VertexIndicesItr())
		{
			if (Grouped[VertexID]) { continue; }
			const FVector3d Position = Mesh.GetVertex(VertexID);
			Group.Reset();
			Grid.FindPointsInBall(Position, Radius,
				[&Mesh, &Position](const int32& Other) { return FVector3d::DistSquared(Mesh.GetVertex(Other), Position); },
				Group, [&Grouped](const int32& Other) { return Grouped[Other]; });
			Grouped[VertexID] = true;
			if (Group.Num() < 2) { continue; }
			FVector3d Sum = FVector3d::Zero();
			for (const int32 Member : Group) { Sum += Normals[Member]; }
			// Opposite normals (the two sides of a zero-thickness sheet) have no average: each keeps its own.
			const bool bHasAverage = Normalize(Sum) > 0.0;
			for (const int32 Member : Group)
			{
				if (bHasAverage) { Normals[Member] = Sum; }
				Grouped[Member] = true;
			}
		}
	}

	/** The target's surface normal at a point of a triangle; at an edge or corner, that of the faces around it. */
	FVector3d GetSurfaceNormal(const FDynamicMesh3& Mesh, int32 TriangleID, const FVector3d& Bary)
	{
		constexpr double OnEdge = 1.e-6;
		int32 NumZero = 0;
		int32 LastZero = INDEX_NONE;
		int32 Largest = 0;
		for (int32 Corner = 0; Corner < 3; ++Corner)
		{
			if (Bary[Corner] < OnEdge) { ++NumZero; LastZero = Corner; }
			if (Bary[Corner] > Bary[Largest]) { Largest = Corner; }
		}
		FVector3d Normal = FVector3d::Zero();
		if (NumZero >= 2)
		{
			// By angle, so how the faces around the corner are triangulated does not matter.
			Normal = FMeshNormals::ComputeVertexNormal(Mesh, Mesh.GetTriangle(TriangleID)[Largest], /*bWeightByArea=*/false, /*bWeightByAngle=*/true);
		}
		else if (NumZero == 1)
		{
			// Edge i of a triangle joins corners i and i + 1, so the edge opposite a corner is the next one.
			const FIndex2i Faces = Mesh.GetEdgeT(Mesh.GetTriEdges(TriangleID)[(LastZero + 1) % 3]);
			Normal = Mesh.GetTriNormal(Faces.A);
			if (Faces.B != FDynamicMesh3::InvalidID) { Normal += Mesh.GetTriNormal(Faces.B); }
		}
		if (Normalize(Normal) > 0.0) { return Normal; }
		return Mesh.GetTriNormal(TriangleID);
	}

	/** A vertex's place on the target's surface. */
	struct FSurfaceHit
	{
		FVector3d Point = FVector3d::Zero();
		FVector3d Bary = FVector3d::Zero();
		int32 TriangleID = FDynamicMesh3::InvalidID;
	};

	bool FindNearestPoint(const FPCGUtilsDynMeshShrinkwrapTarget& Target, const FVector3d& Position, double MaxDistance, FSurfaceHit& OutHit)
	{
		IMeshSpatial::FQueryOptions Options;
		if (MaxDistance > 0.0) { Options.MaxDistance = MaxDistance; }
		double DistanceSquared = 0.0;
		OutHit.TriangleID = Target.Tree->FindNearestTriangle(Position, DistanceSquared, Options);
		if (OutHit.TriangleID == FDynamicMesh3::InvalidID) { return false; }
		const FDistPoint3Triangle3d Query = TMeshQueries<FDynamicMesh3>::TriangleDistance(*Target.Mesh, OutHit.TriangleID, Position);
		OutHit.Point = Query.ClosestTrianglePoint;
		OutHit.Bary = Query.TriangleBaryCoords;
		return true;
	}

	bool FindAlongLine(const FPCGUtilsDynMeshShrinkwrapTarget& Target, const FVector3d& Position, const FVector3d& Direction,
		EPCGUtilsDynMeshShrinkwrapSide Side, double MaxDistance, FSurfaceHit& OutHit)
	{
		// Rays start a little behind the vertex, so one already on the surface finds it.
		constexpr double Back = 1.e-4;
		double Best = TNumericLimits<double>::Max();
		auto Cast = [&](const FVector3d& RayDirection)
		{
			IMeshSpatial::FQueryOptions Options;
			if (MaxDistance > 0.0) { Options.MaxDistance = MaxDistance + Back; }
			double Distance = 0.0;
			int TriangleID = FDynamicMesh3::InvalidID;
			FVector3d Bary;
			// Watertight: a ray through a shared edge (a grid over a grid) must not slip between the two faces.
			const FWatertightRay3d Ray(Position - RayDirection * Back, RayDirection);
			if (!Target.Tree->FindNearestHitTriangle(Ray, Distance, TriangleID, Bary, Options)) { return; }
			const double FromVertex = FMath::Abs(Distance - Back);
			if (FromVertex < Best)
			{
				Best = FromVertex;
				OutHit.Point = Ray.Origin + RayDirection * Distance;
				OutHit.Bary = Bary;
				OutHit.TriangleID = TriangleID;
			}
		};
		if (Side != EPCGUtilsDynMeshShrinkwrapSide::Backward) { Cast(Direction); }
		if (Side != EPCGUtilsDynMeshShrinkwrapSide::Forward) { Cast(-Direction); }
		return OutHit.TriangleID != FDynamicMesh3::InvalidID;
	}

	/** The faces of the selected region: a face selection's faces, else the faces whose three corners are selected. */
	TSet<int32> GetRegionFaces(const FPCGUtilsMeshTargetHandle& Handle, const UPCGDynamicMeshSelectionData* SelectionData, const FDynamicMesh3& Mesh)
	{
		TSet<int32> Faces;
		if (!Handle.IsSelection() || Handle.IsEmptySelectionNoOp()) { return Faces; }
		if (SelectionData && SelectionData->GetSelection().ElementType == EGeometryElementType::Face)
		{
			TArray<int32> Triangles;
			Handle.GetSelection().ConvertToMeshIndexArray(Mesh, Triangles, EGeometryScriptIndexType::Triangle);
			Faces.Append(Triangles);
			return Faces;
		}
		TSet<int32> Vertices;
		Handle.GetSelection().ProcessByVertexID(Mesh, [&Vertices](int32 VertexID) { Vertices.Add(VertexID); }, false);
		for (const int32 TriangleID : Mesh.TriangleIndicesItr())
		{
			const FIndex3i Corners = Mesh.GetTriangle(TriangleID);
			if (Vertices.Contains(Corners.A) && Vertices.Contains(Corners.B) && Vertices.Contains(Corners.C)) { Faces.Add(TriangleID); }
		}
		return Faces;
	}
}

UPCGDynMeshShrinkwrapSettings::UPCGDynMeshShrinkwrapSettings()
	: Offset(0.0, TEXT("ShrinkwrapOffset"))
	, MaxDistance(0.0, TEXT("ShrinkwrapMaxDistance"))
	, Strength(1.0, TEXT("ShrinkwrapStrength"))
{
}

#if WITH_EDITOR
FText UPCGDynMeshShrinkwrapSettings::GetDefaultNodeTitle() const
{
	return LOCTEXT("NodeTitle", "DynMesh | Shrinkwrap");
}

FText UPCGDynMeshShrinkwrapSettings::GetNodeTooltipText() const
{
	return LOCTEXT("NodeTooltip",
		"Projects the vertices of a DynMesh onto the Target DynMesh: to the nearest point, along each vertex's normal, or along a "
		"fixed direction. Offset keeps a distance from the target, Max Distance leaves far vertices where they are, and Strength "
		"moves them part of the way. With a Selection or Selector only the selected vertices move; a Feathered Selection "
		"Restoration blends the wrap into the rest. One target wraps every mesh; N targets pair with N meshes by index. Topology is kept.");
}

EPCGChangeType UPCGDynMeshShrinkwrapSettings::GetChangeTypeForProperty(FPropertyChangedEvent& PropertyChangedEvent) const
{
	EPCGChangeType ChangeType = Super::GetChangeTypeForProperty(PropertyChangedEvent);
	if (PCGUtilsDynMeshFeatherOutput::IsPinChange(PropertyChangedEvent))
	{
		// Adds or removes the Feathered pin.
		ChangeType |= EPCGChangeType::Structural;
	}
	return ChangeType;
}
#endif

FString UPCGDynMeshShrinkwrapSettings::GetAdditionalTitleInformation() const
{
	switch (Mode)
	{
	case EPCGUtilsDynMeshShrinkwrapMode::VertexNormal: return TEXT("Vertex Normal");
	case EPCGUtilsDynMeshShrinkwrapMode::FixedDirection: return TEXT("Fixed Direction");
	default: return TEXT("Nearest Point");
	}
}

FName UPCGDynMeshShrinkwrapSettings::GetRegionLayerName() const
{
	if (!RegionLayerName.IsNone()) { return RegionLayerName; }
	// Property overrides duplicate settings into the transient package. Always derive identity from the authoring node.
	const UPCGSettings* Source = OriginalSettings ? OriginalSettings : this;
	return FName(*(TEXT("PCGUtils.Shrinkwrap.") + Source->GetPathName()));
}

FName UPCGDynMeshShrinkwrapSettings::GetFeatherLayerName() const
{
	return PCGUtilsDynMeshFeatherOutput::ResolveLayerName(*this, FeatherLayerName, TEXT("Shrinkwrap"));
}

void UPCGDynMeshShrinkwrapSettings::GetSelectorOutputs(TArray<FPCGUtilsDynMeshSelectorOutputDeclaration>& OutOutputs) const
{
	FPCGUtilsDynMeshSelectorOutputDeclaration& Boundary = OutOutputs.AddDefaulted_GetRef();
	Boundary.Id = TEXT("Boundary");
	Boundary.PinLabel = TEXT("Boundary");
	Boundary.Tooltip = LOCTEXT("BoundaryOut",
		"Bound Selector: the border of the selected region, the edges between it and the rest of the mesh. Edges natively; vertices "
		"are their ends; faces those either side. Empty without a selection. The mesh's own open edges are not part of it.");
	Boundary.Settings = &BoundaryOutput;
	Boundary.Rule.AddInterface({ PCGDynMeshShrinkwrapInternal::RegionFace }, {});

	OutOutputs.Add(PCGUtilsDynMeshFeatherOutput::MakeDeclaration(FeatheredOutput, SelectionBlend, GetFeatherLayerName()));
}

TArray<FPCGPinProperties> UPCGDynMeshShrinkwrapSettings::InputPinProperties() const
{
	TArray<FPCGPinProperties> Pins = Super::InputPinProperties();
	// Mutated data first, then this required dependency, then the optional Selector (base pins: In, Selector).
	FPCGPinProperties TargetPin(TargetPinLabel, EPCGDataType::DynamicMesh, /*bAllowMultipleConnections*/ true, /*bAllowMultipleData*/ true,
		LOCTEXT("TargetPinTooltip", "The DynMesh to wrap onto. One target wraps every mesh; N targets pair with N meshes by index."));
	TargetPin.SetRequiredPin();
	Pins.Insert(MoveTemp(TargetPin), FMath::Min(1, Pins.Num()));
	return Pins;
}

FPCGElementPtr UPCGDynMeshShrinkwrapSettings::CreateElement() const
{
	return MakeShared<FPCGDynMeshShrinkwrapElement>();
}

TSharedPtr<const FPCGUtilsDynMeshProcessOperation> UPCGDynMeshShrinkwrapSettings::CreateProcessOperation(FPCGContext* InContext) const
{
	using namespace UE::Geometry;
	check(InContext);

	// Settings invariants, each on its own.
	if (Mode == EPCGUtilsDynMeshShrinkwrapMode::FixedDirection)
	{
		if (Direction.ContainsNaN())
		{
			PCGLog::LogErrorOnGraph(LOCTEXT("NonFiniteDirection", "Direction is not finite; Fixed Direction needs a finite vector."), InContext);
			return nullptr;
		}
		if (Direction.IsNearlyZero())
		{
			PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("ZeroDirection", "Direction is ({0}, {1}, {2}); Fixed Direction needs a non-zero vector."),
				FText::AsNumber(Direction.X), FText::AsNumber(Direction.Y), FText::AsNumber(Direction.Z)), InContext);
			return nullptr;
		}
	}

	const TArray<FPCGTaggedData> TargetInputs = InContext->InputData.GetInputsByPin(TargetPinLabel);
	if (TargetInputs.IsEmpty())
	{
		PCGLog::LogErrorOnGraph(LOCTEXT("NoTarget", "Target: the Target pin has no data. Connect the DynMesh to wrap onto."), InContext);
		return nullptr;
	}
	int32 MeshCount = 0;
	for (const FPCGTaggedData& Input : InContext->InputData.GetInputsByPin(GetMainInputPinLabel()))
	{
		MeshCount += (!Input.Data || !Input.Data->IsA<UPCGUtilsDynMeshBuilderFactoryData>()) ? 1 : 0;
	}
	if (TargetInputs.Num() != 1 && TargetInputs.Num() != MeshCount)
	{
		PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("TargetCountMismatch",
			"Target: the Target pin has {0} meshes but the {1} pin has {2}. Give one target for every mesh, or exactly one per mesh."),
			FText::AsNumber(TargetInputs.Num()), FText::FromName(GetMainInputPinLabel()), FText::AsNumber(MeshCount)), InContext);
		return nullptr;
	}

	TSharedPtr<FPCGUtilsDynMeshShrinkwrapOperation> Operation = MakeShared<FPCGUtilsDynMeshShrinkwrapOperation>();
	for (int32 Index = 0; Index < TargetInputs.Num(); ++Index)
	{
		const UPCGDynamicMeshData* TargetData = Cast<const UPCGDynamicMeshData>(TargetInputs[Index].Data);
		if (!TargetData)
		{
			PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("TargetNotAMesh", "Target (target {0}): received {1}, which is not DynMesh data."),
				FText::AsNumber(Index), FText::FromString(TargetInputs[Index].Data ? TargetInputs[Index].Data->GetClass()->GetName() : TEXT("null data"))), InContext);
			return nullptr;
		}
		const FDynamicMesh3* TargetMesh = TargetData->GetDynamicMesh() ? TargetData->GetDynamicMesh()->GetMeshPtr() : nullptr;
		if (!TargetMesh)
		{
			PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("TargetHasNoMesh", "Target (target {0}): the DynMesh data holds no mesh."), FText::AsNumber(Index)), InContext);
			return nullptr;
		}
		if (TargetMesh->TriangleCount() == 0)
		{
			PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("TargetEmpty", "Target (target {0}): the mesh has 0 triangles; at least one is needed to wrap onto."),
				FText::AsNumber(Index)), InContext);
			return nullptr;
		}
		// The data lives on the Target pin for the whole execution, so its mesh is read in place.
		TSharedPtr<FPCGUtilsDynMeshShrinkwrapTarget> Target = MakeShared<FPCGUtilsDynMeshShrinkwrapTarget>();
		Target->Mesh = TargetMesh;
		Target->Tree = MakeUnique<FDynamicMeshAABBTree3>(TargetMesh, true);
		Target->ActorTransform = PCGDynMeshShrinkwrapInternal::GetActorTransform(InContext, TargetData);
		Operation->Targets.Add(Target);
	}

	Operation->Mode = Mode;
	Operation->Direction = Direction.GetSafeNormal();
	Operation->DirectionSpace = DirectionSpace;
	Operation->Side = Side;
	Operation->Offset = Offset;
	Operation->MaxDistance = MaxDistance;
	Operation->Strength = Strength;
	Operation->bAverageCoincidentVertices = bAverageCoincidentVertices;
	Operation->CoincidentTolerance = CoincidentTolerance;
	Operation->bRecomputeNormals = bRecomputeNormals;
	Operation->SelectionBlend = SelectionBlend;
	if (HasEnabledSelectorOutputs()) { Operation->RegionLayerName = GetRegionLayerName(); }
	if (PCGUtilsDynMeshFeatherOutput::IsEnabled(FeatheredOutput, SelectionBlend)) { Operation->FeatherLayerName = GetFeatherLayerName(); }
	return Operation;
}

void FPCGUtilsDynMeshShrinkwrapOperation::AddToConfigCrc(FArchive& Ar) const
{
	for (const TSharedPtr<const FPCGUtilsDynMeshShrinkwrapTarget>& Target : Targets)
	{
		FTransform ActorTransform = Target->ActorTransform;
		Ar << ActorTransform;
	}
}

bool FPCGUtilsDynMeshShrinkwrapOperation::Execute(
	const FPCGUtilsDynMeshProcessInvocation& Invocation, FPCGUtilsDynMeshProcessOutcome& OutOutcome) const
{
	using namespace UE::Geometry;
	using namespace PCGDynMeshShrinkwrapInternal;

	// Vertices move; connectivity and therefore the selection survive.
	OutOutcome.SelectionOutcome = EPCGUtilsDynMeshProcessSelectionOutcome::Preserve;

	const int32 TargetIndex = Targets.Num() == 1 ? 0 : Invocation.InputIndex;
	if (!Targets.IsValidIndex(TargetIndex))
	{
		PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("NoTargetForInput", "Target (input {0}): there is no target for this input ({1} were read)."),
			FText::AsNumber(Invocation.InputIndex), FText::AsNumber(Targets.Num())), Invocation.Context);
		return false;
	}

	const UPCGDynamicMeshData* SourceData = Invocation.SourceMeshData ? Invocation.SourceMeshData : Invocation.MeshData;
	double OffsetValue = 0.0, MaxDistanceValue = 0.0, StrengthValue = 1.0;
	FText Error;
	if (!Offset.TryReadDataValue(SourceData, OffsetValue, Error, LOCTEXT("OffsetLabel", "Offset"), Invocation.InputIndex) ||
		!MaxDistance.TryReadDataValue(SourceData, MaxDistanceValue, Error, LOCTEXT("MaxDistanceLabel", "Max Distance"), Invocation.InputIndex) ||
		!Strength.TryReadDataValue(SourceData, StrengthValue, Error, LOCTEXT("StrengthLabel", "Strength"), Invocation.InputIndex))
	{
		PCGLog::LogErrorOnGraph(Error, Invocation.Context);
		return false;
	}
	if (!FMath::IsFinite(OffsetValue))
	{
		PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("NonFiniteOffset", "Offset (input {0}) is not a finite number."), FText::AsNumber(Invocation.InputIndex)), Invocation.Context);
		return false;
	}
	if (!FMath::IsFinite(MaxDistanceValue))
	{
		PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("NonFiniteMaxDistance", "Max Distance (input {0}) is not a finite number; 0 is no limit."), FText::AsNumber(Invocation.InputIndex)), Invocation.Context);
		return false;
	}
	// The details panel and @Data reads already keep these in range; an override or C++ can still set anything.
	if (MaxDistanceValue < 0.0)
	{
		PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("NegativeMaxDistance", "Max Distance (input {0}) is {1}; it must be 0 (no limit) or more."),
			FText::AsNumber(Invocation.InputIndex), FText::AsNumber(MaxDistanceValue)), Invocation.Context);
		return false;
	}
	if (!(StrengthValue >= 0.0 && StrengthValue <= 1.0))
	{
		PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("StrengthOutOfRange", "Strength (input {0}) is {1}; it must be from 0 to 1."),
			FText::AsNumber(Invocation.InputIndex), FText::AsNumber(StrengthValue)), Invocation.Context);
		return false;
	}

	FPCGUtilsMeshTargetHandle Handle = FPCGUtilsMeshTargetFunctions::CreateTargetInPlace(Invocation, EPCGUtilsMeshTargetPreparation::FullMeshCopy);
	if (!Handle.IsValid())
	{
		return false;
	}

	if (!Handle.IsEmptySelectionNoOp())
	{
		// Both meshes are local to their own target actor. Nearly always the same actor; when not, a copy of the target is
		// brought into this mesh's space, so every distance is measured in this mesh's units.
		TSharedPtr<const FPCGUtilsDynMeshShrinkwrapTarget> Target = Targets[TargetIndex];
		const FTransform MeshActor = GetActorTransform(Invocation.Context, Invocation.MeshData);
		if (!MeshActor.Equals(Target->ActorTransform, UE_DOUBLE_SMALL_NUMBER)) { Target = ConvertTarget(*Target, MeshActor); }

		FVector3d MeshDirection(Direction);
		if (Mode == EPCGUtilsDynMeshShrinkwrapMode::FixedDirection && DirectionSpace == EPCGUtilsDynMeshSpace::World)
		{
			const FTransform MeshToWorld = PCGUtilsDynMeshSpaceHelpers::ResolveMeshActorTransform(Invocation.Context, Invocation.MeshData, true);
			MeshDirection = FVector3d(MeshToWorld.InverseTransformVector(Direction));
			if (!(Normalize(MeshDirection) > 0.0))
			{
				PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("DirectionLostInMeshSpace",
					"Direction (input {0}) has no length in the mesh's coordinates: the target actor's scale is 0 along it."),
					FText::AsNumber(Invocation.InputIndex)), Invocation.Context);
				return false;
			}
		}

		const bool bWholeMesh = !Handle.IsSelection();
		int32 NumMoved = 0;
		int32 NumFound = 0;
		Handle.GetTargetMesh()->EditMesh([&](FDynamicMesh3& Mesh)
		{
			TArray<int32> Vertices;
			if (bWholeMesh)
			{
				Vertices.Reserve(Mesh.VertexCount());
				for (const int32 VertexID : Mesh.VertexIndicesItr()) { Vertices.Add(VertexID); }
			}
			else
			{
				Handle.GetSelection().ProcessByVertexID(Mesh, [&Vertices](int32 VertexID) { Vertices.Add(VertexID); }, false);
			}

			// Everything is read from the unmoved mesh first, then applied.
			TArray<FVector3d> Normals;
			if (Mode == EPCGUtilsDynMeshShrinkwrapMode::VertexNormal)
			{
				Normals.Init(FVector3d::Zero(), Mesh.MaxVertexID());
				for (const int32 VertexID : Mesh.VertexIndicesItr()) { Normals[VertexID] = GetProjectionNormal(Mesh, VertexID); }
				if (bAverageCoincidentVertices) { AverageCoincidentNormals(Mesh, CoincidentTolerance, Normals); }
			}

			TArray<FVector3d> Projected;
			Projected.SetNumUninitialized(Vertices.Num());
			TArray<bool> Found;
			Found.Init(false, Vertices.Num());
			ParallelFor(Vertices.Num(), [&](int32 Index)
			{
				const FVector3d Position = Mesh.GetVertex(Vertices[Index]);
				FSurfaceHit Hit;
				if (Mode == EPCGUtilsDynMeshShrinkwrapMode::NearestPoint)
				{
					if (!FindNearestPoint(*Target, Position, MaxDistanceValue, Hit)) { return; }
				}
				else
				{
					const FVector3d LineDirection = Mode == EPCGUtilsDynMeshShrinkwrapMode::VertexNormal ? Normals[Vertices[Index]] : MeshDirection;
					// A vertex without faces has no normal to follow.
					if (LineDirection.SquaredLength() < 0.5) { return; }
					if (!FindAlongLine(*Target, Position, LineDirection, Side, MaxDistanceValue, Hit)) { return; }
				}
				Projected[Index] = Hit.Point;
				if (OffsetValue != 0.0) { Projected[Index] += GetSurfaceNormal(*Target->Mesh, Hit.TriangleID, Hit.Bary) * OffsetValue; }
				Found[Index] = true;
			});

			NumMoved = Vertices.Num();
			for (int32 Index = 0; Index < Vertices.Num(); ++Index)
			{
				if (!Found[Index]) { continue; }
				++NumFound;
				Mesh.SetVertex(Vertices[Index], FMath::Lerp(Mesh.GetVertex(Vertices[Index]), Projected[Index], StrengthValue));
			}

			if (bRecomputeNormals && bWholeMesh)
			{
				if (Mesh.HasAttributes() && Mesh.Attributes()->PrimaryNormals())
				{
					FMeshNormals::QuickRecomputeOverlayNormals(Mesh);
				}
				else if (Mesh.HasVertexNormals())
				{
					FMeshNormals::QuickComputeVertexNormals(Mesh);
				}
			}
		}, EDynamicMeshChangeType::GeneralEdit, EDynamicMeshAttributeChangeFlags::Unknown, false);

		if (NumFound == 0 && NumMoved > 0)
		{
			PCGLog::LogWarningOnGraph(FText::Format(LOCTEXT("NothingFound",
				"Input {0}: none of the {1} vertices to wrap found the target, so nothing moved. Check Mode, Side and Max Distance, and where the target is."),
				FText::AsNumber(Invocation.InputIndex), FText::AsNumber(NumMoved)), Invocation.Context);
		}
	}

	// Composites straight back into Invocation.MeshData (CreateTargetInPlace adopted it): unselected vertices are restored,
	// selected ones take the wrapped position by their hard or feathered weight, and the weights are kept for the output.
	FPCGUtilsMeshTargetFunctions::RestoreVertexPositions(Handle, SelectionBlend, FeatherLayerName);
	if (bRecomputeNormals)
	{
		// A no-op for a whole mesh, which was recomputed above.
		FPCGUtilsMeshTargetFunctions::RecomputeSelectionAffectedNormals(Handle);
	}

	if (!RegionLayerName.IsNone())
	{
		Handle.GetTargetMesh()->EditMesh([&](FDynamicMesh3& Mesh)
		{
			const TSet<int32> Faces = GetRegionFaces(Handle, Invocation.SelectionData, Mesh);
			PCGUtilsDynMeshLayerRules::StampLayer(Mesh, RegionLayerName, [&Faces](int32 TriangleID) { return Faces.Contains(TriangleID) ? RegionFace : 0; });
		}, EDynamicMeshChangeType::GeneralEdit, EDynamicMeshAttributeChangeFlags::Unknown, false);
	}
	return true;
}

#undef LOCTEXT_NAMESPACE
