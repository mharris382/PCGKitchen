// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"
#include "Elements/PCGUtilsFractureElementBase.h"

#include "PCGGeometryCollectionMergeIntoNeighbors.generated.h"

namespace PCGGeometryCollectionMergeIntoNeighborsConstants
{
	inline const FName CollectionInputPin = TEXT("GC");
	inline const FName CollectionOutputPin = TEXT("GC");
}

/** Which of the pieces it touches a piece is merged into. */
UENUM()
enum class EPCGGeometryCollectionMergeNeighbor : uint8
{
	/** The one it shares the most surface with, so the joined piece keeps the most natural shape. */
	LargestContact UMETA(DisplayName="Largest Contact Area"),

	/** The one with the largest volume. */
	LargestPiece UMETA(DisplayName="Largest Piece"),

	/** The one whose bounds centre is nearest. */
	NearestCenter UMETA(DisplayName="Nearest Center")
};

/**
 * Merges the selected pieces into the pieces they touch, so small or thin leftovers of a fracture disappear without
 * leaving a hole. GC | Prune deletes them instead.
 *
 * Uses the engine's MergeBones, the same backend as Fracture Mode's Tiny Geo tool. Lives in this module rather than next
 * to Prune because that backend is PlanarCut.
 */
UCLASS(BlueprintType, ClassGroup=(Procedural), Category="PCGUtils|Fracture",
	meta=(Keywords="Geometry Collection GC Merge Combine Recombine Join Weld Neighbour Tiny Geo Small Thin Sliver Slivers Fix Clean Auto Magnet Bones Pieces Fracture"))
class PCGKITCHENFRACTURE_API UPCGGeometryCollectionMergeIntoNeighborsSettings : public UPCGUtilsFractureElementBaseSettings
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("MergeGCIntoNeighbors"); }
	virtual FText GetDefaultNodeTitle() const override;
	virtual FText GetNodeTooltipText() const override;
#endif

	/** Which touching piece each selected piece goes into. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	EPCGGeometryCollectionMergeNeighbor Neighbor = EPCGGeometryCollectionMergeNeighbor::LargestContact;

	/**
	 * Only merge into pieces under the same parent bone, so a sliver of one brick never joins the brick next to it. Off, any
	 * touching piece will do, and clusters left with no pieces are removed.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	bool bSameParentOnly = true;

	/**
	 * Remove the cut between the joined pieces and connect their surfaces, so the result is one solid. Off, the pieces are
	 * only put together in one bone and the faces of the cut stay inside it, which is faster.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	bool bWeldPieces = true;

protected:
	virtual TArray<FPCGPinProperties> InputPinProperties() const override;
	virtual TArray<FPCGPinProperties> OutputPinProperties() const override;
	virtual FPCGElementPtr CreateElement() const override;
};

class PCGKITCHENFRACTURE_API FPCGGeometryCollectionMergeIntoNeighborsElement : public IPCGElement
{
protected:
	virtual bool ExecuteInternal(FPCGContext* Context) const override;
};
