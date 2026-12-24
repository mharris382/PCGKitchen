// Copyright Max Harris

#include "Geometry/PCGUtilsDynMeshResultCache.h"

#include "Data/PCGDynamicMeshData.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInterface.h"
#include "Misc/ScopeLock.h"
#include "PCGData.h"
#include "PCGUtilsDynMesh.h"
#include "UDynamicMesh.h"

namespace PCGUtilsDynMeshResultCacheSettings
{
	static TAutoConsoleVariable<bool> CVarEnabled(
		TEXT("pcgutils.DynMeshResultCache.Enabled"),
		true,
		TEXT("Whether DynMesh nodes with Cache Result on reuse stored results. 0 makes every such node run every time, ")
		TEXT("which is the way to check whether a wrong mesh comes from the cache."));

	static TAutoConsoleVariable<int32> CVarMaxMegabytes(
		TEXT("pcgutils.DynMeshResultCache.MaxMegabytes"),
		1024,
		TEXT("Most memory, in megabytes, the results stored by DynMesh nodes with Cache Result on (and Fracture | Path with Cache ")
		TEXT("Cutter on) may hold together. Least recently used results are dropped past it, also when it is lowered. A single ")
		TEXT("result larger than this is not stored. 0 stores nothing and drops everything."),
		FConsoleVariableDelegate::CreateLambda([](IConsoleVariable*) { FPCGUtilsDynMeshResultCache::Get().EvictToLimit(); }));

	static FAutoConsoleCommand CmdClear(
		TEXT("pcgutils.DynMeshResultCache.Clear"),
		TEXT("Drops every result stored by DynMesh nodes with Cache Result on. The next graph run rebuilds what it needs."),
		FConsoleCommandDelegate::CreateLambda([]() { FPCGUtilsDynMeshResultCache::Get().Clear(); }));

	static FAutoConsoleCommand CmdLogStats(
		TEXT("pcgutils.DynMeshResultCache.LogStats"),
		TEXT("Logs how many results the DynMesh result cache holds, their size, and its hit and miss counts."),
		FConsoleCommandDelegate::CreateLambda([]()
		{
			const FPCGUtilsDynMeshResultCache& Cache = FPCGUtilsDynMeshResultCache::Get();
			const FPCGUtilsDynMeshResultCacheStats Stats = Cache.GetStats();
			UE_LOG(LogPCGUtilsDynMesh, Display,
				TEXT("DynMesh result cache: %d results, %.1f MB of %d MB (peak %.1f MB). Reused %lld, built %lld, stored %lld, dropped for space %lld, too large to store %lld."),
				Cache.NumEntries(), static_cast<double>(Cache.NumBytes()) / (1024.0 * 1024.0), CVarMaxMegabytes.GetValueOnAnyThread(),
				static_cast<double>(Stats.PeakBytes) / (1024.0 * 1024.0), Stats.Hits, Stats.Misses, Stats.Stores, Stats.Evictions, Stats.TooLarge);
		}));

	static int64 MeshBytes(const UPCGDynamicMeshData* MeshData)
	{
		const UDynamicMesh* MeshObject = MeshData ? MeshData->GetDynamicMesh() : nullptr;
		const UE::Geometry::FDynamicMesh3* Mesh = MeshObject ? MeshObject->GetMeshPtr() : nullptr;
		return Mesh ? FPCGUtilsDynMeshResultCache::EstimateMeshBytes(*Mesh) : 0;
	}

	static bool UsesWorld(const UPCGDynamicMeshData* MeshData, const UWorld* World)
	{
		if (!MeshData)
		{
			return false;
		}
		for (const TObjectPtr<UMaterialInterface>& Material : MeshData->GetMaterials())
		{
			// A material instance made for an actor lives inside that actor's world.
			if (Material && Material->IsIn(World))
			{
				return true;
			}
		}
		return false;
	}
}

FPCGUtilsDynMeshResultCache& FPCGUtilsDynMeshResultCache::Get()
{
	// Never destroyed: an FGCObject must outlive the last garbage collection, and static destruction comes after it.
	static FPCGUtilsDynMeshResultCache* Instance = new FPCGUtilsDynMeshResultCache();
	return *Instance;
}

bool FPCGUtilsDynMeshResultCache::IsEnabled()
{
	return PCGUtilsDynMeshResultCacheSettings::CVarEnabled.GetValueOnAnyThread();
}

FPCGUtilsDynMeshResultCache::FPCGUtilsDynMeshResultCache()
{
	FWorldDelegates::OnWorldCleanup.AddRaw(this, &FPCGUtilsDynMeshResultCache::HandleWorldCleanup);
}

int64 FPCGUtilsDynMeshResultCache::EstimateMeshBytes(const UE::Geometry::FDynamicMesh3& Mesh)
{
	const int64 PerVertex = sizeof(FVector3d)
		+ (Mesh.HasVertexNormals() ? sizeof(FVector3f) : 0)
		+ (Mesh.HasVertexColors() ? sizeof(FVector3f) : 0)
		+ (Mesh.HasVertexUVs() ? sizeof(FVector2f) : 0);
	const int64 PerTriangle = 2 * sizeof(UE::Geometry::FIndex3i) + (Mesh.HasTriangleGroups() ? sizeof(int32) : 0);
	const int64 PerEdge = 4 * sizeof(int32);
	return static_cast<int64>(Mesh.GetByteCount())
		+ PerVertex * Mesh.MaxVertexID() + PerTriangle * Mesh.MaxTriangleID() + PerEdge * Mesh.MaxEdgeID();
}

int32 FPCGUtilsDynMeshResultCache::NumEntries() const
{
	FScopeLock ScopeLock(&Lock);
	return Entries.Num();
}

int64 FPCGUtilsDynMeshResultCache::NumBytes() const
{
	FScopeLock ScopeLock(&Lock);
	return TotalBytes;
}

FPCGUtilsDynMeshResultCacheStats FPCGUtilsDynMeshResultCache::GetStats() const
{
	FScopeLock ScopeLock(&Lock);
	return Stats;
}

void FPCGUtilsDynMeshResultCache::ResetStats()
{
	FScopeLock ScopeLock(&Lock);
	Stats = FPCGUtilsDynMeshResultCacheStats();
	Stats.PeakBytes = TotalBytes;
}

void FPCGUtilsDynMeshResultCache::EvictToLimit()
{
	FScopeLock ScopeLock(&Lock);
	EvictIfNeeded();
}

TSharedPtr<const FPCGUtilsDynMeshCachedResult> FPCGUtilsDynMeshResultCache::Find(const FPCGUtilsDynMeshContentHash& Key)
{
	FScopeLock ScopeLock(&Lock);
	if (FEntry* Entry = Entries.Find(Key))
	{
		Entry->LastUsed = ++UseCounter;
		++Stats.Hits;
		return Entry->Result;
	}
	++Stats.Misses;
	return nullptr;
}

void FPCGUtilsDynMeshResultCache::Store(const FPCGUtilsDynMeshContentHash& Key, TSharedRef<FPCGUtilsDynMeshCachedResult> Result)
{
	// Measured before the lock: it walks the meshes.
	Result->Bytes = PCGUtilsDynMeshResultCacheSettings::MeshBytes(Result->Output);
	for (const FPCGUtilsDynMeshCachedResult::FAuxiliaryMesh& Auxiliary : Result->AuxiliaryMeshes)
	{
		Result->Bytes += PCGUtilsDynMeshResultCacheSettings::MeshBytes(Auxiliary.MeshData);
	}
	if (Result->Payload)
	{
		Result->Bytes += Result->Payload->GetByteCount();
	}

	FScopeLock ScopeLock(&Lock);

	const int64 MaxBytes = static_cast<int64>(FMath::Max(0, PCGUtilsDynMeshResultCacheSettings::CVarMaxMegabytes.GetValueOnAnyThread())) * 1024 * 1024;
	if (Result->Bytes > MaxBytes)
	{
		++Stats.TooLarge;
		UE_LOG(LogPCGUtilsDynMesh, Verbose,
			TEXT("DynMesh result cache: a %.1f MB result was not stored, it is larger than pcgutils.DynMeshResultCache.MaxMegabytes (%d)."),
			static_cast<double>(Result->Bytes) / (1024.0 * 1024.0), PCGUtilsDynMeshResultCacheSettings::CVarMaxMegabytes.GetValueOnAnyThread());
		return;
	}

	if (const FEntry* Existing = Entries.Find(Key))
	{
		TotalBytes -= Existing->Result->Bytes;
	}
	FEntry& Entry = Entries.FindOrAdd(Key);
	Entry.Result = Result;
	Entry.LastUsed = ++UseCounter;
	TotalBytes += Result->Bytes;
	++Stats.Stores;
	EvictIfNeeded();
	Stats.PeakBytes = FMath::Max(Stats.PeakBytes, TotalBytes);
}

void FPCGUtilsDynMeshResultCache::EvictIfNeeded()
{
	const int64 MaxBytes = static_cast<int64>(FMath::Max(0, PCGUtilsDynMeshResultCacheSettings::CVarMaxMegabytes.GetValueOnAnyThread())) * 1024 * 1024;
	while (TotalBytes > MaxBytes && Entries.Num() > 0)
	{
		const FPCGUtilsDynMeshContentHash* Oldest = nullptr;
		uint64 OldestUse = TNumericLimits<uint64>::Max();
		for (const TPair<FPCGUtilsDynMeshContentHash, FEntry>& Pair : Entries)
		{
			if (Pair.Value.LastUsed < OldestUse)
			{
				OldestUse = Pair.Value.LastUsed;
				Oldest = &Pair.Key;
			}
		}
		if (!Oldest)
		{
			break;
		}
		TotalBytes -= Entries[*Oldest].Result->Bytes;
		const FPCGUtilsDynMeshContentHash KeyToRemove = *Oldest;
		Entries.Remove(KeyToRemove);
		++Stats.Evictions;
	}
}

void FPCGUtilsDynMeshResultCache::Clear()
{
	FScopeLock ScopeLock(&Lock);
	Entries.Reset();
	TotalBytes = 0;
}

void FPCGUtilsDynMeshResultCache::HandleWorldCleanup(UWorld* World, bool /*bSessionEnded*/, bool /*bCleanupResources*/)
{
	FScopeLock ScopeLock(&Lock);
	if (!World || Entries.IsEmpty())
	{
		return;
	}
	for (auto It = Entries.CreateIterator(); It; ++It)
	{
		const FPCGUtilsDynMeshCachedResult& Result = *It->Value.Result;
		// Companion data can be of any type and may hold on to anything, so it never outlives a world.
		bool bDrop = !Result.AuxiliaryData.IsEmpty() || PCGUtilsDynMeshResultCacheSettings::UsesWorld(Result.Output, World);
		for (int32 Index = 0; !bDrop && Index < Result.AuxiliaryMeshes.Num(); ++Index)
		{
			bDrop = PCGUtilsDynMeshResultCacheSettings::UsesWorld(Result.AuxiliaryMeshes[Index].MeshData, World);
		}
		if (bDrop)
		{
			TotalBytes -= Result.Bytes;
			It.RemoveCurrent();
		}
	}
}

void FPCGUtilsDynMeshResultCache::AddReferencedObjects(FReferenceCollector& Collector)
{
	FScopeLock ScopeLock(&Lock);
	for (TPair<FPCGUtilsDynMeshContentHash, FEntry>& Pair : Entries)
	{
		FPCGUtilsDynMeshCachedResult& Result = *Pair.Value.Result;
		Collector.AddReferencedObject(Result.Output);
		for (FPCGUtilsDynMeshCachedResult::FAuxiliaryMesh& Auxiliary : Result.AuxiliaryMeshes)
		{
			Collector.AddReferencedObject(Auxiliary.MeshData);
		}
		for (FPCGUtilsDynMeshCachedResult::FAuxiliaryData& Auxiliary : Result.AuxiliaryData)
		{
			Collector.AddReferencedObject(Auxiliary.Data);
		}
	}
}
