// Copyright Max Harris

#include "Elements/Edit/PCGGeometryCollectionMergeIntoNeighbors.h"

#include "Data/PCGGeometryCollectionData.h"
#include "Data/PCGUtilsGeometryCollectionBones.h"
#include "Data/PCGUtilsGeometryCollectionRevisionPublisher.h"
#include "Elements/Selections/PCGGeometryCollectionSelectBySize.h"
#include "Factories/PCGUtilsGeometryCollectionSelectionFactory.h"
#include "FunctionLibraries/PCGUtilsGeometryCollectionFaceLayers.h"
#include "FunctionLibraries/PCGUtilsGeometryCollectionHelpers.h"
#include "FunctionLibraries/PCGUtilsGeometryCollectionHierarchy.h"
#include "GeometryCollection/GeometryCollection.h"
#include "GeometryCollection/GeometryCollectionClusteringUtility.h"
#include "PCGContext.h"
#include "PCGPin.h"
#include "PCGUtilsFracture.h"
#include "PlanarCut.h"
#include "Utils/PCGLogErrors.h"

#define LOCTEXT_NAMESPACE "PCGGCMergeIntoNeighbors"

namespace
{
	UE::PlanarCut::ENeighborSelectionMethod MergeNeighborMethod(EPCGGeometryCollectionMergeNeighbor InNeighbor)
	{
		switch (InNeighbor)
		{
		case EPCGGeometryCollectionMergeNeighbor::LargestPiece: return UE::PlanarCut::ENeighborSelectionMethod::LargestNeighbor;
		case EPCGGeometryCollectionMergeNeighbor::NearestCenter: return UE::PlanarCut::ENeighborSelectionMethod::NearestCenter;
		default: return UE::PlanarCut::ENeighborSelectionMethod::LargestContactArea;
		}
	}

	/**
	 * Merges the pieces with the given ids until none is left or none of the rest touches anything. Returns how many remain.
	 *
	 * MergeBones keeps joining a group while its volume is under a minimum. Selected pieces are handed in with no volume and
	 * the others with at least 1, so "big enough" means "has reached a piece that was not selected", whatever the real sizes.
	 * Selected pieces that only chose each other come out as one selected piece, and the next pass takes that on.
	 */
	int32 MergeSelectedPieces(FGeometryCollection& InOutCollection, const TSet<FGuid>& InSelectedIds,
		const UPCGGeometryCollectionMergeIntoNeighborsSettings& InSettings)
	{
		while (true)
		{
			TArray<int32> Pieces;
			PCGUtilsGeometryCollectionHierarchy::GatherPieces(InOutCollection, Pieces);
			TArray<FTransform> Globals;
			PCGUtilsGeometryCollectionHelpers::ComputeGlobalTransforms(InOutCollection, Globals);

			TArray<int32> Selected;
			TArray<double> Volumes;
			Volumes.Reserve(Pieces.Num());
			for (const int32 Piece : Pieces)
			{
				if (InSelectedIds.Contains(PCGUtilsGeometryCollectionIdentity::GetBoneId(InOutCollection, Piece)))
				{
					Selected.Add(Piece);
					Volumes.Add(0.0);
				}
				else
				{
					Volumes.Add(FMath::Max(1.0, PCGUtilsGeometryCollectionSize::MeasureBone(InOutCollection, Piece, Globals[Piece],
						EPCGGeometryCollectionSizeMeasure::Volume, EPCGGeometryCollectionSizeSurfaceFaces::All)));
				}
			}
			if (Selected.IsEmpty() || Pieces.Num() < 2)
			{
				return Selected.Num();
			}

			MergeBones(InOutCollection, Pieces, Volumes, /*MinVolume=*/0.5, Selected, InSettings.bWeldPieces,
				MergeNeighborMethod(InSettings.Neighbor), /*bUseCollectionProximity=*/false, InSettings.bSameParentOnly);
			if (PCGUtilsGeometryCollectionHierarchy::CountPieces(InOutCollection) == Pieces.Num())
			{
				return Selected.Num();
			}
		}
	}
}

#if WITH_EDITOR
FText UPCGGeometryCollectionMergeIntoNeighborsSettings::GetDefaultNodeTitle() const
{
	return LOCTEXT("Title", "GC | Merge Into Neighbors");
}

FText UPCGGeometryCollectionMergeIntoNeighborsSettings::GetNodeTooltipText() const
{
	return LOCTEXT("Tooltip",
		"Merges each selected piece into a piece it touches, so the small or thin leftovers of a fracture disappear without "
		"leaving a hole. Select them with GC | Select | Slivers or GC | Select | By Size. A selected cluster means all its "
		"pieces. A piece that touches nothing it may merge into is kept, with a warning. Uses the engine's Tiny Geo merge.");
}
#endif

TArray<FPCGPinProperties> UPCGGeometryCollectionMergeIntoNeighborsSettings::InputPinProperties() const
{
	TArray<FPCGPinProperties> Pins;
	Pins.Emplace_GetRef(PCGGeometryCollectionMergeIntoNeighborsConstants::CollectionInputPin,
		FPCGGeometryCollectionDataTypeInfo::AsId(), /*bAllowMultipleConnections=*/true, /*bAllowMultipleData=*/true)
		.SetRequiredPin();
	Pins.Emplace_GetRef(PCGUtilsGeometryCollectionSelectionFactoryConstants::SelectionInputPin,
		FPCGUtilsGeometryCollectionSelectionFactoryDataTypeInfo::AsId(), /*bAllowMultipleConnections=*/false, /*bAllowMultipleData=*/false)
		.SetRequiredPin();
	return Pins;
}

TArray<FPCGPinProperties> UPCGGeometryCollectionMergeIntoNeighborsSettings::OutputPinProperties() const
{
	return {FPCGPinProperties(PCGGeometryCollectionMergeIntoNeighborsConstants::CollectionOutputPin,
		FPCGGeometryCollectionDataTypeInfo::AsId(), true, true)};
}

FPCGElementPtr UPCGGeometryCollectionMergeIntoNeighborsSettings::CreateElement() const
{
	return MakeShared<FPCGGeometryCollectionMergeIntoNeighborsElement>();
}

bool FPCGGeometryCollectionMergeIntoNeighborsElement::ExecuteInternal(FPCGContext* Context) const
{
	check(Context);
	const auto* Settings = Context->GetInputSettings<UPCGGeometryCollectionMergeIntoNeighborsSettings>();
	check(Settings);

	int32 DataIndex = INDEX_NONE;
	for (const FPCGTaggedData& Input :
		Context->InputData.GetInputsByPin(PCGGeometryCollectionMergeIntoNeighborsConstants::CollectionInputPin))
	{
		++DataIndex;
		const UPCGGeometryCollectionData* InputData = Cast<const UPCGGeometryCollectionData>(Input.Data);
		if (!InputData || !InputData->HasCollection())
		{
			PCGLog::LogWarningOnGraph(FText::Format(LOCTEXT("InvalidInput",
				"GC | Merge Into Neighbors: GC input {0} has no Geometry Collection; skipped."), FText::AsNumber(DataIndex)), Context);
			continue;
		}
		if (!PCGUtilsGeometryCollectionBones::ValidateInput(Context, *InputData, DataIndex))
		{
			continue;
		}

		TSharedRef<FGeometryCollection> Collection = InputData->CreateMutableCopy();
		FDataflowTransformSelection Selection;
		bool bHasSelection = false;
		const FPCGUtilsGeometryCollectionSelectionEvaluationContext EvaluationContext(*InputData, *Collection);
		if (!PCGUtilsGeometryCollectionSelectionFactories::ResolveSelectionFromPin(
			Context, PCGUtilsGeometryCollectionSelectionFactoryConstants::SelectionInputPin, EvaluationContext,
			/*bRequired=*/true, Selection, bHasSelection) || !bHasSelection)
		{
			continue;
		}

		// Followed by id: every pass removes bones and so renumbers the rest.
		PCGUtilsGeometryCollectionIdentity::EnsureBoneIds(*Collection);
		TSet<FGuid> SelectedIds;
		for (const int32 Bone : Selection.AsArrayValidated(*Collection))
		{
			TArray<int32> Pieces;
			PCGUtilsGeometryCollectionHierarchy::GatherPiecesUnder(*Collection, Bone, Pieces);
			for (const int32 Piece : Pieces)
			{
				SelectedIds.Add(PCGUtilsGeometryCollectionIdentity::GetBoneId(*Collection, Piece));
			}
		}

		const int32 PiecesBefore = PCGUtilsGeometryCollectionHierarchy::CountPieces(*Collection);
		int32 NumLeft = 0;
		if (!SelectedIds.IsEmpty())
		{
			// The merge rebuilds faces like a cut does, keeping only their material and flags.
			FPCGUtilsGeometryCollectionFaceLayerCarrier FaceLayers;
			FaceLayers.Begin(*Collection, NAME_None);
			NumLeft = MergeSelectedPieces(*Collection, SelectedIds, *Settings);
			FaceLayers.End(*Collection, /*InFirstNewBone=*/MAX_int32, /*InForcedInteriorMaterial=*/INDEX_NONE);
		}
		const int32 PiecesAfter = PCGUtilsGeometryCollectionHierarchy::CountPieces(*Collection);

		if (NumLeft > 0)
		{
			PCGLog::LogWarningOnGraph(FText::Format(Settings->bSameParentOnly
				? LOCTEXT("LeftSameParent", "GC | Merge Into Neighbors (GC input {0}): {1} selected piece(s) touch no other piece under the same parent bone, and were kept. Turn off Same Parent Only to merge across parents.")
				: LOCTEXT("Left", "GC | Merge Into Neighbors (GC input {0}): {1} selected piece(s) touch no other piece, and were kept."),
				FText::AsNumber(DataIndex), FText::AsNumber(NumLeft)), Context);
		}

		FPCGTaggedData& Output = Context->OutputData.TaggedData.Emplace_GetRef(Input);
		Output.Pin = PCGGeometryCollectionMergeIntoNeighborsConstants::CollectionOutputPin;
		if (PiecesAfter == PiecesBefore)
		{
			// Nothing merged: the same data goes out, so selections made from it stay valid.
			continue;
		}
		if (!Settings->bSameParentOnly)
		{
			FGeometryCollectionClusteringUtility::RemoveDanglingClusters(&Collection.Get());
		}

		UPCGGeometryCollectionData* OutputData = PCGUtilsGeometryCollectionRevisionPublisher::PublishRevision(
			Context, InputData, Collection, FPCGUtilsGeometryCollectionMutationResult::Structural());
		if (!OutputData)
		{
			Context->OutputData.TaggedData.Pop();
			continue;
		}
		Output.Data = OutputData;

		UE_LOG(LogPCGUtilsFracture, Log, TEXT("Merge GC Into Neighbors: selected %d piece(s), pieces %d -> %d, kept %d. Result %s (revision %d)"),
			SelectedIds.Num(), PiecesBefore, PiecesAfter, NumLeft,
			*PCGUtilsGeometryCollectionHelpers::DescribeCollection(*Collection), OutputData->GetRevision());
	}
	return true;
}

#undef LOCTEXT_NAMESPACE
