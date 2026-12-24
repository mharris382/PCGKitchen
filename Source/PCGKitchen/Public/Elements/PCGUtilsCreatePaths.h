// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"
#include "Details/PCGUtilsFittingDetails.h"
#include "Details/PCGUtilsInputShorthands.h"
#include "Paths/PCGUtilsPathWriter.h"
#include "PCGElement.h"
#include "PCGSettings.h"
#include "PCGUtilsSettingsBase.h"
#include "PCGUtilsSettingsCategories.h"

#include "PCGUtilsCreatePaths.generated.h"

namespace PCGUtilsCreatePathsConstants
{
	inline const FName TargetsPin = TEXT("Targets");
	inline const FName TargetPathsPin = TEXT("Target Paths");
	inline const FName PathsPin = TEXT("Paths");
}

/** Optional attributes saying where a made path came from. Shared by Path | Create and Path | Create Along Path. */
USTRUCT(BlueprintType)
struct PCGKITCHEN_API FPCGUtilsPathProvenanceSettings
{
	GENERATED_BODY()

	/** Write which shape on the Shapes pin each path came from. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Output", meta = (PCG_Overridable, InlineEditConditionToggle))
	bool bOutputShapeIndex = false;

	/** Optional @Data Integer32: index of the path's shape on the Shapes pin, from 0. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Output", meta = (PCG_Overridable, EditCondition = "bOutputShapeIndex"))
	FName ShapeIndexAttributeName = TEXT("ShapeIndex");

	/** Write which target each path was placed on. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Output", meta = (PCG_Overridable, InlineEditConditionToggle))
	bool bOutputTargetIndex = false;

	/** Optional @Data Integer32: index of the target data the path was placed on, from 0. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Output", meta = (PCG_Overridable, EditCondition = "bOutputTargetIndex"))
	FName TargetIndexAttributeName = TEXT("TargetIndex");

	/** Write which copy on its target each path is. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Output", meta = (PCG_Overridable, InlineEditConditionToggle))
	bool bOutputCopyIndex = false;

	/** Optional @Data Integer32: Path | Create, the target point's index in its data; Path | Create Along Path, the copy's index along its target path. From 0. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Output", meta = (PCG_Overridable, EditCondition = "bOutputCopyIndex"))
	FName CopyIndexAttributeName = TEXT("CopyIndex");

	void GetWrittenDataNames(TArray<FName>& OutNames) const;
	void Write(UPCGData* Data, int32 ShapeIndex, int32 TargetIndex, int32 CopyIndex) const;
};

/**
 * Path | Create: turns Path Shapes into paths. With nothing on Targets each shape is made once, as authored, at the
 * owner. With target points each shape is made once per point and fitted to that point's bounds by the shape's own
 * Fitting settings, all its paths together.
 */
UCLASS(BlueprintType, ClassGroup = (Procedural), Category = "PCGKitchen|Paths",
	meta = (Keywords = "path create paths shape place fit points seeds targets realize realise make generate spline circle spiral braid copy on points",
		PCGUtilsDoc = "PCGUtils/PathShapes.md"))
class PCGKITCHEN_API UPCGUtilsCreatePathsSettings : public UPCGUtilsSettingsBase
{
	GENERATED_BODY()

public:
	/** Points: one point data per path, the form the path nodes read. Spline: one spline data per path. Changes the output pin's type. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings")
	EPCGUtilsPathOutputMode OutputMode = EPCGUtilsPathOutputMode::Points;

	/**
	 * Only with nothing connected to Targets. Off: the paths are placed at the owner actor, in the world, like any other
	 * path. On: they stay in the shape's own space, at the origin. Turn it on for a path used as raw local coordinates,
	 * such as a section profile for DynMesh | Extrude Along Path: left off, the profile would be offset by wherever the
	 * actor happens to stand.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (PCG_Overridable))
	bool bLocalSpaceOutput = false;

	/**
	 * On: each point's rotation is its frame on the path (X along the path, Y across, Z up), rebuilt after fitting so it
	 * is square even when the fit stretched the shape unevenly. Off: every point takes the placement's rotation.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (PCG_Overridable))
	bool bOrientPointsAlongPath = true;

	/**
	 * Copy the target point's own attributes onto the @Data of every path placed on it, so a path knows what it was
	 * placed on. A target attribute with the same name as one of the path values below is not copied, and the node says so.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (PCG_Overridable))
	bool bCopyTargetAttributes = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Output", meta = (PCG_Overridable, ShowOnlyInnerProperties))
	FPCGUtilsPathOutputSettings Output;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Output", meta = (PCG_Overridable, ShowOnlyInnerProperties))
	FPCGUtilsPathProvenanceSettings Provenance;

	/** Work the placements out on one thread. For checking whether a problem comes from running in parallel. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", AdvancedDisplay, meta = (PCG_Overridable))
	bool bDisableParallel = false;

#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("PathCreate"); }
	virtual FText GetDefaultNodeTitle() const override;
	virtual FText GetNodeTooltipText() const override;
	virtual EPCGSettingsType GetType() const override { return PCGUtilsSettingsCategories::AsSettingsType(PCGUtilsSettingsCategories::EValue::Paths); }
	virtual EPCGChangeType GetChangeTypeForProperty(FPropertyChangedEvent& PropertyChangedEvent) const override;
#endif
	virtual FString GetAdditionalTitleInformation() const override;

protected:
	virtual TArray<FPCGPinProperties> InputPinProperties() const override;
	virtual TArray<FPCGPinProperties> OutputPinProperties() const override;
	virtual FPCGElementPtr CreateElement() const override;
};

class PCGKITCHEN_API FPCGUtilsCreatePathsElement : public IPCGElement
{
public:
	virtual bool SupportsBasePointDataInputs(FPCGContext* Context) const override { return true; }
	/** Reads the owner's transform when nothing is connected to Targets. */
	virtual bool CanExecuteOnlyOnMainThread(FPCGContext* Context) const override;

protected:
	virtual bool ExecuteInternal(FPCGContext* Context) const override;
};

/** How Path | Create Along Path decides the number of copies on a target path. */
UENUM(BlueprintType)
enum class EPCGUtilsAlongPathDistribution : uint8
{
	/** A set number of copies, each given an equal stretch of the path. */
	FixedCount UMETA(DisplayName = "Fixed Count"),
	/** One copy every so many cm along the path. */
	FixedDistance UMETA(DisplayName = "Fixed Distance")
};

/**
 * Path | Create Along Path: repeats Path Shapes along target paths. Each copy is given a stretch of the path, fitted
 * to a box over that stretch by the shape's Fitting settings, and either placed whole at the middle of the stretch or
 * bent to follow it.
 */
UCLASS(BlueprintType, ClassGroup = (Procedural), Category = "PCGKitchen|Paths",
	meta = (Keywords = "path create paths along path shape repeat array distribute copies spacing bend deform follow curve windows pattern ornament spline count distance",
		PCGUtilsDoc = "PCGUtils/PathShapes.md"))
class PCGKITCHEN_API UPCGUtilsCreatePathsAlongPathSettings : public UPCGUtilsSettingsBase
{
	GENERATED_BODY()

public:
	UPCGUtilsCreatePathsAlongPathSettings();

	/** Points: one point data per path. Spline: one spline data per path. Changes the output pin's type. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings")
	EPCGUtilsPathOutputMode OutputMode = EPCGUtilsPathOutputMode::Points;

	/** Fixed Count: so many copies, sharing the path equally. Fixed Distance: one copy every Distance. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Distribution", meta = (PCG_Overridable))
	EPCGUtilsAlongPathDistribution Distribution = EPCGUtilsAlongPathDistribution::FixedCount;

	/**
	 * Copies of each shape on each target path. At least 1. Each copy gets an equal stretch of the path, measured
	 * along it. Constant, or an Integer32 read from each target path's @Data. Changing it changes the spacing; the size of
	 * each copy changes only if the shape is fitted along the path (Scale To Fit, Fill on that axis).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Distribution",
		meta = (PCG_Overridable, EditCondition = "Distribution == EPCGUtilsAlongPathDistribution::FixedCount", EditConditionHides))
	FPCGUtilsInputShorthandInteger32Abs Count;

	/**
	 * Length of path given to each copy, measured along the path. Above 0. Constant, or a number read from each
	 * target path's @Data.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Distribution",
		meta = (PCG_Overridable, Units = "cm", EditCondition = "Distribution == EPCGUtilsAlongPathDistribution::FixedDistance", EditConditionHides))
	FPCGUtilsInputShorthandDoubleAbs Distance;

	/**
	 * On: the path is shared out in the whole number of stretches nearest to Distance, so the copies run from end to end
	 * with no gap (a 1050 cm path at 300 cm takes four copies of 262.5 cm). Off: every stretch is exactly Distance, as many
	 * as fit, centred on the path with the remainder split between the two ends (three of 300 cm, 75 cm left at each end);
	 * a path shorter than Distance then takes none.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Distribution",
		meta = (PCG_Overridable, EditCondition = "Distribution == EPCGUtilsAlongPathDistribution::FixedDistance", EditConditionHides))
	bool bFitTargetPathLength = true;

	/**
	 * Attribute on the target path giving the width (cm, across the path) of the box each copy is fitted to. Looked for
	 * per point first (a Float or Double point attribute, read at the middle of the copy's stretch), then in the path's
	 * @Data, then Target Width below is used. Optional.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Target Size", meta = (PCG_Overridable))
	FName TargetWidthAttributeName = TEXT("PathWidth");

	/** Width of the box each copy is fitted to, across the path, when the target path does not carry Target Width Attribute Name. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Target Size", meta = (PCG_Overridable, ClampMin = "0.0", Units = "cm"))
	double TargetWidth = 100.0;

	/** As Target Width Attribute Name, for the height (cm, along the path's up) of the box each copy is fitted to. Optional. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Target Size", meta = (PCG_Overridable))
	FName TargetHeightAttributeName = TEXT("PathHeight");

	/** Height of the box each copy is fitted to, along the path's up, when the target path does not carry Target Height Attribute Name. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Target Size", meta = (PCG_Overridable, ClampMin = "0.0", Units = "cm"))
	double TargetHeight = 100.0;

	/**
	 * Which way each shape is turned in its stretch of path, whose X runs along the path, Y across it and Z along its up.
	 * Used in place of the orientation in the shape's own Fitting. The default stands a flat shape upright: the shape's Y
	 * points up the path's Z and its face (Z) looks across the path, so an arch drawn in XY becomes a window in a wall
	 * that follows the path. Which side the face looks toward depends on the path's direction: reverse the target path
	 * to turn the copies round. X > Y > Z with X > Y lays the shape flat on the path instead.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Orientation", meta = (PCG_Overridable))
	FPCGUtilsFittingOrientation Orientation;

	/**
	 * Off: copies follow the path fully, pitching and rolling with it. On: copies keep world up; only their heading
	 * follows the path, so on a path that climbs the copies climb with it but stay level (windows up a spiral stair whose
	 * sills stay horizontal). Where the path runs straight up, the last heading before that is kept.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Orientation", meta = (PCG_Overridable, DisplayName = "Fixed Z Up"))
	bool bFixedZUp = false;

	/**
	 * Off: each copy keeps its shape and is placed whole at the middle of its stretch. On: each copy is bent to follow
	 * its stretch of path, so a row of copies hugs a curve. A bent flat shape is usually no longer flat: sweep it, do not
	 * fill it.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Bending", meta = (PCG_Overridable))
	bool bAllowBending = false;

	/**
	 * Bending only moves the points a shape has, so a long straight edge stays straight and cuts across a curve. On:
	 * points are added where an edge crosses a corner of the target path, and where the bent edge would stray from the
	 * curve by more than Chord Tolerance. Off: point count and order are kept exactly.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Bending", meta = (PCG_Overridable, EditCondition = "bAllowBending", EditConditionHides))
	bool bAllowSubdivision = false;

	/** The furthest a bent edge may stray from the true curve before it is split. Smaller follows the curve closer with more points. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Bending",
		meta = (PCG_Overridable, ClampMin = "0.001", Units = "cm", EditCondition = "bAllowBending && bAllowSubdivision", EditConditionHides))
	double ChordTolerance = 1.0;

	/** The most times one edge is halved. Stops a tight corner from adding points without end. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Bending", AdvancedDisplay,
		meta = (PCG_Overridable, ClampMin = "0", ClampMax = "12", EditCondition = "bAllowBending && bAllowSubdivision", EditConditionHides))
	int32 MaxSubdivisionDepth = 6;

	/**
	 * Optional @Data Boolean on a target path given as points: true when its last point joins back to its first.
	 * Missing: the path is open. Splines say so themselves.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (PCG_Overridable))
	FName TargetClosedAttributeName = TEXT("IsClosed");

	/** How closely a target spline is followed: the furthest (cm) the measured path may be from the true curve. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", AdvancedDisplay, meta = (PCG_Overridable, ClampMin = "0.001", Units = "cm"))
	double SplineTolerance = 0.5;

	/** On: each point's rotation is its frame on the made path (X along it). Off: every point takes its copy's rotation. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (PCG_Overridable))
	bool bOrientPointsAlongPath = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Output", meta = (PCG_Overridable, ShowOnlyInnerProperties))
	FPCGUtilsPathOutputSettings Output;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Output", meta = (PCG_Overridable, ShowOnlyInnerProperties))
	FPCGUtilsPathProvenanceSettings Provenance;

	/** Work everything out on one thread. For checking whether a problem comes from running in parallel, and for timing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", AdvancedDisplay, meta = (PCG_Overridable))
	bool bDisableParallel = false;

#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("PathCreateAlongPath"); }
	virtual FText GetDefaultNodeTitle() const override;
	virtual FText GetNodeTooltipText() const override;
	virtual EPCGSettingsType GetType() const override { return PCGUtilsSettingsCategories::AsSettingsType(PCGUtilsSettingsCategories::EValue::Paths); }
	virtual EPCGChangeType GetChangeTypeForProperty(FPropertyChangedEvent& PropertyChangedEvent) const override;
#endif
	virtual FString GetAdditionalTitleInformation() const override;

protected:
	virtual TArray<FPCGPinProperties> InputPinProperties() const override;
	virtual TArray<FPCGPinProperties> OutputPinProperties() const override;
	virtual FPCGElementPtr CreateElement() const override;
};

class PCGKITCHEN_API FPCGUtilsCreatePathsAlongPathElement : public IPCGElement
{
public:
	virtual bool SupportsBasePointDataInputs(FPCGContext* Context) const override { return true; }

protected:
	virtual bool ExecuteInternal(FPCGContext* Context) const override;
};

namespace PCGUtilsCreatePaths
{
	/**
	 * What the last run of Path | Create Along Path on this machine did: how many jobs each pass had, whether they went to
	 * other threads and how long they took. For tests and for timing a graph; the node does not read it.
	 */
	PCGKITCHEN_API PCGUtilsPaths::FRunStats GetLastAlongPathStats();
}
