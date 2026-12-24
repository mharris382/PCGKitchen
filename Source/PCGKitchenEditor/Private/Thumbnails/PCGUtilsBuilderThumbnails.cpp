// Copyright Max Harris

#include "Thumbnails/PCGUtilsBuilderThumbnails.h"

#include "Thumbnails/PCGUtilsThumbnailCaptureNode.h"
#include "Components/BoxComponent.h"
#include "Containers/Ticker.h"
#include "ContentBrowserMenuContexts.h"
#include "Data/PCGDynamicMeshData.h"
#include "DataVisualizations/PCGUtilsDynMeshDisplay.h"
#include "Editor.h"
#include "Elements/PCGCreatePoints.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Factories/PCGUtilsDynMeshBuilderFactory.h"
#include "Framework/Notifications/NotificationManager.h"
#include "GameFramework/Actor.h"
#include "GeometryScript/MeshAssetFunctions.h"
#include "Materials/Material.h"
#include "Misc/ObjectThumbnail.h"
#include "ObjectTools.h"
#include "PCGComponent.h"
#include "PCGGraph.h"
#include "PCGNode.h"
#include "PCGPin.h"
#include "PCGSubgraph.h"
#include "Settings/PCGUtilsSettings.h"
#include "StaticMeshCompiler.h"
#include "ToolMenus.h"
#include "UDynamicMesh.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Notifications/SNotificationList.h"

#define LOCTEXT_NAMESPACE "PCGUtilsBuilderThumbnails"

DEFINE_LOG_CATEGORY_STATIC(LogPCGKitchenThumbnails, Log, All);

namespace PCGUtilsBuilderThumbnails
{
	namespace Private
	{
		const FName MenuOwner = TEXT("PCGUtilsBuilderThumbnails");
		constexpr double RunTimeoutSeconds = 60.0;

		FText GraphName(const UPCGGraphInterface* Graph)
		{
			return Graph ? FText::FromString(Graph->GetName()) : LOCTEXT("NoGraph", "(no graph)");
		}

		/** Runs the graphs of one Update call in order, one at a time. Keeps itself alive through its ticker. */
		class FThumbnailRun : public TSharedFromThis<FThumbnailRun>
		{
		public:
			FThumbnailRun(const TArray<UPCGGraphInterface*>& InGraphs, FOnFinished InOnFinished)
				: OnFinished(MoveTemp(InOnFinished))
			{
				for (UPCGGraphInterface* Graph : InGraphs)
				{
					Graphs.Emplace(Graph);
					Outcomes.Emplace_GetRef().Graph = FSoftObjectPath(Graph);
				}
			}

			void Start()
			{
				TSharedRef<FThumbnailRun> Self = AsShared();
				FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Self](float) { return Self->Tick(); }), 0.05f);
			}

		private:
			bool Tick()
			{
				if (Component.IsValid())
				{
					const double Elapsed = FPlatformTime::Seconds() - Started;
					if (Component->IsGenerating())
					{
						bSawGenerating = true;
						if (Elapsed < RunTimeoutSeconds)
						{
							return true;
						}
						Fail(FText::Format(LOCTEXT("TimedOut", "the graph was still running after {0} seconds"), FText::AsNumber(RunTimeoutSeconds)));
					}
					else if (!bSawGenerating && Elapsed < 1.0)
					{
						// Generation is scheduled a frame or two after it is asked for.
						return true;
					}
					else
					{
						Finish();
					}
					CleanUp();
					++Index;
					return true;
				}

				if (!Graphs.IsValidIndex(Index))
				{
					Report();
					return false;
				}
				Begin();
				return true;
			}

			void Fail(const FText& Reason)
			{
				Outcomes[Index].Message = Reason;
				UE_LOG(LogPCGKitchenThumbnails, Warning, TEXT("Builder thumbnail for %s was not updated: %s"),
					*Outcomes[Index].Graph.ToString(), *Reason.ToString());
			}

			/** Starts graph Index, or records why it cannot run and moves on. */
			void Begin()
			{
				UPCGGraphInterface* Graph = Graphs[Index].Get();
				FText Error;
				Capture = FPCGUtilsThumbnailCapture::Open(CaptureId);
				UPCGGraph* RunGraph = Graph ? MakeRunGraph(Graph, CaptureId, Error) : nullptr;
				UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
				if (!Graph)
				{
					Error = LOCTEXT("GraphGone", "the graph is no longer loaded");
				}
				else if (RunGraph && !World)
				{
					Error = LOCTEXT("NoWorld", "there is no editor world to run the graph in");
				}
				if (!RunGraph || !World)
				{
					Fail(Error);
					CleanUp();
					++Index;
					return;
				}

				// A throwaway actor: never saved, not in the outliner, gone as soon as the graph has run.
				FActorSpawnParameters Spawn;
				Spawn.ObjectFlags = RF_Transient;
				Spawn.bTemporaryEditorActor = true;
				Spawn.bHideFromSceneOutliner = true;
				Spawn.bNoFail = true;
				AActor* NewActor = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Spawn);
				if (!NewActor)
				{
					Fail(LOCTEXT("NoActor", "the actor the graph runs on could not be spawned"));
					CleanUp();
					++Index;
					return;
				}
				// A PCG component needs bounds to generate in.
				UBoxComponent* Bounds = NewObject<UBoxComponent>(NewActor, NAME_None, RF_Transient);
				Bounds->SetBoxExtent(FVector(1000.0));
				Bounds->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				NewActor->SetRootComponent(Bounds);
				Bounds->RegisterComponent();

				UPCGComponent* NewComponent = NewObject<UPCGComponent>(NewActor, NAME_None, RF_Transient);
				NewActor->AddInstanceComponent(NewComponent);
				NewComponent->RegisterComponent();
				NewComponent->GenerationTrigger = EPCGComponentGenerationTrigger::GenerateOnDemand;
				NewComponent->SetGraphLocal(RunGraph);

				Actor = NewActor;
				Component = NewComponent;
				KeepRunGraph.Reset(RunGraph);
				Started = FPlatformTime::Seconds();
				bSawGenerating = false;
				NewComponent->GenerateLocal(/*bForce=*/true);
			}

			/** The graph has run: draw what it gave and store the picture. */
			void Finish()
			{
				UPCGGraphInterface* Graph = Graphs[Index].Get();
				if (!Graph)
				{
					Fail(LOCTEXT("GraphGoneAfter", "the graph was unloaded while it ran"));
					return;
				}
				FText Error;
				const UPCGDynamicMeshData* Mesh = MakePreviewMesh(Capture.IsValid() ? Capture->Data : FPCGDataCollection(), Error);
				TStrongObjectPtr<const UPCGDynamicMeshData> KeepMesh(Mesh);
				UStaticMesh* StaticMesh = Mesh ? MakeStaticMesh(Mesh, Error) : nullptr;
				if (!StaticMesh)
				{
					Fail(Error);
					return;
				}
				TStrongObjectPtr<UStaticMesh> KeepStaticMesh(StaticMesh);
				FObjectThumbnail Thumbnail;
				ThumbnailTools::RenderThumbnail(StaticMesh, ThumbnailTools::DefaultThumbnailSize, ThumbnailTools::DefaultThumbnailSize,
					ThumbnailTools::EThumbnailTextureFlushMode::NeverFlush, nullptr, &Thumbnail);
				if (!StoreThumbnail(Graph, Thumbnail, Error))
				{
					Fail(Error);
					return;
				}
				Outcomes[Index].bUpdated = true;
			}

			void CleanUp()
			{
				if (UPCGComponent* Done = Component.Get())
				{
					Done->CleanupLocalImmediate(/*bRemoveComponents=*/true);
				}
				if (AActor* Done = Actor.Get())
				{
					Done->Destroy();
				}
				Component.Reset();
				Actor.Reset();
				KeepRunGraph.Reset();
				FPCGUtilsThumbnailCapture::Close(CaptureId);
				Capture.Reset();
				CaptureId = 0;
			}

			void Report()
			{
				int32 Updated = 0;
				const FOutcome* FirstFailure = nullptr;
				for (const FOutcome& Outcome : Outcomes)
				{
					if (Outcome.bUpdated) { ++Updated; }
					else if (!FirstFailure) { FirstFailure = &Outcome; }
				}
				const int32 Failed = Outcomes.Num() - Updated;
				FText Text;
				if (Failed == 0)
				{
					Text = FText::Format(LOCTEXT("AllUpdated", "Updated {0} Builder {0}|plural(one=thumbnail,other=thumbnails). Save the {0}|plural(one=graph,other=graphs) to keep {0}|plural(one=it,other=them)."),
						FText::AsNumber(Updated));
				}
				else if (Outcomes.Num() == 1)
				{
					Text = FText::Format(LOCTEXT("OneFailed", "{0}: thumbnail not updated. {1}"),
						FText::FromString(FirstFailure->Graph.GetAssetName()), FirstFailure->Message);
				}
				else
				{
					Text = FText::Format(LOCTEXT("SomeFailed", "Updated {0} of {1} Builder thumbnails. {2} not updated; first: {3}: {4} (all reasons are in the Output Log)"),
						FText::AsNumber(Updated), FText::AsNumber(Outcomes.Num()), FText::AsNumber(Failed),
						FText::FromString(FirstFailure->Graph.GetAssetName()), FirstFailure->Message);
				}
				if (FSlateApplication::IsInitialized())
				{
					FNotificationInfo Info(Text);
					Info.ExpireDuration = Failed == 0 ? 4.0f : 10.0f;
					Info.bUseSuccessFailIcons = true;
					if (TSharedPtr<SNotificationItem> Item = FSlateNotificationManager::Get().AddNotification(Info))
					{
						Item->SetCompletionState(Failed == 0 ? SNotificationItem::CS_Success : SNotificationItem::CS_Fail);
					}
				}
				OnFinished.ExecuteIfBound(Outcomes);
			}

			TArray<TWeakObjectPtr<UPCGGraphInterface>> Graphs;
			TArray<FOutcome> Outcomes;
			FOnFinished OnFinished;
			int32 Index = 0;
			TWeakObjectPtr<AActor> Actor;
			TWeakObjectPtr<UPCGComponent> Component;
			TStrongObjectPtr<UPCGGraph> KeepRunGraph;
			TSharedPtr<FPCGUtilsThumbnailCapture> Capture;
			int32 CaptureId = 0;
			double Started = 0.0;
			bool bSawGenerating = false;
		};
	}

	void UpdateThumbnails(const TArray<UPCGGraphInterface*>& Graphs, FOnFinished OnFinished)
	{
		TArray<UPCGGraphInterface*> Unique;
		for (UPCGGraphInterface* Graph : Graphs)
		{
			if (Graph) { Unique.AddUnique(Graph); }
		}
		if (Unique.IsEmpty())
		{
			OnFinished.ExecuteIfBound({});
			return;
		}
		MakeShared<Private::FThumbnailRun>(Unique, MoveTemp(OnFinished))->Start();
	}

	bool HasStoredThumbnail(const UPCGGraphInterface* Graph)
	{
		return Graph && ThumbnailTools::AssetHasCustomThumbnail(Graph->GetFullName());
	}

	bool GraphHasPin(const UPCGGraphInterface* Graph, FName Label, bool bInput)
	{
		// Only the pin list is read here; what runs is the interface itself.
		const UPCGGraph* Template = Graph ? Graph->GetGraph() : nullptr;
		if (!Template || Label.IsNone())
		{
			return false;
		}
		// A graph's inputs are the outputs of its input node, and its outputs the inputs of its output node.
		const UPCGNode* Node = bInput ? Template->GetInputNode() : Template->GetOutputNode();
		return Node && (bInput ? Node->GetOutputPin(Label) : Node->GetInputPin(Label)) != nullptr;
	}

	UPCGGraph* MakeRunGraph(UPCGGraphInterface* Graph, int32 CaptureId, FText& OutError)
	{
		const UPCGUtilsSettings* Settings = GetDefault<UPCGUtilsSettings>();
		const FName OutputPin = Settings->BuilderThumbnailOutputPin;
		const FName InputPin = Settings->BuilderThumbnailInputPin;
		if (!Graph || !Graph->GetGraph())
		{
			OutError = LOCTEXT("NoGraphToRun", "there is no graph to run (a graph instance needs its graph set)");
			return nullptr;
		}
		if (OutputPin.IsNone())
		{
			OutError = LOCTEXT("OutputPinNone", "the project setting Builder Thumbnail Output Pin is None; expected the name of the output pin that gives the Builder");
			return nullptr;
		}
		if (!GraphHasPin(Graph, OutputPin, /*bInput=*/false))
		{
			OutError = FText::Format(LOCTEXT("NoOutputPin",
				"the graph has no output pin named '{0}' (project setting Builder Thumbnail Output Pin); expected that pin to give one Builder"),
				FText::FromName(OutputPin));
			return nullptr;
		}

		UPCGGraph* RunGraph = NewObject<UPCGGraph>(GetTransientPackage(), NAME_None, RF_Transient);
		UPCGSettings* NodeSettings = nullptr;
		UPCGNode* Run = RunGraph->AddNodeOfType(UPCGSubgraphSettings::StaticClass(), NodeSettings);
		UPCGSubgraphSettings* Subgraph = Cast<UPCGSubgraphSettings>(NodeSettings);
		if (!Run || !Subgraph)
		{
			OutError = LOCTEXT("NoSubgraphNode", "a Subgraph node could not be made to run the graph");
			return nullptr;
		}
		Subgraph->SetSubgraph(Graph);
		Run->UpdateAfterSettingsChangeDuringCreation();

		if (!InputPin.IsNone() && GraphHasPin(Graph, InputPin, /*bInput=*/true))
		{
			// What a Builder Assembly gives an entry graph: the point the Builder will be fitted to.
			UPCGNode* Seed = RunGraph->AddNodeOfType(UPCGCreatePointsSettings::StaticClass(), NodeSettings);
			if (UPCGCreatePointsSettings* Points = Cast<UPCGCreatePointsSettings>(NodeSettings))
			{
				const FVector HalfSize = Settings->BuilderPreviewSeedSize.ComponentMax(FVector(0.01)) * 0.5;
				FPCGPoint Point;
				Point.Transform = FTransform::Identity;
				Point.BoundsMin = -HalfSize;
				Point.BoundsMax = HalfSize;
				Point.Density = 1.0f;
				Points->PointsToCreate = { Point };
				Points->CoordinateSpace = EPCGCoordinateSpace::World;
				Seed->UpdateAfterSettingsChangeDuringCreation();
				RunGraph->AddEdge(Seed, PCGPinConstants::DefaultOutputLabel, Run, InputPin);
			}
		}
		UPCGNode* Capture = RunGraph->AddNodeOfType(UPCGUtilsThumbnailCaptureSettings::StaticClass(), NodeSettings);
		if (UPCGUtilsThumbnailCaptureSettings* CaptureSettings = Cast<UPCGUtilsThumbnailCaptureSettings>(NodeSettings))
		{
			CaptureSettings->CaptureId = CaptureId;
		}
		if (!Capture || !RunGraph->AddEdge(Run, OutputPin, Capture, PCGPinConstants::DefaultInputLabel))
		{
			OutError = FText::Format(LOCTEXT("NoEdge", "the graph's output pin '{0}' could not be connected"), FText::FromName(OutputPin));
			return nullptr;
		}
		return RunGraph;
	}

	const UPCGDynamicMeshData* MakePreviewMesh(const FPCGDataCollection& Output, FText& OutError)
	{
		const FName OutputPin = GetDefault<UPCGUtilsSettings>()->BuilderThumbnailOutputPin;
		const UPCGUtilsDynMeshBuilderFactoryData* Builder = nullptr;
		const UPCGDynamicMeshData* Mesh = nullptr;
		const UPCGData* First = nullptr;
		int32 Count = 0;
		for (const FPCGTaggedData& Tagged : Output.TaggedData)
		{
			if (!Tagged.Data)
			{
				continue;
			}
			++Count;
			if (!First) { First = Tagged.Data; }
			if (!Builder) { Builder = Cast<UPCGUtilsDynMeshBuilderFactoryData>(Tagged.Data); }
			if (!Mesh) { Mesh = Cast<UPCGDynamicMeshData>(Tagged.Data); }
		}
		if (Count == 0)
		{
			OutError = FText::Format(LOCTEXT("NoData",
				"the graph gave nothing on its output pin '{0}'; expected one Builder. A graph that reads its actor or its level has nothing to read here"),
				FText::FromName(OutputPin));
			return nullptr;
		}
		if (Builder)
		{
			const PCGUtilsDynMeshDisplay::FBuilderPreview Preview = PCGUtilsDynMeshDisplay::BuildBuilderPreview(Builder);
			if (!Preview.bBuilt || !Preview.MeshData.IsValid())
			{
				OutError = FText::Format(LOCTEXT("BuilderFailed", "the Builder on pin '{0}' could not be built: {1}"), FText::FromName(OutputPin),
					FText::FromString(Preview.Messages.IsEmpty() ? FString(TEXT("no reason was given")) : FString::Join(Preview.Messages, TEXT(" | "))));
				return nullptr;
			}
			Mesh = Preview.MeshData.Get();
		}
		if (!Mesh)
		{
			OutError = FText::Format(LOCTEXT("WrongData",
				"output pin '{0}' gave {1} data, none of them a Builder or a DynMesh (the first is {2})"),
				FText::FromName(OutputPin), FText::AsNumber(Count), FText::FromString(First->GetClass()->GetName()));
			return nullptr;
		}
		const UDynamicMesh* Object = Mesh->GetDynamicMesh();
		if (!Object || Object->GetTriangleCount() == 0)
		{
			OutError = FText::Format(LOCTEXT("EmptyMesh", "the mesh built from output pin '{0}' has no triangles"), FText::FromName(OutputPin));
			return nullptr;
		}
		return Mesh;
	}

	UStaticMesh* MakeStaticMesh(const UPCGDynamicMeshData* Mesh, FText& OutError)
	{
		UDynamicMesh* Source = Mesh ? const_cast<UDynamicMesh*>(Mesh->GetDynamicMesh()) : nullptr;
		if (!Source || Source->GetTriangleCount() == 0)
		{
			OutError = LOCTEXT("NoMeshToDraw", "there is no mesh to draw");
			return nullptr;
		}
		UStaticMesh* StaticMesh = NewObject<UStaticMesh>(GetTransientPackage(), NAME_None, RF_Transient);
		FGeometryScriptCopyMeshToAssetOptions Options;
		Options.bEnableRecomputeNormals = false;
		Options.bEnableRecomputeTangents = false;
		Options.bEmitTransaction = false;
		Options.bDeferMeshPostEditChange = false;
		Options.bReplaceMaterials = true;
		UMaterialInterface* Default = UMaterial::GetDefaultMaterial(MD_Surface);
		for (UMaterialInterface* Material : Mesh->GetMaterials())
		{
			Options.NewMaterials.Add(Material ? Material : Default);
		}
		if (Options.NewMaterials.IsEmpty())
		{
			Options.NewMaterials.Add(Default);
		}
		EGeometryScriptOutcomePins Outcome = EGeometryScriptOutcomePins::Failure;
		UGeometryScriptLibrary_StaticMeshFunctions::CopyMeshToStaticMesh(Source, StaticMesh, Options, FGeometryScriptMeshWriteLOD(), Outcome,
			/*bUseSectionMaterials=*/true, nullptr);
		if (Outcome != EGeometryScriptOutcomePins::Success)
		{
			OutError = LOCTEXT("StaticMeshFailed", "the mesh could not be turned into a Static Mesh to draw");
			return nullptr;
		}
		FStaticMeshCompilingManager::Get().FinishCompilation({ StaticMesh });
		return StaticMesh;
	}

	bool StoreThumbnail(UPCGGraphInterface* Graph, const FObjectThumbnail& Thumbnail, FText& OutError)
	{
		if (!Graph || !Graph->IsAsset())
		{
			OutError = LOCTEXT("NotAnAsset", "the graph is not an asset, so it has no thumbnail to store");
			return false;
		}
		if (Thumbnail.IsEmpty() || Thumbnail.GetImageWidth() <= 0 || Thumbnail.GetImageHeight() <= 0)
		{
			OutError = LOCTEXT("NothingDrawn", "the mesh could not be drawn (no image was produced; the editor may be running without a renderer)");
			return false;
		}
		UPackage* Package = Graph->GetPackage();
		FObjectThumbnail* Stored = ThumbnailTools::CacheThumbnail(Graph->GetFullName(), const_cast<FObjectThumbnail*>(&Thumbnail), Package);
		if (!Stored)
		{
			OutError = LOCTEXT("NotCached", "the picture could not be stored in the graph's package");
			return false;
		}
		// As the Content Browser's own Capture Thumbnail does it: a custom thumbnail is only saved, and kept through
		// later saves, on a class with no thumbnail renderer when it carries this flag.
		Stored->SetCreatedAfterCustomThumbsEnabled();
		Stored->MarkAsDirty();
		Package->MarkPackageDirty();
		// Thumbnail views refresh on this. The graph's own PostEditChange is not called: it would regenerate every
		// component that uses the graph, and nothing in the graph changed.
		FPropertyChangedEvent NoProperty(nullptr);
		FCoreUObjectDelegates::OnObjectPropertyChanged.Broadcast(Graph, NoProperty);
		return true;
	}

	void RegisterMenus()
	{
		UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateLambda([]()
		{
			FToolMenuOwnerScoped OwnerScoped(Private::MenuOwner);
			for (const TCHAR* MenuName : { TEXT("ContentBrowser.AssetContextMenu.PCGGraph"), TEXT("ContentBrowser.AssetContextMenu.PCGGraphInstance") })
			{
				UToolMenu* Menu = UToolMenus::Get()->ExtendMenu(MenuName);
				FToolMenuSection& Section = Menu->FindOrAddSection(TEXT("GetAssetActions"));
				Section.AddDynamicEntry(TEXT("PCGUtilsUpdateBuilderThumbnail"), FNewToolMenuSectionDelegate::CreateLambda([](FToolMenuSection& InSection)
				{
					const UContentBrowserAssetContextMenuContext* Context = InSection.FindContext<UContentBrowserAssetContextMenuContext>();
					if (!Context)
					{
						return;
					}
					const TArray<FAssetData> Selected = Context->SelectedAssets;
					InSection.AddMenuEntry(
						TEXT("PCGUtilsUpdateBuilderThumbnail"),
						LOCTEXT("UpdateThumbnail", "Update Builder Thumbnail"),
						LOCTEXT("UpdateThumbnailTooltip",
							"Runs the graph once and stores a picture of the Builder it gives as the asset's thumbnail.\n\n"
							"The Builder is read from the output pin named in Project Settings > PCG Kitchen > Builder Thumbnail Output Pin (Out by default).\n"
							"The picture is a snapshot: update it again after changing the graph. The asset is marked dirty; save it to keep the picture.\n"
							"A graph that fails keeps the thumbnail it had, and the reason is shown."),
						FSlateIcon(),
						FUIAction(FExecuteAction::CreateLambda([Selected]()
						{
							TArray<UPCGGraphInterface*> Graphs;
							for (const FAssetData& Asset : Selected)
							{
								if (UPCGGraphInterface* Graph = Cast<UPCGGraphInterface>(Asset.GetAsset()))
								{
									Graphs.Add(Graph);
								}
							}
							UpdateThumbnails(Graphs);
						})));
				}));
			}
		}));
	}

	void UnregisterMenus()
	{
		if (UObjectInitialized() && UToolMenus::TryGet())
		{
			UToolMenus::UnregisterOwner(Private::MenuOwner);
		}
	}
}

#undef LOCTEXT_NAMESPACE
