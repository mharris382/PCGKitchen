// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"
#include "Vectorization/PCGUtilsVectorizationTypes.h"

class UTexture;
struct FPCGContext;
struct FPCGUtilsImageSampleOptions;
struct FPCGUtilsVectorizeOptions;

/** One image traced into paths, in image pixels. Immutable once made, so any thread may read it. */
struct FPCGUtilsImageTrace
{
	TArray<FPCGUtilsVectorPath> Paths;
	/** The traced size in pixels, after Max Resolution. */
	FIntPoint Size = FIntPoint::ZeroValue;
};

/** Image tracing and placement shared by the Image Path component, Path | From Image and Builder | Image. */
namespace PCGUtilsImagePaths
{
	/** A hash of everything that affects the traced paths and nothing else: the texture's content and both option sets. */
	PCGKITCHENTEXTURES_API uint32 ComputeTraceKey(
		const UTexture* Texture, const FPCGUtilsImageSampleOptions& Sampling, const FPCGUtilsVectorizeOptions& Vectorization);

	/**
	 * Samples and vectorizes Texture. A texture asset's trace is kept for later calls (the most recent 32) until its
	 * content or the options change; a render target is always traced again. Game thread only.
	 * @return null, with the exact reason in OutError, when the texture cannot be read.
	 */
	PCGKITCHENTEXTURES_API TSharedPtr<const FPCGUtilsImageTrace> FindOrTrace(UTexture* Texture,
		const FPCGUtilsImageSampleOptions& Sampling, const FPCGUtilsVectorizeOptions& Vectorization, FText& OutError);

	/** Traces FindOrTrace has run, for tests. */
	PCGKITCHENTEXTURES_API int32 GetTraceCount();

	/**
	 * An image-space direction laid flat on local XY, upright in the Top viewport: image right is +Y, image up is +X.
	 * A rotation and a scale, so winding is kept.
	 */
	PCGKITCHENTEXTURES_API FVector PixelVectorToLocal(const FVector2D& PixelVector, FIntPoint ImageSize, double ImageWidth);

	/** An image pixel position laid flat on local XY, with Pivot (0..1 UV) at the origin. */
	PCGKITCHENTEXTURES_API FVector PixelToLocal(const FVector2D& Pixel, FIntPoint ImageSize, double ImageWidth,
		const FVector2D& Pivot = FVector2D(0.5, 0.5));

	/** Path's points, each curve segment split into CurveSteps straight ones. A polyline is returned as it is. */
	PCGKITCHENTEXTURES_API TArray<FVector2D> Flatten(const FPCGUtilsVectorPath& Path, int32 CurveSteps);

	/** Regenerates the graph when this image changes, for an image only known while the node runs. */
	PCGKITCHENTEXTURES_API void TrackImage(FPCGContext* Context, const FSoftObjectPath& Image);
}
