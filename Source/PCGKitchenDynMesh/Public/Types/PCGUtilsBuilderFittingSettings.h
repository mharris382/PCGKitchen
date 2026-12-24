// Copyright Max Harris

#pragma once

// Fitting switches shared by Builder nodes (2026-12-23). FPCGUtilsOptionalFittingSettings decides which parts of a
// Builder's own fitting apply where one Builder is fitted to another (DynMesh | Boolean's InB). FPCGUtilsRefitSettings is
// what Builder | Refit changes, and FPCGUtilsPaddingOverride one corner's padding change, drawn on one row in the editor.

#include "CoreMinimal.h"
#include "Details/PCGUtilsFittingDetails.h"
#include "Types/PCGUtilsDynMeshInlineTransform.h"

#include "PCGUtilsBuilderFittingSettings.generated.h"

class FArchiveCrc32;

namespace PCGUtilsBuilderFitting
{
	/** All three axes of EPCGUtilsElementAxisFlags. */
	inline constexpr int32 AllAxes = static_cast<int32>(EPCGUtilsElementAxisFlags::X | EPCGUtilsElementAxisFlags::Y | EPCGUtilsElementAxisFlags::Z);

	/** Whether Axis (0 = X, 1 = Y, 2 = Z) is set in an EPCGUtilsElementAxisFlags mask. */
	inline bool HasAxis(int32 Mask, int32 Axis) { return (Mask & (1 << Axis)) != 0; }
}

/** How a padding override combines with the padding the Builder already has. */
UENUM(BlueprintType)
enum class EPCGUtilsPaddingOperation : uint8
{
	Set UMETA(DisplayName = "=", ToolTip = "Set: replaces the Builder's padding with this value."),
	Add UMETA(DisplayName = "+", ToolTip = "Add: the Builder's padding plus this value."),
	Subtract UMETA(DisplayName = "-", ToolTip = "Subtract: the Builder's padding minus this value."),
	Multiply UMETA(DisplayName = "*", ToolTip = "Multiply: the Builder's padding times this value.")
};

/**
 * Changes one corner's padding (Padding Min or Padding Max) of a Builder's fitting. Only the axes ticked in Axes change;
 * an axis that is off keeps the Builder's padding. Drawn on one row: the tick, the operation, the value and the axes.
 */
USTRUCT(BlueprintType)
struct PCGKITCHENDYNMESH_API FPCGUtilsPaddingOverride
{
	GENERATED_BODY()

	/** Off: the Builder keeps its own padding at this corner. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Padding", meta = (PCG_Overridable))
	bool bEnabled = false;

	/** How Padding combines with the Builder's padding on each ticked axis. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Padding", meta = (PCG_Overridable, EditCondition = "bEnabled"))
	EPCGUtilsPaddingOperation Operation = EPCGUtilsPaddingOperation::Set;

	/** Per axis, in cm (Set, Add, Subtract) or as a factor (Multiply). Positive padding insets the corner, negative outsets it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Padding", meta = (PCG_Overridable, EditCondition = "bEnabled"))
	FVector Padding = FVector::ZeroVector;

	/** The axes this changes. An axis that is off keeps the Builder's padding. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Padding",
		meta = (PCG_Overridable, EditCondition = "bEnabled", Bitmask, BitmaskEnum = "/Script/PCGKitchenDynMesh.EPCGUtilsElementAxisFlags"))
	int32 Axes = PCGUtilsBuilderFitting::AllAxes;

	/** Current with this override applied: Current itself when off. */
	FVector Apply(const FVector& Current) const;

	/** A Set of every axis: what the Refit's ticked Padding did before this struct. */
	static FPCGUtilsPaddingOverride MakeSet(bool bInEnabled, const FVector& InPadding);

	void AddToCrc(FArchiveCrc32& Ar) const;
};

/**
 * Which parts of a Builder's own fitting apply where it is fitted to something (DynMesh | Boolean fitting InB to InA).
 * Off (the default): none do, and the Builder is placed at its own size with its pivot on the frame it is given.
 */
USTRUCT(BlueprintType)
struct PCGKITCHENDYNMESH_API FPCGUtilsOptionalFittingSettings
{
	GENERATED_BODY()

	/** Off: the Builder is not fitted, and keeps its own size with its pivot at the frame's origin. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Fitting", meta = (PCG_Overridable, DisplayName = "Apply Fitting"))
	bool bEnabled = false;

	/** The axes the Builder's Scale To Fit sizes. An axis that is off keeps the Builder's own size. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Fitting",
		meta = (PCG_Overridable, DisplayName = "Apply Scale To Fit", EditCondition = "bEnabled", EditConditionHides,
			Bitmask, BitmaskEnum = "/Script/PCGKitchenDynMesh.EPCGUtilsElementAxisFlags"))
	int32 ScaleToFitAxes = PCGUtilsBuilderFitting::AllAxes;

	/** The axes the Builder's Justification moves. An axis that is off leaves the Builder's pivot on the frame's origin. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Fitting",
		meta = (PCG_Overridable, DisplayName = "Apply Alignment", EditCondition = "bEnabled", EditConditionHides,
			Bitmask, BitmaskEnum = "/Script/PCGKitchenDynMesh.EPCGUtilsElementAxisFlags"))
	int32 AlignmentAxes = PCGUtilsBuilderFitting::AllAxes;

	/** Off: the Builder's Padding Min is ignored. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Fitting",
		meta = (PCG_Overridable, DisplayName = "Apply Padding Min", EditCondition = "bEnabled", EditConditionHides))
	bool bApplyPaddingMin = true;

	/** Off: the Builder's Padding Max is ignored. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Fitting",
		meta = (PCG_Overridable, DisplayName = "Apply Padding Max", EditCondition = "bEnabled", EditConditionHides))
	bool bApplyPaddingMax = true;

	/** Every part applies: what DynMesh | Boolean did before this setting. */
	static FPCGUtilsOptionalFittingSettings MakeAll();

	/** Whether every part of the fitting applies, so masking changes nothing. */
	bool AppliesEverything() const;

	/**
	 * Fitting with only the applied parts left. Scale To Fit on an axis that is off becomes None (Uniform becomes
	 * Individual, which gives the same factor on the axes that stay); Justify on an axis that is off is unticked; padding
	 * that is not applied is zero. Orientation and Local Transform are kept.
	 */
	FPCGUtilsFittingDetails Mask(const FPCGUtilsFittingDetails& Fitting) const;

	void AddToCrc(FArchiveCrc32& Ar) const;
};

/** What Builder | Refit changes about the fitting a finished Builder is placed with. Nothing is changed by default. */
USTRUCT(BlueprintType)
struct PCGKITCHENDYNMESH_API FPCGUtilsRefitSettings
{
	GENERATED_BODY()

	FPCGUtilsRefitSettings();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Fitting", meta = (PCG_Overridable, InlineEditConditionToggle))
	bool bOverrideScaleToFit = false;

	/**
	 * Ticked: replaces how the finished result is scaled to what it is placed on. Unticked: the result keeps the size its
	 * source built. In Individual mode an axis set to None is not overridden and keeps the source's size on that axis;
	 * Uniform rescales all three axes. An axis scaled here whose alignment is not overridden scales about the result's own
	 * pivot.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Fitting", meta = (PCG_Overridable, EditCondition = "bOverrideScaleToFit"))
	FPCGUtilsScaleToFitDetails ScaleToFit;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Fitting", meta = (PCG_Overridable, InlineEditConditionToggle))
	bool bOverrideJustification = false;

	/**
	 * Each axis tick means override. A ticked axis moves the finished result so its From point lands on the To point of
	 * what it is placed on. An unticked axis leaves the result where its source put it on that axis.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Fitting", meta = (PCG_Overridable, EditCondition = "bOverrideJustification"))
	FPCGUtilsJustificationDetails Justification;

	/** Changes the source's padding at the target's minimum corner (positive is inward, negative outward). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Fitting", meta = (PCG_Overridable))
	FPCGUtilsPaddingOverride PaddingMin;

	/** Changes the source's padding at the target's maximum corner (positive is inward, negative outward). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Fitting", meta = (PCG_Overridable))
	FPCGUtilsPaddingOverride PaddingMax;

	void AddToCrc(FArchiveCrc32& Ar) const;
};
