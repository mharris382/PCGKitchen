// Copyright Max Harris

#pragma once

// The Feathered selection output (2026-12-23): a bound Selector for the vertices a feathered Selection Restoration moved
// part of the way. Shared by every node that composites with FPCGUtilsMeshTargetFunctions::RestoreVertexPositions.
//
// A node takes it on in five steps (DynMesh | Shrinkwrap is the first):
//   1. a FPCGUtilsDynMeshSelectorOutputSettings UPROPERTY in Selections, shown only while SelectionBlend is Feathered,
//      and an FName UPROPERTY for the weight layer's name (None: ResolveLayerName makes one from the node's path);
//   2. in GetSelectorOutputs: OutOutputs.Add(MakeDeclaration(FeatheredOutput, SelectionBlend, <layer name>));
//   3. in CreateProcessOperation: give the operation the layer name when IsEnabled(FeatheredOutput, SelectionBlend);
//   4. in Execute: pass that name to RestoreVertexPositions, which writes the weights;
//   5. in GetChangeTypeForProperty: Structural when IsPinChange(PropertyChangedEvent).

#include "CoreMinimal.h"

struct FPCGUtilsDynMeshSelectorOutputDeclaration;
struct FPCGUtilsDynMeshSelectorOutputSettings;
struct FPCGUtilsSelectionBlendOptions;
struct FPropertyChangedEvent;
class UPCGSettings;

namespace PCGUtilsDynMeshFeatherOutput
{
	/** The output's identifier and pin label, the same on every node. */
	inline const FName PinLabel = TEXT("Feathered");

	/** Whether Selection Restoration feathers: the output exists only then. */
	PCGKITCHENDYNMESH_API bool IsFeathered(const FPCGUtilsSelectionBlendOptions& Blend);

	/** Whether the output's pin is on the node now, so the weight layer has to be written. */
	PCGKITCHENDYNMESH_API bool IsEnabled(const FPCGUtilsDynMeshSelectorOutputSettings& Output, const FPCGUtilsSelectionBlendOptions& Blend);

	/** The output's declaration. Output is the node's own member (kept by pointer). Not available unless Blend feathers. */
	PCGKITCHENDYNMESH_API FPCGUtilsDynMeshSelectorOutputDeclaration MakeDeclaration(
		const FPCGUtilsDynMeshSelectorOutputSettings& Output, const FPCGUtilsSelectionBlendOptions& Blend, FName WeightLayerName);

	/** LayerName, or when it is None the automatic name PCGUtils.<NodeName>.Feather.<path of the authoring node>. */
	PCGKITCHENDYNMESH_API FName ResolveLayerName(const UPCGSettings& Settings, FName LayerName, const TCHAR* NodeName);

	/** Whether an edit changed a Selection Restoration's Mode, which adds or removes the output's pin. */
	PCGKITCHENDYNMESH_API bool IsPinChange(const FPropertyChangedEvent& PropertyChangedEvent);
}
