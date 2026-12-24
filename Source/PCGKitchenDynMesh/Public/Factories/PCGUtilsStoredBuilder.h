// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"
#include "PCGManagedResource.h"
#include "UObject/SoftObjectPath.h"

#include "PCGUtilsStoredBuilder.generated.h"

class UPCGData;
class UPCGUtilsDynMeshBuilderFactoryData;
struct FPCGContext;

/**
 * One Builder behind a Soft Object Path, so a point or an attribute set row can refer to it (2026-12-20). Builder | To
 * Module Info writes these paths; DynMesh | Copy Builders in Builder On Points mode reads them back.
 *
 * PCG metadata has no object reference, and a path keeps nothing alive, so the Builder is held by this object, which
 * the PCG component keeps (UPCGUtilsStoredBuilderResource) until it generates again or is cleaned up. Nothing is saved.
 */
UCLASS(Transient)
class PCGKITCHENDYNMESH_API UPCGUtilsStoredBuilder : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(Transient)
	TObjectPtr<const UPCGUtilsDynMeshBuilderFactoryData> Builder;
};

/** Keeps one node's stored Builders alive for as long as the PCG component keeps that generation. */
UCLASS()
class PCGKITCHENDYNMESH_API UPCGUtilsStoredBuilderResource : public UPCGManagedResource
{
	GENERATED_BODY()

public:
	UPROPERTY(Transient, DuplicateTransient)
	TArray<TObjectPtr<UPCGUtilsStoredBuilder>> Builders;
};

namespace PCGUtilsStoredBuilder
{
	/** Default name of the Soft Object Path attribute that refers to a stored Builder. */
	inline const FName DefaultAttribute = TEXT("Builder");

	/**
	 * Stores the Builders and returns one path per Builder. Main thread only. The calling node must not be cacheable: a
	 * generation that skips it would drop the Builders.
	 *
	 * A path is named after the Builder's content and the calling node, so an unchanged graph gives the same paths in
	 * every generation and the nodes after it can keep their cached results.
	 *
	 * @param InCarrier  The data that will hold the paths. Only used when the graph runs without a component (a test):
	 *                   the Builders then live as long as this object.
	 */
	PCGKITCHENDYNMESH_API TArray<FSoftObjectPath> Store(FPCGContext* InContext, const UPCGData* InCarrier,
		TConstArrayView<const UPCGUtilsDynMeshBuilderFactoryData*> InBuilders);

	/**
	 * The Builder a path refers to: a stored Builder, or a Builder object itself. Null when the path is empty or names
	 * nothing loaded that is a Builder. Never loads anything.
	 */
	PCGKITCHENDYNMESH_API const UPCGUtilsDynMeshBuilderFactoryData* Resolve(const FSoftObjectPath& InPath);
}
