// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"
#include "PCGContext.h"
#include "PCGSettings.h"

#include "PCGUtilsSettingsBase.h"
#include "PCGUtilsBuilderAssemblyNodes.generated.h"

namespace PCGUtilsBranchOnDataConstants
{
	inline const FName ConditionPin = TEXT("Condition");
	inline const FName HasDataPin = TEXT("Has Data");
	inline const FName NoDataPin = TEXT("No Data");
}

/**
 * Data | Branch On Data: passes In to Has Data when anything arrives on Condition, and to No Data when nothing does.
 * The other output is inactive, so the nodes after it do not run, as with the engine's Branch. It replaces a Data
 * Count, a Compare and a Branch where a graph only needs to know whether an optional input was given.
 */
UCLASS(BlueprintType, ClassGroup=(Procedural), Category="PCGUtils|Data",
	meta=(Keywords="branch if empty has data any none optional control flow gate exists present"))
class PCGKITCHEN_API UPCGUtilsBranchOnDataSettings : public UPCGUtilsSettingsBase
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return FName(TEXT("BranchOnData")); }
	virtual FText GetDefaultNodeTitle() const override;
	virtual FText GetNodeTooltipText() const override;
	virtual EPCGSettingsType GetType() const override { return EPCGSettingsType::ControlFlow; }
#endif
	virtual bool HasDynamicPins() const override { return true; }
	virtual bool OutputPinsCanBeDeactivated() const override { return true; }

	virtual TArray<FPCGPinProperties> InputPinProperties() const override;
	virtual TArray<FPCGPinProperties> OutputPinProperties() const override;

	/**
	 * On: point data with no points, and plain attribute sets with no entries, on Condition count as nothing. Data of a
	 * class derived from an attribute set (a Builder, for one) always counts. Off: any data object on Condition counts,
	 * even an empty one.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	bool bIgnoreEmptyData = true;

protected:
	virtual FPCGElementPtr CreateElement() const override;
};

class FPCGUtilsBranchOnDataElement : public IPCGElement
{
protected:
	virtual bool ExecuteInternal(FPCGContext* Context) const override;
	virtual bool SupportsBasePointDataInputs(FPCGContext* InContext) const override { return true; }
};

namespace PCGUtilsBuilderTargetFrameConstants
{
	inline const FName TargetsPin = TEXT("Targets");
	inline const FName LocalPin = TEXT("Local");
	inline const FName PlacementPin = TEXT("Placement");
}

/**
 * Builder | Target Frame: splits target points into the two points Assemble Builders works with.
 *
 * Local is the target moved to the origin with no rotation, keeping its bounds and scale: a part fitted to it is built
 * in the target's own frame, where a bounding box follows the target's axes however the target is turned. Placement is
 * the target where it was, with scale one: copying the finished part onto it puts the part back in the world without
 * scaling it a second time. Both keep every attribute of the target. One dataset per point comes out on each pin, in
 * point order, so a loop can take them in pairs.
 */
UCLASS(BlueprintType, ClassGroup=(Procedural), Category="PCGUtils|Builder",
	meta=(Keywords="DynMesh Builder assembly marker target frame local placement seed origin split"))
class PCGKITCHEN_API UPCGUtilsBuilderTargetFrameSettings : public UPCGUtilsSettingsBase
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return FName(TEXT("BuilderTargetFrame")); }
	virtual FText GetDefaultNodeTitle() const override;
	virtual FText GetNodeTooltipText() const override;
	virtual EPCGSettingsType GetType() const override { return EPCGSettingsType::Spatial; }
#endif

	virtual TArray<FPCGPinProperties> InputPinProperties() const override;
	virtual TArray<FPCGPinProperties> OutputPinProperties() const override;

protected:
	virtual FPCGElementPtr CreateElement() const override;
};

class FPCGUtilsBuilderTargetFrameElement : public IPCGElement
{
protected:
	virtual bool ExecuteInternal(FPCGContext* Context) const override;
	virtual bool SupportsBasePointDataInputs(FPCGContext* InContext) const override { return true; }
};
