// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"

struct FPCGContext;
struct FPCGCrc;
struct FPCGGetDependenciesCrcParams;

/**
 * The world-space box a Get Actor Data node keeps meshes or instances in: the same box its actor filter uses. That is
 * the bounds of the Bounding Shape pin's data when there is some, otherwise the bounds of the PCG component that runs.
 */
namespace PCGUtilsOverlapBounds
{
	/** The box for this execution. Invalid (nothing overlaps it) when neither the pin nor the component has bounds. */
	PCGKITCHENCORE_API FBox Resolve(const FPCGContext* Context);

	/**
	 * True when LocalBox, placed by Transform, overlaps Bounds. The placed box keeps its rotation, so a long rotated mesh
	 * whose corners only would reach Bounds as an axis-aligned box is not kept. Touching counts, as for the actor filter.
	 */
	PCGKITCHENCORE_API bool Overlaps(const FBox& Bounds, const FBox& LocalBox, const FTransform& Transform);

	/** Adds the component's bounds to a node's cache key when Resolve would read them (no Bounding Shape data). */
	PCGKITCHENCORE_API void CombineDependencies(const FPCGGetDependenciesCrcParams& Params, FPCGCrc& InOutCrc);
}
