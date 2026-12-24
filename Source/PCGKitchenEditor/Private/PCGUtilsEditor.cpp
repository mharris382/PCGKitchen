#include "PCGUtilsEditor.h"
#include "Thumbnails/PCGUtilsBuilderThumbnails.h"
#include "PCGUtilsEditorStyle.h"
#include "PCGModule.h"
#include "PCGPin.h"
#include "Customizations/PluginCustomizations.h"
#include "DataVisualizations/PCGUtilsDynMeshDataVisualizations.h"
#include "DataVisualizations/PCGUtilsDynMeshDebugVisualization.h"
#include "DataVisualizations/PCGUtilsGeometryCollectionDataVisualizations.h"
#include "Data/Registry/PCGDataTypeRegistry.h"
#include "Factories/PCGUtilsDynMeshBuilderFactory.h"
#include "Factories/PCGUtilsDynMeshPainterFactory.h"
#include "Factories/PCGUtilsDynMeshResultSelectionFactory.h"
#include "Factories/PCGUtilsDynMeshSelectionFactory.h"
#include "Factories/PCGUtilsDynMeshVertexValueFactory.h"
#include "Factories/PCGUtilsFractureFactory.h"
#include "Factories/PCGUtilsGeometryCollectionSelectionFactory.h"
#include "Selectors/PCGVoxelSelector.h"
#include "Selectors/PCGUtilsPointSelector.h"
#include "ComponentsEditor/PCGUtilsComponentsEditor.h"
#include "Editor/UnrealEdEngine.h"
#include "UnrealEdGlobals.h"
#include "Modules/ModuleManager.h"
#include "UObject/Class.h"
#include "UObject/UObjectGlobals.h"

#define LOCTEXT_NAMESPACE "FPCGUtilsEditorModule"

void FPCGUtilsEditor::StartupModule()
{
	FPCGUtilsEditorStyle::Initialize();
	RegisterPinIcons();
	PluginCustomizations::RegisterCustomizations();
	// Content Browser: Update Builder Thumbnail on PCG graphs and graph instances.
	PCGUtilsBuilderThumbnails::RegisterMenus();
	// Debug (D) for plain DynMesh data, at the actor's full transform.
	FPCGUtilsDynMeshDebugVisualization::Register();
	// Inspect (A) / Debug (D) for DynMesh Selection data, Selectors and Builders.
	FPCGUtilsDynMeshDataVisualization::Register();
	// Inspect (A) / Debug (D) for GC data, GC Selectors and Fracture operations.
	FPCGUtilsGeometryCollectionDataVisualization::Register();

	FPCGUtilsComponentsEditor::Register();

	// Now, for an interop plugin already loaded, and again whenever a module finishes loading, for one that loads later.
	HideEngineNodes();
	ModulesChangedHandle = FModuleManager::Get().OnModulesChanged().AddLambda([this](FName, EModuleChangeReason Reason)
	{
		if (Reason == EModuleChangeReason::ModuleLoaded)
		{
			HideEngineNodes();
		}
	});
}

namespace PCGUtilsEditorHiddenNodes
{
	/**
	 * Engine nodes taken out of the PCG palette because a PCGKitchen node does the same job and the two names collide in
	 * search. Only the palette changes: the class keeps loading, so graphs that already use the node open and run as
	 * before. Nothing in the engine is edited; the class's Hidden flag is set for this editor session and cleared again
	 * when the module shuts down.
	 *
	 * - Set Materials On Dynamic Mesh (PCGGeometryScriptInterop): DynMesh | Set Material.
	 */
	static const TCHAR* const HiddenEngineNodes[] = {
		TEXT("/Script/PCGGeometryScriptInterop.PCGSetMaterialsDynamicMeshSettings"),
	};

	/** The classes this module hid, so shutdown clears only the flags it set. */
	static TArray<TWeakObjectPtr<UClass>> HiddenByPCGKitchen;
}

void FPCGUtilsEditor::HideEngineNodes()
{
	using namespace PCGUtilsEditorHiddenNodes;
	for (const TCHAR* Path : HiddenEngineNodes)
	{
		UClass* Class = FindObject<UClass>(nullptr, Path);
		if (Class && !Class->HasAnyClassFlags(CLASS_Hidden))
		{
			Class->ClassFlags |= CLASS_Hidden;
			HiddenByPCGKitchen.Add(Class);
		}
	}
}

void FPCGUtilsEditor::RestoreEngineNodes()
{
	using namespace PCGUtilsEditorHiddenNodes;
	for (const TWeakObjectPtr<UClass>& Class : HiddenByPCGKitchen)
	{
		if (UClass* Resolved = Class.Get())
		{
			Resolved->ClassFlags &= ~CLASS_Hidden;
		}
	}
	HiddenByPCGKitchen.Reset();
}

void FPCGUtilsEditor::ShutdownModule()
{
	FModuleManager::Get().OnModulesChanged().Remove(ModulesChangedHandle);
	RestoreEngineNodes();
	PluginCustomizations::UnregisterCustomizations();
	PCGUtilsBuilderThumbnails::UnregisterMenus();
	FPCGUtilsDynMeshDataVisualization::Unregister();
	FPCGUtilsDynMeshDebugVisualization::Unregister();
	FPCGUtilsGeometryCollectionDataVisualization::Unregister();
	FPCGUtilsComponentsEditor::Unregister();

	UnregisterPinIcons();
	FPCGUtilsEditorStyle::Shutdown();
}

namespace
{
	/** The Selector pin's types on a DynMesh process with a GC wired in: DynMesh Selector | GC Selector. */
	FPCGDataTypeIdentifier MixedSelectorTypes()
	{
		FPCGDataTypeIdentifier Types(FPCGUtilsDynMeshSelectionFactoryDataTypeInfo::AsId());
		Types |= FPCGDataTypeIdentifier(FPCGUtilsGeometryCollectionSelectionFactoryDataTypeInfo::AsId());
		return Types;
	}
}

void FPCGUtilsEditor::RegisterPinIcons()
{
	FPCGModule::GetMutableDataTypeRegistry().RegisterPinIconsFunction(
		FPCGUtilsDynMeshSelectionFactoryDataTypeInfo::AsId(),
		[](const FPCGDataTypeIdentifier&, const FPCGPinProperties&, const bool bIsInput)
		{
			const FSlateBrush* Brush = FPCGUtilsEditorStyle::Get().GetBrush(
				bIsInput
					? FPCGUtilsEditorStyle::SelectionFactoryInputPinIcon
					: FPCGUtilsEditorStyle::SelectionFactoryOutputPinIcon);

			return MakeTuple(Brush, Brush);
		});

	// A Bound Selector (Select | Bind, a topology Result, the Selected output) knows its geometry: the solid box, in either
	// direction and whether wired or not. It is a child of the DynMesh Selector type, and the registry puts children first,
	// so it wins over the hollow rule above; a union of bound and plain Selectors resolves to the parent (hollow).
	FPCGModule::GetMutableDataTypeRegistry().RegisterPinIconsFunction(
		FPCGUtilsDynMeshBoundSelectionFactoryDataTypeInfo::AsId(),
		[](const FPCGDataTypeIdentifier&, const FPCGPinProperties&, const bool)
		{
			const FSlateBrush* Brush = FPCGUtilsEditorStyle::Get().GetBrush(FPCGUtilsEditorStyle::BoundSelectionPinIcon);
			return MakeTuple(Brush, Brush);
		});

	FPCGModule::GetMutableDataTypeRegistry().RegisterPinIconsFunction(
		FPCGUtilsDynMeshPainterFactoryDataTypeInfo::AsId(),
		[](const FPCGDataTypeIdentifier&, const FPCGPinProperties&, const bool bIsInput)
		{
			const FSlateBrush* Brush = FPCGUtilsEditorStyle::Get().GetBrush(
				bIsInput
					? FPCGUtilsEditorStyle::PainterFactoryInputPinIcon
					: FPCGUtilsEditorStyle::PainterFactoryOutputPinIcon);
			return MakeTuple(Brush, Brush);
		});

	// A Vertex Value pin is fed by Painters and looks like a Painter pin.
	FPCGModule::GetMutableDataTypeRegistry().RegisterPinIconsFunction(
		FPCGUtilsDynMeshVertexValueFactoryDataTypeInfo::AsId(),
		[](const FPCGDataTypeIdentifier&, const FPCGPinProperties&, const bool bIsInput)
		{
			const FSlateBrush* Brush = FPCGUtilsEditorStyle::Get().GetBrush(
				bIsInput
					? FPCGUtilsEditorStyle::PainterFactoryInputPinIcon
					: FPCGUtilsEditorStyle::PainterFactoryOutputPinIcon);
			return MakeTuple(Brush, Brush);
		});

	FPCGModule::GetMutableDataTypeRegistry().RegisterPinIconsFunction(
		FPCGUtilsDynMeshBuilderFactoryDataTypeInfo::AsId(),
		[](const FPCGDataTypeIdentifier&, const FPCGPinProperties& PinProperties, const bool bIsInput)
		{
			const bool bIsMultiple =
				PinProperties.bAllowMultipleData || PinProperties.AllowsMultipleConnections();
			const FName& BrushName = bIsMultiple
				? (bIsInput
					? FPCGUtilsEditorStyle::PrimitiveFactoriesInputPinIcon
					: FPCGUtilsEditorStyle::PrimitiveFactoriesOutputPinIcon)
				: (bIsInput
					? FPCGUtilsEditorStyle::PrimitiveFactoryInputPinIcon
					: FPCGUtilsEditorStyle::PrimitiveFactoryOutputPinIcon);
			const FSlateBrush* Brush = FPCGUtilsEditorStyle::Get().GetBrush(BrushName);

			return MakeTuple(Brush, Brush);
		});

	FPCGModule::GetMutableDataTypeRegistry().RegisterPinIconsFunction(
		FPCGUtilsFractureFactoryDataTypeInfo::AsId(),
		[](const FPCGDataTypeIdentifier&, const FPCGPinProperties&, const bool bIsInput)
		{
			const FSlateBrush* Brush = FPCGUtilsEditorStyle::Get().GetBrush(
				bIsInput
					? FPCGUtilsEditorStyle::FractureFactoryInputPinIcon
					: FPCGUtilsEditorStyle::FractureFactoryOutputPinIcon);
			return MakeTuple(Brush, Brush);
		});

	FPCGModule::GetMutableDataTypeRegistry().RegisterPinIconsFunction(
		FPCGUtilsGeometryCollectionSelectionFactoryDataTypeInfo::AsId(),
		[](const FPCGDataTypeIdentifier&, const FPCGPinProperties&, const bool bIsInput)
		{
			const FSlateBrush* Brush = FPCGUtilsEditorStyle::Get().GetBrush(
				bIsInput
					? FPCGUtilsEditorStyle::GCSelectionFactoryInputPinIcon
					: FPCGUtilsEditorStyle::GCSelectionFactoryOutputPinIcon);
			return MakeTuple(Brush, Brush);
		});

	// A DynMesh process fed a GC takes DynMesh Selectors (which faces of each piece) and GC Selectors (which pieces) on
	// one Selector pin. The process base only shows that union while a GC is wired in (GetCurrentPinTypesID); PCG has no
	// icon for a union of types, so it gets its own.
	FPCGModule::GetMutableDataTypeRegistry().RegisterPinIconsFunction(
		MixedSelectorTypes(),
		[](const FPCGDataTypeIdentifier&, const FPCGPinProperties&, const bool)
		{
			const FSlateBrush* Brush = FPCGUtilsEditorStyle::Get().GetBrush(FPCGUtilsEditorStyle::MixedSelectorPinIcon);
			return MakeTuple(Brush, Brush);
		});

	// A Voxel Selector pin looks like the other selector pins.
	FPCGModule::GetMutableDataTypeRegistry().RegisterPinIconsFunction(
		FPCGVoxelSelectorDataTypeInfo::AsId(),
		[](const FPCGDataTypeIdentifier&, const FPCGPinProperties&, const bool bIsInput)
		{
			const FSlateBrush* Brush = FPCGUtilsEditorStyle::Get().GetBrush(
				bIsInput
					? FPCGUtilsEditorStyle::SelectionFactoryInputPinIcon
					: FPCGUtilsEditorStyle::SelectionFactoryOutputPinIcon);
			return MakeTuple(Brush, Brush);
		});

	// A Selector pin (the spatial selectors that belong to no domain, PCGUtilsSelectors) wears the same selector icon
	// as the DynMesh and Voxel Selector pins. Its colour stays the neutral slate PCGUtilsSelectors registers.
	FPCGModule::GetMutableDataTypeRegistry().RegisterPinIconsFunction(
		FPCGUtilsSelectorDataTypeInfo::AsId(),
		[](const FPCGDataTypeIdentifier&, const FPCGPinProperties&, const bool bIsInput)
		{
			const FSlateBrush* Brush = FPCGUtilsEditorStyle::Get().GetBrush(
				bIsInput
					? FPCGUtilsEditorStyle::SelectionFactoryInputPinIcon
					: FPCGUtilsEditorStyle::SelectionFactoryOutputPinIcon);
			return MakeTuple(Brush, Brush);
		});


	bPinIconsRegistered = true;
}

void FPCGUtilsEditor::UnregisterPinIcons()
{
	if (!bPinIconsRegistered || !FModuleManager::Get().IsModuleLoaded(TEXT("PCG")))
	{
		return;
	}

	FPCGModule::GetMutableDataTypeRegistry().UnregisterPinIconsFunction(
		FPCGUtilsDynMeshBoundSelectionFactoryDataTypeInfo::AsId());
	FPCGModule::GetMutableDataTypeRegistry().UnregisterPinIconsFunction(
		FPCGUtilsDynMeshSelectionFactoryDataTypeInfo::AsId());
	FPCGModule::GetMutableDataTypeRegistry().UnregisterPinIconsFunction(
		FPCGUtilsDynMeshBuilderFactoryDataTypeInfo::AsId());
	FPCGModule::GetMutableDataTypeRegistry().UnregisterPinIconsFunction(
		FPCGUtilsDynMeshPainterFactoryDataTypeInfo::AsId());
	FPCGModule::GetMutableDataTypeRegistry().UnregisterPinIconsFunction(
		FPCGUtilsDynMeshVertexValueFactoryDataTypeInfo::AsId());
	FPCGModule::GetMutableDataTypeRegistry().UnregisterPinIconsFunction(
		FPCGUtilsFractureFactoryDataTypeInfo::AsId());
	FPCGModule::GetMutableDataTypeRegistry().UnregisterPinIconsFunction(
		FPCGUtilsGeometryCollectionSelectionFactoryDataTypeInfo::AsId());
	FPCGModule::GetMutableDataTypeRegistry().UnregisterPinIconsFunction(
		FPCGVoxelSelectorDataTypeInfo::AsId());
	FPCGModule::GetMutableDataTypeRegistry().UnregisterPinIconsFunction(
		FPCGUtilsSelectorDataTypeInfo::AsId());
	FPCGModule::GetMutableDataTypeRegistry().UnregisterPinIconsFunction(MixedSelectorTypes());
	bPinIconsRegistered = false;
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FPCGUtilsEditor, PCGKitchenEditor)
