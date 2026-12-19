// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"
#include "Details/PCGUtilsFittingDetails.h"
#include "Image/PCGUtilsGreyscaleImage.h"
#include "PCGElement.h"
#include "PCGUtilsSettingsBase.h"
#include "PCGUtilsSettingsCategories.h"
#include "Vectorization/PCGUtilsVectorizationLibrary.h"

#include "PCGPathFromImage.generated.h"

class UTexture;

/** Where Path | From Image takes its image from. */
UENUM()
enum class EPCGUtilsImageInput : uint8
{
	/** Every point gets the image set on the node. */
	Constant,
	/** Every point names its own image in an attribute. */
	Attribute
};

/** What the Fitting settings of Path | From Image scale and align into each point's bounds. */
UENUM()
enum class EPCGUtilsImageFitTarget : uint8
{
	/** The traced shapes' own bounds, leaving out empty image margins. What Builder | Image fits. */
	Shapes,
	/** The whole image rectangle, margins included, so differently cropped images stay in register. */
	Image
};

/**
 * Traces images into closed paths and places them on points: every shape boundary in the image becomes one path, holes
 * included, with the same sampling and tracing options as the Image Path component. The image lies in the point's XY
 * plane, its right edge toward +Y and its top edge toward +X. With nothing connected to In, the paths are placed once,
 * at the PCG actor.
 *
 * Traces are shared and cached: many points with one image read it once, and moving points never traces again.
 */
UCLASS(BlueprintType, ClassGroup = (Procedural), Category = "PCGKitchen",
	meta = (Keywords = "path from image texture trace vectorize vectorise contour outline silhouette mask logo svg marching squares place points spline",
		PCGUtilsDoc = "PCGUtilsTextures.md"))
class PCGKITCHENTEXTURES_API UPCGPathFromImageSettings : public UPCGUtilsSettingsBase
{
	GENERATED_BODY()

public:
	UPCGPathFromImageSettings();

#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("PathFromImage"); }
	virtual FText GetDefaultNodeTitle() const override;
	virtual FText GetNodeTooltipText() const override;
	virtual EPCGSettingsType GetType() const override { return PCGUtilsSettingsCategories::AsSettingsType(PCGUtilsSettingsCategories::EValue::Paths); }
	virtual void GetStaticTrackedKeys(FPCGSelectionKeyToSettingsMap& OutKeysToSettings, TArray<TObjectPtr<const UPCGGraph>>& OutVisitedGraphs) const override;
#endif
	virtual FString GetAdditionalTitleInformation() const override;

	/** Constant: the image set here. Attribute: each point names its own image. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (PCG_Overridable))
	EPCGUtilsImageInput ImageInput = EPCGUtilsImageInput::Constant;

	/** The image to trace: any 2D texture or render target. Greyscale masks work best. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings",
		meta = (PCG_Overridable, EditCondition = "ImageInput == EPCGUtilsImageInput::Constant", EditConditionHides))
	TSoftObjectPtr<UTexture> Image;

	/**
	 * The attribute holding each point's image: a Soft Object Path or a String. Required in Attribute mode; needs points
	 * on In. A @Data attribute gives every point of that data one image. A point whose value is empty makes no path.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings",
		meta = (PCG_Overridable, EditCondition = "ImageInput == EPCGUtilsImageInput::Attribute", EditConditionHides))
	FPCGAttributePropertyInputSelector ImageAttribute;

	/** Width of the whole image in centimetres before fitting; its height follows its aspect ratio. Must be above 0. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (PCG_Overridable, ClampMin = "0.01", Units = "cm"))
	double ImageWidth = 100.0;

	/** How the image becomes one value per pixel before tracing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Image", meta = (PCG_Overridable))
	FPCGUtilsImageSampleOptions Sampling;

	/** The tracing algorithm and its options. Curve Fit also writes tangents. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Image", meta = (PCG_Overridable))
	FPCGUtilsVectorizeOptions Vectorization;

	/** What is scaled and aligned into each point's bounds. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Fitting", meta = (PCG_Overridable))
	EPCGUtilsImageFitTarget FitTarget = EPCGUtilsImageFitTarget::Shapes;

	/**
	 * How the image fits each point's bounds, as on the Builder nodes. Scale To Fit is off by default: the image keeps
	 * Image Width, times the point's scale. The image is flat, so its thickness never limits a uniform fit.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Fitting", meta = (PCG_Overridable, ShowOnlyInnerProperties))
	FPCGUtilsFittingDetails Fitting;

	/** Give each path point the attributes, density, colour and seed of the point it was placed on. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Output", meta = (PCG_Overridable))
	bool bInheritPointAttributes = true;

	/** Output @Data Boolean, always true here: path nodes read it to close the path. None writes nothing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Output", meta = (PCG_Overridable))
	FName IsClosedAttributeName = TEXT("IsClosed");

	/** Optional output @Data Boolean: true for a path around a hole in a shape, such as the inside of an O. None writes nothing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Output", meta = (PCG_Overridable))
	FName IsHoleAttributeName = TEXT("IsHole");

	/** Optional output @Data Integer32: the path's index within its image, outer shapes first, largest first. None writes nothing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Output", meta = (PCG_Overridable))
	FName PathIndexAttributeName = TEXT("PathIndex");

	/** Optional output @Data Integer32: the index of the point the path was placed on, 0 with no points. None writes nothing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Output", meta = (PCG_Overridable))
	FName PointIndexAttributeName = TEXT("PointIndex");

	/** Optional output Vector per path point, in world space, written by Curve Fit only. None writes nothing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Output", meta = (PCG_Overridable))
	FName ArriveTangentAttributeName = TEXT("ArriveTangent");

	/** Optional output Vector per path point, in world space, written by Curve Fit only. None writes nothing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Output", meta = (PCG_Overridable))
	FName LeaveTangentAttributeName = TEXT("LeaveTangent");

protected:
	virtual TArray<FPCGPinProperties> InputPinProperties() const override;
	virtual TArray<FPCGPinProperties> OutputPinProperties() const override;
	virtual FPCGElementPtr CreateElement() const override;
};

class PCGKITCHENTEXTURES_API FPCGPathFromImageElement : public IPCGElement
{
public:
	/** Loads and reads textures. */
	virtual bool CanExecuteOnlyOnMainThread(FPCGContext* Context) const override { return true; }

protected:
	virtual bool ExecuteInternal(FPCGContext* Context) const override;
};
