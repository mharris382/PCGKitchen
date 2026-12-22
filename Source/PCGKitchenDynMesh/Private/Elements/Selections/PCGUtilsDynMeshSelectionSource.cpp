// Copyright Max Harris

#include "Elements/Selections/PCGUtilsDynMeshSelectionSource.h"
#include "PCGUtilsSettingsBase.h"
#include "Helpers/PCGUtilsParallelInputs.h"

#include "Data/PCGDynamicMeshData.h"
#include "Data/PCGDynamicMeshSelectionData.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "Factories/PCGUtilsDynMeshDomainSelectionFactory.h"
#include "Factories/PCGUtilsDynMeshFactoryData.h"
#include "Factories/PCGUtilsDynMeshResultSelectionFactory.h"
#include "Factories/PCGUtilsDynMeshSelectionFactory.h"
#include "PCGContext.h"
#include "PCGNode.h"
#include "PCGPin.h"
#include "UDynamicMesh.h"
#include "Utils/PCGLogErrors.h"

#define LOCTEXT_NAMESPACE "PCGUtilsDynMeshSelectionSource"

FName UPCGUtilsDynMeshSelectionSourceSettings::GetMainOutputPin() const
{
	return PCGUtilsDynMeshSelectionFactoryConstants::OutputPin;
}

UPCGUtilsDynMeshFactoryData* UPCGUtilsDynMeshSelectionSourceSettings::CreateFactory(
	FPCGContext* InContext, UPCGUtilsDynMeshFactoryData* InFactory) const
{
	UPCGUtilsDynMeshSelectionFactoryData* Selector =
		Cast<UPCGUtilsDynMeshSelectionFactoryData>(InFactory);
	if (!Selector)
	{
		return nullptr;
	}
	Selector->bInvertSelection = bInvertSelection;
	Selector->SelectionDomain = SelectionDomain;

	UE::Geometry::EGeometryElementType FixedElementType;
	if (Selector->GetFixedElementType(FixedElementType) && !Selector->SupportsSelectionDomain(FixedElementType))
	{
		// Exact failed invariant: the chosen domain, and the domains this selector can test instead.
		TArray<FString> Supported;
		const TPair<UE::Geometry::EGeometryElementType, const TCHAR*> Domains[] = {
			{UE::Geometry::EGeometryElementType::Vertex, TEXT("Vertices")},
			{UE::Geometry::EGeometryElementType::Edge, TEXT("Edges")},
			{UE::Geometry::EGeometryElementType::Face, TEXT("Triangles")}};
		for (const TPair<UE::Geometry::EGeometryElementType, const TCHAR*>& Domain : Domains)
		{
			if (Selector->SupportsSelectionDomain(Domain.Key))
			{
				Supported.Add(Domain.Value);
			}
		}
		const UEnum* DomainEnum = StaticEnum<EPCGUtilsDynMeshSelectorDomain>();
#if WITH_EDITOR
		const FText NodeName = GetUndecoratedNodeTitle();
#else
		const FText NodeName = FText::FromString(GetClass()->GetName());
#endif
		PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("UnsupportedSelectionDomain",
			"{0}: Selection Domain is '{1}', but this selector can only test {2}. Set Selection Domain to Auto or to one of those."),
			NodeName, DomainEnum->GetDisplayNameTextByValue(static_cast<int64>(SelectionDomain)),
			FText::FromString(Supported.IsEmpty() ? FString(TEXT("no element type directly")) : FString::Join(Supported, TEXT(", ")))),
			InContext);
		return nullptr;
	}
	return Super::CreateFactory(InContext, Selector);
}

void UPCGUtilsDynMeshSelectionSourceSettings::PostInitProperties()
{
	Super::PostInitProperties();
	bShowSelectionDomain = ExposesSelectionDomain();
}

#if WITH_EDITOR
TArray<FPCGPreConfiguredSettingsInfo> UPCGUtilsDynMeshSelectionSourceSettings::MakeRepresentationPresets(
	const FText& DisplayName, int32 SelectorIndex, int32 SelectionIndex)
{
	// SelectionIndex stays part of the contract - ApplyPreconfiguredSettings still honours it for graphs
	// created before the alias was withdrawn - it simply no longer earns a palette entry of its own.
	(void)SelectionIndex;
	return {
		{SelectorIndex,
			DisplayName,
			LOCTEXT("SelectorPresetTooltip",
				"Authors the selection as a composable Selector. Set Representation (Advanced) to Bound on the placed "
				"node to bind it to a mesh, as Select | Bind does."),
			LOCTEXT("SelectorPresetSearchHints", "select selector selection bound bind DynMesh")}
	};
}

bool UPCGUtilsDynMeshSelectionSourceSettings::ApplyRepresentationPreset(
	int32 PreconfiguredIndex, int32 SelectorIndex, int32 SelectionIndex,
	EPCGUtilsDynMeshSelectionRepresentation& OutRepresentation)
{
	if (PreconfiguredIndex == SelectorIndex)
	{
		OutRepresentation = EPCGUtilsDynMeshSelectionRepresentation::Selector;
		return true;
	}
	if (PreconfiguredIndex == SelectionIndex)
	{
		// The withdrawn Selection preset: what it made is Bound now.
		OutRepresentation = EPCGUtilsDynMeshSelectionRepresentation::Bound;
		return true;
	}
	return false;
}

FString UPCGUtilsDynMeshSelectionSourceSettings::GetNodeTitleDomainGlyph() const
{
	if (!ExposesSelectionDomain())
	{
		return FString();
	}
	switch (SelectionDomain)
	{
	case EPCGUtilsDynMeshSelectorDomain::Vertices:
		return PCGUtilsNodeTitleMarks::VertexGlyph;
	case EPCGUtilsDynMeshSelectorDomain::Edges:
		return PCGUtilsNodeTitleMarks::EdgeGlyph;
	case EPCGUtilsDynMeshSelectorDomain::Triangles:
		return PCGUtilsNodeTitleMarks::TriangleGlyph;
	case EPCGUtilsDynMeshSelectorDomain::Auto:
	default:
		return FString();
	}
}

bool UPCGUtilsDynMeshSelectionSourceSettings::IsNodeTitleDecorationProperty(const FName& InPropertyName) const
{
	return InPropertyName == GET_MEMBER_NAME_CHECKED(UPCGUtilsDynMeshSelectionSourceSettings, bInvertSelection) ||
		InPropertyName == GET_MEMBER_NAME_CHECKED(UPCGUtilsDynMeshSelectionSourceSettings, SelectionDomain) ||
		InPropertyName == GET_MEMBER_NAME_CHECKED(UPCGUtilsDynMeshSelectionSourceSettings, Representation);
}

TArray<FPCGPreConfiguredSettingsInfo> UPCGUtilsDynMeshSelectionSourceSettings::GetPreconfiguredInfo() const
{
	return PCGUtilsPaletteSearch::WithClassKeywords(this, MakeRepresentationPresets(GetUndecoratedNodeTitle(),
		PCGUtilsDynMeshSelectionSourceConstants::SelectorPreconfiguredIndex,
		PCGUtilsDynMeshSelectionSourceConstants::SelectionPreconfiguredIndex));
}

void UPCGUtilsDynMeshSelectionSourceSettings::ApplyPreconfiguredSettings(
	const FPCGPreConfiguredSettingsInfo& PreconfiguredInfo)
{
	Super::ApplyPreconfiguredSettings(PreconfiguredInfo);
	ApplyRepresentationPreset(PreconfiguredInfo.PreconfiguredIndex,
		PCGUtilsDynMeshSelectionSourceConstants::SelectorPreconfiguredIndex,
		PCGUtilsDynMeshSelectionSourceConstants::SelectionPreconfiguredIndex, Representation);
}
#endif

const FPCGDataTypeBaseId& UPCGUtilsDynMeshSelectionSourceSettings::GetFactoryTypeId() const
{
	return FPCGUtilsDynMeshSelectionFactoryDataTypeInfo::AsId();
}

#if WITH_EDITOR
void UPCGUtilsDynMeshSelectionSourceSettings::ApplyDeprecationBeforeUpdatePins(
	UPCGNode* InOutNode, TArray<TObjectPtr<UPCGPin>>& InputPins,
	TArray<TObjectPtr<UPCGPin>>& OutputPins)
{
	Super::ApplyDeprecationBeforeUpdatePins(InOutNode, InputPins, OutputPins);
	if (InOutNode)
	{
		InOutNode->RenameInputPin(TEXT("In"), PCGUtilsDynMeshBoundSelectors::BoundMeshPin);
		InOutNode->RenameInputPin(TEXT("Factories"), TEXT("Selectors"));
		// The materialized Selection's pins (withdrawn 2026-12-21; it loads as Bound): Candidates is the Mesh pin, and
		// its Selection output is the Selector pin. A DynMesh Selection wired into Candidates is no longer accepted.
		InOutNode->RenameInputPin(TEXT("Candidates"), PCGUtilsDynMeshBoundSelectors::BoundMeshPin);
		InOutNode->RenameOutputPin(TEXT("Selection"), PCGUtilsDynMeshSelectionFactoryConstants::OutputPin);
		InOutNode->RenameOutputPin(TEXT("Selection Factory"), PCGUtilsDynMeshSelectionFactoryConstants::OutputPin);
	}
}
#endif

TArray<FPCGPinProperties> UPCGUtilsDynMeshSelectionSourceSettings::InputPinProperties() const
{
	TArray<FPCGPinProperties> Pins;
	if (Representation == EPCGUtilsDynMeshSelectionRepresentation::Bound)
	{
		Pins.Add(PCGUtilsDynMeshBoundSelectors::MakeBoundMeshPin());
	}
	Pins.Append(SourceInputPinProperties());
	return Pins;
}

TArray<FPCGPinProperties> UPCGUtilsDynMeshSelectionSourceSettings::OutputPinProperties() const
{
	TArray<FPCGPinProperties> Pins = Super::OutputPinProperties();
	if (Representation == EPCGUtilsDynMeshSelectionRepresentation::Bound)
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

FPCGElementPtr UPCGUtilsDynMeshSelectionSourceSettings::CreateElement() const
{
	return MakeShared<FPCGUtilsDynMeshSelectionSourceElement>();
}

bool FPCGUtilsDynMeshSelectionSourceElement::ExecuteInternal(FPCGContext* Context) const
{
	check(Context);
	const UPCGUtilsDynMeshSelectionSourceSettings* Settings =
		Context->GetInputSettings<UPCGUtilsDynMeshSelectionSourceSettings>();
	check(Settings);

	UPCGUtilsDynMeshSelectionFactoryData* Selector =
		Cast<UPCGUtilsDynMeshSelectionFactoryData>(Settings->CreateFactory(Context));
	if (!Selector)
	{
		return true;
	}

	if (!Selector->Prepare(Context))
	{
		PCGLog::LogErrorOnGraph(LOCTEXT("SelectorPreparationFailed", "Selector preparation failed."), Context);
		return true;
	}

	for (const FPCGPinProperties& InputPin : Settings->SourceInputPinProperties())
	{
		for (const FPCGTaggedData& TaggedData : Context->InputData.GetInputsByPin(InputPin.Label))
		{
			Selector->AddDataDependency(TaggedData.Data);
		}
	}

	if (Settings->Representation == EPCGUtilsDynMeshSelectionRepresentation::Bound)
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

void FPCGUtilsDynMeshSelectionSourceElement::DisabledPassThroughData(FPCGContext* Context) const
{
	if (Context)
	{
		Context->OutputData.TaggedData.Reset();
	}
}

#undef LOCTEXT_NAMESPACE
