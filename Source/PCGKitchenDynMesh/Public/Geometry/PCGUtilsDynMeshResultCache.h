// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"
#include "Elements/PCGUtilsDynMeshProcessOperation.h"
#include "Geometry/PCGUtilsDynMeshContentHash.h"
#include "Selections/GeometrySelection.h"
#include "UObject/GCObject.h"

class UPCGData;
class UPCGDynamicMeshData;
class UWorld;

/**
 * Everything the process base needs to emit one input's result again without running the node's operation. Immutable
 * once stored: the process base copies the meshes out, it never hands these objects on.
 */
struct PCGKITCHENDYNMESH_API FPCGUtilsDynMeshCachedResult
{
	struct FAuxiliaryMesh
	{
		FName Pin = NAME_None;
		TObjectPtr<UPCGDynamicMeshData> MeshData;
	};
	struct FAuxiliaryData
	{
		FName Pin = NAME_None;
		TObjectPtr<const UPCGData> Data;
		TSet<FString> Tags;
	};

	/** The node's result as the operation left it: mesh, materials and @Data, before the base's own writes. */
	TObjectPtr<UPCGDynamicMeshData> Output;

	/** The selection the operation worked on, when it had one (in the result mesh's IDs when topology was kept). */
	bool bHasEffectiveSelection = false;
	UE::Geometry::FGeometrySelection EffectiveSelection;

	EPCGUtilsDynMeshProcessSelectionOutcome SelectionOutcome = EPCGUtilsDynMeshProcessSelectionOutcome::Preserve;
	/** The operation's new selection, when SelectionOutcome is Replace and it reported one. */
	bool bHasNewSelection = false;
	UE::Geometry::FGeometrySelection NewSelection;

	FTransform GeometryTransform = FTransform::Identity;

	TArray<FAuxiliaryMesh> AuxiliaryMeshes;
	TArray<FAuxiliaryData> AuxiliaryData;

	/**
	 * Something other than PCG data, kept under the same memory limit: immutable geometry a node would otherwise rebuild
	 * (Fracture | Path keeps its finished cutter here). It must hold no UObject, so it never keeps a world alive, and it
	 * must report every buffer it owns.
	 */
	struct FPayload
	{
		virtual ~FPayload() = default;
		virtual int64 GetByteCount() const = 0;
	};
	TSharedPtr<const FPayload> Payload;

	/** Bytes held by the meshes (FDynamicMesh3::GetByteCount). Filled by Store. */
	int64 Bytes = 0;
};

/** Running counts of what the cache did, for logs and tests. Reset with ResetStats(). */
struct PCGKITCHENDYNMESH_API FPCGUtilsDynMeshResultCacheStats
{
	int64 Hits = 0;
	int64 Misses = 0;
	int64 Stores = 0;
	/** Results dropped to stay under the memory limit. */
	int64 Evictions = 0;
	/** Results not kept because one alone is larger than the memory limit. */
	int64 TooLarge = 0;
	/** Most bytes held at once since the stats were last reset. */
	int64 PeakBytes = 0;
};

/**
 * Session cache behind the Cache Result setting of DynMesh process nodes (see UPCGUtilsDynMeshProcessBaseSettings).
 *
 * A result is stored under a content hash of everything the node read: its settings, every input on every pin, the
 * PCG actor's transform and the seed. Nothing is stored for a node that does not ask for it, so a chain of five nodes
 * keeps as many meshes as it has nodes with Cache Result on.
 *
 * Least recently used results are dropped past pcgutils.DynMeshResultCache.MaxMegabytes. pcgutils.DynMeshResultCache.Clear
 * empties it, pcgutils.DynMeshResultCache.Enabled 0 turns every node's Cache Result off at once, and
 * pcgutils.DynMeshResultCache.LogStats prints what it holds. Nothing is saved to disk.
 *
 * Any thread: lookups and stores take a lock, and only for the bookkeeping, never while a result is built. The process
 * base uses it from its serial passes; Fracture | Path, which can run on a worker, from its element.
 */
class PCGKITCHENDYNMESH_API FPCGUtilsDynMeshResultCache : public FGCObject
{
public:
	static FPCGUtilsDynMeshResultCache& Get();

	/** pcgutils.DynMeshResultCache.Enabled. */
	static bool IsEnabled();

	/**
	 * The memory a mesh holds, for the limit: FDynamicMesh3::GetByteCount (reference counts, edge lists, attribute layers)
	 * plus the vertex, triangle and edge arrays and the per-vertex and per-triangle extras it leaves out.
	 */
	static int64 EstimateMeshBytes(const UE::Geometry::FDynamicMesh3& Mesh);

	/** A stored result, or null. Counts a hit or a miss. */
	TSharedPtr<const FPCGUtilsDynMeshCachedResult> Find(const FPCGUtilsDynMeshContentHash& Key);

	/** Stores Result under Key, replacing any result already there, then drops old results past the memory limit. */
	void Store(const FPCGUtilsDynMeshContentHash& Key, TSharedRef<FPCGUtilsDynMeshCachedResult> Result);

	void Clear();

	int32 NumEntries() const;
	int64 NumBytes() const;
	FPCGUtilsDynMeshResultCacheStats GetStats() const;
	void ResetStats();

	/** Drops least recently used results until the cache is within pcgutils.DynMeshResultCache.MaxMegabytes. Runs when the limit changes. */
	void EvictToLimit();

	//~Begin FGCObject interface
	virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	virtual FString GetReferencerName() const override { return TEXT("FPCGUtilsDynMeshResultCache"); }
	//~End FGCObject interface

private:
	FPCGUtilsDynMeshResultCache();

	struct FEntry
	{
		TSharedPtr<FPCGUtilsDynMeshCachedResult> Result;
		uint64 LastUsed = 0;
	};

	/** Called with Lock held. */
	void EvictIfNeeded();
	/** A world is going away: drop every result that could keep one of its objects alive. */
	void HandleWorldCleanup(UWorld* World, bool bSessionEnded, bool bCleanupResources);

	TMap<FPCGUtilsDynMeshContentHash, FEntry> Entries;
	FPCGUtilsDynMeshResultCacheStats Stats;
	int64 TotalBytes = 0;
	uint64 UseCounter = 0;
	mutable FCriticalSection Lock;
};
