// Copyright Max Harris

#include "Elements/Painters/PCGDynMeshThicknessPainter.h"
#include "Helpers/PCGUtilsParallelInputs.h"

#include "Async/ParallelFor.h"
#include "Data/PCGDynamicMeshData.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "Elements/Painters/PCGUtilsPainterRayCasting.h"
#include "Elements/Painters/PCGUtilsPainterShorthandHelpers.h"
#include "Elements/Painters/PCGUtilsPainterVertexValues.h"
#include "Geometry/PCGUtilsDynMeshOcclusion.h"
#include "PCGContext.h"
#include "Sampling/SphericalFibonacci.h"
#include "Serialization/ArchiveCrc32.h"
#include "Utils/PCGLogErrors.h"

#define LOCTEXT_NAMESPACE "PCGDynMeshThicknessPainter"

namespace PCGUtilsPainterThickness
{
	using namespace UE::Geometry;

	/** Directions spread evenly over a cone around +Z. One straight ray for a closed cone or a single ray. */
	TArray<FVector3d> ConeRays(int32 Count, double ConeAngleDegrees)
	{
		if (Count <= 1 || ConeAngleDegrees <= 0.0)
		{
			return {FVector3d::UnitZ()};
		}
		const double MinZ = FMath::Cos(FMath::DegreesToRadians(ConeAngleDegrees * 0.5));
		const TFibonacciLattice<double> Lattice(Count, TFibonacciLattice<double>::EType::Square);
		TArray<FVector3d> Rays;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const FVector2d Sample = Lattice[Index];
			const double Z = FMath::Lerp(1.0, MinZ, Sample.Y);
			const double Side = FMath::Sqrt(FMath::Max(0.0, 1.0 - Z * Z));
			const double Around = Sample.X * UE_DOUBLE_TWO_PI;
			Rays.Add(FVector3d(Side * FMath::Cos(Around), Side * FMath::Sin(Around), Z));
		}
		return Rays;
	}

	class FThicknessPainterOperation final : public FPCGUtilsPainterVertexValuesOperation
	{
	public:
		explicit FThicknessPainterOperation(const UPCGDynMeshThicknessPainterFactoryData* InFactory)
			: Factory(InFactory)
		{
		}

		virtual bool Prepare(const FPCGUtilsDynMeshPainterEvaluationContext& InPainterContext) override
		{
			const FDynamicMesh3& Mesh = *InPainterContext.Mesh;

			// Point data (Point | Paint) is vertices without triangles: it has no inside.
			if (!InPainterContext.bIsNativeDynMeshTarget && Mesh.TriangleCount() == 0 && Mesh.VertexCount() > 0)
			{
				PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("NoTriangles",
					"Painter | Thickness needs a target with triangles; this target has {0} vertices and no triangles (point data has no thickness)."),
					FText::AsNumber(Mesh.VertexCount())), Context);
				return false;
			}
			double MaxThickness = 0.0;
			if (!ReadLength(Factory->MaxThickness, LOCTEXT("MaxThicknessLabel", "Painter | Thickness: Max Thickness"), false, InPainterContext, MaxThickness))
			{
				return false;
			}
			const double Bias = Factory->Bias;
			if (Bias >= MaxThickness)
			{
				PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("BiasTooLarge",
					"Painter | Thickness: Bias ({0}) must be smaller than Max Thickness ({1}, input {2})."),
					FText::AsNumber(Bias), FText::AsNumber(MaxThickness), FText::AsNumber(InPainterContext.DataSetIndex)), Context);
				return false;
			}
			if (Mesh.TriangleCount() > 0 && !Mesh.IsClosed())
			{
				PCGLog::LogWarningOnGraph(FText::Format(LOCTEXT("OpenMesh",
					"Painter | Thickness: the mesh (input {0}) has open borders. Rays that leave through an opening count as Max Thickness."),
					FText::AsNumber(InPainterContext.DataSetIndex)), Context);
			}

			const TArray<int32> VertexIDs = InitializeValues(Mesh, Factory->bInvert ? 0.0f : 1.0f);
			PCGUtilsDynMeshOcclusion::FOccluderSet Self;
			Self.Add(Mesh, InPainterContext.LocalToWorld);

			const TArray<FVector3d> Rays = ConeRays(Factory->RayCount, Factory->ConeAngle);
			const TArray<FVector3d> Normals = PCGUtilsPainterRayCasting::VertexNormals(Mesh);
			const FTransform& LocalToWorld = InPainterContext.LocalToWorld;
			ParallelFor(VertexIDs.Num(), [&](int32 Index)
			{
				const int32 VertexID = VertexIDs[Index];
				const FVector3d Local = Mesh.GetVertex(VertexID);
				const FVector3d Inward = -PCGUtilsDynMeshOcclusion::TransformNormal(LocalToWorld, Normals[VertexID]);
				const FVector3d Origin = FVector3d(LocalToWorld.TransformPosition(FVector(Local))) + Inward * Bias;
				const PCGUtilsPainterRayCasting::FPatternFrame Frame(Inward, Factory->Seed, Local);
				double Sum = 0.0;
				for (const FVector3d& Ray : Rays)
				{
					// Depth along the normal, not length along the ray: a slab then measures its own thickness whatever
					// the cone. Ray.Z is the cosine of the ray's angle, above 0 for every allowed Cone Angle.
					double Distance = 0.0;
					Sum += Self.FindNearestHit(Origin, Frame.Direction(Ray), (MaxThickness - Bias) / Ray.Z, Distance)
						? FMath::Min(Bias + Distance * Ray.Z, MaxThickness) : MaxThickness;
				}
				const double Thickness = Sum / (Rays.Num() * MaxThickness);
				Values[VertexID] = static_cast<float>(Factory->bInvert ? 1.0 - Thickness : Thickness);
			});
			return true;
		}

	private:
		TObjectPtr<const UPCGDynMeshThicknessPainterFactoryData> Factory;
	};
}

TSharedPtr<FPCGUtilsDynMeshPainterOperation> UPCGDynMeshThicknessPainterFactoryData::CreateOperationInternal() const
{
	return MakeShared<PCGUtilsPainterThickness::FThicknessPainterOperation>(this);
}

void UPCGDynMeshThicknessPainterFactoryData::AddToCrc(FArchiveCrc32& Ar, bool bFullDataCrc) const
{
	Super::AddToCrc(Ar, bFullDataCrc);
	if (!bFullDataCrc)
	{
		return;
	}
	int32 Rays = RayCount, SeedValue = Seed;
	double ConeValue = ConeAngle, BiasValue = Bias;
	bool bInverted = bInvert;
	Ar << Rays << SeedValue << ConeValue << BiasValue << bInverted;
	PCGUtilsPainterShorthands::AddToCrc(Ar, MaxThickness, MaxThickness.Constant);
}

#if WITH_EDITOR
FText UPCGDynMeshThicknessPainterProviderSettings::GetDefaultNodeTitle() const
{
	return LOCTEXT("Title", "Painter | Thickness");
}

FText UPCGDynMeshThicknessPainterProviderSettings::GetNodeTooltipText() const
{
	return LOCTEXT("Tooltip",
		"Paints each vertex by how thick the mesh is behind it: 0 at nothing, 1 at Max Thickness or more. Needs a closed "
		"mesh: a ray that leaves through an opening counts as Max Thickness. Invert gives a mask of the thin parts.");
}

FString UPCGDynMeshThicknessPainterProviderSettings::GetAdditionalTitleInformation() const
{
	return MaxThickness.IsAttribute() ? MaxThickness.Attribute.ToString() : FString::SanitizeFloat(MaxThickness.Constant, 0);
}
#endif

FName UPCGDynMeshThicknessPainterProviderSettings::GetMainOutputPin() const
{
	return PCGUtilsDynMeshPainterConstants::OutputPin;
}

const FPCGDataTypeBaseId& UPCGDynMeshThicknessPainterProviderSettings::GetFactoryTypeId() const
{
	return FPCGUtilsDynMeshPainterFactoryDataTypeInfo::AsId();
}

UPCGUtilsDynMeshFactoryData* UPCGDynMeshThicknessPainterProviderSettings::CreateFactory(
	FPCGContext* InContext, UPCGUtilsDynMeshFactoryData* InFactory) const
{
	if (RayCount < 1)
	{
		PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("BadRayCount",
			"Painter | Thickness: Ray Count is {0}; it must be 1 or more."), FText::AsNumber(RayCount)), InContext);
		return nullptr;
	}
	if (!FMath::IsFinite(Bias))
	{
		PCGLog::LogErrorOnGraph(LOCTEXT("NonFiniteBias", "Painter | Thickness: Bias is not a finite number."), InContext);
		return nullptr;
	}
	if (Bias < 0.0)
	{
		PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("NegativeBias",
			"Painter | Thickness: Bias is {0}; it must be 0 or more."), FText::AsNumber(Bias)), InContext);
		return nullptr;
	}
	// Written so that a value that is not a number fails too.
	if (!(ConeAngle >= 0.0 && ConeAngle <= 170.0))
	{
		PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("BadConeAngle",
			"Painter | Thickness: Cone Angle is {0}; it must be from 0 to 170 degrees."), FText::AsNumber(ConeAngle)), InContext);
		return nullptr;
	}

	UPCGDynMeshThicknessPainterFactoryData* Factory = InFactory
		? Cast<UPCGDynMeshThicknessPainterFactoryData>(InFactory)
		: PCGUtilsAsyncObjects::NewObject<UPCGDynMeshThicknessPainterFactoryData>(InContext);
	if (!Factory)
	{
		return nullptr;
	}
	Factory->Priority = Priority;
	Factory->RayCount = RayCount;
	Factory->Bias = Bias;
	Factory->Seed = Seed;   // inherited UPCGSettings::Seed
	Factory->bInvert = bInvert;
	Factory->MaxThickness = MaxThickness;
	Factory->ConeAngle = ConeAngle;
	return Super::CreateFactory(InContext, Factory);
}

#undef LOCTEXT_NAMESPACE
