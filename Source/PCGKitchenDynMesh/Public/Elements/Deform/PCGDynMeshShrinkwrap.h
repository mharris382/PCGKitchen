// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"
#include "Details/PCGUtilsInputShorthands.h"
#include "Elements/PCGUtilsDynMeshProcessBase.h"
#include "Factories/PCGUtilsDynMeshSelectorOutputs.h"
#include "MeshTarget/PCGUtilsFeatherSelectorOutput.h"
#include "MeshTarget/PCGUtilsMeshTargetTypes.h"
#include "PCGUtilsDynMeshNodeColor.h"
#include "Types/PCGUtilsDynMeshSpace.h"

#include "PCGDynMeshShrinkwrap.generated.h"

class UPCGDynamicMeshData;

/** How each vertex finds its place on the target. */
UENUM(BlueprintType)
enum class EPCGUtilsDynMeshShrinkwrapMode : uint8
{
	NearestPoint UMETA(ToolTip="The closest point of the target's surface."),
	VertexNormal UMETA(ToolTip="The first hit along the line of the vertex's own normal."),
	FixedDirection UMETA(ToolTip="The first hit along Direction, the same for every vertex.")
};

/** Which way along its line a vertex looks for the target. */
UENUM(BlueprintType)
enum class EPCGUtilsDynMeshShrinkwrapSide : uint8
{
	Both UMETA(ToolTip="Forward and backward; the nearer hit is used."),
	Forward UMETA(ToolTip="Along the normal or Direction only."),
	Backward UMETA(ToolTip="Against the normal or Direction only.")
};

/**
 * Projects the vertices of a DynMesh onto another DynMesh. Topology, UVs, colors, materials and PolyGroups are kept; only
 * vertex positions (and normals) change. With a DynMesh Selection or a Selector only the selected vertices move, and a
 * feathered Selection Restoration scales how far each goes. See Docs/PCGUtilsDynMesh/Shrinkwrap.md.
 */
UCLASS(BlueprintType, ClassGroup=(Procedural), Category="PCGUtils|DynMesh",
	meta=(Keywords="DynMesh mesh selection selector shrinkwrap shrink wrap project projection onto surface snap conform drape decal retopo nearest closest target deform feather falloff"))
class PCGKITCHENDYNMESH_API UPCGDynMeshShrinkwrapSettings : public UPCGUtilsDynMeshProcessBaseSettings
{
	GENERATED_BODY()

public:
	UPCGDynMeshShrinkwrapSettings();

#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("DynMeshShrinkwrap"); }
	virtual FText GetDefaultNodeTitle() const override;
	virtual FText GetNodeTooltipText() const override;
	virtual FLinearColor GetNodeTitleColor() const override { return PCGUtilsDynMeshNodeColor::Title; }
	virtual EPCGChangeType GetChangeTypeForProperty(FPropertyChangedEvent& PropertyChangedEvent) const override;
#endif
	virtual FString GetAdditionalTitleInformation() const override;

	/** How each vertex finds its place on the target. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	EPCGUtilsDynMeshShrinkwrapMode Mode = EPCGUtilsDynMeshShrinkwrapMode::NearestPoint;

	/** Fixed Direction: the direction every vertex is projected along, in Direction Space. Normalized; must not be zero. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings",
		meta=(PCG_Overridable, EditCondition="Mode==EPCGUtilsDynMeshShrinkwrapMode::FixedDirection", EditConditionHides))
	FVector Direction = FVector(0.0, 0.0, -1.0);

	/** Fixed Direction: the coordinates Direction is given in. World goes through the PCG target actor's transform. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings",
		meta=(PCG_Overridable, EditCondition="Mode==EPCGUtilsDynMeshShrinkwrapMode::FixedDirection", EditConditionHides))
	EPCGUtilsDynMeshSpace DirectionSpace = EPCGUtilsDynMeshSpace::MeshLocal;

	/** Vertex Normal and Fixed Direction: which way along its line a vertex looks for the target. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings",
		meta=(PCG_Overridable, EditCondition="Mode!=EPCGUtilsDynMeshShrinkwrapMode::NearestPoint", EditConditionHides))
	EPCGUtilsDynMeshShrinkwrapSide Side = EPCGUtilsDynMeshShrinkwrapSide::Both;

	/**
	 * Distance kept from the target, in mesh units, along the target's surface normal where the vertex lands: positive
	 * is outside the target, negative inside. At an edge or corner of the target the normals around it are averaged.
	 *
	 * @Data mode reads one number per input from that input's @Data domain; default attribute ShrinkwrapOffset. The
	 * attribute is required on every input: one without it fails with an error and is skipped.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	FPCGUtilsInputShorthandDouble Offset;

	/**
	 * Farthest a vertex may be from its place on the target's surface, in mesh units, measured along the projection and
	 * before Offset. A vertex that finds nothing nearer stays where it is. 0 is no limit.
	 *
	 * @Data mode reads one number per input from that input's @Data domain; default attribute ShrinkwrapMaxDistance,
	 * required on every input. A negative value is an error.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	FPCGUtilsInputShorthandDoubleAbs MaxDistance;

	/**
	 * How far each vertex goes towards its place on the target: 0 stays, 1 arrives. A feathered selection's weight
	 * multiplies it.
	 *
	 * @Data mode reads one number per input from that input's @Data domain; default attribute ShrinkwrapStrength,
	 * required on every input. A value outside 0 to 1 is an error.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	FPCGUtilsInputShorthandDouble01 Strength;

	/**
	 * Vertex Normal: vertices at the same position are projected along the average of their normals, so a mesh with split
	 * vertices (hard edges stored as separate vertices) does not tear. Off: each uses its own normal.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings",
		meta=(PCG_Overridable, EditCondition="Mode==EPCGUtilsDynMeshShrinkwrapMode::VertexNormal", EditConditionHides))
	bool bAverageCoincidentVertices = true;

	/** Vertices closer than this (mesh units) count as coincident. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings",
		meta=(PCG_Overridable, ClampMin="0", EditCondition="Mode==EPCGUtilsDynMeshShrinkwrapMode::VertexNormal && bAverageCoincidentVertices", EditConditionHides))
	double CoincidentTolerance = 0.01;

	/** Recompute normals after moving (keeping hard edges): the whole mesh, or only around the selection. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	bool bRecomputeNormals = true;

	/** The border of the selected region: the edges between it and the rest of the mesh, where the shrinkwrap starts. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Selections", meta=(DisplayName="Boundary"))
	FPCGUtilsDynMeshSelectorOutputSettings BoundaryOutput;

	/** The vertices inside the feather: moved part of the way (weight above 0 and below 1). Only while Selection Restoration is Feathered. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Selections",
		meta=(DisplayName="Feathered", EditCondition="IsFeatheredOutputAvailable()", EditConditionHides))
	FPCGUtilsDynMeshSelectorOutputSettings FeatheredOutput;

	/**
	 * How the selected region's new positions blend into the rest of the mesh. Hard: every selected vertex goes all the
	 * way. Feathered: the weight rises from 0 at the selection's border to 1 at Feather Distance inside it.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Selections", meta=(DisplayName="Selection Restoration", PCG_Overridable))
	FPCGUtilsSelectionBlendOptions SelectionBlend;

	/**
	 * Name of the extended PolyGroup layer (int32 per face) the Boundary output reads, written on every result while a
	 * Selection Output is enabled: 1 = a face of the selected region (all three corners selected), 0 = any other face.
	 * Optional: None generates a name from this node's path (PCGUtils.Shrinkwrap.<path>). Reusing a name replaces that layer.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Selections",
		meta=(PCG_Overridable, EditCondition="ShowRegionLayerName()", EditConditionHides))
	FName RegionLayerName = NAME_None;

	/**
	 * Name of the vertex weight layer (one float per vertex) the Feathered output reads, written on every result while that
	 * output is enabled: 0 = did not move, 1 = went all the way, in between = inside the feather. Optional: None generates a
	 * name from this node's path (PCGUtils.Shrinkwrap.Feather.<path>). Reusing a name replaces that layer.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Selections",
		meta=(PCG_Overridable, EditCondition="ShowFeatherLayerName()", EditConditionHides))
	FName FeatherLayerName = NAME_None;

	UFUNCTION()
	bool IsFeatheredOutputAvailable() const { return PCGUtilsDynMeshFeatherOutput::IsFeathered(SelectionBlend); }

	UFUNCTION()
	bool ShowRegionLayerName() const { return HasEnabledSelectorOutputs(); }

	UFUNCTION()
	bool ShowFeatherLayerName() const { return PCGUtilsDynMeshFeatherOutput::IsEnabled(FeatheredOutput, SelectionBlend); }

	/** The layer names in effect: the settings above, or the automatic names. */
	FName GetRegionLayerName() const;
	FName GetFeatherLayerName() const;

	//~Begin UPCGUtilsDynMeshProcessBaseSettings interface
	virtual void GetSelectorOutputs(TArray<FPCGUtilsDynMeshSelectorOutputDeclaration>& OutOutputs) const override;
	virtual FName GetSelectorOutputLayerName() const override { return GetRegionLayerName(); }
	virtual TSharedPtr<const FPCGUtilsDynMeshProcessOperation> CreateProcessOperation(FPCGContext* InContext) const override;
	/**
	 * No Builders: a Builder's mesh has no place in the actor until it is realised at its points, so there is nothing to
	 * relate the target to. Realize it first.
	 */
	virtual bool SupportsDeferredBuilderProcessing() const override { return false; }
	//~End UPCGUtilsDynMeshProcessBaseSettings interface

	/** Label of the required target mesh pin. */
	static const FName TargetPinLabel;

protected:
	virtual TArray<FPCGPinProperties> InputPinProperties() const override;
	virtual FPCGElementPtr CreateElement() const override;
};

/** Default process executor; the target is read and indexed in CreateProcessOperation on the game thread. */
class PCGKITCHENDYNMESH_API FPCGDynMeshShrinkwrapElement final : public FPCGUtilsDynMeshProcessBaseElement
{
public:
	/** Resolving target actors needs the game thread. */
	virtual bool CanExecuteOnlyOnMainThread(FPCGContext*) const override { return true; }
};

/** One target mesh with its spatial index. Immutable once built, so inputs query it in parallel. */
struct FPCGUtilsDynMeshShrinkwrapTarget;

class PCGKITCHENDYNMESH_API FPCGUtilsDynMeshShrinkwrapOperation final : public FPCGUtilsDynMeshProcessOperation
{
public:
	/** One target for every input, or one per input (indexed by the invocation's InputIndex). */
	TArray<TSharedPtr<const FPCGUtilsDynMeshShrinkwrapTarget>> Targets;

	EPCGUtilsDynMeshShrinkwrapMode Mode = EPCGUtilsDynMeshShrinkwrapMode::NearestPoint;
	FVector Direction = FVector::DownVector;
	EPCGUtilsDynMeshSpace DirectionSpace = EPCGUtilsDynMeshSpace::MeshLocal;
	EPCGUtilsDynMeshShrinkwrapSide Side = EPCGUtilsDynMeshShrinkwrapSide::Both;
	FPCGUtilsInputShorthandDouble Offset;
	FPCGUtilsInputShorthandDoubleAbs MaxDistance;
	FPCGUtilsInputShorthandDouble01 Strength;
	bool bAverageCoincidentVertices = true;
	double CoincidentTolerance = 0.01;
	bool bRecomputeNormals = true;
	FPCGUtilsSelectionBlendOptions SelectionBlend;
	/** The layers to write for the Selection Outputs; None writes nothing. */
	FName RegionLayerName = NAME_None;
	FName FeatherLayerName = NAME_None;

	virtual bool Execute(const FPCGUtilsDynMeshProcessInvocation& Invocation, FPCGUtilsDynMeshProcessOutcome& OutOutcome) const override;
	/** The targets' actor transforms: the only thing read that is not in the settings or the input data. */
	virtual void AddToConfigCrc(FArchive& Ar) const override;
};
