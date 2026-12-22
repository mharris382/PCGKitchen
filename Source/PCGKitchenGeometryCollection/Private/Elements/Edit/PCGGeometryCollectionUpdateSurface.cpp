// Copyright Max Harris

#include "Elements/Edit/PCGGeometryCollectionUpdateSurface.h"

#include "Data/PCGGeometryCollectionData.h"
#include "Data/PCGUtilsGeometryCollectionBones.h"
#include "Data/PCGUtilsGeometryCollectionRevisionPublisher.h"
#include "Factories/PCGUtilsGeometryCollectionSelectionFactory.h"
#include "FunctionLibraries/PCGUtilsGeometryCollectionFaceLayers.h"
#include "FunctionLibraries/PCGUtilsGeometryCollectionHelpers.h"
#include "FunctionLibraries/PCGUtilsGeometryCollectionHierarchy.h"
#include "GeometryCollection/GeometryCollection.h"
#include "PCGContext.h"
#include "PCGPin.h"
#include "PCGUtilsGeometryCollection.h"
#include "Utils/PCGLogErrors.h"

#define LOCTEXT_NAMESPACE "PCGGeometryCollectionUpdateSurface"

#if WITH_EDITOR
FText UPCGGeometryCollectionUpdateSurfaceSettings::GetDefaultNodeTitle() const
{
	return LOCTEXT("Title", "GC | Update Surface");
}

FText UPCGGeometryCollectionUpdateSurfaceSettings::GetNodeTooltipText() const
{
	return LOCTEXT("Tooltip",
		"Works out again which faces are exterior and which are interior, from the geometry as it is now. A face is "
		"interior while another piece lies against it facing the other way (the other side of its cut), and exterior "
		"once nothing does. Use it after GC | Prune or moving pieces: the faces the removed pieces used to cover become "
		"exterior.\n\n"
		"With a Selection, only the faces of the selected pieces (and the pieces under selected clusters) change; every "
		"piece can still cover them. Materials are left alone: GC | Set Materials afterwards gives each class its "
		"material. Save Previous Surface keeps the old classification in a face layer.");
}
#endif

TArray<FPCGPinProperties> UPCGGeometryCollectionUpdateSurfaceSettings::InputPinProperties() const
{
	TArray<FPCGPinProperties> Pins;
	Pins.Emplace_GetRef(PCGGeometryCollectionUpdateSurfaceConstants::CollectionInputPin,
		FPCGGeometryCollectionDataTypeInfo::AsId(), /*bAllowMultipleConnections=*/true, /*bAllowMultipleData=*/true)
		.SetRequiredPin();
	Pins.Emplace(PCGUtilsGeometryCollectionSelectionFactoryConstants::SelectionInputPin,
		FPCGUtilsGeometryCollectionSelectionFactoryDataTypeInfo::AsId(), /*bAllowMultipleConnections=*/true, /*bAllowMultipleData=*/true,
		LOCTEXT("SelectionTooltip", "Pieces whose faces are re-evaluated, with the pieces under selected clusters. Every piece can still cover them. Empty: every piece."));
	return Pins;
}

TArray<FPCGPinProperties> UPCGGeometryCollectionUpdateSurfaceSettings::OutputPinProperties() const
{
	TArray<FPCGPinProperties> Pins;
	Pins.Add(FPCGPinProperties(PCGGeometryCollectionUpdateSurfaceConstants::CollectionOutputPin,
		FPCGGeometryCollectionDataTypeInfo::AsId(), true, true));
	return Pins;
}

FPCGElementPtr UPCGGeometryCollectionUpdateSurfaceSettings::CreateElement() const
{
	return MakeShared<FPCGGeometryCollectionUpdateSurfaceElement>();
}

bool FPCGGeometryCollectionUpdateSurfaceElement::ExecuteInternal(FPCGContext* Context) const
{
	namespace Surface = PCGUtilsGeometryCollectionSurface;

	check(Context);
	const UPCGGeometryCollectionUpdateSurfaceSettings* Settings = Context->GetInputSettings<UPCGGeometryCollectionUpdateSurfaceSettings>();
	check(Settings);

	if (Settings->bSavePreviousSurface)
	{
		if (Settings->PreviousSurfaceLayerName.IsNone())
		{
			PCGLog::LogErrorOnGraph(LOCTEXT("LayerNone",
				"GC | Update Surface: Save Previous Surface is on but Previous Surface Layer Name is None. Give the layer a name, or turn Save Previous Surface off."), Context);
			return true;
		}
		if (PCGUtilsGeometryCollectionFaceLayers::IsReservedName(Settings->PreviousSurfaceLayerName))
		{
			PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("LayerReserved",
				"GC | Update Surface: Previous Surface Layer Name is '{0}', which is one of the engine's own face layers (it always shows the current classification). Pick another name."),
				FText::FromName(Settings->PreviousSurfaceLayerName)), Context);
			return true;
		}
	}

	Surface::FExposureSettings Exposure;
	Exposure.DistanceTolerance = Settings->DistanceTolerance;
	Exposure.NormalToleranceDegrees = Settings->NormalTolerance;
	Exposure.CoverageThreshold = Settings->CoverageThreshold;

	const TArray<FPCGTaggedData> Inputs = Context->InputData.GetInputsByPin(PCGGeometryCollectionUpdateSurfaceConstants::CollectionInputPin);
	for (int32 DataIndex = 0; DataIndex < Inputs.Num(); ++DataIndex)
	{
		const FPCGTaggedData& Input = Inputs[DataIndex];
		const UPCGGeometryCollectionData* InputData = Cast<const UPCGGeometryCollectionData>(Input.Data);
		if (!InputData || !InputData->HasCollection())
		{
			PCGLog::LogWarningOnGraph(FText::Format(
				LOCTEXT("InvalidInput", "GC | Update Surface: GC input {0} holds no Geometry Collection and was skipped."),
				FText::AsNumber(DataIndex)), Context);
			continue;
		}
		if (!PCGUtilsGeometryCollectionBones::ValidateInput(Context, *InputData, DataIndex))
		{
			continue;
		}

		TSharedRef<FGeometryCollection> Collection = InputData->CreateMutableCopy();
		FDataflowTransformSelection Selection;
		bool bHasSelection = false;
		{
			const FPCGUtilsGeometryCollectionSelectionEvaluationContext EvaluationContext(*InputData, *Collection);
			if (!PCGUtilsGeometryCollectionSelectionFactories::ResolveSelectionFromPin(
				Context, PCGUtilsGeometryCollectionSelectionFactoryConstants::SelectionInputPin, EvaluationContext,
				/*bRequired=*/false, Selection, bHasSelection))
			{
				continue;
			}
		}

		// The selected bones and every piece under them. Empty means every piece.
		TArray<int32> Bones;
		if (bHasSelection)
		{
			const int32 NumBones = Collection->NumElements(FGeometryCollection::TransformGroup);
			for (int32 Bone = 0; Bone < NumBones; ++Bone)
			{
				bool bChosen = false;
				for (int32 Ancestor = Bone; !bChosen && Ancestor != INDEX_NONE; Ancestor = Collection->Parent[Ancestor])
				{
					bChosen = Selection.IsValidIndex(Ancestor) && Selection.IsSelected(Ancestor);
				}
				if (bChosen && PCGUtilsGeometryCollectionHierarchy::IsPiece(*Collection, Bone))
				{
					Bones.Add(Bone);
				}
			}
			if (Bones.IsEmpty() && !Settings->bSavePreviousSurface)
			{
				// A valid, empty selection changes nothing: keep the input, and its state, as it is.
				FPCGTaggedData& Output = Context->OutputData.TaggedData.Add_GetRef(Input);
				Output.Pin = PCGGeometryCollectionUpdateSurfaceConstants::CollectionOutputPin;
				continue;
			}
		}

		if (Settings->bSavePreviousSurface)
		{
			TManagedArray<int32>& Layer = PCGUtilsGeometryCollectionFaceLayers::FindOrAdd(*Collection, Settings->PreviousSurfaceLayerName);
			for (int32 Face = 0; Face < Layer.Num(); ++Face)
			{
				Layer[Face] = 1 + static_cast<int32>(Collection->Internal[Face]);
			}
		}

		Surface::FReclassifyResult Result;
		if (!bHasSelection || !Bones.IsEmpty())
		{
			Result = Surface::ReclassifyFaces(*Collection, Exposure, Settings->Mode, Bones);
		}

		if (!Result.AnyChanged() && !Settings->bSavePreviousSurface)
		{
			// Nothing to change: the input is already right. Keeping it keeps its state, so selections still resolve.
			FPCGTaggedData& Output = Context->OutputData.TaggedData.Add_GetRef(Input);
			Output.Pin = PCGGeometryCollectionUpdateSurfaceConstants::CollectionOutputPin;
			UE_LOG(LogPCGUtilsGeometryCollection, Log, TEXT("GC | Update Surface: %d face(s) tested, none changed."), Result.NumEvaluated);
			continue;
		}

		// Face flags (and maybe a face layer) changed; no element was added, removed or moved.
		FPCGUtilsGeometryCollectionMutationResult Mutation;
		Mutation.bGeometryChanged = true;
		UPCGGeometryCollectionData* OutputData = PCGUtilsGeometryCollectionRevisionPublisher::PublishRevision(
			Context, InputData, Collection, Mutation);
		if (!OutputData)
		{
			continue;
		}

		FPCGTaggedData& Output = Context->OutputData.TaggedData.Add_GetRef(Input);
		Output.Data = OutputData;
		Output.Pin = PCGGeometryCollectionUpdateSurfaceConstants::CollectionOutputPin;

		UE_LOG(LogPCGUtilsGeometryCollection, Log,
			TEXT("GC | Update Surface: %d face(s) tested (%d exposed, %d covered); %d became exterior, %d became interior. Result %s (revision %d)"),
			Result.NumEvaluated, Result.NumExposed, Result.NumCovered, Result.NumBecameExterior, Result.NumBecameInterior,
			*PCGUtilsGeometryCollectionHelpers::DescribeCollection(*Collection), OutputData->GetRevision());
	}
	return true;
}

#undef LOCTEXT_NAMESPACE
