// Copyright Max Harris

#include "Elements/Fracture/PCGFractureGeometryCollection.h"

#include "Data/PCGGeometryCollectionData.h"
#include "Data/PCGUtilsGeometryCollectionBones.h"
#include "Data/PCGUtilsGeometryCollectionRevisionPublisher.h"
#include "Elements/Fracture/PCGUtilsFractureGrout.h"
#include "Factories/PCGUtilsFractureBoneAttributes.h"
#include "Factories/PCGUtilsFractureFactory.h"
#include "Factories/PCGUtilsFractureProvider.h"
#include "Factories/PCGUtilsGeometryCollectionSelectionFactory.h"
#include "FunctionLibraries/PCGUtilsGeometryCollectionFaceLayers.h"
#include "FunctionLibraries/PCGUtilsGeometryCollectionBonePaint.h"
#include "FunctionLibraries/PCGUtilsGeometryCollectionHelpers.h"
#include "FunctionLibraries/PCGUtilsGeometryCollectionHierarchy.h"
#include "GeometryCollection/Facades/CollectionTransformSelectionFacade.h"
#include "Async/ParallelFor.h"
#include "GeometryCollection/GeometryCollection.h"
#include "HAL/IConsoleManager.h"
#include "Helpers/PCGUtilsParallelInputs.h"
#include "Misc/ScopeLock.h"
#include "PCGContext.h"
#include "PCGModule.h"
#include "PCGPin.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Tasks/Task.h"
#include "PCGUtilsFracture.h"
#include "Utils/PCGLogErrors.h"

#include <atomic>

#define LOCTEXT_NAMESPACE "PCGFractureGC"

namespace
{
	/**
	 * The default fracture target when no Selection is connected: everything.
	 *
	 * Deliberately not "geometry-bearing leaf bones computed here". Every FFractureEngineFracturing entry
	 * point already narrows a selection to leaves internally (ConvertToLeafSelection + AsArrayValidated), and
	 * Epic's own Voronoi node passes SelectAll for exactly this reason. Duplicating the hierarchy logic would
	 * add a second place for it to be wrong, and would be incorrect for a future operation that legitimately
	 * targets clusters.
	 */
	void SelectAllBones(const FGeometryCollection& InCollection, FDataflowTransformSelection& OutSelection)
	{
		const FManagedArrayCollection& AsManagedArray = static_cast<const FManagedArrayCollection&>(InCollection);
		GeometryCollection::Facades::FCollectionTransformSelectionFacade SelectionFacade(AsManagedArray);

		OutSelection.InitializeFromCollection(AsManagedArray, false);
		OutSelection.SetFromArray(SelectionFacade.SelectAll());
	}
}

#if WITH_EDITOR
FText UPCGFractureGeometryCollectionSettings::GetDefaultNodeTitle() const
{
	return LOCTEXT("Title", "GC | Fracture");
}

FText UPCGFractureGeometryCollectionSettings::GetNodeTooltipText() const
{
	return LOCTEXT("Tooltip",
		"Runs the connected Fracture operations against a copy of the incoming Geometry Collection. Connect a "
		"Selection to restrict which bones are fractured; with nothing connected, every bone is targeted and "
		"the fracture backend narrows that to leaves. Several Fracture operations on the pin run in order.");
}
#endif

TArray<FPCGPinProperties> UPCGFractureGeometryCollectionSettings::InputPinProperties() const
{
	TArray<FPCGPinProperties> Pins;
	Pins.Emplace_GetRef(
		PCGFractureGeometryCollectionConstants::CollectionInputPin,
		FPCGGeometryCollectionDataTypeInfo::AsId(), /*bAllowMultipleConnections=*/true, /*bAllowMultipleData=*/true)
		.SetRequiredPin();

	// Multi-connection: the shared factory resolver already de-duplicates and priority-orders, so ordered
	// multi-operation fracture chains cost nothing extra here.
	Pins.Emplace_GetRef(
		PCGUtilsFractureFactoryConstants::FracturesInputPin,
		FPCGUtilsFractureFactoryDataTypeInfo::AsId(), /*bAllowMultipleConnections=*/true, /*bAllowMultipleData=*/true)
		.SetRequiredPin();

	Pins.Add(FPCGPinProperties(
		PCGUtilsGeometryCollectionSelectionFactoryConstants::SelectionInputPin,
		FPCGUtilsGeometryCollectionSelectionFactoryDataTypeInfo::AsId(), /*bAllowMultipleConnections=*/false, /*bAllowMultipleData=*/false));
	return Pins;
}

TArray<FPCGPinProperties> UPCGFractureGeometryCollectionSettings::OutputPinProperties() const
{
	TArray<FPCGPinProperties> Pins;
	Pins.Add(FPCGPinProperties(
		PCGFractureGeometryCollectionConstants::CollectionOutputPin,
		FPCGGeometryCollectionDataTypeInfo::AsId(), true, true));
	if (bOutputResultSelector)
	{
		Pins.Add(FPCGPinProperties(
			PCGUtilsFractureProviderConstants::ResultOutputPin,
			FPCGUtilsGeometryCollectionSelectionFactoryDataTypeInfo::AsId(), true, true));
	}
	return Pins;
}

FPCGElementPtr UPCGFractureGeometryCollectionSettings::CreateElement() const
{
	return MakeShared<FPCGFractureGeometryCollectionElement>();
}

namespace PCGFractureGeometryCollectionPrivate
{
	TAutoConsoleVariable<int32> CVarBackground(
		TEXT("pcgkitchen.Fracture.Background"), 1,
		TEXT("1 (default): when GC | Fracture runs on the game thread inside a graph execution, it cuts on a background task and ")
		TEXT("pauses meanwhile, so the game thread keeps ticking. 0: it cuts on whichever thread runs the node. 2: as 1, and also ")
		TEXT("when the element is run outside a graph executor (tests; the caller must free the context with FPCGContext::Release)."));

	/** One input collection, from preparation to publication. Only the solve of this slot touches it in between. */
	struct FSlot
	{
		FPCGTaggedData Input;
		int32 DataIndex = INDEX_NONE;
		const UPCGGeometryCollectionData* InputData = nullptr;
		TSharedPtr<FGeometryCollection> Collection;
		int32 BonesBefore = 0;
		TSet<FGuid> BonesBeforeIds;
		FDataflowTransformSelection TargetBones;
		bool bHasAuthoredSelection = false;

		// Written by the solve.
		FPCGUtilsFractureBoneRecorder BoneRecorder;
		FPCGUtilsGeometryCollectionMutationResult Mutation;
		/** Operations whose authored Selection no longer matched; warned about at publication, in order. */
		TArray<int32> StaleSelectionOperations;
		int32 NumTargetBones = 0;
		int32 NumApplied = 0;
		int32 NumRetaggedFaces = 0;
		int32 NumGeometryRemoved = INDEX_NONE;
		bool bCancelled = false;
		double Start = 0.0;
		double End = 0.0;
	};

	struct FContext : public FPCGContext
	{
		virtual ~FContext() override
		{
			// The solve reads this context and its inputs; it must be finished before either goes away.
			bCancel = true;
			if (SolveTask.IsValid())
			{
				SolveTask.Wait();
			}
		}

		bool IsRunByGraphExecutor() { return GetGraphExecutor().IsValid(); }

		bool bPrepared = false;
		bool bParallel = false;
		bool bBackground = false;
		FName CutLayerName;
		bool bOverrideInternalMaterial = false;
		int32 InternalMaterialID = 0;
		bool bKeepHiddenSourceGeometry = false;
		bool bOutputResultSelector = false;
		TArray<TObjectPtr<const UPCGUtilsFractureFactoryData>> Operations;
		TArray<TUniquePtr<FSlot>> Slots;
		UE::Tasks::FTask SolveTask;
		std::atomic<bool> bCancel{false};
	};

	FCriticalSection ReportLock;
	FPCGFractureGeometryCollectionSolveReport LastReport;

	FPCGUtilsGeometryCollectionPublishOptions MakePublishOptions(const FContext& InContext)
	{
		FPCGUtilsGeometryCollectionPublishOptions Options;
		Options.bCompactHiddenGeometry = !InContext.bKeepHiddenSourceGeometry;
		return Options;
	}

	/**
	 * Every operation on one collection, in order, then what publication would otherwise do on the node's thread:
	 * the interior material and normalisation. Touches only the slot, the immutable operations and the context's log.
	 */
	void SolveCollection(FContext& InContext, FSlot& InSlot)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(PCGKitchen_GCFracture_SolveCollection);
		InSlot.Start = FPlatformTime::Seconds();
		FGeometryCollection& Collection = *InSlot.Collection;

		InSlot.BoneRecorder.Begin(Collection, InContext.Operations);
		for (int32 OperationIndex = 0; OperationIndex < InContext.Operations.Num(); ++OperationIndex)
		{
			if (InContext.bCancel)
			{
				InSlot.bCancelled = true;
				break;
			}
			const UPCGUtilsFractureFactoryData* Operation = InContext.Operations[OperationIndex];

			// Every fracture reindexes and grows the transform group, so a selection authored against the
			// previous state cannot address the new one. Rather than silently applying stale bits, fall back
			// to the whole (new) collection for subsequent operations and say so (at publication).
			if (InSlot.TargetBones.Num() != Collection.NumElements(FGeometryCollection::TransformGroup))
			{
				if (InSlot.bHasAuthoredSelection)
				{
					InSlot.StaleSelectionOperations.Add(OperationIndex);
				}
				SelectAllBones(Collection, InSlot.TargetBones);
			}

			const int32 FirstNewBone = Collection.NumElements(FGeometryCollection::TransformGroup);
			FPCGUtilsFractureCutRecord Cut;
			if (!Operation->BoneAttributes.IsEmpty())
			{
				Operation->DescribeCut(Collection, InSlot.TargetBones, Cut);
			}
			FPCGUtilsGeometryCollectionMutationResult OperationMutation;
			FPCGUtilsGeometryCollectionFaceLayerCarrier FaceLayers;
			FaceLayers.Begin(Collection, InContext.CutLayerName);
			bool bFractured = false;
			{
				TRACE_CPUPROFILER_EVENT_SCOPE(PCGKitchen_GCFracture_Cut);
				bFractured = Operation->Fracture(Collection, InSlot.TargetBones, &InContext, OperationMutation);
			}
			FaceLayers.End(Collection, FirstNewBone, Operation->GetForcedInteriorMaterial());
			if (bFractured)
			{
				TRACE_CPUPROFILER_EVENT_SCOPE(PCGKitchen_GCFracture_ClassifyBones);
				if (!Operation->LabelsGrout())
				{
					PCGUtilsFractureGrout::Inherit(Collection, FirstNewBone);
				}
				PCGUtilsGeometryCollectionBonePaint::InheritDensity(Collection, FirstNewBone);
				InSlot.BoneRecorder.Record(*Operation, OperationIndex, Collection, FirstNewBone, Cut, &InContext);
				InSlot.Mutation.Accumulate(OperationMutation);
				++InSlot.NumApplied;
			}
		}
		InSlot.NumTargetBones = InSlot.TargetBones.NumSelected();

		if (InSlot.NumApplied > 0 && !InSlot.bCancelled)
		{
			if (InContext.bOverrideInternalMaterial)
			{
				InSlot.NumRetaggedFaces =
					PCGUtilsGeometryCollectionHelpers::SetInternalFaceMaterialID(Collection, InContext.InternalMaterialID);
				InSlot.Mutation.bGeometryChanged = true;
			}
			TRACE_CPUPROFILER_EVENT_SCOPE(PCGKitchen_GCFracture_Normalize);
			InSlot.NumGeometryRemoved = PCGUtilsGeometryCollectionRevisionPublisher::Normalize(
				Collection, InSlot.Mutation, MakePublishOptions(InContext));
		}
		InSlot.End = FPlatformTime::Seconds();
	}

	/** The collections are independent: each slot owns its copy, recorder and results, so they are cut side by side. */
	void SolveAll(FContext& InContext)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(PCGKitchen_GCFracture_Solve);
		FPCGFractureGeometryCollectionSolveReport Report;
		Report.bBackground = InContext.bBackground;
		Report.bOnGameThread = IsInGameThread();
		Report.bParallel = InContext.bParallel && InContext.Slots.Num() >= 2;
		Report.SolveStart = FPlatformTime::Seconds();
		if (Report.bParallel)
		{
			// No UObject is created and nothing shared is written in here: outputs are made at publication.
			ParallelFor(InContext.Slots.Num(),
				[&InContext](int32 Index) { SolveCollection(InContext, *InContext.Slots[Index]); },
				EParallelForFlags::Unbalanced);
		}
		else
		{
			for (const TUniquePtr<FSlot>& Slot : InContext.Slots)
			{
				SolveCollection(InContext, *Slot);
			}
		}
		Report.SolveEnd = FPlatformTime::Seconds();
		for (const TUniquePtr<FSlot>& Slot : InContext.Slots)
		{
			Report.CollectionSpans.Emplace(Slot->Start, Slot->End);
		}

		UE_LOG(LogPCGUtilsFracture, Verbose, TEXT("Fracture GC: solved %d collection(s) in %.3f s (%s, %s), %.3f s overlapping"),
			InContext.Slots.Num(), Report.SolveEnd - Report.SolveStart, Report.bParallel ? TEXT("parallel") : TEXT("serial"),
			Report.bOnGameThread ? TEXT("game thread") : TEXT("worker"), Report.OverlapSeconds());

		FScopeLock Lock(&ReportLock);
		LastReport = MoveTemp(Report);
	}
}

double FPCGFractureGeometryCollectionSolveReport::OverlapSeconds() const
{
	TArray<TPair<double, int32>> Events;
	for (const TPair<double, double>& Span : CollectionSpans)
	{
		Events.Emplace(Span.Key, 1);
		Events.Emplace(Span.Value, -1);
	}
	Events.Sort([](const TPair<double, int32>& A, const TPair<double, int32>& B)
	{
		return A.Key < B.Key || (A.Key == B.Key && A.Value < B.Value);
	});
	double Overlap = 0.0;
	int32 Running = 0;
	for (int32 Index = 0; Index < Events.Num(); ++Index)
	{
		if (Running >= 2 && Index > 0)
		{
			Overlap += Events[Index].Key - Events[Index - 1].Key;
		}
		Running += Events[Index].Value;
	}
	return Overlap;
}

FPCGFractureGeometryCollectionSolveReport PCGFractureGeometryCollectionDiagnostics::GetLastSolveReport()
{
	using namespace PCGFractureGeometryCollectionPrivate;
	FScopeLock Lock(&ReportLock);
	return LastReport;
}

FPCGContext* FPCGFractureGeometryCollectionElement::CreateContext()
{
	return new PCGFractureGeometryCollectionPrivate::FContext();
}

void FPCGFractureGeometryCollectionElement::AbortInternal(FPCGContext* InContext) const
{
	if (PCGFractureGeometryCollectionPrivate::FContext* Context = static_cast<PCGFractureGeometryCollectionPrivate::FContext*>(InContext))
	{
		Context->bCancel = true;
		if (Context->SolveTask.IsValid())
		{
			Context->SolveTask.Wait();
		}
	}
}

namespace PCGFractureGeometryCollectionPrivate
{
	/** Validation, copies and target bones, in input order. False when there is nothing to solve. */
	bool Prepare(FContext& InContext, const UPCGFractureGeometryCollectionSettings& InSettings)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(PCGKitchen_GCFracture_Prepare);
		FPCGContext* Context = &InContext;

		const FName CutLayerName = InSettings.bNameInteriorFaces ? InSettings.InteriorFacesLayerName : NAME_None;
		if (InSettings.bNameInteriorFaces && CutLayerName.IsNone())
		{
			PCGLog::LogErrorOnGraph(LOCTEXT("CutLayerNone",
				"GC | Fracture: Name Interior Faces is on but Interior Faces Layer Name is None. Give the layer a name."), Context);
			return false;
		}
		if (PCGUtilsGeometryCollectionFaceLayers::IsReservedName(CutLayerName))
		{
			PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("CutLayerReserved",
				"GC | Fracture: Interior Faces Layer Name is '{0}', which GC | To DynMesh writes from the GC's own flags for every cut. Use another name."),
				FText::FromName(CutLayerName)), Context);
			return false;
		}

		if (!PCGUtilsGeometryCollectionFactories::GetInputFactories<UPCGUtilsFractureFactoryData>(
			Context, PCGUtilsFractureFactoryConstants::FracturesInputPin, InContext.Operations,
			PCGUtilsFractureFactories::GetFractureFactoryTypes(), /*bRequired=*/true))
		{
			return false;
		}

		InContext.CutLayerName = CutLayerName;
		InContext.bOverrideInternalMaterial = InSettings.bOverrideInternalMaterial;
		InContext.InternalMaterialID = InSettings.InternalMaterialID;
		InContext.bKeepHiddenSourceGeometry = InSettings.bKeepHiddenSourceGeometry;
		InContext.bOutputResultSelector = InSettings.bOutputResultSelector;

		int32 DataIndex = INDEX_NONE;
		for (const FPCGTaggedData& Input :
			Context->InputData.GetInputsByPin(PCGFractureGeometryCollectionConstants::CollectionInputPin))
		{
			++DataIndex;
			const UPCGGeometryCollectionData* InputData = Cast<const UPCGGeometryCollectionData>(Input.Data);
			if (!InputData || !InputData->HasCollection())
			{
				PCGLog::LogWarningOnGraph(
					LOCTEXT("InvalidInput", "Fracture GC skipped an input with no valid Geometry Collection."),
					Context);
				continue;
			}
			if (!PCGUtilsGeometryCollectionBones::ValidateInput(Context, *InputData, DataIndex))
			{
				continue;
			}

			if (InputData->NumTransforms() == 0)
			{
				PCGLog::LogErrorOnGraph(
					LOCTEXT("EmptyCollection", "Fracture GC received an empty Geometry Collection."), Context);
				continue;
			}

			TUniquePtr<FSlot> Slot = MakeUnique<FSlot>();
			Slot->Input = Input;
			Slot->DataIndex = DataIndex;
			Slot->InputData = InputData;

			// Work on a private copy. The input is never touched, so any other consumer of it is unaffected.
			TSharedRef<FGeometryCollection> Collection = InputData->CreateMutableCopy();
			Slot->Collection = Collection;
			Slot->BonesBefore = Collection->NumElements(FGeometryCollection::TransformGroup);
			if (InSettings.bOutputResultSelector)
			{
				PCGUtilsGeometryCollectionIdentity::EnsureBoneIds(*Collection);
				for (int32 Bone = 0; Bone < Slot->BonesBefore; ++Bone)
				{
					Slot->BonesBeforeIds.Add(PCGUtilsGeometryCollectionIdentity::GetBoneId(*Collection, Bone));
				}
			}

			{
				const FPCGUtilsGeometryCollectionSelectionEvaluationContext EvaluationContext(*InputData, *Collection);
				if (!PCGUtilsGeometryCollectionSelectionFactories::ResolveSelectionFromPin(
					Context, PCGUtilsGeometryCollectionSelectionFactoryConstants::SelectionInputPin, EvaluationContext,
					/*bRequired=*/false, Slot->TargetBones, Slot->bHasAuthoredSelection))
				{
					// The selector already logged; failing the whole input is safer than fracturing the wrong bones.
					continue;
				}
			}

			if (!Slot->bHasAuthoredSelection)
			{
				SelectAllBones(*Collection, Slot->TargetBones);
			}
			else if (!Slot->TargetBones.AnySelected())
			{
				PCGLog::LogWarningOnGraph(
					LOCTEXT("EmptySelection", "Fracture GC's Selection resolved to zero bones; nothing to fracture."),
					Context);
				continue;
			}

			InContext.Slots.Add(MoveTemp(Slot));
		}

		InContext.bParallel = !InSettings.bDisableParallelInputs && PCGUtilsParallelInputs::IsEnabledGlobally();
		return !InContext.Slots.IsEmpty();
	}

	/** Output data, bone attributes and Result selectors, in input order, on the node's own thread. */
	void Publish(FContext& InContext)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(PCGKitchen_GCFracture_Publish);
		FPCGContext* Context = &InContext;
		for (const TUniquePtr<FSlot>& SlotPtr : InContext.Slots)
		{
			FSlot& Slot = *SlotPtr;
			if (Slot.bCancelled)
			{
				continue;
			}
			for (const int32 OperationIndex : Slot.StaleSelectionOperations)
			{
				PCGLog::LogWarningOnGraph(FText::Format(
					LOCTEXT("SelectionInvalidatedByFracture",
						"Fracture GC: the authored Selection no longer matches the collection after the "
						"previous operation, so operation {0} targets the whole collection instead."),
					FText::AsNumber(OperationIndex + 1)), Context);
			}

			if (Slot.NumApplied == 0)
			{
				PCGLog::LogErrorOnGraph(
					LOCTEXT("NoOperationSucceeded", "Fracture GC applied no fracture operations successfully."),
					Context);
				continue;
			}

			const int32 BonesAfter = Slot.Collection->NumElements(FGeometryCollection::TransformGroup);

			// A revision, not a new lineage: same CollectionId, Revision + 1, fresh StateId. Any bone selection
			// authored against the input is now correctly rejected by Select Bones From Points. The solve already
			// normalised (regenerated Level, assigned ids to the new bones and, unless the user asked to keep it,
			// discarded the hidden pre-fracture geometry the cutters leave behind).
			FPCGUtilsGeometryCollectionPublishOptions PublishOptions = MakePublishOptions(InContext);
			PublishOptions.AlreadyNormalizedGeometryRemoved = Slot.NumGeometryRemoved;

			UPCGGeometryCollectionData* OutputData = PCGUtilsGeometryCollectionRevisionPublisher::PublishRevision(
				Context, Slot.InputData, Slot.Collection.ToSharedRef(), Slot.Mutation, PublishOptions);
			if (!OutputData)
			{
				continue;
			}

			Slot.BoneRecorder.Write(*OutputData, Slot.DataIndex, Context);

			FPCGTaggedData& Output = Context->OutputData.TaggedData.Emplace_GetRef(Slot.Input);
			Output.Data = OutputData;
			Output.Pin = PCGFractureGeometryCollectionConstants::CollectionOutputPin;

			if (InContext.bOutputResultSelector)
			{
				UPCGUtilsFractureResultSelectionFactoryData* ResultSelector =
					FPCGContext::NewObject_AnyThread<UPCGUtilsFractureResultSelectionFactoryData>(Context);
				ResultSelector->CollectionId = OutputData->GetCollectionId();
				const FGeometryCollection& PublishedCollection = OutputData->GetCollection();
				for (int32 Bone = 0; Bone < OutputData->NumTransforms(); ++Bone)
				{
					const FGuid BoneId = PCGUtilsGeometryCollectionIdentity::GetBoneId(PublishedCollection, Bone);
					if (BoneId.IsValid() && !Slot.BonesBeforeIds.Contains(BoneId))
					{
						ResultSelector->BoneIds.Add(BoneId);
					}
				}

				FPCGTaggedData& ResultOutput = Context->OutputData.TaggedData.Emplace_GetRef(Slot.Input);
				ResultOutput.Data = ResultSelector;
				ResultOutput.Pin = PCGUtilsFractureProviderConstants::ResultOutputPin;
			}

			UE_LOG(LogPCGUtilsFracture, Log,
				TEXT("Fracture GC: %d operation(s), target bones: %d, bones %d -> %d%s. Result %s (revision %d)"),
				Slot.NumApplied,
				Slot.NumTargetBones,
				Slot.BonesBefore,
				BonesAfter,
				InContext.bOverrideInternalMaterial
					? *FString::Printf(TEXT(", internal faces retagged: %d"), Slot.NumRetaggedFaces) : TEXT(""),
				*PCGUtilsGeometryCollectionHelpers::DescribeCollection(*Slot.Collection),
				OutputData->GetRevision());
		}
	}
}

bool FPCGFractureGeometryCollectionElement::ExecuteInternal(FPCGContext* InContext) const
{
	using namespace PCGFractureGeometryCollectionPrivate;
	check(InContext);
	FContext* Context = static_cast<FContext*>(InContext);

	if (!Context->bPrepared)
	{
		Context->bPrepared = true;
		const UPCGFractureGeometryCollectionSettings* Settings = Context->GetInputSettings<UPCGFractureGeometryCollectionSettings>();
		check(Settings);
		if (!Prepare(*Context, *Settings))
		{
			return true;
		}

		// The executor hands a worker-safe node to the game thread whenever that thread is free, so declaring the node
		// worker-safe is not enough to keep the cutting off it. Instead the node pauses and the cutting runs on a task
		// launched for it; the game thread keeps ticking, and the node resumes next tick to publish.
		// Only the graph executor resumes a paused node and frees its context through FPCGContext::Release, which the
		// resume handle needs. A caller running the element by hand gets the solve on its own thread instead.
		const int32 Background = CVarBackground.GetValueOnAnyThread();
		if (IsInGameThread() && (Background >= 2 || (Background == 1 && Context->IsRunByGraphExecutor())))
		{
			Context->bBackground = true;
			Context->bIsPaused = true;
			Context->SolveTask = UE::Tasks::Launch(UE_SOURCE_LOCATION, [Context, Handle = Context->GetOrCreateHandle()]()
			{
				SolveAll(*Context);
				FPCGModule::GetPCGModuleChecked().ExecuteNextTick([Handle]()
				{
					FPCGContext::FSharedContext<FContext> Shared(Handle);
					if (FContext* Resumed = Shared.Get())
					{
						Resumed->bIsPaused = false;
					}
				});
			});
			return false;
		}
		SolveAll(*Context);
	}

	if (Context->SolveTask.IsValid() && !Context->SolveTask.IsCompleted())
	{
		// Resumed before the task finished: the executor never does this (the task unpauses the node when it is done),
		// but waiting here could make this thread take over a task that has not started and cut on the game thread.
		// Stay paused instead.
		Context->bIsPaused = true;
		return false;
	}
	Context->bIsPaused = false;
	Publish(*Context);
	return true;
}

#undef LOCTEXT_NAMESPACE
