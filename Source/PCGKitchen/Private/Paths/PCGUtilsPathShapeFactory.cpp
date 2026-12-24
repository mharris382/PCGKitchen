// Copyright Max Harris

#include "Paths/PCGUtilsPathShapeFactory.h"

#include "Helpers/PCGUtilsParallelInputs.h"
#include "PCGContext.h"
#include "PCGPin.h"
#include "Serialization/ArchiveCrc32.h"
#include "Utils/PCGLogErrors.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PCGUtilsPathShapeFactory)

#define LOCTEXT_NAMESPACE "PCGUtilsPathShapeFactory"

PCG_DEFINE_TYPE_INFO(FPCGUtilsPathShapeFactoryDataTypeInfo, UPCGUtilsPathShapeFactoryData)

PCGUtilsPaths::FShapeSource UPCGUtilsPathShapeFactoryData::MakeSource() const
{
	PCGUtilsPaths::FShapeSource Source;
	Source.Batch = &Batch;
	Source.Fitting = Fitting;
	Source.Width = GetEnabledWidth();
	Source.Height = GetEnabledHeight();
	Source.bIgnoreSizeForFitting = bIgnoreSizeForFitting;
	return Source;
}

void UPCGUtilsPathShapeFactoryData::AddToCrc(FArchiveCrc32& Ar, bool bFullDataCrc) const
{
	Super::AddToCrc(Ar, bFullDataCrc);
	if (!bFullDataCrc)
	{
		return;
	}
	uint32 Hash = ContentHash;
	bool bIgnore = bIgnoreSizeForFitting;
	Ar << Hash << bIgnore;

	// Every reflected value of the two settings blocks, so a field added to either later is counted too.
	FString PathDataText;
	FPathComponentData::StaticStruct()->ExportText(PathDataText, &PathData, nullptr, nullptr, PPF_None, nullptr);
	FString FittingText;
	FPCGUtilsFittingDetails::StaticStruct()->ExportText(FittingText, &Fitting, nullptr, nullptr, PPF_None, nullptr);
	Ar << PathDataText << FittingText;
}

namespace PCGUtilsPathShapes
{
	bool GetInputShapes(FPCGContext* Context, FName PinLabel, TArray<TObjectPtr<const UPCGUtilsPathShapeFactoryData>>& OutShapes, bool bRequired)
	{
		static const TSet<FPCGDataTypeBaseId> Accepted = {FPCGUtilsPathShapeFactoryDataTypeInfo::AsId()};
		return PCGUtilsFactories::GetInputFactories<UPCGUtilsPathShapeFactoryData>(Context, PinLabel, OutShapes, Accepted, bRequired);
	}

	FPCGPinProperties MakeShapesPin(const FText& Tooltip)
	{
		FPCGPinProperties Pin(PCGUtilsPathShapeConstants::ShapesPin, FPCGUtilsPathShapeFactoryDataTypeInfo::AsId(), true, true, Tooltip);
		Pin.SetRequiredPin();
		return Pin;
	}
}

UPCGUtilsPathShapeProviderSettings::UPCGUtilsPathShapeProviderSettings()
{
	// Paths are often flat: an axis with no size must not count as "already fits" when Min, Max or Average is worked out.
	Fitting.ScaleToFit.bIgnoreFlatAxes = true;
}

const FPCGDataTypeBaseId& UPCGUtilsPathShapeProviderSettings::GetFactoryTypeId() const
{
	return FPCGUtilsPathShapeFactoryDataTypeInfo::AsId();
}

void UPCGUtilsPathShapeProviderSettings::AddPath(PCGUtilsPaths::FBatch& Batch, TConstArrayView<FVector> Positions, bool bClosed) const
{
	Batch.Paths.Add(PCGUtilsPaths::MakeLinearPath(Positions, bClosed, Batch.Paths.Num(), PathData.GetPathDensity(), FVector4(PathData.GetPathColor())));
}

UPCGUtilsPathShapeFactoryData* UPCGUtilsPathShapeProviderSettings::MakeShape(FPCGContext* Context) const
{
	return Cast<UPCGUtilsPathShapeFactoryData>(CreateFactoryBase(Context));
}

UPCGUtilsFactoryData* UPCGUtilsPathShapeProviderSettings::CreateFactoryBase(FPCGContext* InContext) const
{
#if WITH_EDITOR
	const FText Title = GetUndecoratedNodeTitle();
#else
	const FText Title = FText::FromName(GetFName());
#endif

	PCGUtilsPaths::FBatch Batch;
	FText Error, Warning;
	if (!BuildBatch(InContext, Batch, Error, Warning))
	{
		// A shape that reports nothing has already logged, or has nothing to make.
		if (!Error.IsEmpty())
		{
			PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("BuildFailed", "{0}: {1} No shape was made."), Title, Error), InContext);
		}
		return nullptr;
	}
	if (!Warning.IsEmpty())
	{
		PCGLog::LogWarningOnGraph(FText::Format(LOCTEXT("BuildWarning", "{0}: {1}"), Title, Warning), InContext);
	}
	if (!PCGUtilsPaths::SanitizeBatch(Batch, Error))
	{
		PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("SanitizeFailed", "{0}: {1} No shape was made."), Title, Error), InContext);
		return nullptr;
	}
	if (PathData.bHasPathWidth && PathData.PathWidth < 0.f)
	{
		PCGLog::LogWarningOnGraph(FText::Format(LOCTEXT("NegativeWidth", "{0}: Path Width is {1} cm; a negative width is treated as 0."), Title, FText::AsNumber(PathData.PathWidth)), InContext);
	}
	if (PathData.bHasPathHeight && PathData.Height < 0.f)
	{
		PCGLog::LogWarningOnGraph(FText::Format(LOCTEXT("NegativeHeight", "{0}: Path Height is {1} cm; a negative height is treated as 0."), Title, FText::AsNumber(PathData.Height)), InContext);
	}

	UPCGUtilsPathShapeFactoryData* Factory = PCGUtilsAsyncObjects::NewObject<UPCGUtilsPathShapeFactoryData>(InContext);
	Factory->Batch = MoveTemp(Batch);
	Factory->ContentHash = PCGUtilsPaths::HashBatch(Factory->Batch);
	Factory->PathData = PathData;
	Factory->Fitting = Fitting;
	Factory->Fitting.ScaleToFit.bIgnoreFlatAxes = true;
	Factory->bIgnoreSizeForFitting = bIgnorePathSizeForFitting;
	Factory->ShapeName = Title;
	return Factory;
}

#undef LOCTEXT_NAMESPACE
