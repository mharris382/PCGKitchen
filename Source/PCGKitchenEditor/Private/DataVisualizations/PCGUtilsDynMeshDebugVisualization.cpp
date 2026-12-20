// Copyright Max Harris

#include "DataVisualizations/PCGUtilsDynMeshDebugVisualization.h"

#include "AdvancedPreviewScene.h"
#include "Components/DynamicMeshComponent.h"
#include "Data/PCGDynamicMeshData.h"
#include "Editor.h"
#include "Elements/Output/PCGDynMeshComponentOutput.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"
#include "Helpers/PCGHelpers.h"
#include "Modules/ModuleManager.h"
#include "PCGComponent.h"
#include "PCGContext.h"
#include "PCGModule.h"
#include "Resources/PCGDynamicMeshManagedComponent.h"

namespace
{
	TAutoConsoleVariable<bool> CVarDebugDynMeshAtActorTransform(
		TEXT("pcgutils.DebugDynMeshAtActorTransform"),
		true,
		TEXT("true (default): debugging DynMesh data (D) draws it at the actor's location, rotation and scale, as DynMesh | Spawn ")
		TEXT("does. false: the engine's placement, which uses only the actor's location, as Spawn Dynamic Mesh does."),
		ECVF_Default);
}

void FPCGUtilsDynMeshDebugVisualization::ExecuteDebugDisplay(
	FPCGContext* Context, const UPCGSettingsInterface* SettingsInterface, const UPCGData* Data, AActor* TargetActor) const
{
	const UPCGDynamicMeshData* MeshData = Cast<UPCGDynamicMeshData>(Data);
	UPCGComponent* SourceComponent = Context ? Cast<UPCGComponent>(Context->ExecutionSource.Get()) : nullptr;
	if (!MeshData || !SourceComponent)
	{
		return;
	}

	if (!CVarDebugDynMeshAtActorTransform.GetValueOnGameThread() || !TargetActor || !TargetActor->GetRootComponent())
	{
		UPCGDynamicMeshManagedComponent* Managed = PCGDynamicMeshManagedComponent::GetOrCreateDynamicMeshManagedComponent(
			Context, SettingsInterface, MeshData, TargetActor, EPCGEditorDirtyMode::Preview);
		if (UDynamicMeshComponent* Component = Managed ? Managed->GetComponent() : nullptr)
		{
			SourceComponent->IgnoreChangeOriginDuringGenerationWithScope(Component,
				[MeshData, Component]() { MeshData->InitializeDynamicMeshComponentFromData(Component); });
		}
		return;
	}

	const uint64 Crc = MeshData->GetOrComputeCrc(/*bFullDataCrc=*/true).GetValue();
	UPCGDynMeshOutputManagedComponent* Resource = nullptr;
	SourceComponent->ForEachManagedResource([&Resource, Crc, TargetActor](UPCGManagedResource* Candidate)
	{
		UPCGDynMeshOutputManagedComponent* Preview = Cast<UPCGDynMeshOutputManagedComponent>(Candidate);
		if (!Resource && Preview && !Preview->OutputSettings && Preview->DebugDataCrc == Crc && Preview->CanBeUsed()
			&& Preview->GetComponent() && Preview->GetComponent()->GetOwner() == TargetActor)
		{
			Resource = Preview;
		}
	});
	if (!Resource)
	{
		Resource = NewObject<UPCGDynMeshOutputManagedComponent>(SourceComponent);
		Resource->DebugDataCrc = Crc;
		SourceComponent->AddToManagedResources(Resource);

		UDynamicMeshComponent* NewComponent = NewObject<UDynamicMeshComponent>(TargetActor, NAME_None, RF_Transient);
		NewComponent->ComponentTags.AddUnique(SourceComponent->GetFName());
		NewComponent->ComponentTags.AddUnique(PCGHelpers::DefaultPCGTag);
		TargetActor->AddInstanceComponent(NewComponent);
		NewComponent->AttachToComponent(TargetActor->GetRootComponent(), FAttachmentTransformRules::KeepWorldTransform);
		Resource->SetComponent(NewComponent);
	}
	Resource->MarkAsUsed();
	// Previews are never saved.
	Resource->ChangeTransientState(EPCGEditorDirtyMode::Preview);

	AActor* FrameActor = Context->GetTargetActor(MeshData);
	if (!FrameActor)
	{
		FrameActor = TargetActor;
	}
	Resource->FrameActor = FrameActor;
	Resource->MeshToWorld = FrameActor->GetActorTransform();

	UDynamicMeshComponent* Component = Resource->GetComponent();
	SourceComponent->IgnoreChangeOriginDuringGenerationWithScope(Component, [&]()
	{
		Component->UnregisterComponent();
		const bool bIndependentFrame = FrameActor != TargetActor;
		Component->SetAbsolute(bIndependentFrame, bIndependentFrame, bIndependentFrame);
		Component->SetWorldTransform(Resource->MeshToWorld);
		MeshData->InitializeDynamicMeshComponentFromData(Component);
		Component->RegisterComponent();
	});
}

FPCGSetupSceneFunc FPCGUtilsDynMeshDebugVisualization::GetViewportSetupFunc(const UPCGSettingsInterface*, const UPCGData* Data) const
{
	return [WeakData = TWeakObjectPtr<const UPCGDynamicMeshData>(Cast<UPCGDynamicMeshData>(Data))](FPCGSceneSetupParams& InOutParams)
	{
		if (!InOutParams.Scene || !WeakData.IsValid())
		{
			return;
		}
		UDynamicMeshComponent* Component = NewObject<UDynamicMeshComponent>(GetTransientPackage(), NAME_None, RF_Transient);
		WeakData->InitializeDynamicMeshComponentFromData(Component);
		InOutParams.ManagedResources.Add(Component);
		if (GEditor && GEditor->PreviewPlatform.GetEffectivePreviewFeatureLevel() <= ERHIFeatureLevel::ES3_1)
		{
			Component->SetMobility(EComponentMobility::Static);
		}
		InOutParams.Scene->AddComponent(Component, FTransform::Identity);
		InOutParams.FocusBounds = Component->CalcLocalBounds();
	};
}

void FPCGUtilsDynMeshDebugVisualization::Register()
{
	// The engine registers its own display when this module starts; it has to be there first to be replaced.
	FModuleManager::Get().LoadModule(TEXT("PCGGeometryScriptInterop"));
	FPCGDataVisualizationRegistry& Registry = FPCGModule::GetMutablePCGDataVisualizationRegistry();
	Registry.UnregisterPCGDataVisualization(UPCGDynamicMeshData::StaticClass());
	Registry.RegisterPCGDataVisualization(UPCGDynamicMeshData::StaticClass(), MakeUnique<FPCGUtilsDynMeshDebugVisualization>());
}

void FPCGUtilsDynMeshDebugVisualization::Unregister()
{
	if (!FModuleManager::Get().IsModuleLoaded(TEXT("PCG"))) { return; }
	FPCGModule::GetMutablePCGDataVisualizationRegistry().UnregisterPCGDataVisualization(UPCGDynamicMeshData::StaticClass());
}
