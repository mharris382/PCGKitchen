// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"
#include "Elements/Creation/CreatePrimitive/PCGCreatePrimitiveSettingsBase.h"
#include "Elements/Creation/PrimitiveBuilder/PCGPrimitiveBuilderFactory.h"
#include "Image/PCGUtilsGreyscaleImage.h"
#include "Vectorization/PCGUtilsVectorizationLibrary.h"

#include "PCGImagePrimitive.generated.h"

class UTexture;
struct FPCGUtilsImageTrace;
namespace UE::Geometry { class FDynamicMesh3; }

/** What Builder | Image makes of the traced outlines. */
UENUM(BlueprintType)
enum class EPCGUtilsImageBuilderShape : uint8
{
	/** The shapes filled in: a flat face per shape with its holes cut out. */
	Plane,
	/** A flat band of Ring Width along every outline, holes included. */
	Ring
};

/** Where Builder | Image's ring lies relative to the traced outline. */
UENUM(BlueprintType)
enum class EPCGUtilsImageRingSide : uint8
{
	/** Half the width on each side of the outline. */
	Centered,
	/** Inside the shape: the outline is the band's outer edge. */
	Inside,
	/** Outside the shape: the outline is the band's inner edge. */
	Outside
};

/** The shape settings of Builder | Image, shared by the node and the options object it makes. */
USTRUCT(BlueprintType)
struct PCGKITCHENTEXTURES_API FPCGUtilsImageShapeOptions
{
	GENERATED_BODY()

	/** Plane fills the traced shapes; Ring makes a band along their outlines. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (PCG_Overridable))
	EPCGUtilsImageBuilderShape Shape = EPCGUtilsImageBuilderShape::Plane;

	/** Width of the whole image in centimetres before fitting; its height follows its aspect ratio. Must be above 0. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (PCG_Overridable, ClampMin = "0.01", Units = "cm"))
	double ImageWidth = 100.0;

	/** Width of the band in centimetres, before fitting. Must be above 0. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings",
		meta = (PCG_Overridable, ClampMin = "0.001", Units = "cm", EditCondition = "Shape == EPCGUtilsImageBuilderShape::Ring", EditConditionHides))
	double RingWidth = 5.0;

	/** Which side of the traced outline the band lies on. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings",
		meta = (PCG_Overridable, EditCondition = "Shape == EPCGUtilsImageBuilderShape::Ring", EditConditionHides))
	EPCGUtilsImageRingSide RingSide = EPCGUtilsImageRingSide::Centered;

	/** Straight segments per curve segment. Only Curve Fit makes curves. At least 1. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings",
		meta = (PCG_Overridable, ClampMin = "1", UIMax = "32"))
	int32 CurveSteps = 8;
};

namespace PCGUtilsImagePrimitive
{
	/**
	 * The flat mesh of Trace in local XY, facing +Z, centred on the image's centre: one PolyGroup per separate piece
	 * (from 1), normals, and UVs that lay the image itself over the mesh. Null, with the reason in OutError, when it has
	 * no triangles.
	 */
	PCGKITCHENTEXTURES_API TSharedPtr<const UE::Geometry::FDynamicMesh3> BuildMesh(
		const FPCGUtilsImageTrace& Trace, const FPCGUtilsImageShapeOptions& Options, FText& OutError);
}

/**
 * The options object behind Builder | Image: the same role UPCGCreatePrimitiveStaticMeshSettings plays for a Static Mesh.
 * The mesh is made when the Builder node runs, on the game thread, so realising it later on any thread only copies it.
 * Everything that decides the mesh is reflected, ContentHash included, so the Builder's CRC changes with the image.
 */
UCLASS(DisplayName = "Image")
class PCGKITCHENTEXTURES_API UPCGCreatePrimitiveImageSettings : public UPCGCreatePrimitiveSettingsBase
{
	GENERATED_BODY()

public:
	UPROPERTY()
	FSoftObjectPath Image;

	UPROPERTY()
	FPCGUtilsImageSampleOptions Sampling;

	UPROPERTY()
	FPCGUtilsVectorizeOptions Vectorization;

	UPROPERTY()
	FPCGUtilsImageShapeOptions ShapeOptions;

	/** Hash of the made mesh's vertices and triangles: an edited image changes the Builder CRC. */
	UPROPERTY()
	uint32 ContentHash = 0;

	/** Not reflected: a duplicated object makes it again on the game thread, from the cached trace. */
	TSharedPtr<const UE::Geometry::FDynamicMesh3> Mesh;

	virtual void AppendPrimitive(UDynamicMesh* TargetMesh, const FTransform& Transform) const override;
};

/**
 * A Builder whose shape is traced from an image: either the shapes filled in (Plane) or a band along their outlines
 * (Ring), flat in local XY and facing +Z, with the image's right edge toward +Y and its top edge toward +X. It is a leaf
 * like the primitive Builders, with the same Fitting settings; being flat, its thickness never limits a uniform fit.
 * Give it depth with DynMesh | Extrude Faces or DynMesh | Offset after it. Path | From Image gives the outlines as paths.
 */
UCLASS(BlueprintType, ClassGroup = (Procedural), Category = "PCGKitchen",
	meta = (Keywords = "DynMesh Builder Build Builders deferred create realize shape image texture trace vectorize silhouette mask logo emblem sign decal plane ring outline border", PCGUtilsDoc = "PCGUtilsTextures.md"))
class PCGKITCHENTEXTURES_API UPCGImageBuilderSettings : public UPCGPrimitiveBuilderProviderSettingsBase
{
	GENERATED_BODY()

public:
	UPCGImageBuilderSettings();

#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("ImageBuilder"); }
	virtual FText GetDefaultNodeTitle() const override;
	virtual FText GetNodeTooltipText() const override;
	virtual void GetStaticTrackedKeys(FPCGSelectionKeyToSettingsMap& OutKeysToSettings, TArray<TObjectPtr<const UPCGGraph>>& OutVisitedGraphs) const override;
#endif
	virtual FString GetAdditionalTitleInformation() const override;

	/** Loads and reads the texture, which is game-thread only. */
	virtual bool RequiresMainThread(FPCGContext* InContext) const override { return true; }

	/** Validates the settings; each failed rule is its own graph error. */
	virtual UPCGUtilsDynMeshFactoryData* CreateFactory(FPCGContext* InContext, UPCGUtilsDynMeshFactoryData* InFactory = nullptr) const override;

	/** The image to trace: any 2D texture or render target. Required. Greyscale masks work best. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (PCG_Overridable))
	TSoftObjectPtr<UTexture> Image;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (PCG_Overridable, ShowOnlyInnerProperties))
	FPCGUtilsImageShapeOptions ShapeOptions;

	/** How the image becomes one value per pixel before tracing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Image", meta = (PCG_Overridable))
	FPCGUtilsImageSampleOptions Sampling;

	/** The tracing algorithm and its options. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Image", meta = (PCG_Overridable))
	FPCGUtilsVectorizeOptions Vectorization;

	/** PolyGroup Mode: Per Face and Per Quad give each separate piece its own group; Single Group puts everything in group 0. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Options", meta = (PCG_Overridable, ShowOnlyInnerProperties))
	FGeometryScriptPrimitiveOptions PrimitiveOptions;

protected:
	virtual UPCGCreatePrimitiveSettingsBase* CreatePrimitiveSettings(FPCGContext* InContext) const override;
};
