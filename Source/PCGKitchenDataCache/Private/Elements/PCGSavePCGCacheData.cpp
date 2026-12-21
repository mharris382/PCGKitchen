#include "Elements/PCGSavePCGCacheData.h"

#include "PCGComponent.h"
#include "PCGContext.h"
#include "PCGDataCacheComponent.h"
#include "PCGUtilsDataCacheExporter.h"
#include "PCGUtilsDataCacheHelpers.h"
#include "PCGModule.h"
#include "Data/PCGDynamicMeshData.h"
#include "Materials/MaterialInstance.h"
#include "Materials/MaterialInterface.h"

#if WITH_EDITOR
#include "PCGAssetExporter.h"
#include "PCGAssetExporterUtils.h"
#endif

#define LOCTEXT_NAMESPACE "PCGSavePCGCacheData"

namespace PCGSavePCGCacheDataLocals
{
	/** The first material up the instance chain that is a saved asset, or null when there is none. */
	UMaterialInterface* NearestAssetMaterial(UMaterialInterface* Material)
	{
		while (Material && !Material->IsAsset())
		{
			const UMaterialInstance* Instance = Cast<UMaterialInstance>(Material);
			Material = Instance ? Instance->Parent.Get() : nullptr;
		}
		return Material;
	}

	/**
	 * A cache asset can only reference other assets. DynMesh data often carries a material that lives in a level - the
	 * dynamic material instance an actor makes for itself - and SavePackage refuses the whole asset over it. Replace
	 * each such material with the nearest saved material up its instance chain, on a copy so the graph's data is not
	 * changed, and say which slot changed.
	 */
	const UPCGData* WithSaveableMaterials(const UPCGData* Data, int32 InputIndex, FPCGContext* Context)
	{
		const UPCGDynamicMeshData* MeshData = Cast<UPCGDynamicMeshData>(Data);
		if (!MeshData)
		{
			return Data;
		}
		const TArray<TObjectPtr<UMaterialInterface>>& Materials = MeshData->GetMaterials();
		TArray<UMaterialInterface*> Saveable;
		bool bChanged = false;
		for (int32 Slot = 0; Slot < Materials.Num(); ++Slot)
		{
			UMaterialInterface* Material = Materials[Slot];
			UMaterialInterface* Replacement = NearestAssetMaterial(Material);
			Saveable.Add(Replacement);
			if (Replacement == Material)
			{
				continue;
			}
			bChanged = true;
			const FText Owner = FText::FromString(Material->GetOutermostObject() ? Material->GetOutermostObject()->GetName() : FString());
			if (Replacement)
			{
				PCGLog::LogWarningOnGraph(FText::Format(LOCTEXT("MaterialReplaced",
					"Input {0} (DynMesh), material slot {1}: '{2}' lives in '{3}', not in an asset, so a cache asset cannot "
					"reference it. The cache stores its parent material '{4}' instead."),
					FText::AsNumber(InputIndex), FText::AsNumber(Slot), FText::FromString(Material->GetName()), Owner,
					FText::FromString(Replacement->GetPathName())), Context);
			}
			else
			{
				PCGLog::LogWarningOnGraph(FText::Format(LOCTEXT("MaterialCleared",
					"Input {0} (DynMesh), material slot {1}: '{2}' lives in '{3}', not in an asset, and no material up its "
					"instance chain is an asset, so the cache stores no material in that slot."),
					FText::AsNumber(InputIndex), FText::AsNumber(Slot), FText::FromString(Material->GetName()), Owner), Context);
			}
		}
		if (!bChanged)
		{
			return Data;
		}
		UPCGDynamicMeshData* Copy = CastChecked<UPCGDynamicMeshData>(MeshData->DuplicateData(Context));
		Copy->SetMaterials(MoveTemp(Saveable));
		return Copy;
	}
}

UPCGSavePCGCacheDataSettings::UPCGSavePCGCacheDataSettings()
{
	Pins = Super::InputPinProperties();
}

#if WITH_EDITOR
FText UPCGSavePCGCacheDataSettings::GetDefaultNodeTitle() const
{
	return LOCTEXT("NodeTitle", "Save PCG Cache Data");
}

FText UPCGSavePCGCacheDataSettings::GetNodeTooltipText() const
{
	return LOCTEXT("NodeTooltip", "Saves the complete input data collection to this actor's deterministic PCG data cache asset. The input data passes through unchanged.");
}
#endif

TArray<FPCGPinProperties> UPCGSavePCGCacheDataSettings::InputPinProperties() const
{
	return Pins;
}

TArray<FPCGPinProperties> UPCGSavePCGCacheDataSettings::OutputPinProperties() const
{
	return { FPCGPinProperties(PCGPinConstants::DefaultOutputLabel, EPCGDataType::Any) };
}

FPCGElementPtr UPCGSavePCGCacheDataSettings::CreateElement() const
{
	return MakeShared<FPCGSavePCGCacheDataElement>();
}

bool FPCGSavePCGCacheDataElement::ExecuteInternal(FPCGContext* Context) const
{
	check(Context);
	const UPCGSavePCGCacheDataSettings* Settings = Context->GetInputSettings<UPCGSavePCGCacheDataSettings>();
	check(Settings);

	FPCGDataCollection CollectionToSave;
	const TArray<FPCGPinProperties> InputPins = Settings->InputPinProperties();
	for (const FPCGTaggedData& Input : Context->InputData.TaggedData)
	{
		if (InputPins.ContainsByPredicate([&Input](const FPCGPinProperties& Pin) { return Input.Pin == Pin.Label; }))
		{
			FPCGTaggedData& Saved = CollectionToSave.TaggedData.Add_GetRef(Input);
#if WITH_EDITOR
			Saved.Data = PCGSavePCGCacheDataLocals::WithSaveableMaterials(Input.Data, CollectionToSave.TaggedData.Num() - 1, Context);
#endif
			FPCGTaggedData& Output = Context->OutputData.TaggedData.Add_GetRef(Input);
			Output.Pin = PCGPinConstants::DefaultOutputLabel;
		}
	}

#if !WITH_EDITOR
	PCGE_LOG_C(Warning, GraphAndLog, Context, LOCTEXT("PackagedNoOp", "Save PCG Cache Data is editor-only and is a no-op in packaged builds."));
	return true;
#else
	const IPCGGraphExecutionSource* ExecutionSource = Context->ExecutionSource.Get();
	AActor* SourceActor = ExecutionSource ? ExecutionSource->GetExecutionState().GetTypedTarget<AActor>() : nullptr;
	if (!SourceActor)
	{
		PCGE_LOG_C(Error, GraphAndLog, Context, LOCTEXT("NoSourceActor", "Unable to resolve the source actor for this cache save."));
		return true;
	}

	bool bFoundMultiple = false;
	UPCGDataCacheComponent* CacheComponent = PCGUtilsDataCacheHelpers::FindSingleCacheComponent(SourceActor, bFoundMultiple);
	if (bFoundMultiple)
	{
		PCGE_LOG_C(Error, GraphAndLog, Context, LOCTEXT("MultipleComponents", "The source actor has multiple PCG Data Cache components; exactly one is required."));
		return true;
	}
	if (!CacheComponent)
	{
		PCGE_LOG_C(Error, GraphAndLog, Context, LOCTEXT("MissingComponent", "The source actor does not have a PCG Data Cache component."));
		return true;
	}

	if (!CacheComponent->UsesCache(Settings->SaveTargetCache))
	{
		PCGE_LOG_C(Warning, GraphAndLog, Context, LOCTEXT("DisabledCache", "The selected cache target is disabled on the PCG Data Cache component."));
		return true;
	}

	FString PackageName;
	FSoftObjectPath ObjectPath;
	FText PathError;
	if (!PCGUtilsDataCacheHelpers::BuildAssetPath(Settings->SaveTargetCache, CacheComponent->CacheSaveName, PackageName, ObjectPath, PathError))
	{
		PCGE_LOG_C(Error, GraphAndLog, Context, FText::Format(LOCTEXT("BadPath", "Cannot save the PCG cache: {0}"), PathError));
		return true;
	}

	UPCGUtilsDataCacheExporter* Exporter = NewObject<UPCGUtilsDataCacheExporter>();
	Exporter->Data = MoveTemp(CollectionToSave);
	Exporter->AssetDescription = CacheComponent->CacheDescription.ToString();
	Exporter->AssetColor = CacheComponent->CacheColor;

	FPCGAssetExporterParameters Parameters;
	Parameters.bOpenSaveDialog = false;
	Parameters.bSaveOnExportEnded = true;
	Parameters.AssetPath = FPackageName::GetLongPackagePath(PackageName);
	Parameters.AssetName = CacheComponent->CacheSaveName.ToString();

	const UPackage* SavedPackage = UPCGAssetExporterUtils::CreateAsset(Exporter, Parameters, Context);
	if (!SavedPackage)
	{
		PCGE_LOG_C(Error, GraphAndLog, Context, FText::Format(LOCTEXT("SaveFailed", "Failed to save PCG cache asset '{0}'."), FText::FromString(ObjectPath.ToString())));
	}
	else if (SavedPackage->IsDirty())
	{
		// CreateAsset returns the package even when writing it to disk fails; a failed save leaves it dirty.
		PCGE_LOG_C(Error, GraphAndLog, Context, FText::Format(LOCTEXT("WriteFailed", "PCG cache asset '{0}' was created but could not be written to disk. A cache asset can only reference other assets; the Output Log's LogSavePackage 'Invalid Reference Diagnostics' names the object that is not one."), FText::FromString(ObjectPath.ToString())));
	}
	else
	{
		PCGE_LOG_C(Log, LogOnly, Context, FText::Format(LOCTEXT("SaveSucceeded", "Saved PCG cache asset '{0}'."), FText::FromString(ObjectPath.ToString())));
	}

	return true;
#endif
}

#undef LOCTEXT_NAMESPACE
