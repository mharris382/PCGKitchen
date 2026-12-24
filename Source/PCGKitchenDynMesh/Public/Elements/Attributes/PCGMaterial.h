#pragma once

#include "CoreMinimal.h"
#include "Details/PCGUtilsInputShorthands.h"
#include "Elements/PCGUtilsDynMeshProcessBase.h"
#include "Materials/MaterialInterface.h"

#include "PCGUtilsDynMeshNodeColor.h"
#include "PCGMaterial.generated.h"

/** What DynMesh | Set Material does with the material list it is given. */
UENUM(BlueprintType)
enum class EPCGUtilsDynMeshMaterialAssignMode : uint8
{
	/** Assigns Material to the whole mesh, or to the selection. What the node always did. */
	Assign UMETA(DisplayName="Assign"),
	/**
	 * Does nothing to a mesh that already has at least one material. A mesh with none (no list, or a list of empty
	 * slots) gets Default Material everywhere, or on the selection only, and its triangles keep their slots.
	 */
	AssignIfUnassigned UMETA(DisplayName="Assign If Unassigned"),
	/**
	 * Gives Default Material to every slot that has no material: empty slots of the list, and slots triangles use that
	 * the list does not reach. Slots that hold a material keep it, and triangles keep their slots.
	 */
	FillEmptySlots UMETA(DisplayName="Fill Empty Slots")
};

/**
 * Assigns a material to an entire Dynamic Mesh, or to just a selection of it.
 *
 * With a selection, only the selected triangles change. They are moved to the slot that already holds the
 * material, or to a new slot added at the end if no slot holds it. Every other triangle keeps its slot and every
 * existing material stays in the list, so the node can be run repeatedly to build up surfaces by selection.
 *
 * Assign If Unassigned and Fill Empty Slots use Default Material alone, with or without a selection, so a tool can
 * give its own default to parts that brought no material and leave the others as they were authored.
 */
UCLASS(BlueprintType, ClassGroup=(Procedural), Category="PCGUtils|DynMesh", meta=(Keywords="DynMesh mesh selection selector material assign set ids triangles polygroup clear enable all for default fallback unassigned empty slots fill"))
class PCGKITCHENDYNMESH_API UPCGMaterialSettings : public UPCGUtilsDynMeshProcessBaseSettings
{
	GENERATED_BODY()

public:
	UPCGMaterialSettings();

#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("Material"); }
	virtual FText GetDefaultNodeTitle() const override;
	virtual FText GetNodeTooltipText() const override;
	virtual FLinearColor GetNodeTitleColor() const override { return PCGUtilsDynMeshNodeColor::Title; }
	/** Nodes saved as the old Assign Material node (redirected here) named their output pin "In". */
	virtual void ApplyDeprecationBeforeUpdatePins(
		UPCGNode* InOutNode, TArray<TObjectPtr<UPCGPin>>& InputPins, TArray<TObjectPtr<UPCGPin>>& OutputPins) override;
#endif
	/** The mode, when it is not Assign. */
	virtual FString GetAdditionalTitleInformation() const override;

	/**
	 * Assign: Material goes on the whole mesh or the selection. Assign If Unassigned: Default Material goes on a mesh
	 * that has no material at all. Fill Empty Slots: Default Material goes into every slot without a material. The two
	 * fallback modes never read Material.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	EPCGUtilsDynMeshMaterialAssignMode Mode = EPCGUtilsDynMeshMaterialAssignMode::Assign;

	/**
	 * Assign only. The material assigned to the whole mesh or to the supplied selection. Required: with none the mesh
	 * is dropped with a warning. In @Data mode the attribute (default @Data.Material) is read from each mesh, or from
	 * each Builder when it is realised; it must be a Soft Object Path or String naming a material, it is required on
	 * every input, and the constant is not a fallback.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings",
		meta=(PCG_Overridable, EditCondition="Mode == EPCGUtilsDynMeshMaterialAssignMode::Assign", EditConditionHides))
	FPCGUtilsInputShorthandMaterial Material;

	/**
	 * Assign: the material for the triangles outside the selection when the mesh arrives with no material list of its
	 * own. They are given this rather than the selection's material. May be left empty, which leaves those slots
	 * without a material. Unused when the mesh already has materials, or when there is no selection.
	 *
	 * Assign If Unassigned and Fill Empty Slots: the material that is written. Required only on a mesh that needs it: one
	 * that is passed through unchanged never reads it. No selection or Selector is needed.
	 *
	 * In @Data mode the attribute (default @Data.DefaultMaterial) is read from each mesh that needs the value, or from
	 * each Builder when it is realised; it must be a Soft Object Path or String naming a material. A mesh that needs it
	 * and does not carry it fails with an error; Material is never tried in its place.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	FPCGUtilsInputShorthandMaterial DefaultMaterial;

	/**
	 * Assign only. The slot the material is put in when the whole mesh is assigned (no selection). With slot 0 and
	 * Assign To All Triangles on, the mesh is left with this one material. Unused with a selection, which reuses the
	 * slot that already holds the material or adds one.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", AdvancedDisplay,
		meta=(PCG_Overridable, ClampMin="0", EditCondition="Mode == EPCGUtilsDynMeshMaterialAssignMode::Assign", EditConditionHides))
	int32 MaterialSlot = 0;

	/**
	 * Assign only, whole mesh (no selection). On: every triangle is moved to Material Slot. Off: triangles keep the
	 * slots they have and only the material held in Material Slot is replaced, so a mesh whose regions already carry
	 * different materials keeps them.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", AdvancedDisplay,
		meta=(PCG_Overridable, EditCondition="Mode == EPCGUtilsDynMeshMaterialAssignMode::Assign", EditConditionHides))
	bool bAssignToAllTriangles = true;

	virtual TSharedPtr<const FPCGUtilsDynMeshProcessOperation> CreateProcessOperation(
		FPCGContext* InContext) const override;

	/** Topology preserving and fully implemented through its operation, so a Builder can be decorated. */
	virtual bool SupportsDeferredBuilderProcessing() const override { return true; }

protected:
	virtual FPCGElementPtr CreateElement() const override;
};

/** Uses the process base's default executor: all the work lives in the reusable operation. */
class PCGKITCHENDYNMESH_API FPCGMaterialElement : public FPCGUtilsDynMeshProcessBaseElement
{
};

/**
 * Assigns one material to a whole mesh, or to just the effective selection, reusing the slot that already holds
 * the material and adding one only when none does; or, in the two fallback modes, gives Default Material to what has
 * no material. Material assignment never changes topology, so an active Builder selection survives it.
 *
 * Slot rules shared by every mode: a mesh with no material IDs has all its triangles in slot 0; a slot "has a
 * material" when the list reaches it and holds a non-null material (the engine default material counts); a triangle
 * whose ID is negative or at least MaxMaterialSlots is treated as having none, and the list is never grown to reach it.
 */
class PCGKITCHENDYNMESH_API FPCGUtilsDynMeshMaterialOperation final : public FPCGUtilsDynMeshProcessOperation
{
public:
	/** A material list is never grown past this many slots to cover a triangle's ID. */
	static constexpr int32 MaxMaterialSlots = 4096;

	EPCGUtilsDynMeshMaterialAssignMode Mode = EPCGUtilsDynMeshMaterialAssignMode::Assign;

	/**
	 * The constants, resolved at capture time, not evaluation time: an operation must not touch the asset registry
	 * later. Used when the matching input below is Constant (the default, so an operation filled in by hand works).
	 */
	TObjectPtr<UMaterialInterface> AssignedMaterial;
	TObjectPtr<UMaterialInterface> DefaultMaterial;

	/** The settings' inputs. Only Input and Attribute are read here; the constants are the two pointers above. */
	FPCGUtilsInputShorthandMaterial MaterialInput;
	FPCGUtilsInputShorthandMaterial DefaultMaterialInput;

	/**
	 * Materials named by the @Data attributes of the node's own inputs, loaded on the game thread while the node ran,
	 * so a mesh processed on a worker finds its material here. A path that is not here (a Builder whose seed supplies
	 * it) is taken if it is in memory, and loaded only when the operation runs on the game thread.
	 */
	TMap<FSoftObjectPath, TObjectPtr<UMaterialInterface>> PreparedMaterials;

	/** Whole-mesh assignment only; see the settings of the same names. */
	int32 MaterialSlot = 0;
	bool bAssignToAllTriangles = true;

	/** Serial when a value is read per mesh: an unprepared material may then be loaded, which needs the game thread. */
	virtual bool SupportsParallelExecute() const override;

	virtual void GatherReferencedObjects(TArray<const UObject*>& OutObjects) const override;

	virtual bool Execute(
		const FPCGUtilsDynMeshProcessInvocation& Invocation,
		FPCGUtilsDynMeshProcessOutcome& OutOutcome) const override;

private:
	enum class EResolve : uint8 { Ok, Failed };

	/**
	 * The material of one input for this invocation. bRequired: an unset constant or an empty path is an error;
	 * otherwise it gives null. Logs the exact reason and returns Failed.
	 */
	EResolve ResolveMaterial(const FPCGUtilsDynMeshProcessInvocation& Invocation, bool bDefaultInput, bool bRequired,
		UMaterialInterface*& OutMaterial) const;

	bool ExecuteAssign(const FPCGUtilsDynMeshProcessInvocation& Invocation, FPCGUtilsDynMeshProcessOutcome& OutOutcome) const;
	bool ExecuteFallback(const FPCGUtilsDynMeshProcessInvocation& Invocation, FPCGUtilsDynMeshProcessOutcome& OutOutcome) const;
};
