// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"
#include "Image/PCGUtilsGreyscaleImage.h"
#include "Paths/PCGUtilsPathShapeFactory.h"
#include "Vectorization/PCGUtilsVectorizationLibrary.h"

#include "PCGUtilsPathShapeImage.generated.h"

class UTexture;

/**
 * Path Shape | Image: an image traced into closed paths, one per shape boundary, holes included, as a Path Shape. The
 * same tracing as Path | From Image and the Image Path component. Every boundary is its own path; they are placed and
 * fitted together, so a hole stays inside its outline.
 */
UCLASS(BlueprintType, ClassGroup = (Procedural), Category = "PCGKitchen|Paths",
	meta = (Keywords = "path shape image texture trace vectorize vectorise contour outline silhouette mask logo svg emblem",
		PCGUtilsDoc = "PCGUtils/PathShapes.md"))
class PCGKITCHENTEXTURES_API UPCGUtilsPathShapeImageSettings : public UPCGUtilsPathShapeProviderSettings
{
	GENERATED_BODY()

public:
	/** The image to trace: any 2D texture or render target. Greyscale masks work best. Required. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable))
	TSoftObjectPtr<UTexture> Image;

	/**
	 * Width of the whole image in cm; its height follows its aspect ratio. Above 0. The size of the shape where it is
	 * not fitted. The image lies in XY, its right edge toward +Y and its top edge toward +X, centred on the origin.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, ClampMin = "0.01", Units = "cm"))
	double ImageWidth = 100.0;

	/** How the image becomes one value per pixel before tracing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable))
	FPCGUtilsImageSampleOptions Sampling;

	/** The tracing algorithm and its options. Curve Fit also gives the paths tangents. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable))
	FPCGUtilsVectorizeOptions Vectorization;

#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("PathShapeImage"); }
	virtual FText GetUndecoratedNodeTitle() const override;
	virtual FText GetNodeTooltipText() const override;
	virtual void GetStaticTrackedKeys(FPCGSelectionKeyToSettingsMap& OutKeysToSettings, TArray<TObjectPtr<const UPCGGraph>>& OutVisitedGraphs) const override;
#endif
	virtual FString GetAdditionalTitleInformation() const override;

	/** Loads and reads a texture. */
	virtual bool RequiresMainThread(FPCGContext* InContext) const override { return true; }

	virtual bool BuildBatch(FPCGContext* Context, PCGUtilsPaths::FBatch& OutBatch, FText& OutError, FText& OutWarning) const override;
};
