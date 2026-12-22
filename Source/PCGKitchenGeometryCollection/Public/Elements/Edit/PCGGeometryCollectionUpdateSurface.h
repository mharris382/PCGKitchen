// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"
#include "Elements/PCGUtilsFractureElementBase.h"
#include "FunctionLibraries/PCGUtilsGeometryCollectionSurface.h"

#include "PCGGeometryCollectionUpdateSurface.generated.h"

namespace PCGGeometryCollectionUpdateSurfaceConstants
{
	inline const FName CollectionInputPin = TEXT("GC");
	inline const FName CollectionOutputPin = TEXT("GC");
	inline const FName DefaultPreviousSurfaceLayerName = TEXT("GC_PreviousSurface");
}

/**
 * Re-evaluates which faces of a Geometry Collection are exterior and which are interior, from the geometry as it is now.
 *
 * The interior flag is history: a cut marks the faces it makes interior, and they stay interior after the piece on the
 * other side is pruned away, separated or moved. This node runs the exposure test of PCGUtilsGeometryCollectionSurface
 * (ComputeFaceExposure) and rewrites the flag, so faces nothing covers any more become exterior, and everything that
 * reads the classification (GC | Select | With Exterior, GC | Set Materials, GC | To DynMesh's interior layer, Bones To
 * Points' surface attributes, Offset Original Surface) sees the new surface.
 */
UCLASS(BlueprintType, ClassGroup=(Procedural), Category="PCGUtils|Fracture",
	meta=(Keywords="Geometry Collection GC GeometryCollection Update Surface Reevaluate Re-evaluate Recompute Reclassify Exterior Interior Internal Exposed Covered Faces Prune Fracture"))
class PCGKITCHENGEOMETRYCOLLECTION_API UPCGGeometryCollectionUpdateSurfaceSettings : public UPCGUtilsFractureElementBaseSettings
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("GCUpdateSurface"); }
	virtual FText GetDefaultNodeTitle() const override;
	virtual FText GetNodeTooltipText() const override;
#endif

	/**
	 * Which way faces may change. Exposed And Covered: faces nothing covers become exterior and covered faces become
	 * interior. Exposed Only: only interior faces become exterior (after a prune). Covered Only: only exterior faces
	 * become interior (pieces pushed together).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	EPCGUtilsGeometryCollectionReclassifyMode Mode = EPCGUtilsGeometryCollectionReclassifyMode::Both;

	/**
	 * How far, in collection units (cm), a face of another piece may be from a point of this face and still cover it.
	 * The two sides of a cut touch exactly, so a small value is enough; raise it for pieces that were moved slightly.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable, ClampMin="0", UIMin="0", Units="cm"))
	double DistanceTolerance = 0.1;

	/** How far, in degrees, two faces may miss facing exactly opposite ways and still count as the two sides of a cut. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable, ClampMin="0", ClampMax="90", UIMin="0", UIMax="90", Units="Degrees"))
	double NormalTolerance = 10.0;

	/**
	 * Each face is tested at seven points inside it. A face counts as covered when at least this fraction of them lie
	 * against another piece. 0.5 calls a half-covered face covered.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", AdvancedDisplay, meta=(PCG_Overridable, ClampMin="0.01", ClampMax="1", UIMin="0.01", UIMax="1"))
	double CoverageThreshold = 0.5;

	/** Before changing anything, keep the classification the faces had in a face layer (named below). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings|Output", meta=(PCG_Overridable, InlineEditConditionToggle))
	bool bSavePreviousSurface = false;

	/**
	 * Optional output. Name of the face layer (a named PolyGroup layer of the collection) that keeps each face's
	 * classification from before this node: 1 = exterior, 2 = interior, the encoding of the engine's own
	 * GeometryCollectionInternalFaces layer. Every face is written, selected or not; a face a later cut makes gets 0.
	 * GC | To DynMesh emits it as a PolyGroup layer of that name, so Select | By PolyGroup can pick the original
	 * exterior. Must not be None or one of the engine's two layer names.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings|Output", meta=(PCG_Overridable, EditCondition="bSavePreviousSurface"))
	FName PreviousSurfaceLayerName = PCGGeometryCollectionUpdateSurfaceConstants::DefaultPreviousSurfaceLayerName;

protected:
	virtual TArray<FPCGPinProperties> InputPinProperties() const override;
	virtual TArray<FPCGPinProperties> OutputPinProperties() const override;
	virtual FPCGElementPtr CreateElement() const override;
};

class PCGKITCHENGEOMETRYCOLLECTION_API FPCGGeometryCollectionUpdateSurfaceElement : public IPCGElement
{
protected:
	virtual bool ExecuteInternal(FPCGContext* Context) const override;
};
