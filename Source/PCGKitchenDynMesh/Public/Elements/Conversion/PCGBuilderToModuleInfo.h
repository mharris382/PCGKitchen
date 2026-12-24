// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"
#include "PCGSettings.h"
#include "PCGUtilsDynMeshNodeColor.h"
#include "PCGUtilsSettingsBase.h"
#include "PCGUtilsSettingsCategories.h"

#include "PCGBuilderToModuleInfo.generated.h"

/** What Builder | To Module Info gives: a module table for the engine's grammar nodes, or the Builders with the info on them. */
UENUM()
enum class EPCGUtilsBuilderModuleInfoOutput : uint8
{
	/**
	 * One attribute set with a row per Builder (Symbol, Size, Scalable, and a path to the Builder), for the Modules Info
	 * pin of Subdivide Segment, Subdivide Spline or Duplicate Cross Sections. Palette: Builder | To Module Info.
	 */
	ModuleInfo UMETA(DisplayName="Module Info"),

	/**
	 * The Builders themselves, with the same values written to their @Data, to be read later by a To Module Info node.
	 * Palette: Builder | Set Module Info.
	 */
	Builders UMETA(DisplayName="Builders")
};

/** The axes a Builder is measured along. Several give one Size and one Scalable attribute per axis. */
UENUM(meta=(Bitflags, UseEnumValuesAsMaskValuesInEditor="true"))
enum class EPCGUtilsModuleAxes : uint8
{
	None = 0 UMETA(Hidden),
	X = 1 << 0,
	Y = 1 << 1,
	Z = 1 << 2
};
ENUM_CLASS_FLAGS(EPCGUtilsModuleAxes)

/** Where a module's size comes from when the Builder carries none. */
UENUM()
enum class EPCGUtilsBuilderModuleSizeSource : uint8
{
	/** The Builder's own length on the axis, plus the padding its fitting takes off the seed box. */
	FromBuilder UMETA(DisplayName="From Builder"),
	/** Fixed Size, whatever the Builder's mesh measures. */
	Fixed
};

/** How a merged Builder, whose parts are each fitted on their own, gets one size. */
UENUM()
enum class EPCGUtilsBuilderModuleMergedSize : uint8
{
	/** The longest part. Size is a minimum, so every part then fits in the module. */
	Longest,
	/** The shortest part. */
	Shortest,
	/** The parts' average. */
	Average,
	/** The first merged part, whatever the others measure. Its Scalable is also the module's. */
	First
};

/** Whether a module may stretch. */
UENUM()
enum class EPCGUtilsBuilderModuleScalable : uint8
{
	/** On when the Builder's fitting fills that axis (Scale To Fit: Fill). For a merged Builder, when any part does. */
	FromFitting UMETA(DisplayName="From Fitting"),
	/** Always on. */
	On,
	/** Always off. */
	Off
};

/**
 * Builder | To Module Info and Builder | Set Module Info: describes Builders to the engine's grammar nodes.
 *
 * To Module Info gives the attribute set Subdivide Segment, Subdivide Spline and Duplicate Cross Sections read as their
 * Modules Info: one row per Builder with its Symbol, its Size and Scalable along each chosen axis, and a Soft Object Path
 * to the Builder. With Forward Attributes From Modules Info on, every point the grammar makes carries that path, and
 * DynMesh | Copy Builders in Builder On Points mode places the right Builder on each point with no Builder pin.
 *
 * Set Module Info writes the same values to each Builder's @Data instead, so a Builder can carry its own Symbol and
 * size wherever it goes. With Preserve Module Info on (the default) both read those @Data values back first, and only
 * work out what a Builder does not already carry. Any attribute node can also set or remove them on a Builder.
 */
UCLASS(BlueprintType, ClassGroup=(Procedural), Category="PCGUtils|DynMesh",
	meta=(Keywords="DynMesh Builder Builders Module Info Modules Grammar Symbol Size Scalable Subdivide Segment Spline Cross Sections Duplicate shape grammar to set write",
		PCGUtilsDoc="PCGUtilsDynMesh/GrammarModules.md"))
class PCGKITCHENDYNMESH_API UPCGBuilderToModuleInfoSettings : public UPCGUtilsSettingsBase
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("BuilderToModuleInfo"); }
	virtual FText GetDefaultNodeTitle() const override;
	virtual FText GetNodeTooltipText() const override;
	virtual FLinearColor GetNodeTitleColor() const override { return PCGUtilsDynMeshNodeColor::Title; }
	virtual EPCGSettingsType GetType() const override
	{
		return PCGUtilsSettingsCategories::AsSettingsType(PCGUtilsSettingsCategories::EValue::DynMeshConversion);
	}
	using Super::GetChangeTypeForProperty;
	virtual EPCGChangeType GetChangeTypeForProperty(const FName& InPropertyName) const override;
	virtual TArray<FPCGPreConfiguredSettingsInfo> GetPreconfiguredInfo() const override;
	virtual bool OnlyExposePreconfiguredSettings() const override { return true; }
	virtual bool GroupPreconfiguredSettings() const override { return false; }
#endif
	virtual void ApplyPreconfiguredSettings(const FPCGPreConfiguredSettingsInfo& PreconfiguredInfo) override;

	/** The axes, when they are not just X. */
	virtual FString GetAdditionalTitleInformation() const override;

	/**
	 * Module Info gives one attribute set for a grammar node's Modules Info pin. Builders gives the Builders, with the
	 * values written to their @Data. Changes the output pin's type, so it cannot be overridden.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings")
	EPCGUtilsBuilderModuleInfoOutput Output = EPCGUtilsBuilderModuleInfoOutput::ModuleInfo;

	/**
	 * On: a value a Builder already carries in its @Data (Symbol, a Size, a Scalable, Debug Color, under the attribute
	 * names below) is used as it is, and only the missing ones are worked out here. Padding is not added to a carried
	 * Size. A merged Builder carries the @Data of its first part. Off: everything is worked out again.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	bool bPreserveModuleInfo = true;

	/**
	 * The axes to measure. Must include the grammar node's Subdivision Axis (Subdivide Spline always uses X). With one
	 * axis the attributes are called Size and Scalable; with several, each gets the axis as a suffix (Size_X, Size_Y),
	 * and the grammar node is told which to read in its Attribute Names for Module Info.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings",
		meta=(PCG_Overridable, Bitmask, BitmaskEnum="/Script/PCGKitchenDynMesh.EPCGUtilsModuleAxes"))
	uint8 Axes = static_cast<uint8>(EPCGUtilsModuleAxes::X);

	/** From Builder measures each Builder. Fixed gives every Builder Fixed Size. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	EPCGUtilsBuilderModuleSizeSource SizeSource = EPCGUtilsBuilderModuleSizeSource::FromBuilder;

	/** The size on each axis when Size Source is Fixed. Must be more than 0 after Padding. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings",
		meta=(PCG_Overridable, EditCondition="SizeSource == EPCGUtilsBuilderModuleSizeSource::Fixed", EditConditionHides))
	FVector FixedSize = FVector(100.0);

	/**
	 * Added to every size this node works out, per axis. Negative makes neighbouring modules overlap. A size of 0 or less
	 * is an error: the engine's grammar would stop without one.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	FVector Padding = FVector::ZeroVector;

	/**
	 * A merged Builder places each part by its own fitting, so it has no one length. This picks the module's size from
	 * the parts' lengths. To treat two merged Builders differently, use two of these nodes and merge their outputs
	 * (attribute sets merge into one table).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	EPCGUtilsBuilderModuleMergedSize MergedSize = EPCGUtilsBuilderModuleMergedSize::Longest;

	/**
	 * From Fitting: scalable on an axis the Builder fills (Scale To Fit: Fill); a merged Builder is scalable when any part
	 * fills (only the first part, with Merged Size First). On and Off set it for every Builder. The grammar node reads it
	 * only when Scalable is ticked under its Attribute Names for Module Info.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	EPCGUtilsBuilderModuleScalable Scalable = EPCGUtilsBuilderModuleScalable::FromFitting;

	/**
	 * A Builder that carries no Symbol gets this followed by its input index (Builder0, Builder1...). Set a Symbol on a
	 * Builder with Set Module Info or an attribute node to name it yourself. A symbol may not contain spaces or any of
	 * , : [ ] < > { } * +.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	FString SymbolPrefix = TEXT("Builder");

	/**
	 * Name (FName) of each module's grammar symbol. Required. The grammar nodes only forward module attributes to their
	 * points when this is Symbol, so keep it unless you forward nothing.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings|Attributes", meta=(PCG_Overridable))
	FName SymbolAttributeName = TEXT("Symbol");

	/** Name (double) of each module's size along an axis. Required. Gets _X, _Y or _Z when several axes are chosen. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings|Attributes", meta=(PCG_Overridable))
	FName SizeAttributeName = TEXT("Size");

	/** Name (bool) of whether a module stretches along an axis. Required. Gets _X, _Y or _Z when several axes are chosen. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings|Attributes", meta=(PCG_Overridable))
	FName ScalableAttributeName = TEXT("Scalable");

	/** Writes each module's debug colour (Vector4), a colour picked from its Symbol. Optional. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings|Attributes", meta=(PCG_Overridable))
	bool bOutputDebugColor = false;

	/** Name (Vector4) of each module's debug colour. Read by the grammar nodes when Debug Color is ticked there. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings|Attributes",
		meta=(PCG_Overridable, EditCondition="bOutputDebugColor", EditConditionHides))
	FName DebugColorAttributeName = TEXT("DebugColor");

	/**
	 * Module Info only. Name (Soft Object Path) of each row's path to its Builder. Required: DynMesh | Copy Builders in
	 * Builder On Points mode reads it, under the same name, from the points a grammar node made with Forward Attributes
	 * From Modules Info on. The Builder behind it lives until the PCG component generates again.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings|Attributes",
		meta=(PCG_Overridable, EditCondition="Output == EPCGUtilsBuilderModuleInfoOutput::ModuleInfo", EditConditionHides))
	FName BuilderAttributeName = TEXT("Builder");

protected:
	virtual TArray<FPCGPinProperties> InputPinProperties() const override;
	virtual TArray<FPCGPinProperties> OutputPinProperties() const override;
	virtual FPCGElementPtr CreateElement() const override;
};

class PCGKITCHENDYNMESH_API FPCGBuilderToModuleInfoElement : public IPCGElement
{
public:
	/** Builds Builders as authored to measure them, and stores Builders on the PCG component. */
	virtual bool CanExecuteOnlyOnMainThread(FPCGContext* Context) const override { return true; }
	/** Module Info: every generation must store its Builders again, or the component drops them. */
	virtual bool IsCacheable(const UPCGSettings* InSettings) const override;

protected:
	virtual bool ExecuteInternal(FPCGContext* Context) const override;
};
