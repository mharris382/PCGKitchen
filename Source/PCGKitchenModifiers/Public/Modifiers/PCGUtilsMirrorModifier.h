// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"
#include "Details/PCGUtilsInputShorthands.h"
#include "Modifiers/PCGUtilsComponentModifier.h"
#include "PCGUtilsMirrorModifier.generated.h"

struct FPCGUtilsModifierPath;

/** Which frame Mirror Plane is relative to. */
UENUM(BlueprintType)
enum class EPCGUtilsMirrorSpace : uint8
{
	/** The modifier's own component. A marker centred on its component mirrors onto itself here. */
	Component,
	/** The component this one is attached to. */
	AttachParent UMETA(DisplayName="Attach Parent"),
	/** The actor's root component, which is the actor transform. */
	ActorRoot UMETA(DisplayName="Actor (Root Component)"),
	/** A scene component on the same actor, found by name (Mirror Component Name). */
	NamedComponent UMETA(DisplayName="Named Component")
};

/** Which side of a mirror plane Clip keeps. */
UENUM(BlueprintType)
enum class EPCGUtilsMirrorClipSide : uint8
{
	/** The side the input mostly is on: the mean of a path's points, the centre of a mesh's bounds. */
	Auto,
	/** The side the plane's axis points to. */
	Positive,
	/** The side the plane's axis points away from. */
	Negative
};

/**
 * Blender's Mirror modifier for PCG components: adds a reflected copy across a plane, per enabled axis, applied
 * X then Y then Z. The plane passes through Mirror Plane's origin with its normal along Mirror Plane's own axis. Mirror Plane is
 * relative to Mirror Space: the component itself, its attach parent, the actor root, or a named sibling component.
 *
 * Paths can be fused. Draw half a shape as an OPEN path with its ends on the plane: each end within Merge
 * Distance of the plane is joined to its mirror twin, and when both ends join the result is a closed path even
 * though the component's own path is open. A closed path with Fuse on gives the union of the two shapes.
 *
 * Parameters: Modifier | Mirror has an override pin for every setting that applies to a node; in a stack, a setting
 * switched to @Data is read from each input's @Data domain.
 *
 * This is the stackable form, for a component's modifier stack and the Modifier nodes; DynMesh | Mirror is the same
 * operation for meshes in a graph, with bounds-relative planes. Both cut and mirror a mesh through
 * PCGUtilsDynMeshMirrorOp, and the plane maths here is that file's too.
 */
UCLASS(BlueprintType, meta=(DisplayName="Mirror"))
class PCGKITCHENMODIFIERS_API UPCGUtilsMirrorModifier : public UPCGUtilsComponentModifier
{
	GENERATED_BODY()

public:
	/** Mirror across the plane whose normal is the mirror plane's X axis. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mirror", meta=(PCG_Overridable, DisplayName="X"))
	FPCGUtilsInputShorthandBoolean bMirrorX = FPCGUtilsInputShorthandBoolean(true, TEXT("MirrorX"));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mirror", meta=(PCG_Overridable, DisplayName="Y"))
	FPCGUtilsInputShorthandBoolean bMirrorY = FPCGUtilsInputShorthandBoolean(false, TEXT("MirrorY"));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mirror", meta=(PCG_Overridable, DisplayName="Z"))
	FPCGUtilsInputShorthandBoolean bMirrorZ = FPCGUtilsInputShorthandBoolean(false, TEXT("MirrorZ"));

	/**
	 * The frame Mirror Plane is relative to (Blender's Mirror Object). Component mirrors across the component's own
	 * planes; Actor (Root Component) mirrors across the actor's, which suits markers centred on their component.
	 * If the frame can't be found (no attach parent, no component with that name) the modifier warns and uses the
	 * component.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mirror", meta=(PCG_NotOverridable))
	EPCGUtilsMirrorSpace MirrorSpace = EPCGUtilsMirrorSpace::Component;

	/** Named Component only: the name of a scene component on the same actor (its variable name in a Blueprint). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mirror", meta=(PCG_NotOverridable, EditCondition="MirrorSpace == EPCGUtilsMirrorSpace::NamedComponent", EditConditionHides))
	FName MirrorComponentName;

	/** Where the mirror planes are, relative to Mirror Space. Identity mirrors across that frame's own planes. Its scale is ignored. The scene gizmo edits it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mirror", meta=(PCG_Overridable))
	FPCGUtilsInputShorthandTransform MirrorPlane = FPCGUtilsInputShorthandTransform(FTransform::Identity, TEXT("MirrorPlane"));

	/**
	 * Blender's Clip. Paths: points past a mirror plane are moved onto it, so a half shape doesn't have to be drawn
	 * exactly on the plane; runs before Fuse, so clipped ends always join. Meshes: the mesh is cut at the plane before it
	 * is mirrored. Clip Side chooses the side kept. Not used on markers.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mirror", meta=(PCG_Overridable))
	bool bClip = false;

	/**
	 * Clip: the side of each plane that is kept. Auto (the default) keeps the side the input mostly is on: the mean
	 * distance of a path's points, the centre of a mesh's bounds. Positive and Negative name the side by the plane's axis.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mirror", meta=(PCG_Overridable, EditCondition="bClip", EditConditionHides))
	EPCGUtilsMirrorClipSide ClipSide = EPCGUtilsMirrorClipSide::Auto;

	/**
	 * Paths only. Open path: join each end within Merge Distance of the plane to its twin; both ends joined gives
	 * a closed path. Closed path: the union of the original and its mirror. Off: two separate paths.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mirror", meta=(PCG_Overridable))
	FPCGUtilsInputShorthandBoolean bFuse = FPCGUtilsInputShorthandBoolean(true, TEXT("Fuse"));

	/** Markers: drop a mirrored point that lands within Merge Distance of its original (a point on the plane). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mirror", meta=(PCG_Overridable))
	FPCGUtilsInputShorthandBoolean bMerge = FPCGUtilsInputShorthandBoolean(true, TEXT("Merge"));

	/** How close to the plane, in cm, a path end (or a marker) must be to be joined (or merged). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mirror", meta=(PCG_Overridable))
	FPCGUtilsInputShorthandDoubleAbs MergeDistance = FPCGUtilsInputShorthandDoubleAbs(10.0, TEXT("MergeDistance"));

	/** Spacing used to trace curved paths before a closed-path union, in cm; at least 0.01 is used. The union result is a linear path. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category="Mirror", meta=(PCG_Overridable))
	FPCGUtilsInputShorthandDoubleAbs UnionTolerance = FPCGUtilsInputShorthandDoubleAbs(0.5, TEXT("UnionTolerance"));

	/**
	 * Point data only. Off: the original and each mirrored copy come out as their own point data, the original first, so each
	 * can carry its own @Data values. On: they all come out in one point data. Modifiers saved before this setting existed
	 * load with it on.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Output", meta=(PCG_Overridable))
	bool bMergePointData = false;

	/** Write which side of each plane a result is on. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Output", meta=(PCG_Overridable, InlineEditConditionToggle))
	bool bWriteMirrorSide = false;

	/**
	 * Optional. int32 attribute: bit 0 set when reflected across X, bit 1 across Y, bit 2 across Z; 0 = original.
	 * Points: on each output's @Data, or per point with Merge Point Data on. Paths: on @Data of each unfused path (a
	 * fused path mixes sides and gets none).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Output", meta=(PCG_Overridable, EditCondition="bWriteMirrorSide"))
	FName MirrorSideAttributeName = TEXT("MirrorSide");

	//~ UPCGUtilsComponentModifier
	virtual void PostLoad() override;
	virtual bool IsSettingUsed(FName SettingName, EPCGUtilsModifierTarget Target) const override;
	virtual EPCGUtilsModifierTarget GetSupportedTargets() const override { return EPCGUtilsModifierTarget::Marker | EPCGUtilsModifierTarget::Path | EPCGUtilsModifierTarget::Mesh; }
	virtual void ModifyPoints(const FPCGUtilsModifierContext& Context, const UPCGBasePointData* In, TArray<UPCGBasePointData*>& Out) const override;
	virtual void ModifyPath(const FPCGUtilsModifierContext& Context, const UPCGSplineData* In, TArray<UPCGSplineData*>& Out) const override;
	/**
	 * Mirrors the mesh across each enabled plane, X then Y then Z, through the shared Mirror op
	 * (PCGUtilsDynMeshMirrorOp::Apply). Clip cuts the mesh at the plane first, keeping the side Clip Side names (Auto:
	 * the side its bounds centre is on). Merge welds the two halves along the plane. Fuse, Union Tolerance and the
	 * mirror side attribute are for paths and markers and are not used on a mesh.
	 */
	virtual void ModifyMesh(const FPCGUtilsModifierContext& Context, UE::Geometry::FDynamicMesh3& Mesh) const override;

	/** The axes in use, X Y Z order (0, 1, 2). */
	TArray<int32> GetActiveAxes() const;

	/**
	 * The frame Mirror Plane is relative to, in world space, for a modifier on Owner (a scene component). False, with
	 * the reason in OutProblem, when Mirror Space names a frame that doesn't exist; OutFrame is then ModifierToWorld.
	 */
	bool GetMirrorFrameToWorld(const UObject* Owner, const FTransform& ModifierToWorld, FTransform& OutFrame, FText& OutProblem) const;

	/** Mirror Plane resolved into modifier (component) space, scale removed. Warns through Context if its frame is missing. */
	FTransform ResolvePlane(const FPCGUtilsModifierContext& Context) const;

	/** Modifier-space reflection across one plane of a resolved plane (row-vector convention). */
	static FMatrix GetReflection(const FTransform& Plane, int32 Axis);

	/** Signed distance of a modifier-space point from one plane. */
	static double PlaneDistance(const FTransform& Plane, int32 Axis, const FVector& Point);

	/** One plane's normal in modifier space. */
	static FVector PlaneNormal(const FTransform& Plane, int32 Axis);

	/** Blender's Clip on one plane: points on the side not kept (Auto: the side the path mostly isn't on) are moved onto the plane. */
	static void ClipToPlane(const FTransform& Plane, int32 Axis, FPCGUtilsModifierPath& Path, EPCGUtilsMirrorClipSide Side = EPCGUtilsMirrorClipSide::Auto);

	/** A path reflected by one plane, reversed so it winds the same way as the original. */
	static FPCGUtilsModifierPath ReflectReversed(const FPCGUtilsModifierPath& Path, const FMatrix& Reflection);

private:
	void MirrorPathOnce(const FPCGUtilsModifierContext& Context, const FTransform& Plane, int32 Axis, const FPCGUtilsModifierPath& Path, int32 Side, TArray<TPair<FPCGUtilsModifierPath, int32>>& Out) const;
	bool FuseOpen(const FPCGUtilsModifierContext& Context, const FTransform& Plane, int32 Axis, const FPCGUtilsModifierPath& Path, TArray<TPair<FPCGUtilsModifierPath, int32>>& Out) const;
	bool UnionClosed(const FPCGUtilsModifierContext& Context, const FTransform& Plane, int32 Axis, const FPCGUtilsModifierPath& Path, TArray<TPair<FPCGUtilsModifierPath, int32>>& Out) const;
};
