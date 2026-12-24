// Copyright Max Harris

#include "Paths/PCGUtilsPathWriter.h"

#include "Components/SplineComponent.h"
#include "Data/PCGPointArrayData.h"
#include "Data/PCGSplineData.h"
#include "Metadata/PCGMetadata.h"
#include "PCGContext.h"
#include "PCGUtilsHelpers.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PCGUtilsPathWriter)

void FPCGUtilsPathOutputSettings::GetWrittenDataNames(const FPathComponentData& PathData, bool bMultiPath, TArray<FName>& OutNames) const
{
	auto Add = [&OutNames](bool bWritten, FName Name)
	{
		if (bWritten && !Name.IsNone())
		{
			OutNames.AddUnique(Name);
		}
	};
	const bool bEnabledOnly = SizeOutput == EPCGUtilsPathSizeOutput::EnabledOnly;
	Add(true, ClosedAttributeName);
	Add(bMultiPath && bOutputPathIndex, PathIndexAttributeName);
	Add(bMultiPath && bOutputIsHole, IsHoleAttributeName);
	Add(PathSettings.bExtractPathName, PathSettings.PathNameAttributeName);
	Add(PathSettings.bExtractProcessPathGraph, FName(PathSettings.ProcessPathGraphAttributeName));
	Add(PathSettings.bExtractGroup, FName(PathSettings.GroupAttributeName));
	Add(PathSettings.bExtractDensity, FName(PathSettings.PathDensityAttributeName));
	Add(PathSettings.bExtractColor, FName(PathSettings.ColorAttributeName));
	Add(bEnabledOnly ? PathData.bHasPathHeight : PathSettings.bExtractHeight, FName(PathSettings.HeightAttributeName));
	Add(bEnabledOnly ? PathData.bHasPathWidth : PathSettings.bExtractWidth, FName(PathSettings.WidthAttributeName));
}

namespace PCGUtilsPathWriter
{
	UPCGData* CreatePathData(FPCGContext* Context, TArray<FPCGPathPoint>& Points, bool bSpline, bool bLinear, bool bClosed,
		const FTransform* LocalToWorld, FName ArriveTangentName, FName LeaveTangentName)
	{
		if (Points.IsEmpty())
		{
			return nullptr;
		}

		if (bSpline)
		{
			UPCGSplineData* SplineData = FPCGContext::NewObject_AnyThread<UPCGSplineData>(Context);
			TArray<FSplinePoint> SplinePoints;
			SplinePoints.Reserve(Points.Num());
			for (int32 Index = 0; Index < Points.Num(); ++Index)
			{
				const FPCGPathPoint& PathPoint = Points[Index];
				const bool bHasTangents = !PathPoint.ArriveTangent.IsNearlyZero() || !PathPoint.LeaveTangent.IsNearlyZero();
				const ESplinePointType::Type PointType = bLinear
					? ESplinePointType::Linear
					: (bHasTangents ? ESplinePointType::CurveCustomTangent : ESplinePointType::Curve);
				SplinePoints.Emplace(
					static_cast<float>(Index), PathPoint.Transform.GetLocation(),
					PathPoint.ArriveTangent, PathPoint.LeaveTangent,
					PathPoint.Transform.Rotator(), PathPoint.Transform.GetScale3D(), PointType);
			}
			SplineData->Initialize(SplinePoints, bClosed, LocalToWorld ? *LocalToWorld : FTransform::Identity);
			return SplineData;
		}

		if (LocalToWorld)
		{
			for (FPCGPathPoint& Point : Points)
			{
				Point.Transform = Point.Transform * *LocalToWorld;
				Point.ArriveTangent = LocalToWorld->TransformVector(Point.ArriveTangent);
				Point.LeaveTangent = LocalToWorld->TransformVector(Point.LeaveTangent);
			}
		}

		UPCGPointArrayData* PointData = UPCGUtilsHelpers::CreatePointArrayDataFromPathPoints(Context, Points);
		if (!PointData)
		{
			return nullptr;
		}
		UPCGMetadata* Metadata = PointData->MutableMetadata();
		if (Metadata && !bLinear)
		{
			FPCGMetadataDomain* ElementsDomain = Metadata->GetMetadataDomain(PCGMetadataDomainID::Elements);
			FPCGMetadataAttribute<FVector>* ArriveTangentAttribute = ElementsDomain && !ArriveTangentName.IsNone()
				? ElementsDomain->FindOrCreateAttribute<FVector>(ArriveTangentName, FVector::ZeroVector, true, true)
				: nullptr;
			FPCGMetadataAttribute<FVector>* LeaveTangentAttribute = ElementsDomain && !LeaveTangentName.IsNone()
				? ElementsDomain->FindOrCreateAttribute<FVector>(LeaveTangentName, FVector::ZeroVector, true, true)
				: nullptr;
			if (ElementsDomain && (ArriveTangentAttribute || LeaveTangentAttribute))
			{
				auto MetadataEntries = PointData->GetMetadataEntryValueRange();
				for (int32 Index = 0; Index < Points.Num(); ++Index)
				{
					ElementsDomain->InitializeOnSet(MetadataEntries[Index]);
					if (ArriveTangentAttribute) ArriveTangentAttribute->SetValue(MetadataEntries[Index], Points[Index].ArriveTangent);
					if (LeaveTangentAttribute) LeaveTangentAttribute->SetValue(MetadataEntries[Index], Points[Index].LeaveTangent);
				}
			}
		}
		return PointData;
	}

	void WriteTopology(UPCGMetadata* Metadata, bool bClosed, FName ClosedName, int32 PathIndex, FName PathIndexName, bool bIsHole, FName IsHoleName)
	{
		if (!Metadata)
		{
			return;
		}
		if (!ClosedName.IsNone())
		{
			if (FPCGMetadataAttribute<bool>* IsClosedAttribute = Metadata->FindOrCreateAttribute<bool>(
				FPCGAttributeIdentifier(ClosedName, PCGMetadataDomainID::Data), bClosed, false, false, true))
			{
				IsClosedAttribute->SetValue(PCGInvalidEntryKey, bClosed);
			}
		}
		if (PathIndex == INDEX_NONE)
		{
			return;
		}
		if (!PathIndexName.IsNone())
		{
			if (FPCGMetadataAttribute<int32>* Attribute = Metadata->FindOrCreateAttribute<int32>(
				FPCGAttributeIdentifier(PathIndexName, PCGMetadataDomainID::Data), PathIndex, false, true, true))
			{
				Attribute->SetValue(PCGInvalidEntryKey, PathIndex);
			}
		}
		if (!IsHoleName.IsNone())
		{
			if (FPCGMetadataAttribute<bool>* Attribute = Metadata->FindOrCreateAttribute<bool>(
				FPCGAttributeIdentifier(IsHoleName, PCGMetadataDomainID::Data), bIsHole, false, true, true))
			{
				Attribute->SetValue(PCGInvalidEntryKey, bIsHole);
			}
		}
	}

	UPCGData* WritePath(FPCGContext* Context, PCGUtilsPaths::FEvaluatedPath& Path, bool bSpline, bool bMultiPath,
		const FPCGUtilsPathOutputSettings& Settings, const FPathComponentData& PathData)
	{
		UPCGData* Data = CreatePathData(Context, Path.Points, bSpline, Path.bLinear, Path.bClosed, nullptr,
			Settings.ArriveTangentAttributeName, Settings.LeaveTangentAttributeName);
		UPCGMetadata* Metadata = Data ? Data->MutableMetadata() : nullptr;
		if (!Metadata)
		{
			return Data;
		}
		WriteTopology(Metadata, Path.bClosed, Settings.ClosedAttributeName,
			bMultiPath ? Path.SourceIndex : INDEX_NONE,
			Settings.bOutputPathIndex ? Settings.PathIndexAttributeName : NAME_None,
			Path.bIsHole, Settings.bOutputIsHole ? Settings.IsHoleAttributeName : NAME_None);

		FGetPathElementSettingsConfiguration PathSettings = Settings.PathSettings;
		if (Settings.SizeOutput == EPCGUtilsPathSizeOutput::EnabledOnly)
		{
			PathSettings.bExtractWidth = PathData.bHasPathWidth;
			PathSettings.bExtractHeight = PathData.bHasPathHeight;
		}
		UPCGUtilPathDataLibrary::GetPathDataFromSettings(Metadata, &PathSettings, &PathData);
		return Data;
	}
}
