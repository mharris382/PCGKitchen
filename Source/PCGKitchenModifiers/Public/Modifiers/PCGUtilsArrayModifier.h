// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"
#include "Details/PCGUtilsInputShorthands.h"
#include "Details/PCGUtilsStandardEnums.h"
#include "Modifiers/PCGUtilsComponentModifier.h"
#include "PCGUtilsArrayModifier.generated.h"

UENUM(BlueprintType)
enum class EPCGUtilsArrayMode : uint8
{
	/** Copies step along a straight line: copy c sits at c x offset. Rotation and scale steps compound per copy about the copy's own pivot, but never turn the line. */
	Line,
	/** Blender's Object Offset: one step transform applied again for every copy, so rotation compounds into position. Circles, helices, fans, spirals. */
	Transform,
	/** Copies rotated about a centre point around an axis. */
	Circle,
};

UENUM(BlueprintType)
enum class EPCGUtilsArrayFit : uint8
{
	/** Exactly Count copies, the original included. */
	FixedCount,
	/** As many copies as fit in Length, measured from the start of the first copy to the start of the last (Blender's Fit Length). */
	FitLength,
};

/**
 * Blender's Array modifier for PCG components: one marker becomes a row, ring or spiral of markers; one path
 * becomes several paths. All offsets are in the component's own frame.
 *
 * Step translation D = Relative Offset x the input's bounds size + Constant Offset, as in Blender.
 *
 * Parameters: Modifier | Array has an override pin for every setting; in a stack, a setting switched to @Data is read from
 * each input's @Data domain.
 *
 * This is the stackable form, for a component's modifier stack and the Modifier nodes; DynMesh | Array is the same
 * operation for meshes in a graph, with point, spline and bounds placements. Both append their
 * copies through PCGUtilsDynMeshArrayOp, and the copy maths here is that file's too.
 */
UCLASS(BlueprintType, meta=(DisplayName="Array"))
class PCGKITCHENMODIFIERS_API UPCGUtilsArrayModifier : public UPCGUtilsComponentModifier
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Array", meta=(PCG_Overridable))
	EPCGUtilsArrayMode Mode = EPCGUtilsArrayMode::Line;

	/** How the number of copies is decided. Circle always uses Count. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Array", meta=(PCG_Overridable, EditCondition="Mode != EPCGUtilsArrayMode::Circle", EditConditionHides))
	EPCGUtilsArrayFit FitType = EPCGUtilsArrayFit::FixedCount;

	/** Number of copies, the original included. 0 is treated as 1: the original alone. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Array", meta=(PCG_Overridable, EditCondition="Mode == EPCGUtilsArrayMode::Circle || FitType == EPCGUtilsArrayFit::FixedCount", EditConditionHides))
	FPCGUtilsInputShorthandInteger32Abs Count = FPCGUtilsInputShorthandInteger32Abs(2, TEXT("Count"));

	/** Length to fill, in cm, in component space. Count = floor(Length / step length) + 1. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Array", meta=(PCG_Overridable, EditCondition="Mode != EPCGUtilsArrayMode::Circle && FitType == EPCGUtilsArrayFit::FitLength", EditConditionHides))
	FPCGUtilsInputShorthandDoubleAbs Length = FPCGUtilsInputShorthandDoubleAbs(500.0, TEXT("Length"));

	/**
	 * The most copies made, the original included. A Count or a fitted Length that asks for more is cut to this many, with a
	 * warning, so a mistyped Length or a tiny step cannot make millions of copies.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category="Array", meta=(PCG_Overridable, ClampMin="1"))
	int32 MaxCopies = 4096;

	/** Add a step proportional to the input's size (its bounds, per axis). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Offset", meta=(PCG_Overridable, InlineEditConditionToggle))
	bool bUseRelativeOffset = true;

	/** Step as a factor of the input's bounds size, per axis. (1, 0, 0) places copies end to end along X. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Offset", meta=(PCG_Overridable, EditCondition="bUseRelativeOffset"))
	FPCGUtilsInputShorthandVector RelativeOffset = FPCGUtilsInputShorthandVector(FVector(1.0, 0.0, 0.0), TEXT("RelativeOffset"));

	/** Add a fixed step, whatever the input's size. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Offset", meta=(PCG_Overridable, InlineEditConditionToggle))
	bool bUseConstantOffset = false;

	/** Fixed step in component space. In Line mode, the scene gizmo's move edits this. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Offset", meta=(PCG_Overridable, EditCondition="bUseConstantOffset"))
	FPCGUtilsInputShorthandVector ConstantOffset = FPCGUtilsInputShorthandVector(FVector::ZeroVector, TEXT("ConstantOffset"));

	/** Translation of the step transform (Blender's offset object location). Transform mode only. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Offset", meta=(PCG_Overridable, EditCondition="Mode == EPCGUtilsArrayMode::Transform", EditConditionHides))
	FPCGUtilsInputShorthandVector ObjectOffset = FPCGUtilsInputShorthandVector(FVector::ZeroVector, TEXT("ObjectOffset"));

	/** Rotation added per copy. Line: about each copy's own pivot. Transform: part of the step transform, so it also turns the path the copies follow. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Offset", meta=(PCG_Overridable, EditCondition="Mode != EPCGUtilsArrayMode::Circle", EditConditionHides))
	FPCGUtilsInputShorthandRotator RotationStep = FPCGUtilsInputShorthandRotator(FRotator::ZeroRotator, TEXT("RotationStep"));

	/** Scale multiplied in per copy (copy c has ScaleStep^c). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Offset", meta=(PCG_Overridable, EditCondition="Mode != EPCGUtilsArrayMode::Circle", EditConditionHides))
	FPCGUtilsInputShorthandVector ScaleStep = FPCGUtilsInputShorthandVector(FVector::OneVector, TEXT("ScaleStep"));

	/** Point the copies turn about, in component space. The scene gizmo moves it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Circle", meta=(PCG_Overridable, EditCondition="Mode == EPCGUtilsArrayMode::Circle", EditConditionHides))
	FPCGUtilsInputShorthandVector CircleCenter = FPCGUtilsInputShorthandVector(FVector(-200.0, 0.0, 0.0), TEXT("CircleCenter"));

	/** Component-space axis the copies turn around. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Circle", meta=(PCG_Overridable, EditCondition="Mode == EPCGUtilsArrayMode::Circle", EditConditionHides))
	EPCGUtilsAxis CircleAxis = EPCGUtilsAxis::Z;

	/** Angle the copies span, in degrees. At 360 (or more) the copies divide the ring evenly with no duplicate at the seam; less spreads them from the original to the last copy inclusive. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Circle", meta=(PCG_Overridable, EditCondition="Mode == EPCGUtilsArrayMode::Circle", EditConditionHides))
	FPCGUtilsInputShorthandDouble TotalAngle = FPCGUtilsInputShorthandDouble(360.0, TEXT("TotalAngle"));

	/** Markers only: turn each copy to face along the ring. Off keeps the original orientation and only moves copies. Paths always turn. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Circle", meta=(PCG_Overridable, EditCondition="Mode == EPCGUtilsArrayMode::Circle", EditConditionHides))
	FPCGUtilsInputShorthandBoolean bAlignToRing = FPCGUtilsInputShorthandBoolean(true, TEXT("AlignToRing"));

	/** Markers: drop a copy's point when it lands within Merge Distance of the same point in the previous copy (Blender's Merge). Path merging is not built yet. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Merge", meta=(PCG_Overridable))
	bool bMerge = false;

	/** How close, in cm, two points (or a mesh's open edges) must be to be merged. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Merge", meta=(PCG_Overridable, EditCondition="bMerge"))
	FPCGUtilsInputShorthandDoubleAbs MergeDistance = FPCGUtilsInputShorthandDoubleAbs(1.0, TEXT("MergeDistance"));

	/** Also compare the last copy with the first, which removes the duplicate at a closed ring's seam. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Merge", meta=(PCG_Overridable, EditCondition="bMerge"))
	FPCGUtilsInputShorthandBoolean bMergeFirstAndLast = FPCGUtilsInputShorthandBoolean(false, TEXT("MergeFirstAndLast"));

	/**
	 * Point data only. Off: every copy comes out as its own point data, in copy order, so each can carry its own @Data
	 * values. On: all the copies come out in one point data. Modifiers saved before this setting existed load with it on.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Output", meta=(PCG_Overridable))
	bool bMergePointData = false;

	/** Write each copy's number (original = 0). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Output", meta=(PCG_Overridable, InlineEditConditionToggle))
	bool bWriteCopyIndex = false;

	/**
	 * Optional. int32 attribute holding the copy number, original = 0. Points and paths: on each copy's
	 * @Data, since every copy is its own data; with Merge Point Data on, points get one value each instead. Meshes: a
	 * PolyGroup layer of this name, one value
	 * per triangle; when a Selection or Selector narrows a Modifier node to a region, the mesh must already have the layer.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Output", meta=(PCG_Overridable, EditCondition="bWriteCopyIndex"))
	FName CopyIndexAttributeName = TEXT("ArrayIndex");

	//~ UPCGUtilsComponentModifier
	virtual void PostLoad() override;
	virtual bool IsSettingUsed(FName SettingName, EPCGUtilsModifierTarget Target) const override;
#if WITH_EDITOR
	/**
	 * Relative Offset and Constant Offset are off in Circle mode, which has no step. This is here, not in their
	 * EditCondition: the tick box beside each (InlineEditConditionToggle) is only drawn for a condition that is one
	 * bool, and without it Constant Offset could never be turned on.
	 */
	virtual bool CanEditChange(const FProperty* InProperty) const override;
#endif

	virtual EPCGUtilsModifierTarget GetSupportedTargets() const override { return EPCGUtilsModifierTarget::Marker | EPCGUtilsModifierTarget::Path | EPCGUtilsModifierTarget::Mesh; }
	virtual void ModifyPoints(const FPCGUtilsModifierContext& Context, const UPCGBasePointData* In, TArray<UPCGBasePointData*>& Out) const override;
	virtual void ModifyPath(const FPCGUtilsModifierContext& Context, const UPCGSplineData* In, TArray<UPCGSplineData*>& Out) const override;
	/**
	 * Appends the copies to the mesh, through the shared Array op (PCGUtilsDynMeshArrayOp::AppendCopies). Transform and
	 * Circle use the copy matrices as they are. Line turns and scales each copy about its own bounds centre, and its
	 * Relative Offset follows the copies' size: with a Scale Step, each copy's bounds corner (Min for a positive offset,
	 * Max for a negative one) lands Relative Offset x the previous copy's size from the previous copy's corner, so
	 * (0, 0, 1) keeps shrinking copies end to end. Merge welds open edges of neighbouring copies within Merge Distance.
	 * Write Copy Index writes the copy number to a PolyGroup layer. Normals are carried through each copy's matrix.
	 */
	virtual void ModifyMesh(const FPCGUtilsModifierContext& Context, UE::Geometry::FDynamicMesh3& Mesh) const override;

	/**
	 * Line mode on a mesh: copy c's translation of the copy's bounds centre, for a source of the given modifier-space
	 * bounds size. Equal to c x the step when Scale Step is 1.
	 */
	FVector GetLineMeshTranslation(int32 CopyIndex, const FVector& BoundsSize) const;

	/** The step translation D for an input of the given component-space bounds size. */
	FVector GetStepTranslation(const FVector& BoundsSize) const;

	/**
	 * Per-copy matrices in component space (row-vector convention: a component-space point times the matrix), copy 0
	 * first and always the identity. Line mode's rotation and scale are about the component-space origin here; the
	 * points path moves them to each point's pivot.
	 */
	TArray<FMatrix> ComputeCopyMatrices(const FVector& BoundsSize, const FPCGUtilsModifierContext* Context = nullptr) const;

	/** Line mode only: the pure rotation/scale part of copy c, and its translation, kept apart. */
	void GetLineCopyParts(int32 CopyIndex, const FVector& BoundsSize, FMatrix& OutRotationScale, FVector& OutTranslation) const;

	int32 ComputeCount(const FVector& BoundsSize, const FPCGUtilsModifierContext* Context) const;

	static FVector AxisVector(EPCGUtilsAxis Axis);
};
