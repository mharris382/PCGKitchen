// Copyright Max Harris

#include "BuilderAssembly/PCGUtilsBuilderAssemblyNodes.h"

#include "Data/PCGBasePointData.h"
#include "Data/PCGPointArrayData.h"
#include "PCGParamData.h"
#include "PCGPin.h"
#include "Metadata/PCGMetadata.h"

#define LOCTEXT_NAMESPACE "PCGUtilsBuilderAssemblyNodes"

// ---------------------------------------------------------------------------------------------------------------------
// Data | Branch On Data

#if WITH_EDITOR
FText UPCGUtilsBranchOnDataSettings::GetDefaultNodeTitle() const
{
	return LOCTEXT("BranchTitle", "Data | Branch On Data");
}

FText UPCGUtilsBranchOnDataSettings::GetNodeTooltipText() const
{
	return LOCTEXT("BranchTooltip", "Passes In to Has Data when anything arrives on Condition, and to No Data when nothing does. The nodes after the other output do not run.");
}
#endif

TArray<FPCGPinProperties> UPCGUtilsBranchOnDataSettings::InputPinProperties() const
{
	TArray<FPCGPinProperties> Pins;
	FPCGPinProperties& In = Pins.Emplace_GetRef(PCGPinConstants::DefaultInputLabel, EPCGDataType::Any);
	// Required, so a Branch On Data fed only by a switched-off output is switched off with it.
	In.SetRequiredPin();
#if WITH_EDITOR
	In.Tooltip = LOCTEXT("BranchInTooltip", "The data to pass on, unchanged, to one of the two outputs.");
#endif
	FPCGPinProperties& Condition = Pins.Emplace_GetRef(PCGUtilsBranchOnDataConstants::ConditionPin, EPCGDataType::Any);
#if WITH_EDITOR
	Condition.Tooltip = LOCTEXT("BranchConditionTooltip", "Anything here sends In to Has Data; nothing sends it to No Data. The data itself is not used.");
#endif
	return Pins;
}

TArray<FPCGPinProperties> UPCGUtilsBranchOnDataSettings::OutputPinProperties() const
{
	TArray<FPCGPinProperties> Pins;
	Pins.Emplace(PCGUtilsBranchOnDataConstants::HasDataPin, EPCGDataType::Any);
	Pins.Emplace(PCGUtilsBranchOnDataConstants::NoDataPin, EPCGDataType::Any);
	return Pins;
}

FPCGElementPtr UPCGUtilsBranchOnDataSettings::CreateElement() const
{
	return MakeShared<FPCGUtilsBranchOnDataElement>();
}

bool FPCGUtilsBranchOnDataElement::ExecuteInternal(FPCGContext* Context) const
{
	check(Context);
	const UPCGUtilsBranchOnDataSettings* Settings = Context->GetInputSettings<UPCGUtilsBranchOnDataSettings>();
	check(Settings);

	bool bHasData = false;
	for (const FPCGTaggedData& Condition : Context->InputData.GetInputsByPin(PCGUtilsBranchOnDataConstants::ConditionPin))
	{
		if (!Condition.Data)
		{
			continue;
		}
		if (Settings->bIgnoreEmptyData)
		{
			if (const UPCGBasePointData* Points = Cast<UPCGBasePointData>(Condition.Data))
			{
				if (Points->GetNumPoints() == 0) { continue; }
			}
			// Exactly an attribute set: classes derived from it (a Builder, say) carry their content outside the rows.
			else if (const UPCGParamData* Params = (Condition.Data->GetClass() == UPCGParamData::StaticClass() ? Cast<UPCGParamData>(Condition.Data) : nullptr))
			{
				if (!Params->ConstMetadata() || Params->ConstMetadata()->GetItemCountForChild() == 0) { continue; }
			}
		}
		bHasData = true;
		break;
	}

	const FName OutputPin = bHasData ? PCGUtilsBranchOnDataConstants::HasDataPin : PCGUtilsBranchOnDataConstants::NoDataPin;
	for (const FPCGTaggedData& Input : Context->InputData.GetInputsByPin(PCGPinConstants::DefaultInputLabel))
	{
		FPCGTaggedData& Output = Context->OutputData.TaggedData.Add_GetRef(Input);
		Output.Pin = OutputPin;
	}
	// Bit 0 is Has Data, bit 1 is No Data: the one not taken is switched off.
	Context->OutputData.InactiveOutputPinBitmask = bHasData ? 2 : 1;
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Builder | Target Frame

#if WITH_EDITOR
FText UPCGUtilsBuilderTargetFrameSettings::GetDefaultNodeTitle() const
{
	return LOCTEXT("FrameTitle", "Builder | Target Frame");
}

FText UPCGUtilsBuilderTargetFrameSettings::GetNodeTooltipText() const
{
	return LOCTEXT("FrameTooltip", "Splits target points into one Local and one Placement point each. Local is the target at the origin with no rotation, keeping its bounds and scale, to fit and combine parts in the target's own frame. Placement is the target where it was with scale one, to copy the finished part back onto.");
}
#endif

TArray<FPCGPinProperties> UPCGUtilsBuilderTargetFrameSettings::InputPinProperties() const
{
	TArray<FPCGPinProperties> Pins;
	FPCGPinProperties& Targets = Pins.Emplace_GetRef(PCGUtilsBuilderTargetFrameConstants::TargetsPin, EPCGDataType::Point);
	Targets.SetRequiredPin();
#if WITH_EDITOR
	Targets.Tooltip = LOCTEXT("FrameTargetsTooltip", "The target points (markers). Each point is one target.");
#endif
	return Pins;
}

TArray<FPCGPinProperties> UPCGUtilsBuilderTargetFrameSettings::OutputPinProperties() const
{
	TArray<FPCGPinProperties> Pins;
	FPCGPinProperties& Local = Pins.Emplace_GetRef(PCGUtilsBuilderTargetFrameConstants::LocalPin, EPCGDataType::Point);
#if WITH_EDITOR
	Local.Tooltip = LOCTEXT("FrameLocalTooltip", "One single-point dataset per target: the target at the origin with no rotation, with its bounds, scale and attributes.");
#endif
	FPCGPinProperties& Placement = Pins.Emplace_GetRef(PCGUtilsBuilderTargetFrameConstants::PlacementPin, EPCGDataType::Point);
#if WITH_EDITOR
	Placement.Tooltip = LOCTEXT("FramePlacementTooltip", "One single-point dataset per target, in the same order: the target's position and rotation with scale one, with its bounds and attributes.");
#endif
	return Pins;
}

FPCGElementPtr UPCGUtilsBuilderTargetFrameSettings::CreateElement() const
{
	return MakeShared<FPCGUtilsBuilderTargetFrameElement>();
}

bool FPCGUtilsBuilderTargetFrameElement::ExecuteInternal(FPCGContext* Context) const
{
	check(Context);
	TArray<FPCGTaggedData> LocalOutputs;
	TArray<FPCGTaggedData> PlacementOutputs;
	for (const FPCGTaggedData& Input : Context->InputData.GetInputsByPin(PCGUtilsBuilderTargetFrameConstants::TargetsPin))
	{
		const UPCGBasePointData* Source = Cast<UPCGBasePointData>(Input.Data);
		if (!Source)
		{
			continue;
		}
		const TConstPCGValueRange<FTransform> SourceTransforms = Source->GetConstTransformValueRange();
		for (int32 PointIndex = 0; PointIndex < Source->GetNumPoints(); ++PointIndex)
		{
			const auto MakeOne = [Context, Source, PointIndex, &Input](const FTransform& Transform, FName Pin, TArray<FPCGTaggedData>& Outputs)
			{
				// The input, cut down to this point: attributes (every domain), tags and native properties are kept.
				UPCGBasePointData* Out = FPCGContext::NewObject_AnyThread<UPCGPointArrayData>(Context);
				FPCGInitializeFromDataParams Params(Source);
				Params.bInheritSpatialData = true;
				Out->InitializeFromDataWithParams(Params);
				Out->SetNumPoints(1, /*bInitializeValues=*/false);
				Out->AllocateProperties(Source->GetAllocatedProperties() | EPCGPointNativeProperties::Transform);
				Source->CopyPointsTo(Out, PointIndex, 0, 1);
				Out->GetTransformValueRange()[0] = Transform;

				FPCGTaggedData& Output = Outputs.Add_GetRef(Input);
				Output.Data = Out;
				Output.Pin = Pin;
			};
			const FTransform& Target = SourceTransforms[PointIndex];
			MakeOne(FTransform(FQuat::Identity, FVector::ZeroVector, Target.GetScale3D()),
				PCGUtilsBuilderTargetFrameConstants::LocalPin, LocalOutputs);
			MakeOne(FTransform(Target.GetRotation(), Target.GetLocation(), FVector::OneVector),
				PCGUtilsBuilderTargetFrameConstants::PlacementPin, PlacementOutputs);
		}
	}
	Context->OutputData.TaggedData.Append(LocalOutputs);
	Context->OutputData.TaggedData.Append(PlacementOutputs);
	return true;
}

#undef LOCTEXT_NAMESPACE
