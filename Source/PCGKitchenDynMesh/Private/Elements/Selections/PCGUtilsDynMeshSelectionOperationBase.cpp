// Copyright Max Harris

#include "Elements/Selections/PCGUtilsDynMeshSelectionOperationBase.h"
#include "PCGUtilsSettingsBase.h"
#include "Helpers/PCGUtilsParallelInputs.h"

#include "Data/PCGDynamicMeshData.h"
#include "Data/PCGDynamicMeshSelectionData.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "Factories/PCGUtilsDynMeshFactories.h"
#include "Factories/PCGUtilsDynMeshFactoryData.h"
#include "Factories/PCGUtilsDynMeshResultSelectionFactory.h"
#include "Factories/PCGUtilsDynMeshSelectionFactory.h"
#include "PCGContext.h"
#include "PCGPin.h"
#include "PCGNode.h"
#include "UDynamicMesh.h"
#include "Utils/PCGLogErrors.h"

#define LOCTEXT_NAMESPACE "PCGUtilsDynMeshSelectionOperationBase"

#if WITH_EDITOR
TArray<FPCGPreConfiguredSettingsInfo> UPCGUtilsDynMeshSelectionOperationSettings::MakeRepresentationPresets(
	const FText& DisplayName, int32 SelectorIndex, int32 SelectionIndex)
{
	// SelectionIndex stays part of the contract - ApplyPreconfiguredSettings still honours it for graphs
	// created before the alias was withdrawn - it simply no longer earns a palette entry of its own.
	(void)SelectionIndex;
	return {
		{SelectorIndex,
			DisplayName,
			LOCTEXT("SelectorPresetTooltip",
				"Decorates a Selector. Set Representation (Advanced) to Bound on the placed node to bind the result to a "
				"mesh, as Select | Bind does."),
			LOCTEXT("SelectorPresetSearchHints", "select selector selection bound bind DynMesh")}
	};
}

bool UPCGUtilsDynMeshSelectionOperationSettings::ApplyRepresentationPreset(
	int32 PreconfiguredIndex, int32 SelectorIndex, int32 SelectionIndex,
	EPCGUtilsDynMeshSelectionOperationMode& OutMode)
{
	if (PreconfiguredIndex == SelectorIndex)
	{
		OutMode = EPCGUtilsDynMeshSelectionOperationMode::Selector;
		return true;
	}
	if (PreconfiguredIndex == SelectionIndex)
	{
		// The withdrawn Selection preset: what it made is Bound now.
		OutMode = EPCGUtilsDynMeshSelectionOperationMode::Bound;
		return true;
	}
	return false;
}

TArray<FPCGPreConfiguredSettingsInfo> UPCGUtilsDynMeshSelectionOperationSettings::GetPreconfiguredInfo() const
{
	return PCGUtilsPaletteSearch::WithClassKeywords(this, MakeRepresentationPresets(GetUndecoratedNodeTitle(),
		PCGUtilsDynMeshSelectionOperationConstants::SelectorPreconfiguredIndex,
		PCGUtilsDynMeshSelectionOperationConstants::SelectionPreconfiguredIndex));
}

void UPCGUtilsDynMeshSelectionOperationSettings::ApplyPreconfiguredSettings(
	const FPCGPreConfiguredSettingsInfo& PreconfiguredInfo)
{
	Super::ApplyPreconfiguredSettings(PreconfiguredInfo);
	ApplyRepresentationPreset(PreconfiguredInfo.PreconfiguredIndex,
		PCGUtilsDynMeshSelectionOperationConstants::SelectorPreconfiguredIndex,
		PCGUtilsDynMeshSelectionOperationConstants::SelectionPreconfiguredIndex, OperationMode);
}
#endif

void UPCGUtilsDynMeshSelectionOperationSettings::PostInitProperties()
{
	Super::PostInitProperties();
	bShowSelectionDomain = ExposesSelectionDomain();
}

#if WITH_EDITOR
FString UPCGUtilsDynMeshSelectionOperationSettings::GetNodeTitleDomainGlyph() const
{
	if (!ExposesSelectionDomain())
	{
		return FString();
	}
	switch (SelectionDomain)
	{
	case EPCGUtilsDynMeshSelectorDomain::Vertices: return PCGUtilsNodeTitleMarks::VertexGlyph;
	case EPCGUtilsDynMeshSelectorDomain::Edges: return PCGUtilsNodeTitleMarks::EdgeGlyph;
	case EPCGUtilsDynMeshSelectorDomain::Triangles: return PCGUtilsNodeTitleMarks::TriangleGlyph;
	default: return FString();
	}
}

bool UPCGUtilsDynMeshSelectionOperationSettings::IsNodeTitleDecorationProperty(const FName& InPropertyName) const
{
	return Super::IsNodeTitleDecorationProperty(InPropertyName) ||
		InPropertyName == GET_MEMBER_NAME_CHECKED(UPCGUtilsDynMeshSelectionOperationSettings, SelectionDomain);
}
#endif

UPCGUtilsDynMeshSelectionFactoryData* UPCGUtilsDynMeshSelectionOperationSettings::CreateConfiguredDecorator(
	FPCGContext* InContext, const UPCGUtilsDynMeshSelectionFactoryData* ChildSelector) const
{
	UPCGUtilsDynMeshSelectionFactoryData* Decorator = CreateDecoratorFactory(InContext, ChildSelector);
	if (!Decorator || !ExposesSelectionDomain())
	{
		return Decorator;
	}

	Decorator->SelectionDomain = SelectionDomain;
	UE::Geometry::EGeometryElementType FixedElementType;
	if (Decorator->GetFixedElementType(FixedElementType) && !Decorator->SupportsSelectionDomain(FixedElementType))
	{
#if WITH_EDITOR
		const FText NodeName = GetUndecoratedNodeTitle();
#else
		const FText NodeName = FText::FromString(GetClass()->GetName());
#endif
		PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("UnsupportedDecoratorDomain",
			"{0}: Selection Domain is '{1}', but this decorator cannot work in that element type. Set Selection Domain to Auto or to another type."),
			NodeName, StaticEnum<EPCGUtilsDynMeshSelectorDomain>()->GetDisplayNameTextByValue(static_cast<int64>(SelectionDomain))),
			InContext);
		return nullptr;
	}
	return Decorator;
}

#if WITH_EDITOR
void UPCGUtilsDynMeshSelectionOperationSettings::ApplyDeprecationBeforeUpdatePins(
	UPCGNode* InOutNode, TArray<TObjectPtr<UPCGPin>>& InputPins,
	TArray<TObjectPtr<UPCGPin>>& OutputPins)
{
	Super::ApplyDeprecationBeforeUpdatePins(InOutNode, InputPins, OutputPins);
	if (InOutNode)
	{
		InOutNode->RenameInputPin(TEXT("Seed Factory"), TEXT("Seed Selector"));
		InOutNode->RenameInputPin(TEXT("Region Factory"), TEXT("Region Selector"));
		InOutNode->RenameOutputPin(TEXT("Selection Factory"), TEXT("Selector"));
		// The materialized Selection's output (withdrawn 2026-12-21; it loads as Bound) is the Selector pin. Its
		// Selection input took DynMesh Selection data, which nothing takes now: that wire is dropped on load.
		InOutNode->RenameOutputPin(TEXT("Boundary"), PCGUtilsDynMeshSelectionFactoryConstants::OutputPin);
		InOutNode->RenameOutputPin(PCGUtilsDynMeshSelectionOperationConstants::SelectionPin, PCGUtilsDynMeshSelectionFactoryConstants::OutputPin);
	}
}
#endif

FName UPCGUtilsDynMeshSelectionOperationSettings::GetMainOutputPin() const
{
	return PCGUtilsDynMeshSelectionFactoryConstants::OutputPin;
}

const FPCGDataTypeBaseId& UPCGUtilsDynMeshSelectionOperationSettings::GetFactoryTypeId() const
{
	return FPCGUtilsDynMeshSelectionFactoryDataTypeInfo::AsId();
}

UPCGUtilsDynMeshFactoryData* UPCGUtilsDynMeshSelectionOperationSettings::CreateFactory(
	FPCGContext* InContext, UPCGUtilsDynMeshFactoryData* InFactory) const
{
	if (InFactory)
	{
		PCGLog::LogErrorOnGraph(
			LOCTEXT("UnexpectedFactoryOverride", "Selection decorators do not accept a preallocated factory."), InContext);
		return nullptr;
	}

	const TArray<FPCGPinProperties> SelectorPins = SelectorInputPinProperties();
	if (SelectorPins.Num() != 1)
	{
		PCGLog::LogErrorOnGraph(
			LOCTEXT("InvalidDecoratorPinContract", "Selection decorators must declare exactly one child Selector pin."), InContext);
		return nullptr;
	}

	TArray<TObjectPtr<const UPCGUtilsDynMeshSelectionFactoryData>> ChildSelectors;
	if (!PCGUtilsDynMeshFactories::GetInputFactories(
		InContext, SelectorPins[0].Label, ChildSelectors,
		PCGUtilsDynMeshFactories::GetSelectionFactoryTypes()))
	{
		return nullptr;
	}
	if (ChildSelectors.Num() != 1)
	{
		PCGLog::LogErrorOnGraph(
			LOCTEXT("RequiresOneChildSelector", "Selection decorators require exactly one child Selector."), InContext);
		return nullptr;
	}

	// A bound child makes the decorator bound to the same mesh; the decorator inside selects exactly as before.
#if WITH_EDITOR
	const FString NodeName = GetUndecoratedNodeTitle().ToString();
#else
	const FString NodeName = GetClass()->GetName();
#endif
	return PCGUtilsDynMeshBoundSelectors::BindComposition(InContext, CreateConfiguredDecorator(InContext, ChildSelectors[0]),
		PCGUtilsDynMeshBoundSelectors::GatherInputs(InContext, SelectorPins[0].Label), SelectorPins[0].Label, NodeName);
}

bool UPCGUtilsDynMeshSelectionOperationSettings::HasDynamicPins() const
{
	return true;
}

FPCGDataTypeIdentifier UPCGUtilsDynMeshSelectionOperationSettings::GetCurrentPinTypesID(const UPCGPin* InPin) const
{
	if (!InPin || !InPin->IsOutputPin())
	{
		return Super::GetCurrentPinTypesID(InPin);
	}
	if (OperationMode == EPCGUtilsDynMeshSelectionOperationMode::Bound)
	{
		return FPCGDataTypeIdentifier(FPCGUtilsDynMeshBoundSelectionFactoryDataTypeInfo::AsId());
	}
	if (InPin->Properties.Label == PCGUtilsDynMeshSelectionFactoryConstants::OutputPin)
	{
		TArray<FName> Labels;
		for (const FPCGPinProperties& Pin : SelectorInputPinProperties()) { Labels.Add(Pin.Label); }
		if (PCGUtilsDynMeshBoundSelectors::AnyIncidentEdgeIsBound(this, Labels))
		{
			return FPCGDataTypeIdentifier(FPCGUtilsDynMeshBoundSelectionFactoryDataTypeInfo::AsId());
		}
	}
	// Declared types otherwise: the engine's dynamic-pin fallback would copy the first input's type onto every output.
	return InPin->Properties.AllowedTypes;
}

TArray<FPCGPinProperties> UPCGUtilsDynMeshSelectionOperationSettings::InputPinProperties() const
{
	TArray<FPCGPinProperties> Pins;
	if (OperationMode == EPCGUtilsDynMeshSelectionOperationMode::Bound)
	{
		// The mesh the output is bound to, first: what the output describes.
		Pins.Add(PCGUtilsDynMeshBoundSelectors::MakeBoundMeshPin());
	}
	Pins.Append(SelectorInputPinProperties());
	return Pins;
}

TArray<FPCGPinProperties> UPCGUtilsDynMeshSelectionOperationSettings::OutputPinProperties() const
{
	TArray<FPCGPinProperties> Pins = Super::OutputPinProperties();
	if (OperationMode == EPCGUtilsDynMeshSelectionOperationMode::Bound)
	{
		for (FPCGPinProperties& Pin : Pins)
		{
			Pin.AllowedTypes = FPCGDataTypeIdentifier(FPCGUtilsDynMeshBoundSelectionFactoryDataTypeInfo::AsId());
			// One bound Selector per mesh.
			Pin.bAllowMultipleData = true;
		}
	}
	return Pins;
}

FPCGElementPtr UPCGUtilsDynMeshSelectionOperationSettings::CreateElement() const
{
	return MakeShared<FPCGUtilsDynMeshSelectionOperationElement>();
}

bool FPCGUtilsDynMeshSelectionOperationElement::ExecuteInternal(FPCGContext* Context) const
{
	check(Context);
	const UPCGUtilsDynMeshSelectionOperationSettings* Settings =
		Context->GetInputSettings<UPCGUtilsDynMeshSelectionOperationSettings>();
	check(Settings);

	UPCGUtilsDynMeshSelectionFactoryData* Selector = Cast<UPCGUtilsDynMeshSelectionFactoryData>(Settings->CreateFactory(Context));
	if (!Selector)
	{
		return true;
	}

	if (!Selector->Prepare(Context))
	{
		PCGLog::LogErrorOnGraph(LOCTEXT("SelectorPreparationFailed", "Selector preparation failed."), Context);
		return true;
	}

	for (const FPCGPinProperties& InputPin : Settings->SelectorInputPinProperties())
	{
		for (const FPCGTaggedData& TaggedData : Context->InputData.GetInputsByPin(InputPin.Label))
		{
			Selector->AddDataDependency(TaggedData.Data);
		}
	}

	if (Settings->OperationMode == EPCGUtilsDynMeshSelectionOperationMode::Bound)
	{
#if WITH_EDITOR
		const FString NodeName = Settings->GetUndecoratedNodeTitle().ToString();
#else
		const FString NodeName = Settings->GetClass()->GetName();
#endif
		PCGUtilsDynMeshBoundSelectors::EmitBoundToEachMesh(Context, Selector, PCGUtilsDynMeshSelectionFactoryConstants::OutputPin, NodeName);
		return true;
	}

	FPCGTaggedData& Output = Context->OutputData.TaggedData.Emplace_GetRef();
	Output.Data = Selector;
	Output.Pin = PCGUtilsDynMeshSelectionFactoryConstants::OutputPin;
	return true;
}

void FPCGUtilsDynMeshSelectionOperationElement::DisabledPassThroughData(FPCGContext* Context) const
{
	if (Context)
	{
		// A Selector is not its input: a disabled decorator outputs nothing.
		Context->OutputData.TaggedData.Reset();
	}
}

#undef LOCTEXT_NAMESPACE
