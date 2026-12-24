// Copyright Max Harris

#include "Factories/PCGUtilsStoredBuilder.h"

#include "Factories/PCGUtilsDynMeshBuilderFactory.h"
#include "PCGContext.h"
#include "PCGGraphExecutionStateInterface.h"
#include "PCGManagedResourceContainer.h"
#include "PCGNode.h"
#include "UObject/GCObject.h"
#include "UObject/Package.h"

namespace PCGUtilsStoredBuilder
{
	namespace
	{
		using FStoredBuilderList = TArray<TObjectPtr<UPCGUtilsStoredBuilder>>;

		/** Stored Builders of graphs that ran without a component, each list alive as long as the data it was made for. */
		class FStoredBuildersByCarrier final : public FGCObject
		{
		public:
			static FStoredBuildersByCarrier& Get()
			{
				static FStoredBuildersByCarrier* Instance = new FStoredBuildersByCarrier();
				return *Instance;
			}

			void Add(const UPCGData* InCarrier, const FStoredBuilderList& InBuilders)
			{
				for (auto It = ByCarrier.CreateIterator(); It; ++It)
				{
					if (!It.Key().IsValid())
					{
						It.RemoveCurrent();
					}
				}
				ByCarrier.FindOrAdd(InCarrier).Append(InBuilders);
			}

			virtual void AddReferencedObjects(FReferenceCollector& Collector) override
			{
				for (TPair<TWeakObjectPtr<const UPCGData>, FStoredBuilderList>& Pair : ByCarrier)
				{
					if (Pair.Key.IsValid())
					{
						Collector.AddReferencedObjects(Pair.Value);
					}
				}
			}
			virtual FString GetReferencerName() const override { return TEXT("PCGUtilsStoredBuilder"); }

		private:
			TMap<TWeakObjectPtr<const UPCGData>, FStoredBuilderList> ByCarrier;
		};
	}

	TArray<FSoftObjectPath> Store(FPCGContext* InContext, const UPCGData* InCarrier,
		TConstArrayView<const UPCGUtilsDynMeshBuilderFactoryData*> InBuilders)
	{
		check(IsInGameThread());
		check(InContext && InCarrier);

		IPCGGraphExecutionSource* Source = InContext->ExecutionSource.Get();
		UObject* SourceObject = Cast<UObject>(Source);
		FPCGManagedResourceContainerHelper Container(Source);
		const bool bHasContainer = SourceObject && Container.IsValid();
		UObject* Outer = bHasContainer ? SourceObject : static_cast<UObject*>(GetTransientPackage());

		// Two nodes storing equal Builders must not share a holder: each node points its holders at its own Builders.
		const uint32 NodeHash = InContext->Node ? GetTypeHash(InContext->Node->GetPathName()) : 0;

		FStoredBuilderList Stored;
		Stored.Reserve(InBuilders.Num());
		TSet<const UPCGUtilsStoredBuilder*> Claimed;
		TArray<FSoftObjectPath> Paths;
		Paths.Reserve(InBuilders.Num());
		for (const UPCGUtilsDynMeshBuilderFactoryData* Builder : InBuilders)
		{
			if (!Builder)
			{
				Paths.Emplace();
				continue;
			}
			const uint32 ContentHash = HashCombineFast(NodeHash, Builder->GetOrComputeCrc(/*bFullDataCrc=*/true).GetValue());
			UPCGUtilsStoredBuilder* Holder = nullptr;
			for (int32 Suffix = 0; !Holder; ++Suffix)
			{
				const FName Name(*FString::Printf(TEXT("PCGStoredBuilder_%08x_%d"), ContentHash, Suffix));
				UPCGUtilsStoredBuilder* Existing = FindObjectFast<UPCGUtilsStoredBuilder>(Outer, Name);
				if (!Existing)
				{
					Holder = NewObject<UPCGUtilsStoredBuilder>(Outer, Name, RF_Transient);
				}
				else if (IsValid(Existing) && (!Claimed.Contains(Existing) || Existing->Builder == Builder))
				{
					// From an earlier generation (or the same Builder twice in this one): equal content, so the paths the
					// nodes after this one cached still mean the same Builder.
					Holder = Existing;
				}
			}
			Holder->Builder = Builder;
			Claimed.Add(Holder);
			Stored.AddUnique(Holder);
			Paths.Emplace(Holder);
		}

		if (bHasContainer)
		{
			UPCGUtilsStoredBuilderResource* Resource = NewObject<UPCGUtilsStoredBuilderResource>(SourceObject);
			Resource->Builders = MoveTemp(Stored);
			Container.AddManagedResource(Resource);
		}
		else
		{
			FStoredBuildersByCarrier::Get().Add(InCarrier, Stored);
		}
		return Paths;
	}

	const UPCGUtilsDynMeshBuilderFactoryData* Resolve(const FSoftObjectPath& InPath)
	{
		if (InPath.IsNull())
		{
			return nullptr;
		}
		const UObject* Object = InPath.ResolveObject();
		if (const UPCGUtilsStoredBuilder* Holder = Cast<UPCGUtilsStoredBuilder>(Object))
		{
			return Holder->Builder;
		}
		return Cast<UPCGUtilsDynMeshBuilderFactoryData>(Object);
	}
}
