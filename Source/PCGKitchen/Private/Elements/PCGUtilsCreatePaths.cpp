// Copyright Max Harris

#include "Elements/PCGUtilsCreatePaths.h"

#include "Data/PCGBasePointData.h"
#include "Data/PCGSplineData.h"
#include "Helpers/PCGUtilsDataDomainHelpers.h"
#include "Metadata/Accessors/PCGAttributeAccessorHelpers.h"
#include "Metadata/Accessors/PCGAttributeAccessorKeys.h"
#include "Metadata/PCGMetadata.h"
#include "Metadata/PCGMetadataDomain.h"
#include "Misc/ScopeLock.h"
#include "Paths/PCGUtilsPathShapeFactory.h"
#include "PCGContext.h"
#include "PCGGraphExecutionStateInterface.h"
#include "PCGNode.h"
#include "PCGPin.h"
#include "Utils/PCGLogErrors.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PCGUtilsCreatePaths)

#define LOCTEXT_NAMESPACE "PCGUtilsCreatePaths"

namespace
{
	FCriticalSection GCreatePathsStatsLock;
	PCGUtilsPaths::FRunStats GCreatePathsLastAlongStats;

	/** Most messages of one kind a node puts on the graph; the rest are counted. A thousand copies failing alike say it once. */
	constexpr int32 CreatePathsMaxMessages = 8;

	struct FCreatePathsLog
	{
		FPCGContext* Context = nullptr;
		FText NodeName;
		int32 NumErrors = 0;
		int32 NumWarnings = 0;

		void Error(const FText& Message)
		{
			if (++NumErrors <= CreatePathsMaxMessages)
			{
				PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("Prefixed", "{0}: {1}"), NodeName, Message), Context);
			}
		}

		void Warning(const FText& Message)
		{
			if (++NumWarnings <= CreatePathsMaxMessages)
			{
				PCGLog::LogWarningOnGraph(FText::Format(LOCTEXT("PrefixedWarning", "{0}: {1}"), NodeName, Message), Context);
			}
		}

		void Flush()
		{
			if (NumErrors > CreatePathsMaxMessages)
			{
				PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("MoreErrors", "{0}: {1} more errors like these were not listed."),
					NodeName, FText::AsNumber(NumErrors - CreatePathsMaxMessages)), Context);
			}
			if (NumWarnings > CreatePathsMaxMessages)
			{
				PCGLog::LogWarningOnGraph(FText::Format(LOCTEXT("MoreWarnings", "{0}: {1} more warnings like these were not listed."),
					NodeName, FText::AsNumber(NumWarnings - CreatePathsMaxMessages)), Context);
			}
		}
	};

	bool CreatePathsIsPinConnected(const FPCGContext* Context, FName Pin, bool bHasData)
	{
		// Run by hand (a test, a subgraph call without a node) there is no node to ask: data on the pin means connected.
		return Context->Node ? Context->Node->IsInputPinConnected(Pin) : bHasData;
	}

	void CreatePathsWarnOutputNames(FCreatePathsLog& Log, const FPCGUtilsPathOutputSettings& Output, const FPCGUtilsPathProvenanceSettings& Provenance)
	{
		if (Output.ClosedAttributeName.IsNone())
		{
			Log.Warning(LOCTEXT("NoClosedName", "Closed Attribute Name is None, so point paths carry no closed flag and every node after this one reads them as open."));
		}
		if (Output.bOutputPathIndex && Output.PathIndexAttributeName.IsNone())
		{
			Log.Warning(LOCTEXT("NoPathIndexName", "Output Path Index is on but Path Index Attribute Name is None; no path index is written."));
		}
		if (Output.bOutputIsHole && Output.IsHoleAttributeName.IsNone())
		{
			Log.Warning(LOCTEXT("NoIsHoleName", "Output Is Hole is on but Is Hole Attribute Name is None; no hole flag is written."));
		}
		if (Provenance.bOutputShapeIndex && Provenance.ShapeIndexAttributeName.IsNone())
		{
			Log.Warning(LOCTEXT("NoShapeIndexName", "Output Shape Index is on but Shape Index Attribute Name is None; no shape index is written."));
		}
		if (Provenance.bOutputTargetIndex && Provenance.TargetIndexAttributeName.IsNone())
		{
			Log.Warning(LOCTEXT("NoTargetIndexName", "Output Target Index is on but Target Index Attribute Name is None; no target index is written."));
		}
		if (Provenance.bOutputCopyIndex && Provenance.CopyIndexAttributeName.IsNone())
		{
			Log.Warning(LOCTEXT("NoCopyIndexName", "Output Copy Index is on but Copy Index Attribute Name is None; no copy index is written."));
		}
	}

	bool CreatePathsHasAttribute(const UPCGData* Data, FPCGMetadataDomainID Domain, FName Name)
	{
		const UPCGMetadata* Metadata = Data ? Data->ConstMetadata() : nullptr;
		const FPCGMetadataDomain* MetadataDomain = Metadata ? Metadata->GetConstMetadataDomain(Domain) : nullptr;
		return MetadataDomain && MetadataDomain->HasAttribute(Name);
	}

	FPCGAttributePropertyInputSelector CreatePathsSelector(const FString& Text)
	{
		FPCGAttributePropertyInputSelector Selector;
		Selector.Update(Text);
		return Selector;
	}

	FName CreatePathsStripDataPrefix(FName Name)
	{
		FString Text = Name.ToString();
		Text.RemoveFromStart(TEXT("@Data."), ESearchCase::IgnoreCase);
		return FName(Text);
	}

	/** Puts Data on the Paths pin with Tags. */
	void CreatePathsEmit(FPCGContext* Context, UPCGData* Data, const TSet<FString>& Tags)
	{
		FPCGTaggedData& Output = Context->OutputData.TaggedData.Emplace_GetRef();
		Output.Data = Data;
		Output.Pin = PCGUtilsCreatePathsConstants::PathsPin;
		Output.Tags = Tags;
	}

	bool CreatePathsShouldStop(const FPCGContext* Context)
	{
		// The graph's owner went away mid-run: nothing left to make data for.
		return Context->ExecutionSource.IsStale();
	}

	TArray<FPCGPinProperties> CreatePathsOutputPins(EPCGUtilsPathOutputMode Mode)
	{
		TArray<FPCGPinProperties> Pins;
		Pins.Emplace(PCGUtilsCreatePathsConstants::PathsPin, Mode == EPCGUtilsPathOutputMode::Spline ? EPCGDataType::Spline : EPCGDataType::Point, true, true,
			LOCTEXT("PathsPinTooltip", "One data per path, in order: shape, then target, then copy, then the shape's own path order. Paths are never joined to each other."));
		return Pins;
	}
}

void FPCGUtilsPathProvenanceSettings::GetWrittenDataNames(TArray<FName>& OutNames) const
{
	if (bOutputShapeIndex && !ShapeIndexAttributeName.IsNone()) OutNames.AddUnique(ShapeIndexAttributeName);
	if (bOutputTargetIndex && !TargetIndexAttributeName.IsNone()) OutNames.AddUnique(TargetIndexAttributeName);
	if (bOutputCopyIndex && !CopyIndexAttributeName.IsNone()) OutNames.AddUnique(CopyIndexAttributeName);
}

void FPCGUtilsPathProvenanceSettings::Write(UPCGData* Data, int32 ShapeIndex, int32 TargetIndex, int32 CopyIndex) const
{
	FPCGMetadataDomain* Domain = PCGUtilsDataDomain::GetMutableDataDomain(Data);
	if (!Domain)
	{
		return;
	}
	if (bOutputShapeIndex && !ShapeIndexAttributeName.IsNone())
	{
		PCGUtilsDataDomain::WriteValue<int32>(*Domain, ShapeIndexAttributeName, ShapeIndex);
	}
	if (bOutputTargetIndex && !TargetIndexAttributeName.IsNone() && TargetIndex != INDEX_NONE)
	{
		PCGUtilsDataDomain::WriteValue<int32>(*Domain, TargetIndexAttributeName, TargetIndex);
	}
	if (bOutputCopyIndex && !CopyIndexAttributeName.IsNone() && CopyIndex != INDEX_NONE)
	{
		PCGUtilsDataDomain::WriteValue<int32>(*Domain, CopyIndexAttributeName, CopyIndex);
	}
}

// ---------------------------------------------------------------------------------------------------------------
// Path | Create

#if WITH_EDITOR
FText UPCGUtilsCreatePathsSettings::GetDefaultNodeTitle() const
{
	return LOCTEXT("CreateTitle", "Path | Create");
}

FText UPCGUtilsCreatePathsSettings::GetNodeTooltipText() const
{
	return LOCTEXT("CreateTooltip",
		"Makes paths from Path Shapes. With nothing on Targets, each shape is made once as authored, at the owner actor. "
		"With target points, each shape is made once per point and fitted to that point's bounds by the shape's own Fitting "
		"settings. A shape of several paths (a braid, an image with holes) is fitted as one, so its paths keep their "
		"arrangement; each still comes out as its own data. Targets connected but empty make nothing.");
}

EPCGChangeType UPCGUtilsCreatePathsSettings::GetChangeTypeForProperty(FPropertyChangedEvent& PropertyChangedEvent) const
{
	EPCGChangeType ChangeType = Super::GetChangeTypeForProperty(PropertyChangedEvent);
	if (PropertyChangedEvent.GetMemberPropertyName() == GET_MEMBER_NAME_CHECKED(UPCGUtilsCreatePathsSettings, OutputMode))
	{
		ChangeType |= EPCGChangeType::Structural;
	}
	return ChangeType;
}
#endif

FString UPCGUtilsCreatePathsSettings::GetAdditionalTitleInformation() const
{
	return OutputMode == EPCGUtilsPathOutputMode::Spline ? TEXT("Splines") : FString();
}

TArray<FPCGPinProperties> UPCGUtilsCreatePathsSettings::InputPinProperties() const
{
	TArray<FPCGPinProperties> Pins;
	Pins.Add(PCGUtilsPathShapes::MakeShapesPin(LOCTEXT("ShapesPinTooltip",
		"Path Shapes to make paths from (Path Shape | Circle, Spiral, Braid...). Several are made in connection order.")));
	Pins.Emplace(PCGUtilsCreatePathsConstants::TargetsPin, EPCGDataType::Point, true, true,
		LOCTEXT("TargetsPinTooltip",
			"Optional. Points to place the shapes on: each shape is fitted to each point's transform and bounds. Nothing connected: each shape is made once, as authored. Connected but empty: nothing is made."));
	return Pins;
}

TArray<FPCGPinProperties> UPCGUtilsCreatePathsSettings::OutputPinProperties() const
{
	return CreatePathsOutputPins(OutputMode);
}

FPCGElementPtr UPCGUtilsCreatePathsSettings::CreateElement() const
{
	return MakeShared<FPCGUtilsCreatePathsElement>();
}

bool FPCGUtilsCreatePathsElement::CanExecuteOnlyOnMainThread(FPCGContext* Context) const
{
	return Context && Context->Node && !Context->Node->IsInputPinConnected(PCGUtilsCreatePathsConstants::TargetsPin);
}

bool FPCGUtilsCreatePathsElement::ExecuteInternal(FPCGContext* Context) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPCGUtilsCreatePathsElement::ExecuteInternal);
	check(Context);
	const UPCGUtilsCreatePathsSettings* Settings = Context->GetInputSettings<UPCGUtilsCreatePathsSettings>();
	check(Settings);

	FCreatePathsLog Log;
	Log.Context = Context;
	Log.NodeName = LOCTEXT("CreateName", "Path | Create");

	TArray<TObjectPtr<const UPCGUtilsPathShapeFactoryData>> Shapes;
	if (!PCGUtilsPathShapes::GetInputShapes(Context, PCGUtilsPathShapeConstants::ShapesPin, Shapes))
	{
		return true;
	}
	CreatePathsWarnOutputNames(Log, Settings->Output, Settings->Provenance);

	const TArray<FPCGTaggedData> TargetInputs = Context->InputData.GetInputsByPin(PCGUtilsCreatePathsConstants::TargetsPin);
	const bool bConnected = CreatePathsIsPinConnected(Context, PCGUtilsCreatePathsConstants::TargetsPin, !TargetInputs.IsEmpty());

	TArray<PCGUtilsPaths::FSeed> Seeds;
	if (!bConnected)
	{
		PCGUtilsPaths::FSeed& Seed = Seeds.Emplace_GetRef();
		Seed.bAuthored = true;
		Seed.Dataset = INDEX_NONE;
		Seed.Point = INDEX_NONE;
		if (!Settings->bLocalSpaceOutput)
		{
			const IPCGGraphExecutionSource* Source = Context->ExecutionSource.Get();
			Seed.Transform = Source ? Source->GetExecutionState().GetTransform() : FTransform::Identity;
		}
	}
	else
	{
		int64 NumSeeds = 0;
		for (const FPCGTaggedData& Input : TargetInputs)
		{
			const UPCGBasePointData* Points = Cast<UPCGBasePointData>(Input.Data);
			NumSeeds += Points ? Points->GetNumPoints() : 0;
		}
		constexpr int64 MaxSeeds = 10 * 1000 * 1000;
		if (NumSeeds > MaxSeeds)
		{
			Log.Error(FText::Format(LOCTEXT("TooManyTargets", "Targets holds {0} points; the most this node places on is {1}. Nothing was made."),
				FText::AsNumber(NumSeeds), FText::AsNumber(MaxSeeds)));
			return true;
		}
		Seeds.Reserve(static_cast<int32>(NumSeeds));
		for (int32 InputIndex = 0; InputIndex < TargetInputs.Num(); ++InputIndex)
		{
			const UPCGBasePointData* Points = Cast<UPCGBasePointData>(TargetInputs[InputIndex].Data);
			if (!Points)
			{
				Log.Error(FText::Format(LOCTEXT("TargetNotPoints", "Targets data {0} is not point data, so it was skipped."), FText::AsNumber(InputIndex)));
				continue;
			}
			const TConstPCGValueRange<FTransform> Transforms = Points->GetConstTransformValueRange();
			const TConstPCGValueRange<FVector> BoundsMin = Points->GetConstBoundsMinValueRange();
			const TConstPCGValueRange<FVector> BoundsMax = Points->GetConstBoundsMaxValueRange();
			for (int32 PointIndex = 0; PointIndex < Points->GetNumPoints(); ++PointIndex)
			{
				PCGUtilsPaths::FSeed& Seed = Seeds.Emplace_GetRef();
				Seed.Transform = Transforms[PointIndex];
				Seed.Bounds = FBox(BoundsMin[PointIndex], BoundsMax[PointIndex]);
				Seed.Dataset = InputIndex;
				Seed.Point = PointIndex;
			}
		}
	}
	if (Seeds.IsEmpty())
	{
		Log.Flush();
		return true;
	}

	TArray<PCGUtilsPaths::FShapeSource> Sources;
	Sources.Reserve(Shapes.Num());
	for (const UPCGUtilsPathShapeFactoryData* Shape : Shapes)
	{
		Sources.Add(Shape->MakeSource());
	}

	PCGUtilsPaths::FRunResult Result;
	const bool bFinished = PCGUtilsPaths::RunOnSeeds(Sources, Seeds, Settings->bOrientPointsAlongPath, !Settings->bDisableParallel,
		PCGUtilsPaths::FAlongPathOptions().MaxTotalPoints, Result, [Context]() { return CreatePathsShouldStop(Context); });
	for (const FText& Error : Result.Errors)
	{
		Log.Error(Error);
	}
	if (!bFinished)
	{
		Log.Flush();
		return true;
	}

	// Which target attributes cannot be copied because a path value takes the same name: found once per shape and data.
	const bool bSpline = Settings->OutputMode == EPCGUtilsPathOutputMode::Spline;
	TSet<FName> ReportedCollisions;
	static const TSet<FString> NoTags;

	for (const PCGUtilsPaths::FPlacement& Placement : Result.Placements)
	{
		const UPCGUtilsPathShapeFactoryData* Shape = Shapes[Placement.Shape];
		const PCGUtilsPaths::FSeed& Seed = Seeds[Placement.Copy];
		if (!Placement.bValid)
		{
			Log.Error(Seed.bAuthored
				? FText::Format(LOCTEXT("AuthoredFailed", "shape {0} ({1}): {2} It was skipped."), FText::AsNumber(Placement.Shape), Shape->ShapeName, Placement.Message)
				: FText::Format(LOCTEXT("PlacementFailed", "shape {0} ({1}) on Targets data {2}, point {3}: {4} That placement was skipped."),
					FText::AsNumber(Placement.Shape), Shape->ShapeName, FText::AsNumber(Seed.Dataset), FText::AsNumber(Seed.Point), Placement.Message));
			continue;
		}

		const FPCGTaggedData* TargetInput = Seed.bAuthored ? nullptr : &TargetInputs[Seed.Dataset];
		TArray<FName> WrittenNames;
		if (TargetInput && Settings->bCopyTargetAttributes)
		{
			Settings->Output.GetWrittenDataNames(Shape->PathData, Shape->Batch.bMultiPath, WrittenNames);
			Settings->Provenance.GetWrittenDataNames(WrittenNames);
		}

		for (int32 Member = 0; Member < Shape->Batch.Paths.Num(); ++Member)
		{
			PCGUtilsPaths::FEvaluatedPath& Path = Result.Paths[Placement.FirstResult + Member];
			UPCGData* Data = PCGUtilsPathWriter::WritePath(Context, Path, bSpline, Shape->Batch.bMultiPath, Settings->Output, Shape->PathData);
			if (!Data)
			{
				continue;
			}
			if (TargetInput && Settings->bCopyTargetAttributes)
			{
				if (FPCGMetadataDomain* OutDomain = PCGUtilsDataDomain::GetMutableDataDomain(Data))
				{
					// Copied onto a scratch data first, so a target attribute never overwrites a path value of the same name.
					const UPCGMetadata* TargetMetadata = TargetInput->Data->ConstMetadata();
					const FPCGMetadataDomain* TargetDomain = TargetMetadata ? TargetMetadata->GetConstMetadataDomain(PCGMetadataDomainID::Elements) : nullptr;
					TArray<FName> Names;
					TArray<EPCGMetadataTypes> Types;
					if (TargetDomain)
					{
						TargetDomain->GetAttributes(Names, Types);
					}
					TArray<FName> Kept;
					for (const FName Name : Names)
					{
						if (WrittenNames.Contains(Name))
						{
							if (!ReportedCollisions.Contains(Name))
							{
								ReportedCollisions.Add(Name);
								Log.Warning(FText::Format(LOCTEXT("TargetCollision",
									"the target attribute '{0}' has the same name as a path value this node writes, so it was not copied. Rename one of them (the path value's name is under Output)."),
									FText::FromName(Name)));
							}
						}
						else
						{
							Kept.Add(Name);
						}
					}
					if (Kept.Num() == Names.Num())
					{
						PCGUtilsDataDomain::CopyElementAttributes(TargetInput->Data, NAME_None, Seed.Point, *OutDomain);
					}
					else if (!Kept.IsEmpty())
					{
						UPCGParamData* Scratch = FPCGContext::NewObject_AnyThread<UPCGParamData>(Context);
						FPCGMetadataDomain* ScratchDomain = PCGUtilsDataDomain::GetMutableDataDomain(Scratch);
						if (ScratchDomain)
						{
							PCGUtilsDataDomain::CopyElementAttributes(TargetInput->Data, NAME_None, Seed.Point, *ScratchDomain);
							PCGUtilsDataDomain::CopyDataAttributes(Scratch, *OutDomain, WrittenNames);
						}
					}
				}
			}
			Settings->Provenance.Write(Data, Placement.Shape, Seed.Dataset, Seed.Point);
			CreatePathsEmit(Context, Data, TargetInput ? TargetInput->Tags : NoTags);
		}
	}

	Log.Flush();
	return true;
}

// ---------------------------------------------------------------------------------------------------------------
// Path | Create Along Path

UPCGUtilsCreatePathsAlongPathSettings::UPCGUtilsCreatePathsAlongPathSettings()
{
	Count.Constant = 4;
	Count.Attribute.Update(TEXT("@Data.Count"));
	Distance.Constant = 100.0;
	Distance.Attribute.Update(TEXT("@Data.Distance"));
	// A flat shape drawn in XY stands upright on the path: its Y up the path's Z, its face across the path.
	Orientation.AxisOrder = EPCGUtilsAxisOrder::XZY;
	Orientation.RotationConstruction = EPCGUtilsMakeRotAxis::YZ;
}

#if WITH_EDITOR
FText UPCGUtilsCreatePathsAlongPathSettings::GetDefaultNodeTitle() const
{
	return LOCTEXT("AlongTitle", "Path | Create Along Path");
}

FText UPCGUtilsCreatePathsAlongPathSettings::GetNodeTooltipText() const
{
	return LOCTEXT("AlongTooltip",
		"Repeats Path Shapes along target paths: windows round a tower, links along a chain, a pattern following a curve. "
		"Distribution decides how many copies there are and how much path each gets; the shape's Fitting decides whether a copy "
		"is stretched to fill that stretch or keeps its size. Copies are placed whole unless Allow Bending is on. Every path of "
		"every copy comes out as its own data.");
}

EPCGChangeType UPCGUtilsCreatePathsAlongPathSettings::GetChangeTypeForProperty(FPropertyChangedEvent& PropertyChangedEvent) const
{
	EPCGChangeType ChangeType = Super::GetChangeTypeForProperty(PropertyChangedEvent);
	if (PropertyChangedEvent.GetMemberPropertyName() == GET_MEMBER_NAME_CHECKED(UPCGUtilsCreatePathsAlongPathSettings, OutputMode))
	{
		ChangeType |= EPCGChangeType::Structural;
	}
	return ChangeType;
}
#endif

FString UPCGUtilsCreatePathsAlongPathSettings::GetAdditionalTitleInformation() const
{
	if (Distribution == EPCGUtilsAlongPathDistribution::FixedCount)
	{
		return Count.IsConstant() ? FString::Printf(TEXT("x%d"), Count.Constant) : TEXT("x@Data");
	}
	return Distance.IsConstant() ? FString::Printf(TEXT("every %s cm"), *FString::SanitizeFloat(Distance.Constant, 0)) : TEXT("every @Data");
}

TArray<FPCGPinProperties> UPCGUtilsCreatePathsAlongPathSettings::InputPinProperties() const
{
	TArray<FPCGPinProperties> Pins;
	Pins.Emplace_GetRef(PCGUtilsCreatePathsConstants::TargetPathsPin, EPCGDataType::Point | EPCGDataType::Spline, true, true,
		LOCTEXT("TargetPathsPinTooltip",
			"Paths to place copies along: point data with points in path order (an optional @Data Boolean, Target Closed Attribute Name, marks a closed one), or splines.")).SetRequiredPin();
	Pins.Add(PCGUtilsPathShapes::MakeShapesPin(LOCTEXT("AlongShapesPinTooltip",
		"Path Shapes to repeat along each target path. Each shape is distributed on its own, in connection order.")));
	return Pins;
}

TArray<FPCGPinProperties> UPCGUtilsCreatePathsAlongPathSettings::OutputPinProperties() const
{
	return CreatePathsOutputPins(OutputMode);
}

FPCGElementPtr UPCGUtilsCreatePathsAlongPathSettings::CreateElement() const
{
	return MakeShared<FPCGUtilsCreatePathsAlongPathElement>();
}

namespace
{
	/** Reads one target path into plain values. False, with the reason, when it cannot be a path. */
	bool CreatePathsReadTarget(const UPCGData* Data, const UPCGUtilsCreatePathsAlongPathSettings& Settings, int32 InputIndex,
		PCGUtilsPaths::FTargetPath& OutTarget, FText& OutError, FCreatePathsLog& Log)
	{
		const FName WidthName = CreatePathsStripDataPrefix(Settings.TargetWidthAttributeName);
		const FName HeightName = CreatePathsStripDataPrefix(Settings.TargetHeightAttributeName);
		OutTarget.DataWidth = Settings.TargetWidth;
		OutTarget.DataHeight = Settings.TargetHeight;

		auto ReadDataSize = [Data, InputIndex, &Log](FName Name, const FText& Label, double& OutValue)
		{
			if (Name.IsNone() || !CreatePathsHasAttribute(Data, PCGMetadataDomainID::Data, Name))
			{
				return;
			}
			double Value = 0.0;
			FText ReadError;
			if (!PCGUtilsInputShorthands::ReadDataDomainValue(Data, CreatePathsSelector(TEXT("@Data.") + Name.ToString()), Value, ReadError))
			{
				Log.Warning(FText::Format(LOCTEXT("SizeUnreadable", "Target path {0}: @Data.{1} ({2}) cannot be read as a number, so the node's own value is used: {3}"),
					FText::AsNumber(InputIndex), FText::FromName(Name), Label, ReadError));
				return;
			}
			OutValue = Value;
		};

		if (const UPCGSplineData* Spline = Cast<UPCGSplineData>(Data))
		{
			const FPCGSplineStruct& Struct = Spline->SplineStruct;
			OutTarget.bClosed = Spline->IsClosed();
			const int32 NumSegments = Struct.GetNumberOfSplineSegments();
			const float Tolerance = static_cast<float>(FMath::Square(FMath::Max(Settings.SplineTolerance, 1.e-3)));
			TArray<FVector> SegmentPoints;
			for (int32 Segment = 0; Segment < NumSegments; ++Segment)
			{
				SegmentPoints.Reset();
				Struct.ConvertSplineSegmentToPolyLine(Segment, ESplineCoordinateSpace::World, Tolerance, SegmentPoints);
				// Each segment starts where the last one ended; a closed spline's last segment ends on the first point.
				const int32 First = Segment == 0 ? 0 : 1;
				const int32 Last = (OutTarget.bClosed && Segment == NumSegments - 1) ? SegmentPoints.Num() - 1 : SegmentPoints.Num();
				for (int32 Index = First; Index < Last; ++Index)
				{
					const float Key = Struct.FindInputKeyOnSegmentClosestToWorldLocation(SegmentPoints[Index], Segment);
					OutTarget.Positions.Add(SegmentPoints[Index]);
					OutTarget.Ups.Add(Struct.GetQuaternionAtSplineInputKey(Key, ESplineCoordinateSpace::World).GetUpVector());
				}
			}
			ReadDataSize(WidthName, LOCTEXT("TargetWidthLabel", "Target Width Attribute Name"), OutTarget.DataWidth);
			ReadDataSize(HeightName, LOCTEXT("TargetHeightLabel", "Target Height Attribute Name"), OutTarget.DataHeight);
			return true;
		}

		const UPCGBasePointData* Points = Cast<UPCGBasePointData>(Data);
		if (!Points)
		{
			OutError = LOCTEXT("TargetNotPath", "it is neither point data nor a spline.");
			return false;
		}

		const FName ClosedName = CreatePathsStripDataPrefix(Settings.TargetClosedAttributeName);
		if (!ClosedName.IsNone() && CreatePathsHasAttribute(Data, PCGMetadataDomainID::Data, ClosedName))
		{
			FText ReadError;
			if (!PCGUtilsInputShorthands::ReadDataDomainValue(Data, CreatePathsSelector(TEXT("@Data.") + ClosedName.ToString()), OutTarget.bClosed, ReadError))
			{
				OutError = FText::Format(LOCTEXT("ClosedUnreadable", "@Data.{0} (Target Closed Attribute Name) is there but cannot be read as a Boolean: {1}"),
					FText::FromName(ClosedName), ReadError);
				return false;
			}
		}

		const int32 NumPoints = Points->GetNumPoints();
		const TConstPCGValueRange<FTransform> Transforms = Points->GetConstTransformValueRange();
		OutTarget.Positions.Reserve(NumPoints);
		OutTarget.Ups.Reserve(NumPoints);
		for (int32 Index = 0; Index < NumPoints; ++Index)
		{
			OutTarget.Positions.Add(Transforms[Index].GetLocation());
			OutTarget.Ups.Add(Transforms[Index].GetRotation().GetUpVector());
		}

		auto ReadPointSize = [Points, NumPoints, InputIndex, &Log](FName Name, const FText& Label, TArray<double>& OutValues) -> bool
		{
			if (Name.IsNone() || NumPoints < 1 || !CreatePathsHasAttribute(Points, PCGMetadataDomainID::Elements, Name))
			{
				return false;
			}
			const FPCGAttributePropertyInputSelector Selector = CreatePathsSelector(Name.ToString());
			const TUniquePtr<const IPCGAttributeAccessor> Accessor = PCGAttributeAccessorHelpers::CreateConstAccessor(Points, Selector, /*bQuiet=*/true);
			const TUniquePtr<const IPCGAttributeAccessorKeys> Keys = PCGAttributeAccessorHelpers::CreateConstKeys(Points, Selector);
			OutValues.SetNumZeroed(NumPoints);
			if (!Accessor || !Keys || Keys->GetNum() < NumPoints
				|| !Accessor->GetRange<double>(TArrayView<double>(OutValues), 0, *Keys, EPCGAttributeAccessorFlags::AllowBroadcastAndConstructible))
			{
				OutValues.Reset();
				Log.Warning(FText::Format(LOCTEXT("PointSizeUnreadable",
					"Target path {0}: the point attribute '{1}' ({2}) cannot be read as a number per point, so it was not used."),
					FText::AsNumber(InputIndex), FText::FromName(Name), Label));
				return false;
			}
			return true;
		};
		if (!ReadPointSize(WidthName, LOCTEXT("TargetWidthLabel2", "Target Width Attribute Name"), OutTarget.Widths))
		{
			ReadDataSize(WidthName, LOCTEXT("TargetWidthLabel3", "Target Width Attribute Name"), OutTarget.DataWidth);
		}
		if (!ReadPointSize(HeightName, LOCTEXT("TargetHeightLabel2", "Target Height Attribute Name"), OutTarget.Heights))
		{
			ReadDataSize(HeightName, LOCTEXT("TargetHeightLabel3", "Target Height Attribute Name"), OutTarget.DataHeight);
		}
		return true;
	}
}

bool FPCGUtilsCreatePathsAlongPathElement::ExecuteInternal(FPCGContext* Context) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPCGUtilsCreatePathsAlongPathElement::ExecuteInternal);
	check(Context);
	const UPCGUtilsCreatePathsAlongPathSettings* Settings = Context->GetInputSettings<UPCGUtilsCreatePathsAlongPathSettings>();
	check(Settings);

	FCreatePathsLog Log;
	Log.Context = Context;
	Log.NodeName = LOCTEXT("AlongName", "Path | Create Along Path");

	// Prepare: everything that touches PCG data happens here, on this thread. The passes after it see plain values only.
	TArray<TObjectPtr<const UPCGUtilsPathShapeFactoryData>> Shapes;
	if (!PCGUtilsPathShapes::GetInputShapes(Context, PCGUtilsPathShapeConstants::ShapesPin, Shapes))
	{
		return true;
	}
	CreatePathsWarnOutputNames(Log, Settings->Output, Settings->Provenance);

	FString OrientationError;
	if (!Settings->Orientation.Validate(OrientationError))
	{
		Log.Error(FText::FromString(OrientationError));
		return true;
	}

	const TArray<FPCGTaggedData> TargetInputs = Context->InputData.GetInputsByPin(PCGUtilsCreatePathsConstants::TargetPathsPin);
	const bool bFixedCount = Settings->Distribution == EPCGUtilsAlongPathDistribution::FixedCount;

	TArray<PCGUtilsPaths::FTargetPath> Targets;
	TArray<PCGUtilsPaths::FTargetAllocation> Allocations;
	TArray<int32> TargetInputIndices;
	Targets.Reserve(TargetInputs.Num());
	for (int32 InputIndex = 0; InputIndex < TargetInputs.Num(); ++InputIndex)
	{
		const UPCGData* Data = TargetInputs[InputIndex].Data;
		PCGUtilsPaths::FTargetPath Target;
		FText Error;
		if (!CreatePathsReadTarget(Data, *Settings, InputIndex, Target, Error, Log))
		{
			Log.Error(FText::Format(LOCTEXT("TargetUnreadable", "Target path {0}: {1} It was skipped."), FText::AsNumber(InputIndex), Error));
			continue;
		}

		PCGUtilsPaths::FTargetAllocation Allocation;
		if (bFixedCount)
		{
			int32 Value = 0;
			if (!Settings->Count.TryReadDataValue(Data, Value, Error, LOCTEXT("CountLabel", "Count"), InputIndex))
			{
				Log.Error(FText::Format(LOCTEXT("CountUnreadable", "{0} That target path was skipped."), Error));
				continue;
			}
			Allocation.Count = Value;
		}
		else
		{
			if (!Settings->Distance.TryReadDataValue(Data, Allocation.Distance, Error, LOCTEXT("DistanceLabel", "Distance"), InputIndex))
			{
				Log.Error(FText::Format(LOCTEXT("DistanceUnreadable", "{0} That target path was skipped."), Error));
				continue;
			}
		}
		Targets.Add(MoveTemp(Target));
		Allocations.Add(Allocation);
		TargetInputIndices.Add(InputIndex);
	}
	if (Targets.IsEmpty())
	{
		Log.Flush();
		return true;
	}

	TArray<PCGUtilsPaths::FShapeSource> Sources;
	Sources.Reserve(Shapes.Num());
	for (const UPCGUtilsPathShapeFactoryData* Shape : Shapes)
	{
		Sources.Add(Shape->MakeSource());
	}

	PCGUtilsPaths::FAlongPathOptions Options;
	Options.Distribution = bFixedCount ? PCGUtilsPaths::EDistribution::FixedCount : PCGUtilsPaths::EDistribution::FixedDistance;
	Options.bFitTargetLength = Settings->bFitTargetPathLength;
	Options.Orientation = Settings->Orientation;
	Options.bFixedZUp = Settings->bFixedZUp;
	Options.bAllowBending = Settings->bAllowBending;
	Options.bAllowSubdivision = Settings->bAllowBending && Settings->bAllowSubdivision;
	Options.ChordTolerance = Settings->ChordTolerance;
	Options.MaxSubdivisionDepth = Settings->MaxSubdivisionDepth;
	Options.bWriteFrames = Settings->bOrientPointsAlongPath;
	Options.bAllowParallel = !Settings->bDisableParallel;

	// The parallel passes. Nothing below this call and above the commit touches a UObject.
	PCGUtilsPaths::FRunResult Result;
	const bool bFinished = PCGUtilsPaths::RunAlongPath(Sources, Targets, Allocations, Options, Result, [Context]() { return CreatePathsShouldStop(Context); });
	{
		FScopeLock Lock(&GCreatePathsStatsLock);
		GCreatePathsLastAlongStats = Result.Stats;
	}
	for (const FText& Error : Result.Errors)
	{
		Log.Error(Error);
	}
	for (const FText& Warning : Result.Warnings)
	{
		Log.Warning(Warning);
	}
	if (!bFinished)
	{
		Log.Flush();
		return true;
	}

	// Commit: PCG data is made here, on this thread, in the order the placements were planned.
	const bool bSpline = Settings->OutputMode == EPCGUtilsPathOutputMode::Spline;
	for (const PCGUtilsPaths::FPlacement& Placement : Result.Placements)
	{
		const UPCGUtilsPathShapeFactoryData* Shape = Shapes[Placement.Shape];
		const int32 InputIndex = TargetInputIndices[Placement.Target];
		if (!Placement.bValid)
		{
			Log.Error(FText::Format(LOCTEXT("AlongPlacementFailed", "shape {0} ({1}) on target path {2}, copy {3}: {4} That copy was skipped."),
				FText::AsNumber(Placement.Shape), Shape->ShapeName, FText::AsNumber(InputIndex), FText::AsNumber(Placement.Copy), Placement.Message));
			continue;
		}
		if (!Placement.Message.IsEmpty())
		{
			Log.Warning(FText::Format(LOCTEXT("AlongPlacementWarning", "shape {0} ({1}) on target path {2}, copy {3}: {4}"),
				FText::AsNumber(Placement.Shape), Shape->ShapeName, FText::AsNumber(InputIndex), FText::AsNumber(Placement.Copy), Placement.Message));
		}
		for (int32 Member = 0; Member < Shape->Batch.Paths.Num(); ++Member)
		{
			UPCGData* Data = PCGUtilsPathWriter::WritePath(Context, Result.Paths[Placement.FirstResult + Member], bSpline, Shape->Batch.bMultiPath, Settings->Output, Shape->PathData);
			if (!Data)
			{
				continue;
			}
			Settings->Provenance.Write(Data, Placement.Shape, InputIndex, Placement.Copy);
			CreatePathsEmit(Context, Data, TargetInputs[InputIndex].Tags);
		}
	}

	Log.Flush();
	return true;
}

namespace PCGUtilsCreatePaths
{
	PCGUtilsPaths::FRunStats GetLastAlongPathStats()
	{
		FScopeLock Lock(&GCreatePathsStatsLock);
		return GCreatePathsLastAlongStats;
	}
}

#undef LOCTEXT_NAMESPACE
