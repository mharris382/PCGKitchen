// Copyright Max Harris

#include "Elements/PCGPathFromImage.h"

#include "Data/PCGPointArrayData.h"
#include "Engine/Texture.h"
#include "GameFramework/Actor.h"
#include "Helpers/PCGUtilsDataDomainHelpers.h"
#include "Metadata/Accessors/IPCGAttributeAccessor.h"
#include "Metadata/Accessors/PCGAttributeAccessorHelpers.h"
#include "Metadata/PCGMetadata.h"
#include "Metadata/PCGMetadataAttributeTpl.h"
#include "PCGContext.h"
#include "PCGGraphExecutionStateInterface.h"
#include "PCGNode.h"
#include "PCGPin.h"
#include "Utils/PCGLogErrors.h"
#include "Vectorization/PCGUtilsImagePaths.h"

#define LOCTEXT_NAMESPACE "PCGPathFromImage"

namespace PCGPathFromImagePrivate
{
	void ImageError(FPCGContext* Context, const FText& Message)
	{
		PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("ErrorPrefix", "Path | From Image: {0}"), Message), Context);
	}

	void ImageWarning(FPCGContext* Context, const FText& Message)
	{
		PCGLog::LogWarningOnGraph(FText::Format(LOCTEXT("WarningPrefix", "Path | From Image: {0}"), Message), Context);
	}

	/** One image as this node places it: its trace, and the local box the Fitting settings work on. */
	struct FPlacedImage
	{
		TSharedPtr<const FPCGUtilsImageTrace> Trace;
		FBox LocalBounds = FBox(ForceInit);
	};

	/** Loads and traces Path. Reports every failure once, with the image's name. */
	FPlacedImage ReadImage(FPCGContext* Context, const UPCGPathFromImageSettings& Settings, const FSoftObjectPath& Path)
	{
		FPlacedImage Result;
		UObject* Object = Path.TryLoad();
		if (!Object)
		{
			ImageError(Context, FText::Format(LOCTEXT("LoadFailed", "image '{0}' could not be loaded."), FText::FromString(Path.ToString())));
			return Result;
		}
		UTexture* Texture = Cast<UTexture>(Object);
		if (!Texture)
		{
			ImageError(Context, FText::Format(LOCTEXT("NotTexture", "image '{0}' is a {1}, not a texture."),
				FText::FromString(Path.ToString()), FText::FromString(Object->GetClass()->GetName())));
			return Result;
		}
		FText Error;
		Result.Trace = PCGUtilsImagePaths::FindOrTrace(Texture, Settings.Sampling, Settings.Vectorization, Error);
		if (!Result.Trace)
		{
			ImageError(Context, FText::Format(LOCTEXT("ReadFailed", "image '{0}' could not be read: {1}."), FText::FromString(Path.ToString()), Error));
			return Result;
		}
		if (Result.Trace->Paths.IsEmpty())
		{
			ImageWarning(Context, FText::Format(LOCTEXT("NoShapes",
				"image '{0}' has no shape to trace with these Sampling and Vectorize settings, so it makes no path."), FText::FromString(Path.ToString())));
			return Result;
		}

		const FIntPoint Size = Result.Trace->Size;
		if (Settings.FitTarget == EPCGUtilsImageFitTarget::Image)
		{
			Result.LocalBounds += PCGUtilsImagePaths::PixelToLocal(FVector2D::ZeroVector, Size, Settings.ImageWidth);
			Result.LocalBounds += PCGUtilsImagePaths::PixelToLocal(FVector2D(Size), Size, Settings.ImageWidth);
		}
		else
		{
			for (const FPCGUtilsVectorPath& TracedPath : Result.Trace->Paths)
			{
				for (const FVector2D& Point : PCGUtilsImagePaths::Flatten(TracedPath, 8))
				{
					Result.LocalBounds += PCGUtilsImagePaths::PixelToLocal(Point, Size, Settings.ImageWidth);
				}
			}
		}
		return Result;
	}

	/** Each point's image path. Attribute mode only; reports why it cannot be read. */
	bool ReadImageAttribute(FPCGContext* Context, const UPCGPathFromImageSettings& Settings, const UPCGBasePointData* Points,
		int32 InputIndex, TArray<FSoftObjectPath>& OutPaths)
	{
		const FPCGAttributePropertyInputSelector Selector = Settings.ImageAttribute.CopyAndFixLast(Points);
		const FText Name = Selector.GetDisplayText();
		const TUniquePtr<const IPCGAttributeAccessor> Accessor = PCGAttributeAccessorHelpers::CreateConstAccessor(Points, Selector);
		const TUniquePtr<const IPCGAttributeAccessorKeys> Keys = PCGAttributeAccessorHelpers::CreateConstKeys(Points, Selector);
		if (!Accessor || !Keys)
		{
			ImageError(Context, FText::Format(LOCTEXT("NoAttribute", "input {0} has no attribute '{1}' (Image Attribute)."), FText::AsNumber(InputIndex), Name));
			return false;
		}
		const int32 NumPoints = Points->GetNumPoints();
		OutPaths.SetNum(NumPoints);
		if (Accessor->GetRange<FSoftObjectPath>(OutPaths, 0, *Keys))
		{
			return true;
		}
		TArray<FString> Strings;
		Strings.SetNum(NumPoints);
		if (!Accessor->GetRange<FString>(Strings, 0, *Keys))
		{
			ImageError(Context, FText::Format(LOCTEXT("BadAttributeType",
				"input {0}: attribute '{1}' (Image Attribute) must be a Soft Object Path or a String."), FText::AsNumber(InputIndex), Name));
			return false;
		}
		for (int32 Index = 0; Index < NumPoints; ++Index)
		{
			OutPaths[Index] = FSoftObjectPath(Strings[Index]);
		}
		return true;
	}

	template <typename T>
	void WriteDataValue(UPCGMetadata* Metadata, FName Name, const T& Value)
	{
		if (Name.IsNone())
		{
			return;
		}
		if (FPCGMetadataAttribute<T>* Attribute = Metadata->FindOrCreateAttribute<T>(
			FPCGAttributeIdentifier(Name, PCGMetadataDomainID::Data), Value, false, true, true))
		{
			Attribute->SetValue(PCGInvalidEntryKey, Value);
		}
	}

	/** Emits every path of Image at Placement. Source is the data the point came from, or null. */
	void EmitPaths(FPCGContext* Context, const UPCGPathFromImageSettings& Settings, const FPlacedImage& Image, const FTransform& Placement,
		const UPCGBasePointData* Source, int32 PointIndex, const TSet<FString>& Tags)
	{
		const FPCGUtilsImageTrace& Trace = *Image.Trace;
		for (int32 PathIndex = 0; PathIndex < Trace.Paths.Num(); ++PathIndex)
		{
			const FPCGUtilsVectorPath& Path = Trace.Paths[PathIndex];
			const int32 NumPoints = Path.Points.Num();

			UPCGPointArrayData* Output = FPCGContext::NewObject_AnyThread<UPCGPointArrayData>(Context);
			const bool bInherit = Source && Settings.bInheritPointAttributes;
			if (bInherit)
			{
				// @Data, attributes and target actor come from the points; the points themselves are new.
				FPCGInitializeFromDataParams Params(Source);
				Params.bInheritSpatialData = false;
				Output->InitializeFromDataWithParams(Params);
			}
			else if (Source)
			{
				Output->TargetActor = Source->TargetActor;
				PCGUtilsDataDomain::InheritDataAttributes(Source, Output);
			}
			Output->SetNumPoints(NumPoints, /*bInitializeValues=*/true);
			UPCGMetadata* Metadata = Output->MutableMetadata();

			if (bInherit)
			{
				Output->SetDensity(Source->GetConstDensityValueRange()[PointIndex]);
				Output->SetColor(Source->GetConstColorValueRange()[PointIndex]);
				Output->SetSeed(Source->GetConstSeedValueRange()[PointIndex]);
			}
			const PCGMetadataEntryKey SourceEntry = bInherit ? Source->GetConstMetadataEntryValueRange()[PointIndex] : PCGInvalidEntryKey;

			const bool bTangents = Path.HasTangents();
			FPCGMetadataAttribute<FVector>* Arrive = bTangents && !Settings.ArriveTangentAttributeName.IsNone()
				? Metadata->FindOrCreateAttribute<FVector>(Settings.ArriveTangentAttributeName, FVector::ZeroVector, true, true, true) : nullptr;
			FPCGMetadataAttribute<FVector>* Leave = bTangents && !Settings.LeaveTangentAttributeName.IsNone()
				? Metadata->FindOrCreateAttribute<FVector>(Settings.LeaveTangentAttributeName, FVector::ZeroVector, true, true, true) : nullptr;

			auto Transforms = Output->GetTransformValueRange();
			auto Entries = Output->GetMetadataEntryValueRange();
			for (int32 Index = 0; Index < NumPoints; ++Index)
			{
				Transforms[Index] = FTransform(Placement.GetRotation(),
					Placement.TransformPosition(PCGUtilsImagePaths::PixelToLocal(Path.Points[Index], Trace.Size, Settings.ImageWidth)));
				Entries[Index] = Metadata->AddEntry(SourceEntry);
				if (Arrive)
				{
					Arrive->SetValue(Entries[Index], Placement.TransformVector(
						PCGUtilsImagePaths::PixelVectorToLocal(Path.ArriveTangents[Index], Trace.Size, Settings.ImageWidth)));
				}
				if (Leave)
				{
					Leave->SetValue(Entries[Index], Placement.TransformVector(
						PCGUtilsImagePaths::PixelVectorToLocal(Path.LeaveTangents[Index], Trace.Size, Settings.ImageWidth)));
				}
			}

			WriteDataValue<bool>(Metadata, Settings.IsClosedAttributeName, Path.bClosed);
			WriteDataValue<bool>(Metadata, Settings.IsHoleAttributeName, Path.bIsHole);
			WriteDataValue<int32>(Metadata, Settings.PathIndexAttributeName, PathIndex);
			WriteDataValue<int32>(Metadata, Settings.PointIndexAttributeName, PointIndex);

			FPCGTaggedData& Tagged = Context->OutputData.TaggedData.Emplace_GetRef();
			Tagged.Data = Output;
			Tagged.Pin = PCGPinConstants::DefaultOutputLabel;
			Tagged.Tags = Tags;
		}
	}
}

UPCGPathFromImageSettings::UPCGPathFromImageSettings()
{
	ImageAttribute.Update(TEXT("Image"));
}

#if WITH_EDITOR
FText UPCGPathFromImageSettings::GetDefaultNodeTitle() const
{
	return LOCTEXT("NodeTitle", "Path | From Image");
}

FText UPCGPathFromImageSettings::GetNodeTooltipText() const
{
	return LOCTEXT("NodeTooltip",
		"Traces an image into closed paths, one per shape boundary with holes included, and places them on each point. Every "
		"point uses the same image, or names its own in an attribute. The image lies in the point's XY plane and can be "
		"fitted to the point's bounds. With nothing connected to In, the paths are placed once, at the PCG actor.");
}

void UPCGPathFromImageSettings::GetStaticTrackedKeys(
	FPCGSelectionKeyToSettingsMap& OutKeysToSettings, TArray<TObjectPtr<const UPCGGraph>>& OutVisitedGraphs) const
{
	Super::GetStaticTrackedKeys(OutKeysToSettings, OutVisitedGraphs);
	// An overridden or per-point image is tracked while the node runs.
	if (!Image.IsNull() && !IsPropertyOverriddenByPin(GET_MEMBER_NAME_CHECKED(UPCGPathFromImageSettings, Image)))
	{
		OutKeysToSettings.FindOrAdd(FPCGSelectionKey::CreateFromPath(Image.ToSoftObjectPath())).Emplace(this, /*bCulling=*/false);
	}
}
#endif

FString UPCGPathFromImageSettings::GetAdditionalTitleInformation() const
{
	return ImageInput == EPCGUtilsImageInput::Attribute ? ImageAttribute.GetDisplayText().ToString() : Image.GetAssetName();
}

TArray<FPCGPinProperties> UPCGPathFromImageSettings::InputPinProperties() const
{
	TArray<FPCGPinProperties> Pins;
	Pins.Emplace(PCGPinConstants::DefaultInputLabel, EPCGDataType::Point, true, true, LOCTEXT("InTooltip",
		"Optional. Points to place the traced paths on. With nothing connected they are placed once, at the PCG actor."));
	return Pins;
}

TArray<FPCGPinProperties> UPCGPathFromImageSettings::OutputPinProperties() const
{
	TArray<FPCGPinProperties> Pins;
	Pins.Emplace(PCGPinConstants::DefaultOutputLabel, EPCGDataType::Point, true, true,
		LOCTEXT("OutTooltip", "One closed path per shape boundary per point: points in path order, with @Data IsClosed, IsHole, PathIndex and PointIndex."));
	return Pins;
}

FPCGElementPtr UPCGPathFromImageSettings::CreateElement() const
{
	return MakeShared<FPCGPathFromImageElement>();
}

bool FPCGPathFromImageElement::ExecuteInternal(FPCGContext* Context) const
{
	using namespace PCGPathFromImagePrivate;
	TRACE_CPUPROFILER_EVENT_SCOPE(FPCGPathFromImageElement::ExecuteInternal);
	check(Context);
	const UPCGPathFromImageSettings* Settings = Context->GetInputSettings<UPCGPathFromImageSettings>();
	check(Settings);

	if (!(Settings->ImageWidth > 0.0))
	{
		ImageError(Context, FText::Format(LOCTEXT("BadWidth", "Image Width is {0}; it must be greater than 0."), FText::AsNumber(Settings->ImageWidth)));
		return true;
	}
	const bool bPerPoint = Settings->ImageInput == EPCGUtilsImageInput::Attribute;
	const FSoftObjectPath ConstantPath = Settings->Image.ToSoftObjectPath();
	if (!bPerPoint && ConstantPath.IsNull())
	{
		ImageError(Context, LOCTEXT("NoImage", "Image is not set; choose a texture, or set Image Input to Attribute."));
		return true;
	}

	TMap<FSoftObjectPath, FPlacedImage> Images;
	const auto GetImage = [&](const FSoftObjectPath& Path) -> const FPlacedImage&
	{
		if (const FPlacedImage* Found = Images.Find(Path))
		{
			return *Found;
		}
		PCGUtilsImagePaths::TrackImage(Context, Path);
		return Images.Add(Path, ReadImage(Context, *Settings, Path));
	};
	FPCGUtilsFittingDetails Fitting = Settings->Fitting;
	Fitting.ScaleToFit.bIgnoreFlatAxes = true;

	const TArray<FPCGTaggedData> Inputs = Context->InputData.GetInputsByPin(PCGPinConstants::DefaultInputLabel);
	if (Inputs.IsEmpty())
	{
		// Connected but empty means no points; only an unused pin means "place it once".
		if (Context->Node && Context->Node->IsInputPinConnected(PCGPinConstants::DefaultInputLabel))
		{
			return true;
		}
		if (bPerPoint)
		{
			ImageError(Context, LOCTEXT("AttributeNeedsPoints", "Image Input is Attribute, which reads each point's image, but nothing is connected to In."));
			return true;
		}
		const FPlacedImage& Image = GetImage(ConstantPath);
		if (Image.Trace)
		{
			const IPCGGraphExecutionSource* Source = Context->ExecutionSource.Get();
			FTransform Placement;
			Fitting.ComputeAuthoredTransform(Source ? Source->GetExecutionState().GetTransform() : FTransform::Identity, Placement);
			EmitPaths(Context, *Settings, Image, Placement, nullptr, 0, {});
		}
		return true;
	}

	for (int32 InputIndex = 0; InputIndex < Inputs.Num(); ++InputIndex)
	{
		const UPCGBasePointData* Points = Cast<UPCGBasePointData>(Inputs[InputIndex].Data);
		if (!Points)
		{
			ImageError(Context, FText::Format(LOCTEXT("NotPoints", "input {0} is not point data; it was skipped."), FText::AsNumber(InputIndex)));
			continue;
		}
		TArray<FSoftObjectPath> PointImages;
		if (bPerPoint && !ReadImageAttribute(Context, *Settings, Points, InputIndex, PointImages))
		{
			continue;
		}

		const auto Transforms = Points->GetConstTransformValueRange();
		const auto BoundsMin = Points->GetConstBoundsMinValueRange();
		const auto BoundsMax = Points->GetConstBoundsMaxValueRange();
		int32 NumEmpty = 0;
		int32 FirstEmpty = INDEX_NONE;
		for (int32 PointIndex = 0; PointIndex < Points->GetNumPoints(); ++PointIndex)
		{
			const FSoftObjectPath& Path = bPerPoint ? PointImages[PointIndex] : ConstantPath;
			if (Path.IsNull())
			{
				FirstEmpty = NumEmpty++ == 0 ? PointIndex : FirstEmpty;
				continue;
			}
			const FPlacedImage& Image = GetImage(Path);
			if (!Image.Trace || Image.Trace->Paths.IsEmpty())
			{
				continue;
			}
			FTransform Placement;
			Fitting.ComputeLocalTransform(Transforms[PointIndex], FBox(BoundsMin[PointIndex], BoundsMax[PointIndex]), Image.LocalBounds, Placement);
			EmitPaths(Context, *Settings, Image, Placement, Points, PointIndex, Inputs[InputIndex].Tags);
		}
		if (NumEmpty > 0)
		{
			ImageWarning(Context, FText::Format(LOCTEXT("EmptyImages",
				"input {0}: {1} points have an empty '{2}' (the first is point {3}), so they make no path."), FText::AsNumber(InputIndex),
				FText::AsNumber(NumEmpty), Settings->ImageAttribute.GetDisplayText(), FText::AsNumber(FirstEmpty)));
		}
	}
	return true;
}

#undef LOCTEXT_NAMESPACE
