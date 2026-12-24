// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"
#include "Details/PCGUtilsInputShorthands.h"
#include "Factories/PCGUtilsDynMeshFactoryProvider.h"
#include "Factories/PCGUtilsDynMeshPainterFactory.h"
#include "Types/PCGUtilsDynMeshSpace.h"

#include "PCGDynMeshCurvaturePainter.generated.h"

/** Which curvature Painter | Curvature gives, and how its sign becomes a 0 to 1 value. */
UENUM()
enum class EPCGUtilsPainterCurvatureOutput : uint8
{
	Convex UMETA(DisplayName="Convex", ToolTip="Exposed edges and corners are 1, flat and concave areas 0. The mask for edge wear."),
	Concave UMETA(DisplayName="Concave", ToolTip="Cavities and inside corners are 1, flat and convex areas 0. The mask for dirt."),
	Signed UMETA(DisplayName="Signed (0.5 Is Flat)", ToolTip="Both in one value: 0 is fully concave, 0.5 flat, 1 fully convex."),
	Absolute UMETA(DisplayName="Absolute", ToolTip="Any bend is 1, convex or concave. Flat areas are 0.")
};

/** Configuration of a Curvature Painter. */
UCLASS(BlueprintType, ClassGroup=(Procedural), Category="PCGUtils|DynMesh|Painters")
class PCGKITCHENPAINTER_API UPCGDynMeshCurvaturePainterFactoryData : public UPCGUtilsDynMeshPainterFactoryData
{
	GENERATED_BODY()

public:
	UPROPERTY()
	EPCGUtilsPainterCurvatureOutput Output = EPCGUtilsPainterCurvatureOutput::Convex;

	UPROPERTY()
	FPCGUtilsInputShorthandDoubleAbs Radius = FPCGUtilsInputShorthandDoubleAbs(5.0, TEXT("CurvatureRadius"));

	UPROPERTY()
	EPCGUtilsDynMeshSpace Space = EPCGUtilsDynMeshSpace::World;

	UPROPERTY()
	double MinAngle = 0.0;

	UPROPERTY()
	double MaxAngle = 90.0;

	UPROPERTY()
	bool bOpenEdgesAreConvex = false;

protected:
	virtual TSharedPtr<FPCGUtilsDynMeshPainterOperation> CreateOperationInternal() const override;
	virtual void AddToCrc(FArchiveCrc32& Ar, bool bFullDataCrc) const override;
};

/**
 * Paints by how far the surface turns around each vertex: convex edges, concave edges or both.
 *
 * The measure is the angle the surface turns through within Radius of the vertex, not the angle between two
 * neighbouring triangles, so it does not depend on how finely the mesh is divided. Mesh normals are not used.
 */
UCLASS(BlueprintType, ClassGroup=(Procedural), Category="PCGUtils|DynMesh|Painters",
	meta=(Keywords="DynMesh Painter curvature convex concave edge wear cavity crease dihedral angle bevel dirt mask"))
class PCGKITCHENPAINTER_API UPCGDynMeshCurvaturePainterProviderSettings : public UPCGUtilsDynMeshFactoryProviderSettings
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("DynMeshCurvaturePainter"); }
	virtual FText GetDefaultNodeTitle() const override;
	virtual FText GetNodeTooltipText() const override;
	virtual FString GetAdditionalTitleInformation() const override;
#endif

	/** Which curvature is painted: exposed edges, cavities, both with 0.5 as flat, or any bend. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	EPCGUtilsPainterCurvatureOutput Output = EPCGUtilsPainterCurvatureOutput::Convex;

	/**
	 * How far around each vertex the bend is measured, in the units of Space. It is the width of the mask on each side
	 * of an edge, and it smooths: details smaller than Radius merge. A round surface needs a Radius larger than its
	 * triangles to be measured the same at any density. Cost grows with the number of triangles inside one Radius.
	 *
	 * @Data mode reads one positive number per target mesh from its @Data domain (attribute default "CurvatureRadius"):
	 * Integer32, Integer64, Float or Double. The attribute is required on every target.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	FPCGUtilsInputShorthandDoubleAbs Radius = FPCGUtilsInputShorthandDoubleAbs(5.0, TEXT("CurvatureRadius"));

	/** Where Radius and the shape are measured: World centimetres (scaled targets included), or the mesh's own coordinates. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	EPCGUtilsDynMeshSpace Space = EPCGUtilsDynMeshSpace::World;

	/** Bends up to this angle count as flat. Raise it to ignore gentle curves and surface noise. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable, ClampMin="0", UIMax="180", Units="Degrees"))
	double MinAngle = 0.0;

	/** The bend that gives the full value. 90 makes the edge of a box 1. Lower it to make soft bends stronger. Must be above Min Angle. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable, ClampMin="0", UIMax="180", Units="Degrees"))
	double MaxAngle = 90.0;

	/**
	 * Treat the open border of a mesh as a convex edge that turns 180 degrees, as the rim of a thin sheet would. Off, a
	 * border has no curvature of its own, and a crease running into it keeps its full strength.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	bool bOpenEdgesAreConvex = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", AdvancedDisplay, meta=(PCG_Overridable))
	int32 Priority = 0;

	virtual FName GetMainOutputPin() const override;
	virtual UPCGUtilsDynMeshFactoryData* CreateFactory(
		FPCGContext* InContext, UPCGUtilsDynMeshFactoryData* InFactory = nullptr) const override;

protected:
	virtual const FPCGDataTypeBaseId& GetFactoryTypeId() const override;
};
