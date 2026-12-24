// Copyright Max Harris

#include "Elements/Creation/PrimitiveBuilder/PCGUtilsPathShapeBuilder.h"

#include "Data/PCGDynamicMeshData.h"
#include "Data/PCGPointArrayData.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/MeshTransforms.h"
#include "DynamicMeshEditor.h"
#include "Elements/Creation/PCGDynMeshExtrudeAlongPath.h"
#include "Elements/Creation/PCGDynMeshPathToMesh.h"
#include "Elements/Creation/PrimitiveBuilder/PCGDynMeshSourcePrimitive.h"
#include "Helpers/PCGUtilsDataDomainHelpers.h"
#include "Details/PCGUtilsInputShorthands.h"
#include "PCGUtilsSettingsBase.h"
#include "Helpers/PCGUtilsParallelInputs.h"
#include "Metadata/PCGMetadata.h"
#include "Misc/ScopeExit.h"
#include "Paths/PCGUtilsPathShapeFactory.h"
#include "Paths/PCGUtilsPathWriter.h"
#include "PCGContext.h"
#include "PCGPin.h"
#include "UDynamicMesh.h"
#include "Utils/PCGLogErrors.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PCGUtilsPathShapeBuilder)

#define LOCTEXT_NAMESPACE "PCGUtilsPathShapeBuilder"

namespace
{
	const FString PathShapeBuilderHoleTag = TEXT("PCGUtilsPathShapeHole");
	const FName PathShapeBuilderFrameName = TEXT("MeshTransform");

	FText PathShapeBuilderTitle(EPCGUtilsPathShapeBuilderMode Mode)
	{
		return Mode == EPCGUtilsPathShapeBuilderMode::Fill
			? LOCTEXT("FillTitle", "Builder | Path Fill")
			: LOCTEXT("SweepTitle", "Builder | Path Sweep");
	}

	void PathShapeBuilderError(FPCGContext* Context, EPCGUtilsPathShapeBuilderMode Mode, const FText& Message)
	{
		PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("Prefixed", "{0}: {1}"), PathShapeBuilderTitle(Mode), Message), Context);
	}

	/** Appends every DynMesh in Outputs to OutMesh, each moved by its @Data frame when it carries one. */
	void PathShapeBuilderGather(const FPCGDataCollection& Outputs, bool bApplyFrame, UE::Geometry::FDynamicMesh3& OutMesh, TArray<TObjectPtr<UMaterialInterface>>& OutMaterials)
	{
		using namespace UE::Geometry;
		for (const FPCGTaggedData& Output : Outputs.TaggedData)
		{
			const UPCGDynamicMeshData* Data = Cast<const UPCGDynamicMeshData>(Output.Data);
			const UDynamicMesh* Source = Data ? Data->GetDynamicMesh() : nullptr;
			if (Output.Pin != PCGPinConstants::DefaultOutputLabel || !Source || !Source->GetMeshPtr() || Source->GetMeshPtr()->TriangleCount() == 0)
			{
				continue;
			}
			FDynamicMesh3 Copy(*Source->GetMeshPtr());
			if (bApplyFrame)
			{
				FPCGAttributePropertyInputSelector Selector;
				Selector.Update(TEXT("@Data.") + PathShapeBuilderFrameName.ToString());
				FTransform Frame;
				FText ReadError;
				if (PCGUtilsInputShorthands::ReadDataDomainValue(Data, Selector, Frame, ReadError))
				{
					MeshTransforms::ApplyTransform(Copy, (FTransformSRT3d)Frame, true);
				}
			}
			if (OutMaterials.IsEmpty())
			{
				OutMaterials = Data->GetMaterials();
			}
			if (OutMesh.TriangleCount() == 0)
			{
				OutMesh = MoveTemp(Copy);
			}
			else
			{
				OutMesh.EnableMatchingAttributes(Copy);
				FMeshIndexMappings Mappings;
				FDynamicMeshEditor(&OutMesh).AppendMesh(&Copy, Mappings);
			}
		}
	}
}

#if WITH_EDITOR
FText UPCGUtilsPathShapeBuilderSettings::GetDefaultNodeTitle() const
{
	return PathShapeBuilderTitle(Mode);
}

FText UPCGUtilsPathShapeBuilderSettings::GetNodeTooltipText() const
{
	return LOCTEXT("Tooltip",
		"A Path Shape as a Builder, with no path data to wire in between. Sweep runs a section along every path of the shape "
		"(a cord, a knot, a braid); Fill fills its closed paths and cuts its hole paths (a plate, a star, an emblem). The mesh "
		"is the one DynMesh | Extrude Along Path or DynMesh | Path To Mesh would make from the same paths, and from here on "
		"it is an ordinary Builder: fit it to seeds, refit it, use it in a Boolean.");
}

TArray<FPCGPreConfiguredSettingsInfo> UPCGUtilsPathShapeBuilderSettings::GetPreconfiguredInfo() const
{
	return PCGUtilsPaletteSearch::WithClassKeywords(this, {
		{0, PathShapeBuilderTitle(EPCGUtilsPathShapeBuilderMode::Sweep),
			LOCTEXT("SweepEntryTooltip", "A Path Shape swept with a round or many-sided section, as a Builder: a cord round a handle, a torus knot, a braid.")},
		{1, PathShapeBuilderTitle(EPCGUtilsPathShapeBuilderMode::Fill),
			LOCTEXT("FillEntryTooltip", "A Path Shape filled and given a thickness, as a Builder: a star, a plate, an emblem traced from an image, holes cut out.")}
	});
}

void UPCGUtilsPathShapeBuilderSettings::ApplyPreconfiguredSettings(const FPCGPreConfiguredSettingsInfo& PreconfiguredInfo)
{
	Mode = PreconfiguredInfo.PreconfiguredIndex == 1 ? EPCGUtilsPathShapeBuilderMode::Fill : EPCGUtilsPathShapeBuilderMode::Sweep;
}
#endif

FName UPCGUtilsPathShapeBuilderSettings::GetOutputSourcePin() const
{
	return PCGUtilsPathShapeConstants::ShapesPin;
}

TArray<FPCGPinProperties> UPCGUtilsPathShapeBuilderSettings::InputPinProperties() const
{
	TArray<FPCGPinProperties> Pins;
	Pins.Add(PCGUtilsPathShapes::MakeShapesPin(LOCTEXT("ShapesPinTooltip",
		"The Path Shapes to turn into Builders (Path Shape | Circle, Spiral, Torus Knot, Image...). One Builder comes out per shape, in order; a shape of several paths makes one mesh.")));
	Pins.Append(Super::InputPinProperties());
	return Pins;
}

UPCGUtilsDynMeshFactoryData* UPCGUtilsPathShapeBuilderSettings::CreateFactory(FPCGContext* InContext, UPCGUtilsDynMeshFactoryData* InFactory) const
{
	TArray<UPCGUtilsFactoryData*> Factories;
	CreateFactoriesBase(InContext, Factories);
	return Factories.IsEmpty() ? nullptr : Cast<UPCGUtilsDynMeshFactoryData>(Factories[0]);
}

void UPCGUtilsPathShapeBuilderSettings::CreateFactoriesBase(FPCGContext* InContext, TArray<UPCGUtilsFactoryData*>& OutFactories) const
{
	check(InContext);
	const bool bFill = Mode == EPCGUtilsPathShapeBuilderMode::Fill;

	TArray<TObjectPtr<const UPCGUtilsPathShapeFactoryData>> Shapes;
	if (!PCGUtilsPathShapes::GetInputShapes(InContext, PCGUtilsPathShapeConstants::ShapesPin, Shapes))
	{
		return;
	}
	if (!bFill && !(SectionWidth > 0.0))
	{
		PathShapeBuilderError(InContext, Mode, FText::Format(LOCTEXT("BadWidth", "Section Width is {0}; it must be greater than 0."), FText::AsNumber(SectionWidth)));
		return;
	}
	if (!bFill && !(SectionHeight > 0.0))
	{
		PathShapeBuilderError(InContext, Mode, FText::Format(LOCTEXT("BadHeight", "Section Height is {0}; it must be greater than 0."), FText::AsNumber(SectionHeight)));
		return;
	}
	if (!bFill && SectionSides < 3)
	{
		PathShapeBuilderError(InContext, Mode, FText::Format(LOCTEXT("BadSides", "Section Sides is {0}; it must be at least 3."), FText::AsNumber(SectionSides)));
		return;
	}
	if (bFill && Thickness < 0.0)
	{
		PathShapeBuilderError(InContext, Mode, FText::Format(LOCTEXT("BadThickness", "Thickness is {0}; it must be 0 or more."), FText::AsNumber(Thickness)));
		return;
	}

	// Paths are written with the plain contract, in the shape's own space: no sizes, since the size is given below as a constant.
	FPCGUtilsPathOutputSettings PathOutput;
	PathOutput.SizeOutput = EPCGUtilsPathSizeOutput::PathSettings;
	PathOutput.PathSettings = FGetPathElementSettingsConfiguration();
	PathOutput.PathSettings.bExtractPathName = false;
	PathOutput.PathSettings.bExtractProcessPathGraph = false;
	PathOutput.PathSettings.bExtractGroup = false;
	PathOutput.PathSettings.bExtractDensity = false;
	PathOutput.PathSettings.bExtractColor = false;
	PathOutput.PathSettings.bExtractHeight = false;
	PathOutput.PathSettings.bExtractWidth = false;

	TArray<UPCGUtilsFactoryData*> Made;
	for (int32 ShapeIndex = 0; ShapeIndex < Shapes.Num(); ++ShapeIndex)
	{
		const UPCGUtilsPathShapeFactoryData* Shape = Shapes[ShapeIndex];

		// The mesh nodes read Context->InputData and write Context->OutputData: lend them a scratch pair for the call.
		FPCGDataCollection ScratchInput;
		FPCGDataCollection ScratchOutput;
		int32 NumUsable = 0;
		for (const PCGUtilsPaths::FEvaluatedPath& Source : Shape->Batch.Paths)
		{
			if (bFill && !Source.bClosed)
			{
				continue;
			}
			PCGUtilsPaths::FEvaluatedPath Path = Source;
			UPCGData* PathData = PCGUtilsPathWriter::WritePath(InContext, Path, /*bSpline=*/false, Shape->Batch.bMultiPath, PathOutput, Shape->PathData);
			if (!PathData)
			{
				continue;
			}
			FPCGTaggedData& Input = ScratchInput.TaggedData.Emplace_GetRef();
			Input.Data = PathData;
			Input.Pin = bFill ? PCGPinConstants::DefaultInputLabel : PCGDynMeshExtrudeAlongPathConstants::PathsPin;
			if (bFill && Source.bIsHole)
			{
				Input.Tags.Add(PathShapeBuilderHoleTag);
			}
			else
			{
				++NumUsable;
			}
		}
		if (NumUsable == 0)
		{
			PathShapeBuilderError(InContext, Mode, bFill
				? FText::Format(LOCTEXT("NoClosedPath", "shape {0} ({1}) has no closed path to fill. Fill needs a closed path; sweep an open one."),
					FText::AsNumber(ShapeIndex), Shape->ShapeName)
				: FText::Format(LOCTEXT("NoPath", "shape {0} ({1}) has no path."), FText::AsNumber(ShapeIndex), Shape->ShapeName));
			return;
		}

		bool bRan = false;
		{
			Swap(InContext->InputData, ScratchInput);
			Swap(InContext->OutputData, ScratchOutput);
			ON_SCOPE_EXIT
			{
				Swap(InContext->InputData, ScratchInput);
				Swap(InContext->OutputData, ScratchOutput);
			};

			if (bFill)
			{
				UPCGDynMeshPathToMeshSettings* Fill = PCGUtilsAsyncObjects::NewObject<UPCGDynMeshPathToMeshSettings>(InContext);
				Fill->bConvertWorldToLocal = false;
				Fill->bUseTransformAttribute = false;
				Fill->MeshTransformAttributeName = PathShapeBuilderFrameName;
				Fill->bHasHolePaths = true;
				Fill->HolePathTag = PathShapeBuilderHoleTag;
				Fill->bCopyDataAttributes = false;
				Fill->Thickness.Input = EPCGUtilsInputValueType::Constant;
				Fill->Thickness.Constant = Shape->PathData.bHasPathHeight ? FMath::Max<double>(Shape->PathData.Height, 0.0) : Thickness;
				bRan = FPCGDynMeshPathToMeshElement::Run(InContext, Fill);
			}
			else
			{
				// The section: a regular polygon in the profile's YZ plane, one unit across. Fit To Width/Height sizes it.
				TArray<FPCGPathPoint> ProfilePoints;
				ProfilePoints.SetNum(SectionSides);
				const double Start = FMath::DegreesToRadians(SectionAngle);
				for (int32 Side = 0; Side < SectionSides; ++Side)
				{
					const double Angle = Start + 2.0 * UE_DOUBLE_PI * Side / SectionSides;
					FPCGPathPoint& Point = ProfilePoints[Side];
					Point.Transform = FTransform(FVector(0.0, 0.5 * FMath::Cos(Angle), 0.5 * FMath::Sin(Angle)));
					Point.ArriveTangent = FVector::ZeroVector;
					Point.LeaveTangent = FVector::ZeroVector;
				}
				UPCGData* Profile = PCGUtilsPathWriter::CreatePathData(InContext, ProfilePoints, /*bSpline=*/false, /*bLinear=*/true, /*bClosed=*/true, nullptr, NAME_None, NAME_None);
				FPCGTaggedData& ProfileInput = InContext->InputData.TaggedData.Emplace_GetRef();
				ProfileInput.Data = Profile;
				ProfileInput.Pin = PCGDynMeshExtrudeAlongPathConstants::ProfilePin;

				UPCGDynMeshExtrudeAlongPathSettings* Sweep = PCGUtilsAsyncObjects::NewObject<UPCGDynMeshExtrudeAlongPathSettings>(InContext);
				Sweep->bConvertWorldToLocal = false;
				Sweep->Source = EPCGUtilsDynMeshExtrudeAlongPathSource::Profile;
				Sweep->Sizing = EPCGUtilsDynMeshExtrudeAlongPathSizing::FitToSize;
				Sweep->Width.Input = EPCGUtilsInputValueType::Constant;
				Sweep->Width.Constant = Shape->PathData.bHasPathWidth && Shape->PathData.PathWidth > 0.f ? Shape->PathData.PathWidth : SectionWidth;
				Sweep->Height.Input = EPCGUtilsInputValueType::Constant;
				Sweep->Height.Constant = Shape->PathData.bHasPathHeight && Shape->PathData.Height > 0.f ? Shape->PathData.Height : SectionHeight;
				Sweep->bCapEnds = bCapEnds;
				Sweep->HardEdgeAngle = HardEdgeAngle;
				Sweep->bCopyDataAttributes = false;
				Sweep->bWriteMeshID = false;
				Sweep->bKeepWorldSize = false;
				bRan = FPCGDynMeshExtrudeAlongPathElement::Run(InContext, Sweep);
			}
		}

		UE::Geometry::FDynamicMesh3 Mesh;
		TArray<TObjectPtr<UMaterialInterface>> Materials;
		if (bRan)
		{
			PathShapeBuilderGather(ScratchOutput, /*bApplyFrame=*/bFill, Mesh, Materials);
		}
		if (Mesh.TriangleCount() == 0)
		{
			PathShapeBuilderError(InContext, Mode, FText::Format(LOCTEXT("NoMesh",
				"shape {0} ({1}) made no mesh; the message above from the mesh step says why. No Builder was made."),
				FText::AsNumber(ShapeIndex), Shape->ShapeName));
			return;
		}

		UPCGDynamicMeshData* MeshData = PCGUtilsAsyncObjects::NewObject<UPCGDynamicMeshData>(InContext);
		MeshData->Initialize(MoveTemp(Mesh), Materials);
		UPCGPrimitiveBuilderFactoryData* Factory = PCGUtilsDynMeshSourceBuilder::Make(InContext, MeshData, bUseShapeFitting ? Shape->Fitting : Fitting);
		if (!Factory)
		{
			return;
		}
		PCGUtilsDataDomain::InheritDataAttributes(Shape, Factory);
		UPCGUtilsDynMeshFactoryData* Result = UPCGUtilsDynMeshFactoryProviderSettings::CreateFactory(InContext, Factory);
		if (!Result)
		{
			return;
		}
		Made.Add(Result);
	}
	// All or nothing, so outputs always line up with inputs.
	OutFactories.Append(Made);
}

#undef LOCTEXT_NAMESPACE
