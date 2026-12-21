// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"
#include "Details/PCGUtilsPlanarFitting.h"
#include "PCGSettings.h"
#include "PCGUtilsSettingsBase.h"
#include "PCGUtilsSettingsCategories.h"

#include "PCGPlaneLayers.generated.h"

/**
 * Point | Plane Layers: parallel planes through each input point's box, as points.
 *
 * Each input point is a frame - its location, rotation and bounds. Count planes are spread along Axis from Start to End
 * (both included), measured on the point's box with the planar fitting every plane node shares. Each plane is a point
 * whose local Z is the plane's normal, on the line through the box's centre along Axis, with bounds covering the box's
 * slice. Tilt, jitter or remove them, then feed them to Fracture | Planar's Planes (Explicit), DynMesh | Plane Slice's
 * Slice Points, or Selector | By Plane's Planes.
 */
UCLASS(BlueprintType, ClassGroup=(Procedural), Category="PCGKitchen",
	meta=(Keywords="Point Points Plane Planes Layer Layers Strata Stack Slice Slab Cut Rock Wall Planar Fitting Along Axis"))
class PCGKITCHEN_API UPCGPlaneLayersSettings : public UPCGUtilsSettingsBase
{
	GENERATED_BODY()

public:
	virtual TArray<FPCGPinProperties> InputPinProperties() const override;
	virtual TArray<FPCGPinProperties> OutputPinProperties() const override;

#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return FName(TEXT("PlaneLayers")); }
	virtual FText GetDefaultNodeTitle() const override;
	virtual FText GetNodeTooltipText() const override;
	virtual FString GetAdditionalTitleInformation() const override;
	virtual EPCGSettingsType GetType() const override { return PCGUtilsSettingsCategories::AsSettingsType(PCGUtilsSettingsCategories::EValue::Points); }
#endif

	/**
	 * Axis: the planes' normal and the direction the layers run, in each point's own frame (or world space with World
	 * Axis). Start and End: where the first and last planes sit, as fractions of the point's box along Axis plus cm
	 * offsets, or End a fixed length past Start.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable, ShowOnlyInnerProperties))
	FPCGUtilsPlanarRangeDetails Range;

	/** Planes per input point, from Start to End with both included: plane i sits at i / (Count - 1). One plane sits at Start. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable, ClampMin="1", UIMax="32"))
	int32 Count = 4;

	/**
	 * Off: Axis is in each point's own frame, so the layers turn with the point, and its box is measured in that frame. On:
	 * Axis is a world direction and the point's box is measured as it stands in the world (all eight corners).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	bool bWorldAxis = false;

	/** Write each plane's index, 0 at Start, as an int32 point attribute named Plane Index Attribute. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings|Attributes", meta=(PCG_Overridable, InlineEditConditionToggle))
	bool bWritePlaneIndex = true;

	/** Optional output. Int32 point attribute: the plane's index among its point's planes, 0 at Start. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings|Attributes", meta=(PCG_Overridable, EditCondition="bWritePlaneIndex"))
	FName PlaneIndexAttribute = TEXT("PlaneIndex");

	/** Write each plane's fraction from Start (0) to End (1) as a double point attribute named Plane Fraction Attribute. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings|Attributes", meta=(PCG_Overridable, InlineEditConditionToggle))
	bool bWritePlaneFraction = true;

	/** Optional output. Double point attribute: i / (Count - 1), 0 at Start and 1 at End; 0 for a single plane. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings|Attributes", meta=(PCG_Overridable, EditCondition="bWritePlaneFraction"))
	FName PlaneFractionAttribute = TEXT("PlaneFraction");

	/** Write each plane's distance above its box's low end as a double point attribute named Plane Distance Attribute. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings|Attributes", meta=(PCG_Overridable, InlineEditConditionToggle))
	bool bWritePlaneDistance = false;

	/** Optional output. Double point attribute: the plane's distance in cm along Axis from the low end of its point's box. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings|Attributes", meta=(PCG_Overridable, EditCondition="bWritePlaneDistance"))
	FName PlaneDistanceAttribute = TEXT("PlaneDistance");

protected:
	virtual FPCGElementPtr CreateElement() const override;
};

class PCGKITCHEN_API FPCGPlaneLayersElement : public IPCGElement
{
protected:
	virtual bool ExecuteInternal(FPCGContext* Context) const override;
	virtual bool SupportsBasePointDataInputs(FPCGContext* Context) const override { return true; }
};
