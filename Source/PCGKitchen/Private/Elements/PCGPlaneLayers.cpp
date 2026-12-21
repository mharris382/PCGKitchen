// Copyright Max Harris

#include "Elements/PCGPlaneLayers.h"

#include "Data/PCGBasePointData.h"
#include "Data/PCGPointArrayData.h"
#include "Helpers/PCGHelpers.h"
#include "PCGContext.h"
#include "PCGPin.h"
#include "PCGUtilsAttributeTargets.h"
#include "Utils/PCGLogErrors.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PCGPlaneLayers)

#define LOCTEXT_NAMESPACE "PCGPlaneLayers"

namespace PCGPlaneLayersPrivate
{
	const FText NodeName = LOCTEXT("NodeName", "Point | Plane Layers");

	void LogError(FPCGContext* Context, const FText& Message)
	{
		PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("ErrorFormat", "{0}: {1}"), NodeName, Message), Context);
	}

	/** One output attribute, resolved on the output data; false (and an error naming the setting) when it cannot be written. */
	bool ResolveTarget(FPCGContext* Context, UPCGData& Output, FName Name, const TCHAR* SettingLabel,
		PCGUtilsAttributeTargets::FResolvedTarget& OutTarget)
	{
		FText Message;
		if (Name.IsNone())
		{
			LogError(Context, FText::Format(LOCTEXT("NameNone", "{0} is None. Name the attribute or turn that output off."),
				FText::FromString(SettingLabel)));
			return false;
		}
		if (!PCGUtilsAttributeTargets::Resolve(Output, Name, SettingLabel, OutTarget, Message))
		{
			LogError(Context, Message);
			return false;
		}
		if (OutTarget.IsDataDomain())
		{
			LogError(Context, FText::Format(LOCTEXT("DataDomain",
				"{0} is '{1}', but the value differs per plane; expected a point attribute name without a domain prefix."),
				FText::FromString(SettingLabel), FText::FromName(Name)));
			return false;
		}
		return true;
	}

	/** The box's eight corners. */
	void Corners(const FBox& Box, FVector (&Out)[8])
	{
		for (int32 Index = 0; Index < 8; ++Index)
		{
			Out[Index] = FVector(Index & 1 ? Box.Max.X : Box.Min.X, Index & 2 ? Box.Max.Y : Box.Min.Y, Index & 4 ? Box.Max.Z : Box.Min.Z);
		}
	}
}

TArray<FPCGPinProperties> UPCGPlaneLayersSettings::InputPinProperties() const
{
	FPCGPinProperties Pin(PCGPinConstants::DefaultInputLabel, EPCGDataType::Point);
	Pin.SetRequiredPin();
#if WITH_EDITOR
	Pin.Tooltip = LOCTEXT("InTip",
		"Points whose boxes the planes are measured on: each point's location, rotation and bounds. For a mesh, DynMesh | To "
		"Bounds gives one.");
#endif
	return {Pin};
}

TArray<FPCGPinProperties> UPCGPlaneLayersSettings::OutputPinProperties() const
{
	FPCGPinProperties Pin(PCGPinConstants::DefaultOutputLabel, EPCGDataType::Point);
#if WITH_EDITOR
	Pin.Tooltip = LOCTEXT("OutTip",
		"Count planes per input point, one point data per input. Each plane's local Z is its normal; it keeps its source "
		"point's attributes and tags.");
#endif
	return {Pin};
}

#if WITH_EDITOR
FText UPCGPlaneLayersSettings::GetDefaultNodeTitle() const
{
	return PCGPlaneLayersPrivate::NodeName;
}

FText UPCGPlaneLayersSettings::GetNodeTooltipText() const
{
	return LOCTEXT("Tooltip",
		"Parallel planes through each point's box, as points. Count planes run along Axis from Start to End, both included; "
		"Start and End are fractions of the box along Axis plus cm offsets, or End a fixed length past Start - the planar "
		"fitting Linear Gradient, Selector | By Plane and the cut nodes share, so the same numbers land in the same place. "
		"Each plane's local Z is its normal. Tilt, jitter or remove them, then cut with Fracture | Planar (Explicit) or "
		"DynMesh | Plane Slice (Points).");
}

FString UPCGPlaneLayersSettings::GetAdditionalTitleInformation() const
{
	return FString::Printf(TEXT("%d plane%s"), Count, Count == 1 ? TEXT("") : TEXT("s"));
}
#endif

FPCGElementPtr UPCGPlaneLayersSettings::CreateElement() const
{
	return MakeShared<FPCGPlaneLayersElement>();
}

bool FPCGPlaneLayersElement::ExecuteInternal(FPCGContext* Context) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPCGPlaneLayersElement::ExecuteInternal);
	using namespace PCGPlaneLayersPrivate;
	const UPCGPlaneLayersSettings* Settings = Context->GetInputSettings<UPCGPlaneLayersSettings>();
	check(Settings);

	if (Settings->Count < 1)
	{
		LogError(Context, FText::Format(LOCTEXT("Count", "Count is {0}; it must be 1 or more."), FText::AsNumber(Settings->Count)));
		return true;
	}
	FText Message;
	FVector Normal;
	if (!PCGUtilsPlanarFitting::ValidateAxis(Settings->Range.Axis, LOCTEXT("AxisName", "Axis"), Message))
	{
		LogError(Context, Message);
		return true;
	}
	PCGUtilsPlanarFitting::NormalizeAxis(Settings->Range.Axis, Normal);
	const int32 Count = Settings->Count;

	const TArray<FPCGTaggedData> Inputs = Context->InputData.GetInputsByPin(PCGPinConstants::DefaultInputLabel);
	for (int32 InputIndex = 0; InputIndex < Inputs.Num(); ++InputIndex)
	{
		const FPCGTaggedData& Input = Inputs[InputIndex];
		const UPCGBasePointData* InPoints = Cast<const UPCGBasePointData>(Input.Data);
		if (!InPoints)
		{
			LogError(Context, FText::Format(LOCTEXT("NotPoints", "input {0} is {1}, expected point data. It has no output."),
				FText::AsNumber(InputIndex), FText::FromString(Input.Data ? Input.Data->GetClass()->GetName() : TEXT("null"))));
			continue;
		}
		const int32 NumIn = InPoints->GetNumPoints();
		const TConstPCGValueRange<FTransform> InTransforms = InPoints->GetConstTransformValueRange();
		const TConstPCGValueRange<FVector> InMins = InPoints->GetConstBoundsMinValueRange();
		const TConstPCGValueRange<FVector> InMaxs = InPoints->GetConstBoundsMaxValueRange();

		// Every point checked before anything is written: one bad point is named, and the input has no output.
		bool bInputValid = true;
		for (int32 Point = 0; Point < NumIn && bInputValid; ++Point)
		{
			for (int32 Axis = 0; Axis < 3; ++Axis)
			{
				if (InMins[Point][Axis] > InMaxs[Point][Axis])
				{
					const TCHAR* AxisName = Axis == 0 ? TEXT("X") : Axis == 1 ? TEXT("Y") : TEXT("Z");
					LogError(Context, FText::Format(LOCTEXT("InvertedBounds",
						"input {0}, point {1}: BoundsMin.{2} is {3}, above BoundsMax.{2} ({4}); the box is inverted. The input has no output."),
						FText::AsNumber(InputIndex), FText::AsNumber(Point), FText::FromString(AxisName),
						FText::AsNumber(InMins[Point][Axis]), FText::AsNumber(InMaxs[Point][Axis])));
					bInputValid = false;
					break;
				}
			}
		}
		if (!bInputValid)
		{
			continue;
		}

		// Where each point's planes go, in the space its box is measured in, and that space's frame.
		struct FResolved
		{
			FTransform Frame = FTransform::Identity;
			FVector Corners[8];
			FVector Centre = FVector::ZeroVector;
			PCGUtilsPlanarFitting::FSpan Span;
			double Start = 0.0;
			double End = 0.0;
		};
		TArray<FResolved> Resolved;
		Resolved.SetNum(NumIn);
		for (int32 Point = 0; Point < NumIn && bInputValid; ++Point)
		{
			FResolved& Out = Resolved[Point];
			const FTransform& Transform = InTransforms[Point];
			FVector Local[8];
			Corners(FBox(InMins[Point], InMaxs[Point]), Local);
			if (Settings->bWorldAxis)
			{
				// The box as it stands in the world; the planes are built in world space.
				for (int32 Corner = 0; Corner < 8; ++Corner)
				{
					Out.Corners[Corner] = Transform.TransformPosition(Local[Corner]);
				}
			}
			else
			{
				// The point's rotation and location, with its scale folded into the box so offsets stay in cm.
				Out.Frame = FTransform(Transform.GetRotation(), Transform.GetLocation());
				for (int32 Corner = 0; Corner < 8; ++Corner)
				{
					Out.Corners[Corner] = Local[Corner] * Transform.GetScale3D();
				}
			}
			FBox Measured(ForceInit);
			for (const FVector& Corner : Out.Corners)
			{
				Measured += Corner;
			}
			Out.Centre = Measured.GetCenter();
			Out.Span = PCGUtilsPlanarFitting::ProjectPoints(Out.Corners, Normal);
			PCGUtilsPlanarFitting::ResolveRange(Out.Span, Settings->Range.Start, Settings->Range.End, Out.Start, Out.End);
			if (Count > 1 && !PCGUtilsPlanarFitting::ValidateRange(Out.Start, Out.End, Message))
			{
				LogError(Context, FText::Format(LOCTEXT("PointRange", "input {0}, point {1}: {2} The input has no output."),
					FText::AsNumber(InputIndex), FText::AsNumber(Point), Message));
				bInputValid = false;
			}
		}
		if (!bInputValid)
		{
			continue;
		}

		UPCGBasePointData* OutPoints = FPCGContext::NewObject_AnyThread<UPCGPointArrayData>(Context);
		OutPoints->InitializeFromDataWithParams(FPCGInitializeFromDataParams(InPoints));
		FPCGTaggedData& Output = Context->OutputData.TaggedData.Emplace_GetRef(Input);
		Output.Pin = PCGPinConstants::DefaultOutputLabel;
		Output.Data = OutPoints;
		const int32 NumOut = NumIn * Count;
		if (NumOut == 0)
		{
			continue;
		}

		OutPoints->SetNumPoints(NumOut, /*bInitializeValues=*/false);
		OutPoints->AllocateProperties(InPoints->GetAllocatedProperties() | EPCGPointNativeProperties::Transform
			| EPCGPointNativeProperties::Seed | EPCGPointNativeProperties::BoundsMin | EPCGPointNativeProperties::BoundsMax
			| EPCGPointNativeProperties::MetadataEntry);
		// Each plane starts as a copy of its source point (colour, density, steepness, attributes), then is placed.
		TArray<int32> ReadIndices, WriteIndices;
		ReadIndices.SetNumUninitialized(NumOut);
		WriteIndices.SetNumUninitialized(NumOut);
		for (int32 Out = 0; Out < NumOut; ++Out)
		{
			ReadIndices[Out] = Out / Count;
			WriteIndices[Out] = Out;
		}
		InPoints->CopyPropertiesTo(OutPoints, ReadIndices, WriteIndices, EPCGPointNativeProperties::All);

		TArray<int32> Indices;
		TArray<double> Fractions;
		TArray<double> Distances;
		Indices.SetNumUninitialized(NumOut);
		Fractions.SetNumUninitialized(NumOut);
		Distances.SetNumUninitialized(NumOut);
		{
			auto Transforms = OutPoints->GetTransformValueRange();
			auto Seeds = OutPoints->GetSeedValueRange();
			auto Mins = OutPoints->GetBoundsMinValueRange();
			auto Maxs = OutPoints->GetBoundsMaxValueRange();
			for (int32 Point = 0; Point < NumIn; ++Point)
			{
				const FResolved& Source = Resolved[Point];
				const int32 SourceSeed = Seeds[Point * Count];
				for (int32 Layer = 0; Layer < Count; ++Layer)
				{
					const int32 Out = Point * Count + Layer;
					const double Distance = PCGUtilsPlanarFitting::Interpolate(Source.Start, Source.End, Layer, Count);
					const FTransform Plane = PCGUtilsPlanarFitting::MakePlaneFrame(Normal, Distance, Source.Centre);
					// The plane's bounds: the slice of the box it crosses, flat along its normal.
					FBox Slice(ForceInit);
					for (const FVector& Corner : Source.Corners)
					{
						Slice += Plane.InverseTransformPosition(Corner);
					}
					Transforms[Out] = Plane * Source.Frame;
					Mins[Out] = FVector(Slice.Min.X, Slice.Min.Y, 0.0);
					Maxs[Out] = FVector(Slice.Max.X, Slice.Max.Y, 0.0);
					Seeds[Out] = PCGHelpers::ComputeSeed(SourceSeed, Layer);
					Indices[Out] = Layer;
					Fractions[Out] = PCGUtilsPlanarFitting::LayerFraction(Layer, Count);
					Distances[Out] = Distance - Source.Span.Low;
				}
			}
		}

		PCGUtilsAttributeTargets::FResolvedTarget IndexTarget, FractionTarget, DistanceTarget;
		const bool bIndex = Settings->bWritePlaneIndex
			&& ResolveTarget(Context, *OutPoints, Settings->PlaneIndexAttribute, TEXT("Plane Index Attribute"), IndexTarget);
		const bool bFraction = Settings->bWritePlaneFraction
			&& ResolveTarget(Context, *OutPoints, Settings->PlaneFractionAttribute, TEXT("Plane Fraction Attribute"), FractionTarget);
		const bool bDistance = Settings->bWritePlaneDistance
			&& ResolveTarget(Context, *OutPoints, Settings->PlaneDistanceAttribute, TEXT("Plane Distance Attribute"), DistanceTarget);
		if (!bIndex && !bFraction && !bDistance)
		{
			continue;
		}

		// The planes share their source point's entry; give each its own, parented to it, before writing per-plane values.
		auto Entries = OutPoints->GetMetadataEntryValueRange();
		TArray<int64*> EntryPointers;
		EntryPointers.SetNumUninitialized(NumOut);
		for (int32 Out = 0; Out < NumOut; ++Out)
		{
			EntryPointers[Out] = &Entries[Out];
		}
		OutPoints->MutableMetadata()->AddEntriesInPlace(EntryPointers);

		if (bIndex)
		{
			IndexTarget.Domain->DeleteAttribute(IndexTarget.AttributeName);
			IndexTarget.Domain->CreateAttribute<int32>(IndexTarget.AttributeName, 0, false, true)->SetValues(Entries, Indices);
		}
		if (bFraction)
		{
			FractionTarget.Domain->DeleteAttribute(FractionTarget.AttributeName);
			FractionTarget.Domain->CreateAttribute<double>(FractionTarget.AttributeName, 0.0, true, true)->SetValues(Entries, Fractions);
		}
		if (bDistance)
		{
			DistanceTarget.Domain->DeleteAttribute(DistanceTarget.AttributeName);
			DistanceTarget.Domain->CreateAttribute<double>(DistanceTarget.AttributeName, 0.0, true, true)->SetValues(Entries, Distances);
		}
	}
	return true;
}

#undef LOCTEXT_NAMESPACE
