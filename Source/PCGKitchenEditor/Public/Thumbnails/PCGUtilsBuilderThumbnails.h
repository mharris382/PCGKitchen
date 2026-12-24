// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"
#include "UObject/SoftObjectPath.h"

class FObjectThumbnail;
class UPCGDynamicMeshData;
class UPCGGraph;
class UPCGGraphInterface;
class UStaticMesh;
struct FPCGDataCollection;

/**
 * Asset thumbnails for PCG graphs that make a Builder (2026-12-23). The graph is run once on a throwaway actor, the
 * Builder (or DynMesh) on its output pin is built as the Builder preview builds it, and a picture of that mesh is
 * stored in the graph asset's package as its custom thumbnail, where the Content Browser and asset pickers read it.
 *
 * The picture is a snapshot: it changes only when it is updated again. Updating marks the asset dirty; the picture is
 * on disk once the asset is saved. The pin names come from the project settings (PCG Kitchen: Builder Thumbnail
 * Output Pin, Builder Thumbnail Input Pin).
 */
namespace PCGUtilsBuilderThumbnails
{
	/** What happened to one graph. */
	struct FOutcome
	{
		FSoftObjectPath Graph;
		bool bUpdated = false;
		/** Empty when updated; otherwise the one thing that stopped it. */
		FText Message;
	};

	DECLARE_DELEGATE_OneParam(FOnFinished, const TArray<FOutcome>&);

	/**
	 * Updates the thumbnail of each graph, one after another, and shows one notification at the end. Returns at once:
	 * the graphs run over the next frames. A graph that fails keeps the thumbnail it had, and its reason is logged
	 * and returned. OnFinished is called once, with one outcome per graph, in order.
	 */
	PCGKITCHENEDITOR_API void UpdateThumbnails(const TArray<UPCGGraphInterface*>& Graphs, FOnFinished OnFinished = FOnFinished());

	/** True when Graph's package holds a stored picture (in memory or on disk). */
	PCGKITCHENEDITOR_API bool HasStoredThumbnail(const UPCGGraphInterface* Graph);

	// The steps, exposed so each can be tested on its own. ----------------------------------------------------------

	/** True when Graph has a pin named Label: one of its inputs when bInput, else one of its outputs. */
	PCGKITCHENEDITOR_API bool GraphHasPin(const UPCGGraphInterface* Graph, FName Label, bool bInput);

	/**
	 * A transient graph that runs Graph as a subgraph (the instance itself, when it is one, so its parameter values
	 * are used) and hands what its thumbnail output pin gives to the capture with id CaptureId. The data is captured
	 * inside the graph because a PCG component cannot keep a Builder as its generated output. When Graph has the
	 * thumbnail input pin, it is given one point at the origin with the Builder Preview Seed Size as its bounds. Null,
	 * with OutError naming the pin, when Graph has no output pin of the configured name.
	 */
	PCGKITCHENEDITOR_API UPCGGraph* MakeRunGraph(UPCGGraphInterface* Graph, int32 CaptureId, FText& OutError);

	/**
	 * The mesh to draw for what a run graph captured (any pin): the first Builder, built as the Builder preview builds it,
	 * or else the first DynMesh. Null, with OutError saying what was found instead, when there is neither, when the
	 * Builder fails to build, or when the mesh has no triangles.
	 */
	PCGKITCHENEDITOR_API const UPCGDynamicMeshData* MakePreviewMesh(const FPCGDataCollection& Output, FText& OutError);

	/** A transient Static Mesh with Mesh's triangles and materials (slots with no material get the default one). */
	PCGKITCHENEDITOR_API UStaticMesh* MakeStaticMesh(const UPCGDynamicMeshData* Mesh, FText& OutError);

	/**
	 * Stores Thumbnail as Graph's custom thumbnail, marks its package dirty and tells open thumbnail views to refresh.
	 * False, with OutError, when Thumbnail holds no image or Graph is not an asset.
	 */
	PCGKITCHENEDITOR_API bool StoreThumbnail(UPCGGraphInterface* Graph, const FObjectThumbnail& Thumbnail, FText& OutError);

	/** Adds "Update Builder Thumbnail" to the Content Browser menu of PCG graphs and graph instances. */
	void RegisterMenus();
	void UnregisterMenus();
}
