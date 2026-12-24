// Copyright Max Harris

#include "Elements/PCGUtilsPathShapeImage.h"

#include "Engine/Texture.h"
#include "PCGContext.h"
#include "Vectorization/PCGUtilsImagePaths.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PCGUtilsPathShapeImage)

#define LOCTEXT_NAMESPACE "PCGUtilsPathShapeImage"

#if WITH_EDITOR
FText UPCGUtilsPathShapeImageSettings::GetUndecoratedNodeTitle() const
{
	return LOCTEXT("Title", "Path Shape | Image");
}

FText UPCGUtilsPathShapeImageSettings::GetNodeTooltipText() const
{
	return LOCTEXT("Tooltip",
		"An image traced into closed paths, as a Path Shape: one path per shape boundary, holes included. The boundaries are "
		"placed and fitted as one, so an emblem keeps its arrangement on every target; each still comes out as its own path, "
		"with Is Hole marking the holes for Path To Mesh.");
}

void UPCGUtilsPathShapeImageSettings::GetStaticTrackedKeys(
	FPCGSelectionKeyToSettingsMap& OutKeysToSettings, TArray<TObjectPtr<const UPCGGraph>>& OutVisitedGraphs) const
{
	Super::GetStaticTrackedKeys(OutKeysToSettings, OutVisitedGraphs);
	// An overridden image is tracked while the node runs.
	if (!Image.IsNull() && !IsPropertyOverriddenByPin(GET_MEMBER_NAME_CHECKED(UPCGUtilsPathShapeImageSettings, Image)))
	{
		OutKeysToSettings.FindOrAdd(FPCGSelectionKey::CreateFromPath(Image.ToSoftObjectPath())).Emplace(this, /*bCulling=*/false);
	}
}
#endif

FString UPCGUtilsPathShapeImageSettings::GetAdditionalTitleInformation() const
{
	return Image.GetAssetName();
}

bool UPCGUtilsPathShapeImageSettings::BuildBatch(FPCGContext* Context, PCGUtilsPaths::FBatch& OutBatch, FText& OutError, FText& OutWarning) const
{
	if (!(ImageWidth > 0.0))
	{
		OutError = FText::Format(LOCTEXT("BadWidth", "Image Width is {0}; it must be greater than 0."), FText::AsNumber(ImageWidth));
		return false;
	}
	const FSoftObjectPath Path = Image.ToSoftObjectPath();
	if (Path.IsNull())
	{
		OutError = LOCTEXT("NoImage", "Image is not set; choose a texture.");
		return false;
	}
	if (Context)
	{
		PCGUtilsImagePaths::TrackImage(Context, Path);
	}
	UObject* Object = Path.TryLoad();
	if (!Object)
	{
		OutError = FText::Format(LOCTEXT("LoadFailed", "Image '{0}' could not be loaded."), FText::FromString(Path.ToString()));
		return false;
	}
	UTexture* Texture = Cast<UTexture>(Object);
	if (!Texture)
	{
		OutError = FText::Format(LOCTEXT("NotTexture", "Image '{0}' is a {1}, not a texture."),
			FText::FromString(Path.ToString()), FText::FromString(Object->GetClass()->GetName()));
		return false;
	}
	FText TraceError;
	const TSharedPtr<const FPCGUtilsImageTrace> Trace = PCGUtilsImagePaths::FindOrTrace(Texture, Sampling, Vectorization, TraceError);
	if (!Trace)
	{
		OutError = FText::Format(LOCTEXT("ReadFailed", "Image '{0}' could not be read: {1}."), FText::FromString(Path.ToString()), TraceError);
		return false;
	}
	if (Trace->Paths.IsEmpty())
	{
		OutError = FText::Format(LOCTEXT("NoShapes", "Image '{0}' has no shape to trace with these Sampling and Vectorization settings."),
			FText::FromString(Path.ToString()));
		return false;
	}

	OutBatch.bMultiPath = true;
	const float Density = PathData.GetPathDensity();
	const FVector4 Color(PathData.GetPathColor());
	for (int32 PathIndex = 0; PathIndex < Trace->Paths.Num(); ++PathIndex)
	{
		const FPCGUtilsVectorPath& Traced = Trace->Paths[PathIndex];
		PCGUtilsPaths::FEvaluatedPath& Out = OutBatch.Paths.Emplace_GetRef();
		Out.bClosed = Traced.bClosed;
		Out.bLinear = !Traced.HasTangents();
		Out.SourceIndex = PathIndex;
		Out.bIsHole = Traced.bIsHole;
		Out.ParentIndex = Traced.ParentIndex;
		Out.Points.SetNum(Traced.Points.Num());
		for (int32 Index = 0; Index < Traced.Points.Num(); ++Index)
		{
			FPCGPathPoint& Point = Out.Points[Index];
			Point.Transform = FTransform(PCGUtilsImagePaths::PixelToLocal(Traced.Points[Index], Trace->Size, ImageWidth));
			Point.Density = Density;
			Point.Color = Color;
			Point.Steepness = 1.f;
			Point.Seed = 0;
			Point.ArriveTangent = Out.bLinear ? FVector::ZeroVector : PCGUtilsImagePaths::PixelVectorToLocal(Traced.ArriveTangents[Index], Trace->Size, ImageWidth);
			Point.LeaveTangent = Out.bLinear ? FVector::ZeroVector : PCGUtilsImagePaths::PixelVectorToLocal(Traced.LeaveTangents[Index], Trace->Size, ImageWidth);
		}
	}
	return true;
}

#undef LOCTEXT_NAMESPACE
