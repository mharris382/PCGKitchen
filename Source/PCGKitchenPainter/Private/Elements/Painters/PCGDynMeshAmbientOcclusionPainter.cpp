// Copyright Max Harris

#include "Elements/Painters/PCGDynMeshAmbientOcclusionPainter.h"
#include "Helpers/PCGUtilsParallelInputs.h"

#include "Async/ParallelFor.h"
#include "Data/PCGDynamicMeshData.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "Elements/Painters/PCGUtilsPainterRayCasting.h"
#include "Elements/Painters/PCGUtilsPainterShorthandHelpers.h"
#include "Elements/Painters/PCGUtilsPainterVertexValues.h"
#include "Elements/PCGUtilsDynMeshSpaceHelpers.h"
#include "Geometry/PCGUtilsDynMeshOcclusion.h"
#include "PCGContext.h"
#include "PCGPin.h"
#include "Sampling/SphericalFibonacci.h"
#include "Serialization/ArchiveCrc32.h"
#include "UDynamicMesh.h"
#include "Utils/PCGLogErrors.h"

#define LOCTEXT_NAMESPACE "PCGDynMeshAmbientOcclusionPainter"

namespace PCGUtilsPainterAmbientOcclusion
{
	using namespace UE::Geometry;

	class FAmbientOcclusionPainterOperation final : public FPCGUtilsPainterVertexValuesOperation
	{
	public:
		explicit FAmbientOcclusionPainterOperation(const UPCGDynMeshAmbientOcclusionPainterFactoryData* InFactory)
			: Factory(InFactory)
		{
		}

		/** Everything happens here, not in Initialize: Paint Static Mesh Vertex Colors initializes against an empty probe first. */
		virtual bool Prepare(const FPCGUtilsDynMeshPainterEvaluationContext& InPainterContext) override
		{
			const FDynamicMesh3& Mesh = *InPainterContext.Mesh;
			double MaxDistance = 0.0;
			if (!ReadLength(Factory->MaxDistance, LOCTEXT("MaxDistanceLabel", "Painter | Ambient Occlusion: Max Distance"), true, InPainterContext, MaxDistance))
			{
				return false;
			}
			const TArray<int32> VertexIDs = InitializeValues(Mesh, Factory->bInvert ? 0.0f : 1.0f);
			if (VertexIDs.IsEmpty())
			{
				return true;
			}

			PCGUtilsDynMeshOcclusion::FOccluderSet Occluders;
			for (int32 Index = 0; Index < Factory->OccluderMeshes.Num(); ++Index)
			{
				const UPCGDynamicMeshData* OccluderData = Factory->OccluderMeshes[Index];
				const FDynamicMesh3* OccluderMesh = OccluderData && OccluderData->GetDynamicMesh()
					? OccluderData->GetDynamicMesh()->GetMeshPtr() : nullptr;
				const FTransform OccluderToWorld = OccluderData && Factory->bOccludersAreActorLocal
					? PCGUtilsDynMeshSpaceHelpers::ResolveMeshActorTransform(Context, OccluderData, true) : FTransform::Identity;
				if (!OccluderMesh || Occluders.Add(*OccluderMesh, OccluderToWorld) == INDEX_NONE)
				{
					PCGLog::LogWarningOnGraph(FText::Format(LOCTEXT("EmptyOccluder",
						"Painter | Ambient Occlusion: Occluders input {0} has no triangles and blocks nothing; it is ignored."),
						FText::AsNumber(Index)), Context);
				}
			}
			if (Factory->bIncludeSelf)
			{
				Occluders.Add(Mesh, InPainterContext.LocalToWorld);
			}
			if (Occluders.IsEmpty())
			{
				PCGLog::LogErrorOnGraph(Factory->bIncludeSelf
					? LOCTEXT("NothingToHitSelf", "Painter | Ambient Occlusion has nothing to trace against: the target has no triangles and the Occluders pin has no mesh with triangles.")
					: LOCTEXT("NothingToHit", "Painter | Ambient Occlusion has nothing to trace against: Include Self is off and the Occluders pin has no mesh with triangles."), Context);
				return false;
			}

			// Cosine weighted, as light falls on a surface, so the average is a plain count.
			const THemisphericalFibonacci<double> Pattern(Factory->RayCount, THemisphericalFibonacci<double>::EDistribution::Cosine);
			TArray<FVector3d> Rays;
			for (int32 Index = 0; Index < Pattern.Num(); ++Index)
			{
				Rays.Add(Pattern[Index]);
			}

			const TArray<FVector3d> Normals = PCGUtilsPainterRayCasting::VertexNormals(Mesh);
			const FTransform& LocalToWorld = InPainterContext.LocalToWorld;
			ParallelFor(VertexIDs.Num(), [&](int32 Index)
			{
				const int32 VertexID = VertexIDs[Index];
				const FVector3d Local = Mesh.GetVertex(VertexID);
				const FVector3d Normal = PCGUtilsDynMeshOcclusion::TransformNormal(LocalToWorld, Normals[VertexID]);
				const FVector3d Origin = FVector3d(LocalToWorld.TransformPosition(FVector(Local))) + Normal * Factory->Bias;
				const PCGUtilsPainterRayCasting::FPatternFrame Frame(Normal, Factory->Seed, Local);
				int32 Blocked = 0;
				for (const FVector3d& Ray : Rays)
				{
					// The triangles around the vertex are not skipped: in a crevice they are what blocks the ray.
					Blocked += Occluders.IsOccluded(Origin, Frame.Direction(Ray), MaxDistance) ? 1 : 0;
				}
				const float Occlusion = static_cast<float>(Blocked) / Rays.Num();
				Values[VertexID] = Factory->bInvert ? Occlusion : 1.0f - Occlusion;
			});
			return true;
		}

	private:
		TObjectPtr<const UPCGDynMeshAmbientOcclusionPainterFactoryData> Factory;
	};
}

TSharedPtr<FPCGUtilsDynMeshPainterOperation> UPCGDynMeshAmbientOcclusionPainterFactoryData::CreateOperationInternal() const
{
	return MakeShared<PCGUtilsPainterAmbientOcclusion::FAmbientOcclusionPainterOperation>(this);
}

void UPCGDynMeshAmbientOcclusionPainterFactoryData::AddToCrc(FArchiveCrc32& Ar, bool bFullDataCrc) const
{
	Super::AddToCrc(Ar, bFullDataCrc);
	if (!bFullDataCrc)
	{
		return;
	}
	int32 Rays = RayCount, SeedValue = Seed;
	double BiasValue = Bias;
	bool bSelf = bIncludeSelf, bInverted = bInvert, bLocal = bOccludersAreActorLocal;
	Ar << Rays << SeedValue << BiasValue << bSelf << bInverted << bLocal;
	PCGUtilsPainterShorthands::AddToCrc(Ar, MaxDistance, MaxDistance.Constant);
	int32 Count = OccluderMeshes.Num();
	Ar << Count;
	for (const UPCGDynamicMeshData* Occluder : OccluderMeshes)
	{
		uint32 OccluderCrc = Occluder ? Occluder->GetOrComputeCrc(bFullDataCrc).GetValue() : 0;
		Ar << OccluderCrc;
	}
}

#if WITH_EDITOR
FText UPCGDynMeshAmbientOcclusionPainterProviderSettings::GetDefaultNodeTitle() const
{
	return LOCTEXT("Title", "Painter | Ambient Occlusion");
}

FText UPCGDynMeshAmbientOcclusionPainterProviderSettings::GetNodeTooltipText() const
{
	return LOCTEXT("Tooltip",
		"Paints each vertex by how open its surroundings are: 1 where nothing is within Max Distance, towards 0 in crevices "
		"and under cover. The mesh shades itself, and meshes on the Occluders pin shade it too. Invert gives a dirt mask.");
}

FString UPCGDynMeshAmbientOcclusionPainterProviderSettings::GetAdditionalTitleInformation() const
{
	return FString::Printf(TEXT("%d rays, %s"), RayCount,
		MaxDistance.IsAttribute() ? *MaxDistance.Attribute.ToString() : *FString::SanitizeFloat(MaxDistance.Constant, 0));
}
#endif

FName UPCGDynMeshAmbientOcclusionPainterProviderSettings::GetMainOutputPin() const
{
	return PCGUtilsDynMeshPainterConstants::OutputPin;
}

const FPCGDataTypeBaseId& UPCGDynMeshAmbientOcclusionPainterProviderSettings::GetFactoryTypeId() const
{
	return FPCGUtilsDynMeshPainterFactoryDataTypeInfo::AsId();
}

TArray<FPCGPinProperties> UPCGDynMeshAmbientOcclusionPainterProviderSettings::InputPinProperties() const
{
	TArray<FPCGPinProperties> Pins;
	FPCGPinProperties& Pin = Pins.Emplace_GetRef(PCGUtilsPainterAmbientOcclusionConstants::OccludersPin, EPCGDataType::DynamicMesh, true, true);
#if WITH_EDITOR
	Pin.Tooltip = LOCTEXT("OccludersTip", "Optional. More DynMeshes that block rays, such as the floor the mesh stands on. Several act together.");
#endif
	return Pins;
}

UPCGUtilsDynMeshFactoryData* UPCGDynMeshAmbientOcclusionPainterProviderSettings::CreateFactory(
	FPCGContext* InContext, UPCGUtilsDynMeshFactoryData* InFactory) const
{
	if (RayCount < 1)
	{
		PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("BadRayCount",
			"Painter | Ambient Occlusion: Ray Count is {0}; it must be 1 or more."), FText::AsNumber(RayCount)), InContext);
		return nullptr;
	}
	if (!FMath::IsFinite(Bias))
	{
		PCGLog::LogErrorOnGraph(LOCTEXT("NonFiniteBias", "Painter | Ambient Occlusion: Bias is not a finite number."), InContext);
		return nullptr;
	}
	if (Bias < 0.0)
	{
		PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("NegativeBias",
			"Painter | Ambient Occlusion: Bias is {0}; it must be 0 or more."), FText::AsNumber(Bias)), InContext);
		return nullptr;
	}

	UPCGDynMeshAmbientOcclusionPainterFactoryData* Factory = InFactory
		? Cast<UPCGDynMeshAmbientOcclusionPainterFactoryData>(InFactory)
		: PCGUtilsAsyncObjects::NewObject<UPCGDynMeshAmbientOcclusionPainterFactoryData>(InContext);
	if (!Factory)
	{
		return nullptr;
	}
	Factory->Priority = Priority;
	Factory->RayCount = RayCount;
	Factory->Bias = Bias;
	Factory->Seed = Seed;   // inherited UPCGSettings::Seed
	Factory->bInvert = bInvert;
	Factory->MaxDistance = MaxDistance;
	Factory->bIncludeSelf = bIncludeSelf;
	Factory->bOccludersAreActorLocal = bConvertWorldToLocal;
	if (InContext)
	{
		for (const FPCGTaggedData& Input : InContext->InputData.GetInputsByPin(PCGUtilsPainterAmbientOcclusionConstants::OccludersPin))
		{
			if (const UPCGDynamicMeshData* MeshData = Cast<const UPCGDynamicMeshData>(Input.Data))
			{
				Factory->OccluderMeshes.Add(MeshData);
			}
		}
	}
	return Super::CreateFactory(InContext, Factory);
}

#undef LOCTEXT_NAMESPACE
