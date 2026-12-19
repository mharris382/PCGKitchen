// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"
#include "Elements/Creation/PCGDynMeshRealizeBuilders.h"
#include "Elements/PCGUtilsDynMeshProcessBase.h"
#include "PCGUtilsDynMeshNodeColor.h"

#include "PCGDynMeshToBounds.generated.h"

/** What DynMesh | To Bounds makes one box of. */
UENUM()
enum class EPCGUtilsDynMeshBoundsPer : uint8
{
	/** One box per island, as Islands By divides the mesh or selection. */
	Island,
	/** One box around the whole mesh, or around everything selected. */
	Whole
};

/** What separates two neighbouring triangles into different islands. Triangles that share no edge are always separate. */
UENUM()
enum class EPCGUtilsDynMeshBoundsIsland : uint8
{
	/** Nothing: every connected patch is one island. */
	Connected,
	/** An edge the surface bends at by more than Normal Angle. A cube gives its six sides. */
	Normal,
	/** A change of PolyGroup. */
	PolyGroup UMETA(DisplayName = "PolyGroup"),
	/** A seam in the first UV channel. */
	UV UMETA(DisplayName = "UV"),
	/** A change of material ID. */
	Material
};

/** How DynMesh | To Bounds turns its boxes. */
UENUM()
enum class EPCGUtilsDynMeshBoundsOrientation : uint8
{
	/** Along the mesh's own axes. */
	Mesh,
	/** Along the world axes. */
	World,
	/** Z along the island's average normal, X along its longest direction: lies flat on a sloped face. */
	Surface,
	/** The smallest box that holds the island, whichever way that turns it. */
	Smallest
};

namespace PCGUtilsDynMeshBounds
{
	struct PCGKITCHENDYNMESH_API FIsland
	{
		/** Mesh triangles, ascending. Empty for an island of a vertex or edge selection. */
		TArray<int32> Triangles;
		/** Mesh vertices, ascending. */
		TArray<int32> Vertices;
	};

	/**
	 * The islands of Mesh, or of Selection when given, ordered by lowest element ID. Triangles are joined across a shared
	 * edge unless By separates them there; the edges of an edge selection are joined at shared vertices; the vertices of
	 * a vertex selection along mesh edges. bWhole puts everything in one island. Nothing selected gives no island.
	 */
	PCGKITCHENDYNMESH_API TArray<FIsland> FindIslands(const UE::Geometry::FDynamicMesh3& Mesh, const UE::Geometry::FGeometrySelection* Selection,
		bool bWhole, EPCGUtilsDynMeshBoundsIsland By, double NormalAngle);
}

/**
 * DynMesh | To Bounds: bounding boxes of a mesh as points, one per island or one around everything. With a Selection or a
 * Selector only the selected elements count, so selecting the faces that look up gives one box per patch of them. Each
 * point sits at its box's centre and carries the box as its bounds, ready for Select | In Bounds, for spawning, or for
 * filtering by size. GC | Bones To Points does the same for the pieces of a Geometry Collection.
 */
UCLASS(BlueprintType, ClassGroup=(Procedural), Category="PCGUtils|DynMesh",
	meta=(Keywords="DynMesh mesh selection selector to bounds bounding box boxes aabb obb extents size islands normal polygroup uv material convert points get",
		PCGUtilsDoc="PCGUtilsDynMesh/ToBounds.md"))
class PCGKITCHENDYNMESH_API UPCGDynMeshToBoundsSettings : public UPCGUtilsDynMeshProcessBaseSettings
{
	GENERATED_BODY()

public:
	/** This node's element runs its own loop over the inputs, not the process base's, so it has no Cache Result. */
	virtual bool SupportsResultCache() const override { return false; }
	/** Own executor, see above. */
	virtual bool SupportsParallelInputs() const override { return false; }
	/** Reads the mesh and emits points, so it can take the mesh and the selection from one bound Selector. */
	virtual bool OffersBoundSelectorInput() const override { return true; }

#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("DynMeshToBounds"); }
	virtual FText GetDefaultNodeTitle() const override;
	virtual FText GetNodeTooltipText() const override;
	virtual FLinearColor GetNodeTitleColor() const override { return PCGUtilsDynMeshNodeColor::Title; }
	/** The mesh is in the target actor's space; the points are world space. */
	virtual bool UsesLocalSpaceConversion() const override { return true; }
	/** Two palette entries: the node as it is, and one with Use Bound Selector on (found when dragging from a bound Selector). */
	virtual TArray<FPCGPreConfiguredSettingsInfo> GetPreconfiguredInfo() const override;
	virtual bool OnlyExposePreconfiguredSettings() const override { return true; }
	virtual bool GroupPreconfiguredSettings() const override { return false; }
#endif
	virtual void ApplyPreconfiguredSettings(const FPCGPreConfiguredSettingsInfo& PreconfiguredInfo) override;

	/** One box per island, or one around the whole mesh or selection. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	EPCGUtilsDynMeshBoundsPer BoundsPer = EPCGUtilsDynMeshBoundsPer::Island;

	/**
	 * What divides the triangles into islands, besides not touching. Only selected triangles count, so two selected patches
	 * that meet through unselected ones are two islands. Vertex and edge selections are always divided by Connected.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings",
		meta=(PCG_Overridable, EditCondition="BoundsPer == EPCGUtilsDynMeshBoundsPer::Island", EditConditionHides))
	EPCGUtilsDynMeshBoundsIsland IslandsBy = EPCGUtilsDynMeshBoundsIsland::Connected;

	/** Neighbouring triangles whose normals differ by more than this many degrees are in different islands. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings",
		meta=(PCG_Overridable, ClampMin="0", ClampMax="180", Units="Degrees",
			EditCondition="BoundsPer == EPCGUtilsDynMeshBoundsPer::Island && IslandsBy == EPCGUtilsDynMeshBoundsIsland::Normal", EditConditionHides))
	double NormalAngle = 15.0;

	/** How each box is turned. The point takes the box's rotation; its bounds are the box's size, at scale 1. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	EPCGUtilsDynMeshBoundsOrientation Orientation = EPCGUtilsDynMeshBoundsOrientation::Mesh;

	/**
	 * Added to both ends of each box axis, in centimetres. A flat island has a box with no thickness; give it some here
	 * when Select | In Bounds has to catch what lies just off the surface.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable, ClampMin="0"))
	FVector Padding = FVector::ZeroVector;

	/** A Builder on In, or a Selector bound to one: where the Builder's origin sits when it is built for this, as in DynMesh | To Points. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings|Builders", meta=(PCG_Overridable))
	EPCGUtilsDynMeshBuilderSpace BuilderSpace = EPCGUtilsDynMeshBuilderSpace::ActorLocal;

	/** Optional output point attribute (int32): the island's number within its mesh, in order of lowest element ID. None writes nothing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings|Output", meta=(PCG_Overridable))
	FName IslandIndexAttribute = TEXT("IslandIndex");

	/** Optional output point attribute (int32): how many triangles the box was made from, 0 for a vertex or edge selection. None writes nothing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings|Output", meta=(PCG_Overridable))
	FName TriangleCountAttribute = TEXT("TriangleCount");

	/** Optional output point attribute (double): the surface area of those triangles in square centimetres, in output space. None writes nothing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings|Output", meta=(PCG_Overridable))
	FName AreaAttribute = TEXT("Area");

	/** Copy the mesh's @Data attributes onto the points' @Data. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings|Output", meta=(PCG_Overridable))
	bool bCopyDataAttributes = true;

protected:
	virtual TArray<FPCGPinProperties> InputPinProperties() const override;
	virtual TArray<FPCGPinProperties> OutputPinProperties() const override;
	virtual FPCGElementPtr CreateElement() const override;
};

class PCGKITCHENDYNMESH_API FPCGDynMeshToBoundsElement : public FPCGUtilsDynMeshProcessBaseElement
{
public:
	/** Builders are built here. */
	virtual bool CanExecuteOnlyOnMainThread(FPCGContext* Context) const override { return true; }

protected:
	virtual bool ExecuteInternal(FPCGContext* Context) const override;
};
