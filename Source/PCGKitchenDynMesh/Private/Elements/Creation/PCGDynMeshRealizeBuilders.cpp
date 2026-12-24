// Copyright Max Harris

#include "Elements/Creation/PCGDynMeshRealizeBuilders.h"

#include "Elements/Creation/PrimitiveBuilder/PCGDynMeshSourcePrimitive.h"
#include "Helpers/PCGUtilsParallelInputs.h"

#include "Helpers/PCGUtilsDataDomainHelpers.h"
#include "Data/PCGBasePointData.h"
#include "Data/PCGDynamicMeshData.h"
#include "Data/PCGUtilsDynMeshIdentity.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "Factories/PCGUtilsDynMeshBuilderFactory.h"
#include "Factories/PCGUtilsDynMeshFactories.h"
#include "Factories/PCGUtilsStoredBuilder.h"
#include "Data/PCGPointArrayData.h"
#include "Metadata/Accessors/IPCGAttributeAccessor.h"
#include "Metadata/Accessors/PCGAttributeAccessorHelpers.h"
#include "Metadata/Accessors/PCGAttributeAccessorKeys.h"
#include "Metadata/PCGAttributePropertySelector.h"
#include "Metadata/PCGMetadataAttributeTraits.h"
#include "GameFramework/Actor.h"
#include "GeometryScript/MeshBasicEditFunctions.h"
#include "Metadata/PCGMetadata.h"
#include "Metadata/PCGMetadataDomain.h"
#include "PCGContext.h"
#include "PCGPin.h"
#include "PCGUtilsCustomVersion.h"
#include "UDynamicMesh.h"
#include "Utils/PCGLogErrors.h"

#define LOCTEXT_NAMESPACE "PCGDynMeshRealizeBuilders"

namespace
{
	/**
	 * Rebases a freshly-built Builder result's material IDs onto the combined output material array. A no-op
	 * for the usual case of one Builder, or of Builders that carry no materials at all.
	 */
	void ShiftMaterialIDs(UDynamicMesh* Mesh, int32 Offset)
	{
		if (Offset == 0 || !Mesh)
		{
			return;
		}
		Mesh->EditMesh([Offset](UE::Geometry::FDynamicMesh3& EditMesh)
		{
			if (!EditMesh.HasAttributes() || !EditMesh.Attributes()->HasMaterialID())
			{
				return;
			}
			UE::Geometry::FDynamicMeshMaterialAttribute* MaterialIDs = EditMesh.Attributes()->GetMaterialID();
			for (const int32 TriangleID : EditMesh.TriangleIndicesItr())
			{
				int32 MaterialID = 0;
				MaterialIDs->GetValue(TriangleID, &MaterialID);
				MaterialIDs->SetValue(TriangleID, MaterialID + Offset);
			}
		});
	}

	/** The Builder results one output mesh was put together from: what its @Data comes from. */
	struct FBuiltPieces
	{
		const UPCGDynamicMeshData* First = nullptr;
		int32 Num = 0;

		void Add(const UPCGDynamicMeshData* Piece)
		{
			if (!First)
			{
				First = Piece;
			}
			++Num;
		}
	};

	/**
	 * The output's @Data: the Builder's (the first one's when several pieces went into one mesh, as DynMesh | Merge does),
	 * then the seed data's on top, so a seed attribute of the same name wins. A realized mesh represents geometry, not
	 * seed points, so only the dataset-wide @Data domain transfers.
	 */
	void InheritDataDomains(UPCGDynamicMeshData* OutputData, const FBuiltPieces& Pieces, const UPCGSpatialData* SeedData)
	{
		TArray<FName> Excluded;
		if (Pieces.Num > 1)
		{
			// Several pieces in one mesh are a new mesh: it must not answer to the ID of the first one's source.
			const FPCGUtilsDynMeshIdentityNames IdentityNames;
			Excluded = {IdentityNames.MeshIDAttributeName, IdentityNames.OperationCountAttributeName};
		}
		PCGUtilsDataDomain::InheritDataAttributes(Pieces.First, OutputData, Excluded);
		PCGUtilsDataDomain::InheritDataAttributes(SeedData, OutputData);
	}
}

namespace PCGUtilsDynMeshBuilderRealizationImpl
{
	bool RealizeFactories(
		FPCGContext* Context,
		TConstArrayView<TObjectPtr<const UPCGUtilsDynMeshBuilderFactoryData>> Factories,
		bool bConvertSeedsToLocalSpace,
		EPCGUtilsDynMeshBuilderOutputMode OutputMode,
		const FText& NodeNameForMessages,
		const PCGUtilsDynMeshBuilderRealization::FSeedBuilderFilter& SeedBuilderFilter,
		EPCGUtilsDynMeshSeedScaleHandling SeedScale,
		bool bRerunBuilderChain,
		bool bReportUnselectedSeeds);
}

bool PCGUtilsDynMeshBuilderRealization::Realize(
	FPCGContext* Context,
	bool bConvertSeedsToLocalSpace,
	EPCGUtilsDynMeshBuilderOutputMode OutputMode,
	const FText& NodeNameForMessages,
	const FSeedBuilderFilter& SeedBuilderFilter,
	EPCGUtilsDynMeshSeedScaleHandling SeedScale,
	bool bRerunBuilderChain)
{
	TArray<TObjectPtr<const UPCGUtilsDynMeshBuilderFactoryData>> Factories;
	if (!PCGUtilsDynMeshFactories::GetInputFactories(
		Context, PCGUtilsDynMeshBuilderFactoryConstants::BuildersInputPin, Factories,
		PCGUtilsDynMeshFactories::GetBuilderFactoryTypes(), /*bRequired=*/true))
	{
		return true;
	}
	return PCGUtilsDynMeshBuilderRealizationImpl::RealizeFactories(Context, Factories, bConvertSeedsToLocalSpace, OutputMode,
		NodeNameForMessages, SeedBuilderFilter, SeedScale, bRerunBuilderChain, /*bReportUnselectedSeeds=*/true);
}

bool PCGUtilsDynMeshBuilderRealization::RealizeBuildersOnPoints(
	FPCGContext* Context,
	bool bConvertSeedsToLocalSpace,
	EPCGUtilsDynMeshBuilderOutputMode OutputMode,
	const FText& NodeNameForMessages,
	FName BuilderAttributeName,
	EPCGUtilsDynMeshSeedScaleHandling SeedScale,
	bool bRerunBuilderChain)
{
	if (BuilderAttributeName.IsNone())
	{
		PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("BuilderAttributeNone",
			"{0}: Builder Attribute Name is None. It is required in Builder On Points mode: give the name of the points' Builder path (Builder by default)."),
			NodeNameForMessages), Context);
		return true;
	}

	// Each seed data's Builder per point (null: none), and the Builders in the order first met.
	TMap<const UPCGBasePointData*, TArray<const UPCGUtilsDynMeshBuilderFactoryData*>> BuilderPerPoint;
	TArray<TObjectPtr<const UPCGUtilsDynMeshBuilderFactoryData>> Factories;
	TMap<FSoftObjectPath, const UPCGUtilsDynMeshBuilderFactoryData*> Resolved;

	int32 InputIndex = -1;
	for (const FPCGTaggedData& SeedInput : Context->InputData.GetInputsByPin(PCGDynMeshRealizeBuildersConstants::SeedsPin))
	{
		++InputIndex;
		const UPCGBasePointData* Points = Cast<const UPCGBasePointData>(SeedInput.Data);
		if (!Points || BuilderPerPoint.Contains(Points))
		{
			// Not points: Realize warns. The same data twice: already read.
			continue;
		}
		TArray<const UPCGUtilsDynMeshBuilderFactoryData*>& PerPoint = BuilderPerPoint.Add(Points);
		PerPoint.Init(nullptr, Points->GetNumPoints());
		if (Points->GetNumPoints() == 0)
		{
			continue;
		}

		const FPCGAttributePropertyInputSelector Selector =
			FPCGAttributePropertySelector::CreateAttributeSelector<FPCGAttributePropertyInputSelector>(BuilderAttributeName);
		const TUniquePtr<const IPCGAttributeAccessor> Accessor = PCGAttributeAccessorHelpers::CreateConstAccessor(Points, Selector, /*bQuiet=*/true);
		const TUniquePtr<const IPCGAttributeAccessorKeys> Keys = PCGAttributeAccessorHelpers::CreateConstKeys(Points, Selector);
		if (!Accessor || !Keys)
		{
			PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("NoBuilderAttribute",
				"{0}: Seeds input {1} has no attribute '{2}' (Builder Attribute Name), so none of its points was built. Make the points "
				"with a grammar node whose Forward Attributes From Modules Info is on, fed by Builder | To Module Info."),
				NodeNameForMessages, FText::AsNumber(InputIndex), FText::FromName(BuilderAttributeName)), Context);
			continue;
		}
		TArray<FSoftObjectPath> Paths;
		Paths.SetNum(Points->GetNumPoints());
		if (!Accessor->GetRange<FSoftObjectPath>(Paths, 0, *Keys, EPCGAttributeAccessorFlags::AllowBroadcastAndConstructible))
		{
			PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("BuilderAttributeType",
				"{0}: Seeds input {1}: attribute '{2}' is a {3}; it must be a Soft Object Path or a String."),
				NodeNameForMessages, FText::AsNumber(InputIndex), FText::FromName(BuilderAttributeName),
				FText::FromString(PCG::Private::GetTypeName(Accessor->GetUnderlyingType()))), Context);
			continue;
		}

		TArray<int32> WithoutBuilder;
		int32 UnresolvedCount = 0;
		int32 FirstUnresolved = INDEX_NONE;
		for (int32 PointIndex = 0; PointIndex < Paths.Num(); ++PointIndex)
		{
			const FSoftObjectPath& Path = Paths[PointIndex];
			if (Path.IsNull())
			{
				WithoutBuilder.Add(PointIndex);
				continue;
			}
			const UPCGUtilsDynMeshBuilderFactoryData* Builder = nullptr;
			if (const UPCGUtilsDynMeshBuilderFactoryData* const* Found = Resolved.Find(Path))
			{
				Builder = *Found;
			}
			else
			{
				Builder = PCGUtilsStoredBuilder::Resolve(Path);
				Resolved.Add(Path, Builder);
				if (Builder)
				{
					Factories.Add(Builder);
				}
			}
			if (!Builder)
			{
				if (UnresolvedCount++ == 0)
				{
					FirstUnresolved = PointIndex;
				}
				continue;
			}
			PerPoint[PointIndex] = Builder;
		}
		if (UnresolvedCount > 0)
		{
			PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("UnresolvedBuilders",
				"{0}: Seeds input {1}: {2} points have a '{3}' path that names no loaded Builder (the first is point {4}, '{5}'), and were not built. "
				"A stored Builder lives only until the PCG component that stored it generates again."),
				NodeNameForMessages, FText::AsNumber(InputIndex), FText::AsNumber(UnresolvedCount), FText::FromName(BuilderAttributeName),
				FText::AsNumber(FirstUnresolved), FText::FromString(Paths[FirstUnresolved].ToString())), Context);
		}

		if (!WithoutBuilder.IsEmpty())
		{
			// The points as they came in, attributes and tags included, only fewer.
			UPCGPointArrayData* Remaining = FPCGContext::NewObject_AnyThread<UPCGPointArrayData>(Context);
			FPCGInitializeFromDataParams Params(Points);
			Params.bInheritSpatialData = false;
			Remaining->InitializeFromDataWithParams(Params);
			Remaining->SetNumPoints(WithoutBuilder.Num());
			Remaining->AllocateProperties(Points->GetAllocatedProperties());
			TArray<int32> WriteIndices;
			WriteIndices.SetNum(WithoutBuilder.Num());
			for (int32 Index = 0; Index < WriteIndices.Num(); ++Index)
			{
				WriteIndices[Index] = Index;
			}
			Points->CopyPointsTo(Remaining, WithoutBuilder, WriteIndices);
			FPCGTaggedData& Output = Context->OutputData.TaggedData.Add_GetRef(SeedInput);
			Output.Data = Remaining;
			Output.Pin = PCGDynMeshRealizeBuildersConstants::NoBuilderPin;
		}
	}

	if (Factories.IsEmpty())
	{
		// Every point went to No Builder, or was reported above.
		return true;
	}

	const auto PointsBuilder = [&BuilderPerPoint](const FPCGUtilsDynMeshBuildContext& Seed, const UPCGUtilsDynMeshBuilderFactoryData& Builder)
	{
		const TArray<const UPCGUtilsDynMeshBuilderFactoryData*>* PerPoint = BuilderPerPoint.Find(Seed.SeedData);
		return PerPoint && PerPoint->IsValidIndex(Seed.SeedIndex) && (*PerPoint)[Seed.SeedIndex] == &Builder;
	};
	return PCGUtilsDynMeshBuilderRealizationImpl::RealizeFactories(Context, Factories, bConvertSeedsToLocalSpace, OutputMode,
		NodeNameForMessages, PointsBuilder, SeedScale, bRerunBuilderChain, /*bReportUnselectedSeeds=*/false);
}

bool PCGUtilsDynMeshBuilderRealizationImpl::RealizeFactories(
	FPCGContext* Context,
	TConstArrayView<TObjectPtr<const UPCGUtilsDynMeshBuilderFactoryData>> Factories,
	bool bConvertSeedsToLocalSpace,
	EPCGUtilsDynMeshBuilderOutputMode OutputMode,
	const FText& NodeNameForMessages,
	const PCGUtilsDynMeshBuilderRealization::FSeedBuilderFilter& SeedBuilderFilter,
	EPCGUtilsDynMeshSeedScaleHandling SeedScale,
	bool bRerunBuilderChain,
	bool bReportUnselectedSeeds)
{
	// This is the materialization point: every connected Builder expression is evaluated here, once per seed.
	// Nothing upstream of this node has touched geometry.
	TArray<TSharedPtr<FPCGUtilsDynMeshBuilderOperation>> Operations;
	Operations.Reserve(Factories.Num());
	for (const UPCGUtilsDynMeshBuilderFactoryData* Factory : Factories)
	{
		TSharedPtr<FPCGUtilsDynMeshBuilderOperation> Operation =
			bRerunBuilderChain ? Factory->CreateOperation(Context) : Factory->CreatePlacementOperation(Context);
		if (!Operation)
		{
			PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("BuilderOperationFailed",
				"{0} could not create an operation from one of its Builder inputs."), NodeNameForMessages), Context);
			return true;
		}
		Operations.Add(MoveTemp(Operation));
	}

	const bool bSplitByBuilder =
		OutputMode == EPCGUtilsDynMeshBuilderOutputMode::PerBuilder ||
		OutputMode == EPCGUtilsDynMeshBuilderOutputMode::PerBuilderPerSeed;

	FTransform ActorTransform = FTransform::Identity;
	if (bConvertSeedsToLocalSpace)
	{
		if (const AActor* TargetActor = Context->GetTargetActor(nullptr))
		{
			ActorTransform = TargetActor->GetActorTransform();
		}
		else
		{
			PCGLog::LogWarningOnGraph(FText::Format(LOCTEXT("MissingTargetActor",
				"{0} could not resolve a target actor; seed positions remain in their original space."),
				NodeNameForMessages), Context);
		}
	}

	auto EmitMesh = [Context](UDynamicMesh* Mesh, const TArray<UMaterialInterface*>& Materials,
		const FBuiltPieces& Pieces, const FPCGTaggedData* SourceSeedInput, const UPCGSpatialData* SeedMetadataSource)
	{
		UPCGDynamicMeshData* OutputData = PCGUtilsAsyncObjects::NewObject<UPCGDynamicMeshData>(Context);
		OutputData->Initialize(Mesh, /*bCanTakeOwnership=*/true, Materials);
		InheritDataDomains(OutputData, Pieces, SeedMetadataSource);
		FPCGTaggedData& Output = SourceSeedInput
			? Context->OutputData.TaggedData.Emplace_GetRef(*SourceSeedInput)
			: Context->OutputData.TaggedData.Emplace_GetRef();
		Output.Data = OutputData;
		Output.Pin = PCGPinConstants::DefaultOutputLabel;
	};

	// When several Builders share one output mesh, their material IDs must be rebased onto a concatenated
	// array. When the output is split per Builder that never arises, so each output just carries its own
	// Builder's materials verbatim.
	TArray<UMaterialInterface*> ComposedMaterials;
	TArray<int32> ComposedMaterialOffsets;
	ComposedMaterialOffsets.Init(0, Operations.Num());
	TArray<TArray<UMaterialInterface*>> PerBuilderMaterials;
	PerBuilderMaterials.SetNum(Operations.Num());

	// Resolved the first time each Builder actually builds, not once after the first seed: with a filter in
	// play the first seed need not have evaluated every Builder, and a Builder that has not built yet has
	// contributed no triangles, so claiming its slice of the composed array later is still correct.
	TBitArray<> bBuilderMaterialsResolved(false, Operations.Num());

	// Only meaningful under a filter, and only to suppress outputs a filter emptied.
	TBitArray<> bBuilderWasSelected(false, Operations.Num());
	int32 UnselectedSeedCount = 0;

	// Accumulators for the modes that span seeds.
	UDynamicMesh* SingleTarget = (OutputMode == EPCGUtilsDynMeshBuilderOutputMode::Single)
		? PCGUtilsAsyncObjects::NewObject<UDynamicMesh>(Context) : nullptr;
	FBuiltPieces SinglePieces;
	TArray<FBuiltPieces> PerBuilderPieces;
	PerBuilderPieces.SetNum(Operations.Num());
	TArray<UDynamicMesh*> PerBuilderTargets;
	if (OutputMode == EPCGUtilsDynMeshBuilderOutputMode::PerBuilder)
	{
		PerBuilderTargets.Reserve(Operations.Num());
		for (int32 Index = 0; Index < Operations.Num(); ++Index)
		{
			PerBuilderTargets.Add(PCGUtilsAsyncObjects::NewObject<UDynamicMesh>(Context));
		}
	}

	int32 SeedCount = 0;
	const UPCGSpatialData* AggregateSeedMetadataSource = nullptr;
	bool bAggregateSeedMetadataIsAmbiguous = false;

	for (const FPCGTaggedData& SeedInput :
		Context->InputData.GetInputsByPin(PCGDynMeshRealizeBuildersConstants::SeedsPin))
	{
		const UPCGBasePointData* SeedPointData = Cast<const UPCGBasePointData>(SeedInput.Data);
		if (!SeedPointData)
		{
			PCGLog::LogWarningOnGraph(FText::Format(LOCTEXT("InvalidSeedInput",
				"{0} skipped a Seeds input that was not Point Data."), NodeNameForMessages), Context);
			continue;
		}

		if (!AggregateSeedMetadataSource)
		{
			AggregateSeedMetadataSource = SeedPointData;
		}
		else if (AggregateSeedMetadataSource != SeedPointData)
		{
			bAggregateSeedMetadataIsAmbiguous = true;
		}

		const int32 NumPoints = SeedPointData->GetNumPoints();
		const auto TransformRange = SeedPointData->GetConstTransformValueRange();
		const auto BoundsMinRange = SeedPointData->GetConstBoundsMinValueRange();
		const auto BoundsMaxRange = SeedPointData->GetConstBoundsMaxValueRange();

		for (int32 PointIndex = 0; PointIndex < NumPoints; ++PointIndex)
		{
			FPCGUtilsDynMeshBuildContext BuildContext;
			BuildContext.Context = Context;
			FTransform PointTransform = TransformRange[PointIndex];
			FBox PointBounds(BoundsMinRange[PointIndex], BoundsMaxRange[PointIndex]);
			if (SeedScale == EPCGUtilsDynMeshSeedScaleHandling::ApplyToBounds || SeedScale == EPCGUtilsDynMeshSeedScaleHandling::BoundsOnly)
			{
				// The point's own scale, before any conversion to the actor's space, exactly as an Apply Scale To Bounds
				// node in front of this one would do it. Built from both corners so a negative scale keeps a valid box.
				const FVector Scale = PointTransform.GetScale3D();
				const FVector ScaledA = PointBounds.Min * Scale;
				const FVector ScaledB = PointBounds.Max * Scale;
				PointBounds = FBox(ScaledA.ComponentMin(ScaledB), ScaledA.ComponentMax(ScaledB));
				PointTransform.SetScale3D(FVector::OneVector);
				// Only a fitted axis reads the bounds' size, so the scale also travels on its own for the others. Bounds Only:
				// the others keep their authored size.
				if (SeedScale == EPCGUtilsDynMeshSeedScaleHandling::ApplyToBounds)
				{
					BuildContext.UnfittedSeedScale = Scale.GetAbs();
				}
			}
			BuildContext.SeedTransform = bConvertSeedsToLocalSpace
				? PointTransform.GetRelativeTransform(ActorTransform)
				: PointTransform;
			BuildContext.SeedLocalBounds = PointBounds;
			BuildContext.SeedData = SeedPointData;
			BuildContext.SeedIndex = PointIndex;

			++SeedCount;

			UDynamicMesh* SeedTarget = (OutputMode == EPCGUtilsDynMeshBuilderOutputMode::PerSeed)
				? PCGUtilsAsyncObjects::NewObject<UDynamicMesh>(Context) : nullptr;

			FBuiltPieces SeedPieces;
			bool bAnyBuilderSelected = false;

			for (int32 OperationIndex = 0; OperationIndex < Operations.Num(); ++OperationIndex)
			{
				if (SeedBuilderFilter && !SeedBuilderFilter(BuildContext, *Factories[OperationIndex]))
				{
					continue;
				}
				bAnyBuilderSelected = true;
				bBuilderWasSelected[OperationIndex] = true;

				FPCGUtilsDynMeshBuildResult BuildResult;
				if (!Operations[OperationIndex]->Build(BuildContext, BuildResult) || !BuildResult.IsValid())
				{
					continue;
				}

				if (!bBuilderMaterialsResolved[OperationIndex])
				{
					bBuilderMaterialsResolved[OperationIndex] = true;
					ComposedMaterialOffsets[OperationIndex] = ComposedMaterials.Num();
					for (UMaterialInterface* Material : BuildResult.MeshData->GetMaterials())
					{
						ComposedMaterials.Add(Material);
						PerBuilderMaterials[OperationIndex].Add(Material);
					}
				}

				UDynamicMesh* SeedMesh = BuildResult.MeshData->GetMutableDynamicMesh();

				if (OutputMode == EPCGUtilsDynMeshBuilderOutputMode::PerBuilderPerSeed)
				{
					// The Builder's result already *is* this output; no append or ID rebasing needed.
					EmitMesh(SeedMesh, PerBuilderMaterials[OperationIndex], FBuiltPieces{BuildResult.MeshData, 1}, &SeedInput, SeedPointData);
					continue;
				}

				UDynamicMesh* Target = SeedTarget ? SeedTarget
					: (SingleTarget ? SingleTarget : PerBuilderTargets[OperationIndex]);
				(SeedTarget ? SeedPieces : SingleTarget ? SinglePieces : PerBuilderPieces[OperationIndex]).Add(BuildResult.MeshData);

				if (!bSplitByBuilder)
				{
					ShiftMaterialIDs(SeedMesh, ComposedMaterialOffsets[OperationIndex]);
				}
				UGeometryScriptLibrary_MeshBasicEditFunctions::AppendMeshTransformed(
					Target, SeedMesh, TArray<FTransform>{FTransform::Identity}, FTransform::Identity);
			}

			if (!bAnyBuilderSelected)
			{
				// A seed the filter matched to nothing is not a seed that produced an empty shape.
				++UnselectedSeedCount;
				continue;
			}

			if (SeedTarget)
			{
				EmitMesh(SeedTarget, ComposedMaterials, SeedPieces, &SeedInput, SeedPointData);
			}
		}
	}

	if (SeedCount == 0)
	{
		PCGLog::LogWarningOnGraph(FText::Format(LOCTEXT("NoSeeds",
			"{0} received no seed points."), NodeNameForMessages), Context);
	}
	else if (UnselectedSeedCount > 0 && bReportUnselectedSeeds)
	{
		PCGLog::LogWarningOnGraph(FText::Format(LOCTEXT("UnselectedSeeds",
			"{0} matched no Builder to {1} of its {2} seed points, which produced no output."),
			NodeNameForMessages, FText::AsNumber(UnselectedSeedCount), FText::AsNumber(SeedCount)), Context);
	}

	if (SingleTarget)
	{
		EmitMesh(SingleTarget, ComposedMaterials, SinglePieces, /*SourceSeedInput=*/nullptr,
			bAggregateSeedMetadataIsAmbiguous ? nullptr : AggregateSeedMetadataSource);
	}
	for (int32 Index = 0; Index < PerBuilderTargets.Num(); ++Index)
	{
		if (SeedBuilderFilter && !bBuilderWasSelected[Index])
		{
			// Same reasoning as the unselected seed above, on the other axis.
			continue;
		}
		// Spans every seed, so no single seed input's tags apply.
		EmitMesh(PerBuilderTargets[Index], PerBuilderMaterials[Index], PerBuilderPieces[Index], /*SourceSeedInput=*/nullptr,
			bAggregateSeedMetadataIsAmbiguous ? nullptr : AggregateSeedMetadataSource);
	}

	return true;
}

FBox PCGUtilsDynMeshBuilderRealization::GetAuthoredFallbackBounds()
{
	return FBox(FVector(-50.0), FVector(50.0));
}

FPCGUtilsDynMeshBuildContext PCGUtilsDynMeshBuilderRealization::MakeAuthoredBuildContext(
	FPCGContext* Context, EPCGUtilsDynMeshBuilderSpace Space, const FText& NodeNameForMessages)
{
	FPCGUtilsDynMeshBuildContext BuildContext;
	BuildContext.Context = Context;
	BuildContext.bAuthored = true;
	BuildContext.AuthoredSpace = Space;
	BuildContext.SeedLocalBounds = GetAuthoredFallbackBounds();
	BuildContext.SeedIndex = 0;
	if (Space == EPCGUtilsDynMeshBuilderSpace::World)
	{
		// A seed at the world origin, converted exactly as Seed Points mode converts every seed.
		if (const AActor* TargetActor = Context ? Context->GetTargetActor(nullptr) : nullptr)
		{
			BuildContext.SeedTransform = FTransform::Identity.GetRelativeTransform(TargetActor->GetActorTransform());
		}
		else
		{
			PCGLog::LogWarningOnGraph(FText::Format(LOCTEXT("AuthoredWorldNoActor",
				"{0}: Space is World but no target actor could be resolved, so the Builder origin is the identity (as Actor Local)."),
				NodeNameForMessages), Context);
		}
	}
	return BuildContext;
}

bool PCGUtilsDynMeshBuilderRealization::BuildAuthored(
	FPCGContext* Context, const UPCGUtilsDynMeshBuilderFactoryData& Builder, EPCGUtilsDynMeshBuilderSpace Space,
	const FText& NodeNameForMessages, FPCGUtilsDynMeshBuildResult& OutResult)
{
	const TSharedPtr<FPCGUtilsDynMeshBuilderOperation> Operation = Builder.CreateOperation(Context);
	if (!Operation)
	{
		PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("AuthoredOperationFailed",
			"{0} could not create an operation from one of its Builder inputs."), NodeNameForMessages), Context);
		return false;
	}
	return Operation->Build(MakeAuthoredBuildContext(Context, Space, NodeNameForMessages), OutResult) && OutResult.IsValid();
}

bool PCGUtilsDynMeshBuilderRealization::RealizeWithoutSeeds(
	FPCGContext* Context,
	EPCGUtilsDynMeshBuilderSpace Space,
	EPCGUtilsDynMeshBuilderOutputMode OutputMode,
	const FText& NodeNameForMessages)
{
	TArray<TObjectPtr<const UPCGUtilsDynMeshBuilderFactoryData>> Factories;
	if (!PCGUtilsDynMeshFactories::GetInputFactories(
		Context, PCGUtilsDynMeshBuilderFactoryConstants::BuildersInputPin, Factories,
		PCGUtilsDynMeshFactories::GetBuilderFactoryTypes(), /*bRequired=*/true))
	{
		return true;
	}

	if (!Context->InputData.GetInputsByPin(PCGDynMeshRealizeBuildersConstants::SeedsPin).IsEmpty())
	{
		// Only reachable when Mode is overridden to No Seeds: the pin is not there otherwise.
		PCGLog::LogWarningOnGraph(FText::Format(LOCTEXT("SeedsIgnored",
			"{0}: Mode is No Seeds, so the data on the Seeds pin was ignored."), NodeNameForMessages), Context);
	}

	// Each Builder's tags, from the first connection that carried it (GetInputFactories keeps one entry per object).
	TMap<const UPCGData*, TSet<FString>> BuilderTags;
	for (const FPCGTaggedData& Input : Context->InputData.GetInputsByPin(PCGUtilsDynMeshBuilderFactoryConstants::BuildersInputPin))
	{
		if (Input.Data && !BuilderTags.Contains(Input.Data))
		{
			BuilderTags.Add(Input.Data, Input.Tags);
		}
	}

	TArray<TSharedPtr<FPCGUtilsDynMeshBuilderOperation>> Operations;
	Operations.Reserve(Factories.Num());
	for (const UPCGUtilsDynMeshBuilderFactoryData* Factory : Factories)
	{
		TSharedPtr<FPCGUtilsDynMeshBuilderOperation> Operation = Factory->CreateOperation(Context);
		if (!Operation)
		{
			PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("BuilderOperationFailedNoSeeds",
				"{0} could not create an operation from one of its Builder inputs."), NodeNameForMessages), Context);
			return true;
		}
		Operations.Add(MoveTemp(Operation));
	}

	const FPCGUtilsDynMeshBuildContext BuildContext = MakeAuthoredBuildContext(Context, Space, NodeNameForMessages);

	struct FAuthoredBuild
	{
		UDynamicMesh* Mesh = nullptr;
		TArray<UMaterialInterface*> Materials;
		TSet<FString> Tags;
		const UPCGDynamicMeshData* Data = nullptr;
	};
	TArray<FAuthoredBuild> Builds;
	FBuiltPieces AllPieces;
	TSet<FString> AllTags;
	for (int32 Index = 0; Index < Operations.Num(); ++Index)
	{
		const TSet<FString>* Tags = BuilderTags.Find(Factories[Index].Get());
		if (Tags)
		{
			AllTags.Append(*Tags);
		}

		FPCGUtilsDynMeshBuildResult BuildResult;
		if (!Operations[Index]->Build(BuildContext, BuildResult) || !BuildResult.IsValid())
		{
			// The Builder logged why. As in Seed Points mode, a failed Builder contributes nothing.
			continue;
		}
		FAuthoredBuild& Build = Builds.AddDefaulted_GetRef();
		Build.Mesh = BuildResult.MeshData->GetMutableDynamicMesh();
		Build.Data = BuildResult.MeshData;
		AllPieces.Add(BuildResult.MeshData);
		for (UMaterialInterface* Material : BuildResult.MeshData->GetMaterials())
		{
			Build.Materials.Add(Material);
		}
		if (Tags)
		{
			Build.Tags = *Tags;
		}
	}

	auto EmitAuthoredMesh = [Context](UDynamicMesh* Mesh, const TArray<UMaterialInterface*>& Materials, const FBuiltPieces& Pieces, const TSet<FString>& Tags)
	{
		UPCGDynamicMeshData* OutputData = PCGUtilsAsyncObjects::NewObject<UPCGDynamicMeshData>(Context);
		OutputData->Initialize(Mesh, /*bCanTakeOwnership=*/true, Materials);
		InheritDataDomains(OutputData, Pieces, /*SeedData=*/nullptr);
		FPCGTaggedData& Output = Context->OutputData.TaggedData.Emplace_GetRef();
		Output.Data = OutputData;
		Output.Pin = PCGPinConstants::DefaultOutputLabel;
		Output.Tags = Tags;
	};

	const bool bSplitByBuilder =
		OutputMode == EPCGUtilsDynMeshBuilderOutputMode::PerBuilder ||
		OutputMode == EPCGUtilsDynMeshBuilderOutputMode::PerBuilderPerSeed;
	if (bSplitByBuilder)
	{
		// The realised mesh is emitted as built, so its vertex and triangle IDs are the ones the chain made.
		for (const FAuthoredBuild& Build : Builds)
		{
			EmitAuthoredMesh(Build.Mesh, Build.Materials, FBuiltPieces{Build.Data, 1}, Build.Tags);
		}
		return true;
	}

	if (Builds.Num() == 1)
	{
		// One Builder: the same mesh as Per Builder, element IDs included (appending would compact them).
		EmitAuthoredMesh(Builds[0].Mesh, Builds[0].Materials, AllPieces, AllTags);
		return true;
	}

	// Several Builders in one mesh, composed exactly as Seed Points mode composes them for one seed. With none built
	// this is an empty mesh, as Per Seed emits for a seed whose Builders all failed.
	UDynamicMesh* Target = PCGUtilsAsyncObjects::NewObject<UDynamicMesh>(Context);
	TArray<UMaterialInterface*> ComposedMaterials;
	for (const FAuthoredBuild& Build : Builds)
	{
		ShiftMaterialIDs(Build.Mesh, ComposedMaterials.Num());
		ComposedMaterials.Append(Build.Materials);
		UGeometryScriptLibrary_MeshBasicEditFunctions::AppendMeshTransformed(
			Target, Build.Mesh, TArray<FTransform>{FTransform::Identity}, FTransform::Identity);
	}
	EmitAuthoredMesh(Target, ComposedMaterials, AllPieces, AllTags);
	return true;
}

void UPCGDynMeshRealizeBuildersSettings::PostLoad()
{
	Super::PostLoad();
	MigrateLegacySpaceSwitch(bConvertSeedsToLocalSpace, /*bOldDefault=*/true);
}

#if WITH_EDITOR
FText UPCGDynMeshRealizeBuildersSettings::GetDefaultNodeTitle() const
{
	return LOCTEXT("NodeTitle", "DynMesh | Copy Builders");
}

EPCGChangeType UPCGDynMeshRealizeBuildersSettings::GetChangeTypeForProperty(const FName& InPropertyName) const
{
	EPCGChangeType ChangeType = Super::GetChangeTypeForProperty(InPropertyName);
	if (InPropertyName == GET_MEMBER_NAME_CHECKED(UPCGDynMeshRealizeBuildersSettings, Mode) ||
		InPropertyName == GET_MEMBER_NAME_CHECKED(UPCGDynMeshRealizeBuildersSettings, Output))
	{
		ChangeType |= EPCGChangeType::Structural;
	}
	return ChangeType;
}

void UPCGDynMeshRealizeBuildersSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	if (PropertyChangedEvent.GetPropertyName() == GET_MEMBER_NAME_CHECKED(UPCGDynMeshRealizeBuildersSettings, Mode) &&
		Mode == EPCGUtilsDynMeshRealizeBuildersMode::BuilderOnPoints && SeedScale == EPCGUtilsDynMeshSeedScaleHandling::ApplyToBounds)
	{
		// A grammar gives a stretched module its smallest box and a scale; a part that does not fill must keep its length.
		SeedScale = EPCGUtilsDynMeshSeedScaleHandling::BoundsOnly;
	}
	Super::PostEditChangeProperty(PropertyChangedEvent);
}

FText UPCGDynMeshRealizeBuildersSettings::GetNodeTooltipText() const
{
	return LOCTEXT("NodeTooltip",
		"Places every connected Builder on each seed point and outputs the resulting geometry as DynMesh data. Each "
		"Builder is a finished mesh, scaled and aligned to the seed's bounds by its own Fitting settings. "
		"Several Builders on the pin compose one shape per seed; Output Mode decides how the results are "
		"split across output data. Mode No Seeds needs no points: each Builder becomes a DynMesh as authored, "
		"its origin at the actor (Actor Local) or the world origin (World). Output Builder gives each result as "
		"a Builder instead of a DynMesh, so the copies can be copied again or used in a larger Builder chain. Mode Builder On "
		"Points has no Builders pin: each point names its own Builder (a path from Builder | To Module Info, carried by a grammar "
		"node), and points with none come out on the No Builder pin.");
}
#endif

void UPCGDynMeshRealizeBuildersSettings::Serialize(FArchive& Ar)
{
	Ar.UsingCustomVersion(FPCGUtilsCustomVersion::GUID);
	// Seed Scale is new and defaults to Apply To Bounds. A node saved before it existed scaled the built mesh, and has
	// no saved value to say so, so that is set here before the saved properties are read. Only for real loads of saved
	// data: duplication and undo carry current values.
	if (Ar.IsLoading() && Ar.IsPersistent() && !Ar.IsTransacting() &&
		!Ar.HasAnyPortFlags(PPF_Duplicate | PPF_DuplicateForPIE) && !HasAnyFlags(RF_ClassDefaultObject))
	{
		if (Ar.CustomVer(FPCGUtilsCustomVersion::GUID) < FPCGUtilsCustomVersion::RealizeBuildersScaleToBounds)
		{
			SeedScale = EPCGUtilsDynMeshSeedScaleHandling::ScaleMesh;
		}
		if (Ar.CustomVer(FPCGUtilsCustomVersion::GUID) < FPCGUtilsCustomVersion::BuildersPlaceFinishedMesh)
		{
			bRerunBuilderChain = true;
		}
	}
	Super::Serialize(Ar);
}

FString UPCGDynMeshRealizeBuildersSettings::GetAdditionalTitleInformation() const
{
	FString Info;
	if (Mode == EPCGUtilsDynMeshRealizeBuildersMode::NoSeeds)
	{
		Info = Space == EPCGUtilsDynMeshBuilderSpace::World ? TEXT("No Seeds, World") : TEXT("No Seeds");
	}
	else if (Mode == EPCGUtilsDynMeshRealizeBuildersMode::BuilderOnPoints)
	{
		Info = TEXT("On Points");
	}
	if (Output == EPCGUtilsDynMeshCopyBuildersOutput::Builder)
	{
		Info += Info.IsEmpty() ? TEXT("To Builder") : TEXT(", To Builder");
	}
	return Info;
}

TArray<FPCGPinProperties> UPCGDynMeshRealizeBuildersSettings::InputPinProperties() const
{
	TArray<FPCGPinProperties> Pins;
	if (Mode != EPCGUtilsDynMeshRealizeBuildersMode::NoSeeds)
	{
		Pins.Emplace_GetRef(PCGDynMeshRealizeBuildersConstants::SeedsPin,
			EPCGDataType::Point, true, true).SetRequiredPin();
	}
	if (Mode == EPCGUtilsDynMeshRealizeBuildersMode::BuilderOnPoints)
	{
		// Each point names its own Builder.
		return Pins;
	}
	// Multiple connections: every Builder on this pin is evaluated for every seed and appended, which is
	// how a compound shape (column, frame, window) is expressed.
	Pins.Emplace_GetRef(
		PCGUtilsDynMeshBuilderFactoryConstants::BuildersInputPin,
		FPCGUtilsDynMeshBuilderFactoryDataTypeInfo::AsId(), true, true).SetRequiredPin();
	return Pins;
}

TArray<FPCGPinProperties> UPCGDynMeshRealizeBuildersSettings::OutputPinProperties() const
{
	TArray<FPCGPinProperties> Pins;
	if (Output == EPCGUtilsDynMeshCopyBuildersOutput::Builder)
	{
		Pins.Emplace(PCGPinConstants::DefaultOutputLabel, FPCGUtilsDynMeshBuilderFactoryDataTypeInfo::AsId(), true, true);
	}
	else
	{
		Pins.Emplace(PCGPinConstants::DefaultOutputLabel, EPCGDataType::DynamicMesh, true, true);
	}
	if (Mode == EPCGUtilsDynMeshRealizeBuildersMode::BuilderOnPoints)
	{
		Pins.Emplace(PCGDynMeshRealizeBuildersConstants::NoBuilderPin, EPCGDataType::Point, true, true);
	}
	return Pins;
}

FPCGElementPtr UPCGDynMeshRealizeBuildersSettings::CreateElement() const
{
	return MakeShared<FPCGDynMeshRealizeBuildersElement>();
}

bool FPCGDynMeshRealizeBuildersElement::IsCacheable(const UPCGSettings* InSettings) const
{
	const UPCGDynMeshRealizeBuildersSettings* Settings = Cast<UPCGDynMeshRealizeBuildersSettings>(InSettings);
	return !Settings || Settings->Mode != EPCGUtilsDynMeshRealizeBuildersMode::BuilderOnPoints;
}

bool FPCGDynMeshRealizeBuildersElement::ExecuteInternal(FPCGContext* Context) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPCGDynMeshRealizeBuildersElement::ExecuteInternal);
	check(Context);

	const UPCGDynMeshRealizeBuildersSettings* Settings =
		Context->GetInputSettings<UPCGDynMeshRealizeBuildersSettings>();
	check(Settings);

	if (Settings->Mode == EPCGUtilsDynMeshRealizeBuildersMode::NoSeeds)
	{
		PCGUtilsDynMeshBuilderRealization::RealizeWithoutSeeds(
			Context, Settings->Space, Settings->OutputMode, LOCTEXT("NodeNameNoSeeds", "Copy Builders"));
	}
	else if (Settings->Mode == EPCGUtilsDynMeshRealizeBuildersMode::BuilderOnPoints)
	{
		PCGUtilsDynMeshBuilderRealization::RealizeBuildersOnPoints(
			Context, Settings->bConvertWorldToLocal, Settings->OutputMode, LOCTEXT("NodeNameOnPoints", "Copy Builders"),
			Settings->BuilderAttributeName, Settings->SeedScale, Settings->bRerunBuilderChain);
	}
	else
	{
		PCGUtilsDynMeshBuilderRealization::Realize(
			Context, Settings->bConvertWorldToLocal, Settings->OutputMode,
			LOCTEXT("NodeName", "Copy Builders"), nullptr, Settings->SeedScale, Settings->bRerunBuilderChain);
	}

	if (Settings->Output == EPCGUtilsDynMeshCopyBuildersOutput::Builder)
	{
		// The copies are made above, exactly as for a DynMesh output; each becomes a Builder holding that mesh as one
		// shape. Tags stay on the output; the Builder depends on every input, as a Builder node's output does.
		TArray<FPCGTaggedData> Meshes = MoveTemp(Context->OutputData.TaggedData);
		Context->OutputData.TaggedData.Reset();
		for (int32 Index = 0; Index < Meshes.Num(); ++Index)
		{
			if (Meshes[Index].Pin != PCGPinConstants::DefaultOutputLabel)
			{
				// The No Builder points.
				Context->OutputData.TaggedData.Add(Meshes[Index]);
				continue;
			}
			UPCGPrimitiveBuilderFactoryData* Builder = PCGUtilsDynMeshSourceBuilder::Make(
				Context, Cast<const UPCGDynamicMeshData>(Meshes[Index].Data), FPCGUtilsFittingDetails());
			if (!Builder)
			{
				PCGLog::LogWarningOnGraph(FText::Format(LOCTEXT("EmptyCopy",
					"Copy Builders: output {0} has 0 triangles, so no Builder was made for it."), FText::AsNumber(Index)), Context);
				continue;
			}
			if (!Builder->Prepare(Context))
			{
				PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("CopyPrepareFailed",
					"Copy Builders: the Builder for output {0} could not be prepared."), FText::AsNumber(Index)), Context);
				continue;
			}
			for (const FPCGTaggedData& Input : Context->InputData.TaggedData)
			{
				Builder->AddDataDependency(Input.Data);
			}
			FPCGTaggedData& Out = Context->OutputData.TaggedData.Add_GetRef(Meshes[Index]);
			Out.Data = Builder;
		}
	}
	return true;
}

#undef LOCTEXT_NAMESPACE
