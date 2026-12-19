// Copyright Max Harris

#include "Elements/Conversion/PCGDynMeshToBounds.h"

#include "Algo/Unique.h"
#include "CompGeom/FitOrientedBox2.h"
#include "Data/PCGDynamicMeshData.h"
#include "Data/PCGDynamicMeshSelectionData.h"
#include "Data/PCGPointArrayData.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "Elements/PCGUtilsDynMeshSpaceHelpers.h"
#include "Factories/PCGUtilsDynMeshBuilderFactory.h"
#include "Helpers/PCGHelpers.h"
#include "Helpers/PCGUtilsDataDomainHelpers.h"
#include "Helpers/PCGUtilsParallelInputs.h"
#include "MeshTarget/PCGUtilsMeshTargetFunctions.h"
#include "Metadata/PCGMetadata.h"
#include "Metadata/PCGMetadataAttributeTpl.h"
#include "MinVolumeBox3.h"
#include "PCGContext.h"
#include "PCGPin.h"
#include "UDynamicMesh.h"
#include "Utils/PCGLogErrors.h"

#define LOCTEXT_NAMESPACE "PCGDynMeshToBounds"

namespace PCGUtilsDynMeshBounds
{
	using namespace UE::Geometry;

	struct FSets
	{
		TArray<int32> Parent;

		explicit FSets(int32 Num)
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
		void Join(int32 A, int32 B) { Parent[Find(A)] = Find(B); }
	};

	TArray<FIsland> FindIslands(const FDynamicMesh3& Mesh, const FGeometrySelection* Selection, bool bWhole,
		EPCGUtilsDynMeshBoundsIsland By, double NormalAngle)
	{
		const EGeometryElementType ElementType = Selection ? Selection->ElementType : EGeometryElementType::Face;

		// The elements to divide, ascending: triangle, edge or vertex IDs.
		TArray<int32> Elements;
		if (!Selection)
		{
			Elements.Reserve(Mesh.TriangleCount());
			for (const int32 TriangleID : Mesh.TriangleIndicesItr()) { Elements.Add(TriangleID); }
		}
		else
		{
			Elements.Reserve(Selection->Selection.Num());
			for (const uint64 EncodedID : Selection->Selection)
			{
				const uint32 GeometryID = FGeoSelectionID(EncodedID).GeometryID;
				if (ElementType == EGeometryElementType::Face)
				{
					if (Mesh.IsTriangle(GeometryID)) { Elements.Add(GeometryID); }
				}
				else if (ElementType == EGeometryElementType::Vertex)
				{
					if (Mesh.IsVertex(GeometryID)) { Elements.Add(GeometryID); }
				}
				else
				{
					// An edge is listed once per side, as a triangle and its side.
					const FMeshTriEdgeID TriEdge(GeometryID);
					if (Mesh.IsTriangle(TriEdge.TriangleID)) { Elements.Add(Mesh.GetTriEdge(TriEdge.TriangleID, TriEdge.TriEdgeIndex)); }
				}
			}
			Elements.Sort();
			Elements.SetNum(Algo::Unique(Elements));
		}

		const int32 MaxID = ElementType == EGeometryElementType::Face ? Mesh.MaxTriangleID() : Mesh.MaxVertexID();
		FSets Sets(bWhole ? 0 : MaxID);
		if (!bWhole && ElementType == EGeometryElementType::Edge)
		{
			for (const int32 EdgeID : Elements)
			{
				const FIndex2i Ends = Mesh.GetEdgeV(EdgeID);
				Sets.Join(Ends.A, Ends.B);
			}
		}
		else if (!bWhole)
		{
			TBitArray<> InSet(false, MaxID);
			for (const int32 ID : Elements) { InSet[ID] = true; }
			const double MinDot = FMath::Cos(FMath::DegreesToRadians(FMath::Clamp(NormalAngle, 0.0, 180.0))) - 1.e-6;
			const FDynamicMeshUVOverlay* UVs = Mesh.HasAttributes() ? Mesh.Attributes()->PrimaryUV() : nullptr;
			const FDynamicMeshMaterialAttribute* Materials = Mesh.HasAttributes() ? Mesh.Attributes()->GetMaterialID() : nullptr;
			for (const int32 EdgeID : Mesh.EdgeIndicesItr())
			{
				const FIndex2i Pair = ElementType == EGeometryElementType::Vertex ? Mesh.GetEdgeV(EdgeID) : Mesh.GetEdgeT(EdgeID);
				if (Pair.A < 0 || Pair.B < 0 || !InSet[Pair.A] || !InSet[Pair.B]) { continue; }
				bool bSeparate = false;
				if (ElementType == EGeometryElementType::Face)
				{
					switch (By)
					{
					case EPCGUtilsDynMeshBoundsIsland::Normal: bSeparate = Mesh.GetTriNormal(Pair.A).Dot(Mesh.GetTriNormal(Pair.B)) < MinDot; break;
					case EPCGUtilsDynMeshBoundsIsland::PolyGroup: bSeparate = Mesh.GetTriangleGroup(Pair.A) != Mesh.GetTriangleGroup(Pair.B); break;
					case EPCGUtilsDynMeshBoundsIsland::UV: bSeparate = UVs && UVs->IsSeamEdge(EdgeID); break;
					case EPCGUtilsDynMeshBoundsIsland::Material: bSeparate = Materials && Materials->GetValue(Pair.A) != Materials->GetValue(Pair.B); break;
					default: break;
					}
				}
				if (!bSeparate) { Sets.Join(Pair.A, Pair.B); }
			}
		}

		// Ascending elements number the islands by their lowest element.
		TArray<FIsland> Islands;
		TMap<int32, int32> IslandOfSet;
		for (const int32 ID : Elements)
		{
			const int32 Set = bWhole ? 0 : Sets.Find(ElementType == EGeometryElementType::Edge ? Mesh.GetEdgeV(ID).A : ID);
			int32* Found = IslandOfSet.Find(Set);
			FIsland& Island = Islands[Found ? *Found : IslandOfSet.Add(Set, Islands.AddDefaulted())];
			if (ElementType == EGeometryElementType::Face)
			{
				const FIndex3i Corners = Mesh.GetTriangle(ID);
				Island.Triangles.Add(ID);
				Island.Vertices.Append({Corners.A, Corners.B, Corners.C});
			}
			else if (ElementType == EGeometryElementType::Edge)
			{
				const FIndex2i Ends = Mesh.GetEdgeV(ID);
				Island.Vertices.Append({Ends.A, Ends.B});
			}
			else
			{
				Island.Vertices.Add(ID);
			}
		}
		for (FIsland& Island : Islands)
		{
			Island.Vertices.Sort();
			Island.Vertices.SetNum(Algo::Unique(Island.Vertices));
		}
		return Islands;
	}

	struct FBoxResult
	{
		FQuat Rotation = FQuat::Identity;
		FVector Center = FVector::ZeroVector;
		FVector HalfSize = FVector::ZeroVector;
		double Area = 0.0;
	};

	/** Z along Normal, X along the longer side of the smallest rectangle around Points seen along it. */
	FQuat SurfaceRotation(const TArray<FVector3d>& Points, const FVector& Normal)
	{
		const FQuat Upright = FRotationMatrix::MakeFromZ(Normal).ToQuat();
		TArray<FVector2d> Flat;
		Flat.Reserve(Points.Num());
		for (const FVector3d& Point : Points)
		{
			const FVector Local = Upright.UnrotateVector(Point - Points[0]);
			Flat.Emplace(Local.X, Local.Y);
		}
		const TOrientedBox2<double> Box = FitOrientedBox2Points<double>(Flat);
		FVector2d Longest = Box.UnitAxisX;
		if (Box.Extents.Y > Box.Extents.X * (1.0 + 1.e-6))
		{
			Longest = FVector2d(-Longest.Y, Longest.X);
		}
		if (!Longest.Normalize()) { return Upright; }
		// Either way along the line is the same box; point it the way the axis leans so the result does not flip.
		if (Longest.X < -1.e-9 || (FMath::Abs(Longest.X) <= 1.e-9 && Longest.Y < 0.0)) { Longest = -Longest; }
		return FRotationMatrix::MakeFromZX(Normal, Upright.RotateVector(FVector(Longest.X, Longest.Y, 0.0))).ToQuat();
	}

	FBoxResult ComputeBox(const FDynamicMesh3& Mesh, const FIsland& Island, const FTransform& MeshToOutput, EPCGUtilsDynMeshBoundsOrientation Orientation)
	{
		FBoxResult Result;
		TArray<FVector3d> Points;
		Points.Reserve(Island.Vertices.Num());
		for (const int32 VertexID : Island.Vertices) { Points.Add(MeshToOutput.TransformPosition(Mesh.GetVertex(VertexID))); }

		// Area-weighted normal, in output space so a scaled actor's slopes are right.
		FVector Normal = FVector::ZeroVector;
		auto AddTriangle = [&](int32 TriangleID)
		{
			FVector3d A, B, C;
			Mesh.GetTriVertices(TriangleID, A, B, C);
			A = MeshToOutput.TransformPosition(A);
			const FVector Cross = FVector::CrossProduct(MeshToOutput.TransformPosition(C) - A, MeshToOutput.TransformPosition(B) - A);
			Normal += Cross;
			return 0.5 * Cross.Length();
		};
		for (const int32 TriangleID : Island.Triangles) { Result.Area += AddTriangle(TriangleID); }
		if (Island.Triangles.IsEmpty() && Orientation != EPCGUtilsDynMeshBoundsOrientation::Mesh && Orientation != EPCGUtilsDynMeshBoundsOrientation::World)
		{
			for (const int32 VertexID : Island.Vertices) { Mesh.EnumerateVertexTriangles(VertexID, AddTriangle); }
		}
		if (MeshToOutput.GetDeterminant() < 0.0) { Normal = -Normal; }

		const FQuat MeshRotation = MeshToOutput.GetRotation();
		// A closed island's normals cancel out: it has no surface direction, so it keeps the mesh's axes.
		const FQuat Surface = Normal.Normalize(1.e-6) && Points.Num() >= 2 ? SurfaceRotation(Points, Normal) : MeshRotation;
		switch (Orientation)
		{
		case EPCGUtilsDynMeshBoundsOrientation::World: break;
		case EPCGUtilsDynMeshBoundsOrientation::Surface: Result.Rotation = Surface; break;
		case EPCGUtilsDynMeshBoundsOrientation::Smallest:
		{
			FMinVolumeBox3d Smallest;
			FOrientedBox3d Box;
			// Flat and line-shaped islands have no volume to minimise; the surface box is their smallest one.
			Result.Rotation = Surface;
			if (Points.Num() >= 4 && Smallest.Solve(Points.Num(), [&Points](int32 Index) { return Points[Index]; }, false, nullptr)
				&& Smallest.IsSolutionAvailable())
			{
				Smallest.GetResult(Box);
				if (Box.Extents.GetMin() > UE_DOUBLE_KINDA_SMALL_NUMBER)
				{
					Result.Rotation = FQuat(Box.ReparameterizedCloserToWorldFrame().Frame.Rotation);
				}
			}
			break;
		}
		default: Result.Rotation = MeshRotation; break;
		}

		// The box's own extents, whichever way it was found, so it always holds every vertex.
		FBox Local(ForceInit);
		for (const FVector3d& Point : Points) { Local += Result.Rotation.UnrotateVector(Point); }
		Result.Center = Result.Rotation.RotateVector(Local.GetCenter());
		Result.HalfSize = Local.GetExtent();
		return Result;
	}
}

#if WITH_EDITOR
FText UPCGDynMeshToBoundsSettings::GetDefaultNodeTitle() const
{
	return LOCTEXT("Title", "DynMesh | To Bounds");
}

FText UPCGDynMeshToBoundsSettings::GetNodeTooltipText() const
{
	return LOCTEXT("Tooltip",
		"Bounding boxes of a mesh, as points: one per island, or one around everything. With a Selection or a Selector only "
		"what is selected counts. Islands By can also divide the surface where its normal turns, or by PolyGroup, UV island "
		"or material. Each point sits at the box's centre with the box as its bounds, so Select | In Bounds can use it to "
		"refine a selection.");
}

TArray<FPCGPreConfiguredSettingsInfo> UPCGDynMeshToBoundsSettings::GetPreconfiguredInfo() const
{
	return PCGUtilsPaletteSearch::WithClassKeywords(this, {
		{0, LOCTEXT("Title", "DynMesh | To Bounds"),
			LOCTEXT("EntryTip", "Bounding boxes of a mesh or a selection as points, one per island or one around everything.")},
		{1, LOCTEXT("BoundTitle", "DynMesh | Bound Selector To Bounds"),
			LOCTEXT("BoundEntryTip", "To Bounds with Use Bound Selector on: the bounding boxes of what a bound Selector selects on the mesh it is bound to.")},
	});
}
#endif

void UPCGDynMeshToBoundsSettings::ApplyPreconfiguredSettings(const FPCGPreConfiguredSettingsInfo& PreconfiguredInfo)
{
	bUseBoundSelector = PreconfiguredInfo.PreconfiguredIndex == 1;
}

TArray<FPCGPinProperties> UPCGDynMeshToBoundsSettings::InputPinProperties() const
{
	TArray<FPCGPinProperties> Pins = Super::InputPinProperties();
	Pins[0] = FPCGUtilsMeshTargetFunctions::MakeMeshInputPinProperties(PCGUtilsDynMeshProcessConstants::InputPin, true, true);
	Pins[0].AllowedTypes |= FPCGDataTypeIdentifier(FPCGUtilsDynMeshBuilderFactoryDataTypeInfo::AsId());
	ApplyBoundSelectorInputPin(Pins, PCGUtilsDynMeshProcessConstants::InputPin);
	Pins[0].SetRequiredPin();
	return Pins;
}

TArray<FPCGPinProperties> UPCGDynMeshToBoundsSettings::OutputPinProperties() const
{
	TArray<FPCGPinProperties> Pins;
	Pins.Emplace(PCGPinConstants::DefaultOutputLabel, EPCGDataType::Point, true, true);
	AppendSelectorOutputPins(Pins);
	return Pins;
}

FPCGElementPtr UPCGDynMeshToBoundsSettings::CreateElement() const
{
	return MakeShared<FPCGDynMeshToBoundsElement>();
}

bool FPCGDynMeshToBoundsElement::ExecuteInternal(FPCGContext* Context) const
{
	using namespace PCGUtilsDynMeshBounds;
	TRACE_CPUPROFILER_EVENT_SCOPE(FPCGDynMeshToBoundsElement::ExecuteInternal);
	check(Context);
	const UPCGDynMeshToBoundsSettings* Settings = Context->GetInputSettings<UPCGDynMeshToBoundsSettings>();
	check(Settings);

	const FVector Padding = Settings->Padding.ComponentMax(FVector::ZeroVector);
	const TArray<FPCGUtilsDynMeshReadInput> Inputs = FPCGUtilsDynMeshProcessFunctions::GatherReadInputs(
		Context, Settings, PCGUtilsDynMeshProcessConstants::InputPin, LOCTEXT("NodeName", "DynMesh | To Bounds"), Settings->BuilderSpace);
	for (const FPCGUtilsDynMeshReadInput& Input : Inputs)
	{
		const FPCGUtilsDynMeshResolvedInput Resolved = FPCGUtilsDynMeshProcessFunctions::ResolveReadInput(Input, Settings, Context);
		const UDynamicMesh* DynamicMesh = Resolved.IsValid() ? Resolved.MeshData->GetDynamicMesh() : nullptr;
		if (!DynamicMesh)
		{
			continue;
		}
		const FDynamicMesh3& Mesh = DynamicMesh->GetMeshRef();
		const TArray<FIsland> Islands = FindIslands(Mesh, Resolved.SelectionData ? &Resolved.SelectionData->GetSelection() : nullptr,
			Settings->BoundsPer == EPCGUtilsDynMeshBoundsPer::Whole, Settings->IslandsBy, Settings->NormalAngle);
		const FTransform MeshToOutput = PCGUtilsDynMeshSpaceHelpers::ResolveMeshActorTransform(
			Context, Resolved.MeshData, Settings->bConvertWorldToLocal);

		TArray<FBoxResult> Boxes;
		Boxes.SetNum(Islands.Num());
		ParallelFor(Islands.Num(), [&](int32 Index) { Boxes[Index] = ComputeBox(Mesh, Islands[Index], MeshToOutput, Settings->Orientation); });

		UPCGPointArrayData* Points = PCGUtilsAsyncObjects::NewObject<UPCGPointArrayData>(Context);
		Points->SetNumPoints(Boxes.Num(), /*bInitializeValues=*/true);
		UPCGMetadata* Metadata = Points->MutableMetadata();
		if (Settings->bCopyDataAttributes)
		{
			PCGUtilsDataDomain::InheritDataAttributes(Resolved.MeshData, Points);
		}
		auto MakeAttribute = [&]<typename T>(FName Name, const T& Default) -> FPCGMetadataAttribute<T>*
		{
			return Name.IsNone() ? nullptr : Metadata->FindOrCreateAttribute<T>(Name, Default, /*bAllowsInterpolation=*/false, /*bOverrideParent=*/true, true);
		};
		FPCGMetadataAttribute<int32>* IndexAttribute = MakeAttribute(Settings->IslandIndexAttribute, 0);
		FPCGMetadataAttribute<int32>* CountAttribute = MakeAttribute(Settings->TriangleCountAttribute, 0);
		FPCGMetadataAttribute<double>* AreaAttribute = MakeAttribute(Settings->AreaAttribute, 0.0);

		auto Transforms = Points->GetTransformValueRange();
		auto BoundsMin = Points->GetBoundsMinValueRange();
		auto BoundsMax = Points->GetBoundsMaxValueRange();
		auto Densities = Points->GetDensityValueRange();
		auto Steepness = Points->GetSteepnessValueRange();
		auto Seeds = Points->GetSeedValueRange();
		auto Entries = Points->GetMetadataEntryValueRange();
		for (int32 Index = 0; Index < Boxes.Num(); ++Index)
		{
			const FBoxResult& Box = Boxes[Index];
			Transforms[Index] = FTransform(Box.Rotation, Box.Center);
			BoundsMax[Index] = Box.HalfSize + Padding;
			BoundsMin[Index] = -BoundsMax[Index];
			Densities[Index] = 1.0f;
			Steepness[Index] = 1.0f;
			Seeds[Index] = PCGHelpers::ComputeSeedFromPosition(Box.Center);
			Entries[Index] = Metadata->AddEntry();
			if (IndexAttribute) { IndexAttribute->SetValue(Entries[Index], Index); }
			if (CountAttribute) { CountAttribute->SetValue(Entries[Index], Islands[Index].Triangles.Num()); }
			if (AreaAttribute) { AreaAttribute->SetValue(Entries[Index], Box.Area); }
		}
		if (Settings->bWriteMeshID)
		{
			PCGUtilsDynMeshIdentity::Stamp(*Points, *Resolved.MeshData, Settings->Identity, /*bTopologyChanged=*/false);
		}

		FPCGTaggedData& Output = Context->OutputData.TaggedData.Emplace_GetRef(Input.Tagged);
		Output.Data = Points;
		Output.Pin = PCGPinConstants::DefaultOutputLabel;
	}
	return true;
}

#undef LOCTEXT_NAMESPACE
