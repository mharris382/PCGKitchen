// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "PCGComponent.h"
#include "Data/PCGBakeSettings.h"
#include "Engine/DeveloperSettings.h"
#include "UObject/SoftObjectPtr.h"
#include "PCGUtilsSettings.generated.h"




/** What the editor's Builder preview (Inspect / Debug on Builder data) builds. */
UENUM()
enum class EPCGUtilsDynMeshBuilderPreviewMode : uint8
{
	/**
	 * One seed at the origin, unrotated, with Builder Preview Seed Size as its bounds: what DynMesh | Copy Builders
	 * builds for that seed. Scale To Fit, Justification and Padding all apply, so shapes combined from several Builders
	 * sit as they will on a real seed of that size.
	 */
	PreviewSeed UMETA(DisplayName="Fitted To Preview Seed"),

	/**
	 * No seed: what DynMesh | Copy Builders builds in No Seeds mode. Every Builder keeps its authored size at the
	 * origin and its Scale To Fit, Justification and Padding are ignored, so a shape combined from Builders that fit
	 * differently does not look like its seeded result.
	 */
	AsAuthored UMETA(DisplayName="As Authored (No Seed)")
};

/**
 * PCGKitchen's project settings: the only PCGKitchen page under Project Settings > Plugins. The DynMesh options were a
 * second page, "PCG Utils DynMesh", until 2026-12-20; values saved there (DefaultEditor.ini) are read once on load.
 */
UCLASS(Config=Game, DefaultConfig, meta=(DisplayName="PCGKitchen"))
class PCGKITCHEN_API UPCGUtilsSettings : public UDeveloperSettings
{
	GENERATED_BODY()
public:
	
	UPROPERTY(Config, EditAnywhere, Category="PCG Actor Defaults", meta = (ToolTip = "Default Save Path where PCGActors will save assets"))
	FDirectoryPath DefaultAssetSavePath = FDirectoryPath(TEXT("/Game/_Generated"));

	/** Name of the folder made beside a level for baked assets when Bake Settings use Save Folder Mode: Local Folder. */
	UPROPERTY(Config, EditAnywhere, Category="PCG Actor Defaults")
	FString LocalGeneratedFolderName = TEXT("_Generated");

	/** Save Folder Mode a new PCG Actor's Bake Settings start with. Local Folder bakes beside the level, as Modeling Mode does; Global Folder uses Default Asset Save Path. */
	UPROPERTY(Config, EditAnywhere, Category="PCG Actor Defaults")
	EPCGUtilsBakeFolderMode DefaultBakeFolderMode = EPCGUtilsBakeFolderMode::LocalFolder;
	
	UPROPERTY(Config, EditAnywhere, Category="PCG Actor Defaults", meta = (ToolTip = "Default GenerationTrigger for the PCGActor's PCG Component"))
	EPCGComponentGenerationTrigger DefaultGenerationTrigger = EPCGComponentGenerationTrigger::GenerateOnDemand;

	UPROPERTY(Config, EditAnywhere, Category="PCG Actor Defaults", meta = (ToolTip = "Default Behavior for the PCGActor's PCG Component"))
	bool bRegenerateInEditorByDefault = true;

	UPROPERTY(Config, EditAnywhere, Category="PCG Actor Defaults", meta = (ToolTip = "Default Behavior for the PCGActor's PCG Component"))
	bool bGenerateOnDropByDefault = true;
	
	UPROPERTY(Config, EditAnywhere, Category = "PCG Actor Defaults|RuntimeGeneration", meta = (ToolTip = "override default generation radii for the PCGActor's PCG Component"))
	bool bOverrideGenerationRadiiByDefault = false;

	UPROPERTY(Config, EditAnywhere, Category = "PCG Actor Defaults|RuntimeGeneration", meta = (EditCondition = "bOverrideGenerationRadiiByDefault", ToolTip = "PCGActor's PCG Component default generation radii"))
	FPCGRuntimeGenerationRadii DefaultGenerationRadii;
	
	UPROPERTY(Config,	EditAnywhere,Category = "PCG Editor",	meta = (DisplayName = "Disable PCG Editor Cache on Startup",ToolTip = "Automatically disables pcg.cache.editor.enabled when PCGUtils loads."))
	bool bAutoDisablePCGEditorCache = false;
	
	UPROPERTY(Config,	EditAnywhere,Category = "PCG Editor",	meta = (ToolTip = "If true, pcg util components that trigger automatic regeneration in the editor will only be able to regenerate if a PCGComponentProvider is implemented by the actor or a component on the actor.  Otherwise the first PCGComponent found will be used if no provider is located "))
	bool bRequirePCGComponentProviderForAutoRegeneration = false;	

	UPROPERTY(Config, EditAnywhere, Category="Data Cache", meta=(ContentDir, LongPackageName, ToolTip="Content folder used for PCG data cache assets intended to be cooked and loaded at runtime."))
	FDirectoryPath RuntimeCacheFolder = FDirectoryPath(TEXT("/Game/PCG/_DataCaches/Runtime"));

	UPROPERTY(Config, EditAnywhere, Category="Data Cache", meta=(ContentDir, LongPackageName, ToolTip="Content folder used for editor-only or offline PCG data cache assets."))
	FDirectoryPath OfflineCacheFolder = FDirectoryPath(TEXT("/Game/PCG/_DataCaches/Offline"));
	
	UPROPERTY(Config, EditAnywhere, Category="DynMesh|Brushes", meta=(DisplayName = "Default Mesh Brush Override Material", AllowedClasses="/Script/Engine.MaterialInterface"))
	TSoftObjectPtr<UMaterialInterface> StaticMeshBrushMaterial;

	/**
	 * Show a DynMesh node's main output pin as the type it will actually emit (purple Dynamic Mesh, or DynMesh
	 * Selection when Output Selection Data is on) instead of the grey union of every type the node can handle.
	 * A Builder input still turns the pin into a Builder pin. Open graphs refresh their pins when a node changes
	 * or the graph is reopened.
	 */
	UPROPERTY(Config, EditAnywhere, Category="DynMesh|Graph Editor", meta=(DisplayName="Show Concrete DynMesh Output Pin Types"))
	bool bShowConcreteOutputPinTypes = true;

	/**
	 * What the Builder preview builds when Builder data is inspected or debugged in the graph editor. As Authored (the
	 * default) shows every Builder at its own size; fitting only happens when a Builder is placed on something.
	 */
	UPROPERTY(Config, EditAnywhere, Category="DynMesh|Graph Editor", meta=(DisplayName="Builder Preview"))
	EPCGUtilsDynMeshBuilderPreviewMode BuilderPreviewMode = EPCGUtilsDynMeshBuilderPreviewMode::AsAuthored;

	/**
	 * Size of the preview seed's bounds in cm, centred on the origin. Set it to the size of the seeds the graph is
	 * realised on to see the same proportions. Each axis must be greater than 0.
	 */
	UPROPERTY(Config, EditAnywhere, Category="DynMesh|Graph Editor",
		meta=(DisplayName="Builder Preview Seed Size", ClampMin="0.01",
			EditCondition="BuilderPreviewMode == EPCGUtilsDynMeshBuilderPreviewMode::PreviewSeed"))
	FVector BuilderPreviewSeedSize = FVector(100.0);

	/**
	 * The output pin Update Builder Thumbnail reads on a PCG graph: the pin that gives the Builder (or DynMesh) drawn as
	 * the asset's thumbnail. Required: a graph without an output pin of this name gets no thumbnail, and None turns
	 * the action into an error. Out is the pin a Builder Assembly entry graph already uses.
	 */
	UPROPERTY(Config, EditAnywhere, Category="DynMesh|Thumbnails", meta=(DisplayName="Builder Thumbnail Output Pin"))
	FName BuilderThumbnailOutputPin = TEXT("Out");

	/**
	 * The input pin Update Builder Thumbnail feeds, when the graph has it: one point at the origin whose bounds are
	 * Builder Preview Seed Size, which is what a Builder Assembly gives an entry graph to fit to. Optional: a graph
	 * without the pin is run with no input, and None feeds nothing.
	 */
	UPROPERTY(Config, EditAnywhere, Category="DynMesh|Thumbnails", meta=(DisplayName="Builder Thumbnail Input Pin"))
	FName BuilderThumbnailInputPin = TEXT("In");

	/**
	 * Size of the markers drawn for selected vertices and edges when DynMesh data or a Selector is inspected or debugged.
	 * Markers are sized from the mesh's median edge length, so they stay smaller than the triangles they mark on any
	 * mesh; this multiplies that size. 1 is the default; lower it for dense meshes, raise it to find a few elements.
	 */
	UPROPERTY(Config, EditAnywhere, Category="DynMesh|Graph Editor", meta=(DisplayName="Selection Marker Scale", ClampMin="0.01", UIMax="4.0"))
	float SelectionMarkerScale = 1.0f;

	virtual FName GetCategoryName() const override { return FName("Plugins"); }
	virtual void PostInitProperties() override;

private:
	/** Reads the DynMesh options saved under the old "PCG Utils DynMesh" page when this page has no value for them. */
	void ImportLegacyDynMeshSettings();
};
