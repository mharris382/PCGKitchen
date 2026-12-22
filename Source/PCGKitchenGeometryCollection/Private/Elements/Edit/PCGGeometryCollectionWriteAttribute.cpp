// Copyright Max Harris

#include "Elements/Edit/PCGGeometryCollectionWriteAttribute.h"

#include "Data/PCGGeometryCollectionData.h"
#include "Data/PCGUtilsGeometryCollectionBones.h"
#include "Factories/PCGUtilsGeometryCollectionSelectionFactory.h"
#include "GeometryCollection/GeometryCollection.h"
#include "Metadata/PCGMetadata.h"
#include "Metadata/PCGMetadataAttribute.h"
#include "Metadata/PCGMetadataAttributeTpl.h"
#include "Metadata/PCGMetadataDomain.h"
#include "PCGContext.h"
#include "PCGPin.h"
#include "PCGUtilsGeometryCollection.h"
#include "Utils/PCGLogErrors.h"

#define LOCTEXT_NAMESPACE "PCGGeometryCollectionWriteAttribute"

namespace PCGGeometryCollectionWriteAttributeLocal
{
	FText TypeName(int16 TypeId)
	{
		return StaticEnum<EPCGMetadataTypes>()->GetDisplayNameTextByValue(TypeId);
	}

	/** Writes one value per bone. Unselected bones are skipped when bKeepUnselected (an existing attribute). */
	template<typename T>
	void WriteValues(FPCGMetadataAttribute<T>& Attribute, const FDataflowTransformSelection& Selection, int32 NumBones,
		const T& Selected, const T& Unselected, bool bKeepUnselected, int32& OutNumSelected)
	{
		for (int32 Bone = 0; Bone < NumBones; ++Bone)
		{
			const bool bSelected = Selection.IsValidIndex(Bone) && Selection.IsSelected(Bone);
			OutNumSelected += bSelected ? 1 : 0;
			if (bSelected)
			{
				Attribute.SetValue(Bone, Selected);
			}
			else if (!bKeepUnselected)
			{
				Attribute.SetValue(Bone, Unselected);
			}
		}
	}
}

#if WITH_EDITOR
FText UPCGGeometryCollectionWriteAttributeSettings::GetDefaultNodeTitle() const
{
	return LOCTEXT("Title", "GC | Write Attribute");
}

FText UPCGGeometryCollectionWriteAttributeSettings::GetNodeTooltipText() const
{
	return LOCTEXT("Tooltip",
		"Writes which bones a GC Selection picks onto a Bones attribute: true (or Selected Value) on the selected bones, "
		"false (or Unselected Value) on the rest. The attribute survives later prunes and fractures, which a selection "
		"does not, so a later node can still find these bones with GC | Select | Attribute Compare. The collection "
		"itself is unchanged.");
}

FString UPCGGeometryCollectionWriteAttributeSettings::GetAdditionalTitleInformation() const
{
	return AttributeName.ToString();
}
#endif

TArray<FPCGPinProperties> UPCGGeometryCollectionWriteAttributeSettings::InputPinProperties() const
{
	TArray<FPCGPinProperties> Pins;
	Pins.Emplace_GetRef(PCGGeometryCollectionWriteAttributeConstants::CollectionInputPin,
		FPCGGeometryCollectionDataTypeInfo::AsId(), /*bAllowMultipleConnections=*/true, /*bAllowMultipleData=*/true)
		.SetRequiredPin();
	Pins.Emplace_GetRef(PCGUtilsGeometryCollectionSelectionFactoryConstants::SelectionInputPin,
		FPCGUtilsGeometryCollectionSelectionFactoryDataTypeInfo::AsId(), /*bAllowMultipleConnections=*/true, /*bAllowMultipleData=*/true,
		LOCTEXT("SelectionTooltip", "Required. The bones to mark. Several selectors mean their union."))
		.SetRequiredPin();
	return Pins;
}

TArray<FPCGPinProperties> UPCGGeometryCollectionWriteAttributeSettings::OutputPinProperties() const
{
	TArray<FPCGPinProperties> Pins;
	Pins.Add(FPCGPinProperties(PCGGeometryCollectionWriteAttributeConstants::CollectionOutputPin,
		FPCGGeometryCollectionDataTypeInfo::AsId(), true, true));
	return Pins;
}

FPCGElementPtr UPCGGeometryCollectionWriteAttributeSettings::CreateElement() const
{
	return MakeShared<FPCGGeometryCollectionWriteAttributeElement>();
}

bool FPCGGeometryCollectionWriteAttributeElement::ExecuteInternal(FPCGContext* Context) const
{
	using namespace PCGGeometryCollectionWriteAttributeLocal;

	check(Context);
	const UPCGGeometryCollectionWriteAttributeSettings* Settings = Context->GetInputSettings<UPCGGeometryCollectionWriteAttributeSettings>();
	check(Settings);

	const FName Name = Settings->AttributeName;
	if (Name.IsNone())
	{
		PCGLog::LogErrorOnGraph(LOCTEXT("NameNone",
			"GC | Write Attribute: Attribute Name is None. Name the Bones attribute to write."), Context);
		return true;
	}
	if (!FPCGMetadataAttributeBase::IsValidName(Name))
	{
		PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("NameInvalid",
			"GC | Write Attribute: Attribute Name '{0}' is not a valid attribute name (letters, digits, spaces, '_', '-' and '/' only)."),
			FText::FromName(Name)), Context);
		return true;
	}

	bool bAnySelector = false;
	for (const FPCGTaggedData& Tagged : Context->InputData.GetInputsByPin(PCGUtilsGeometryCollectionSelectionFactoryConstants::SelectionInputPin))
	{
		bAnySelector |= Tagged.Data != nullptr;
	}
	if (!bAnySelector)
	{
		PCGLog::LogErrorOnGraph(LOCTEXT("NoSelection",
			"GC | Write Attribute: the Selection pin is required and has no GC Selection connected. Connect the selector whose result should be written."), Context);
		return true;
	}

	const bool bBoolean = Settings->ValueType == EPCGGeometryCollectionWriteAttributeType::Boolean;
	const EPCGMetadataTypes ExpectedType = bBoolean ? EPCGMetadataTypes::Boolean : EPCGMetadataTypes::Integer32;

	const TArray<FPCGTaggedData> Inputs = Context->InputData.GetInputsByPin(PCGGeometryCollectionWriteAttributeConstants::CollectionInputPin);
	for (int32 DataIndex = 0; DataIndex < Inputs.Num(); ++DataIndex)
	{
		const FPCGTaggedData& Input = Inputs[DataIndex];
		const UPCGGeometryCollectionData* InputData = Cast<const UPCGGeometryCollectionData>(Input.Data);
		if (!InputData || !InputData->HasCollection())
		{
			PCGLog::LogWarningOnGraph(FText::Format(
				LOCTEXT("InvalidInput", "GC | Write Attribute: GC input {0} holds no Geometry Collection and was skipped."),
				FText::AsNumber(DataIndex)), Context);
			continue;
		}
		if (!PCGUtilsGeometryCollectionBones::ValidateInput(Context, *InputData, DataIndex))
		{
			continue;
		}

		const FName Guard = PCGUtilsGeometryCollectionBones::GetGuardAttribute(*InputData);
		if (Name == Guard)
		{
			PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("NameIsGuard",
				"GC | Write Attribute (GC input {0}): Attribute Name '{1}' is the bone guard attribute of this GC, which every GC node checks; pick another name."),
				FText::AsNumber(DataIndex), FText::FromName(Name)), Context);
			continue;
		}

		const FPCGMetadataDomain* InputBones = PCGUtilsGeometryCollectionBones::GetBonesDomain(*InputData);
		const FPCGMetadataAttributeBase* Existing = InputBones ? InputBones->GetConstAttribute(Name) : nullptr;
		if (Existing && Existing->GetTypeId() != static_cast<int16>(ExpectedType))
		{
			PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("TypeMismatch",
				"GC | Write Attribute (GC input {0}): the Bones attribute '{1}' already exists as {2}, but Value Type is {3}. Set Value Type to match, or write another attribute."),
				FText::AsNumber(DataIndex), FText::FromName(Name), TypeName(Existing->GetTypeId()),
				TypeName(static_cast<int16>(ExpectedType))), Context);
			continue;
		}

		FDataflowTransformSelection Selection;
		bool bHasSelection = false;
		{
			const FPCGUtilsGeometryCollectionSelectionEvaluationContext EvaluationContext(*InputData, InputData->GetCollection());
			if (!PCGUtilsGeometryCollectionSelectionFactories::ResolveSelectionFromPin(
				Context, PCGUtilsGeometryCollectionSelectionFactoryConstants::SelectionInputPin, EvaluationContext,
				/*bRequired=*/true, Selection, bHasSelection) || !bHasSelection)
			{
				continue;
			}
		}

		// Only metadata changes: the duplicate keeps the collection, its state and every other attribute.
		UPCGGeometryCollectionData* OutputData = CastChecked<UPCGGeometryCollectionData>(InputData->DuplicateData(Context, /*bInitializeMetadata=*/true));
		FPCGMetadataDomain* Bones = PCGUtilsGeometryCollectionBones::GetMutableBonesDomain(*OutputData);
		check(Bones);

		const int32 NumBones = InputData->NumTransforms();
		const bool bKeepUnselected = Settings->bKeepUnselectedValues && Existing != nullptr;
		int32 NumSelected = 0;
		if (bBoolean)
		{
			FPCGMetadataAttribute<bool>* Attribute = Bones->FindOrCreateAttribute<bool>(Name, false,
				/*bAllowsInterpolation=*/false, /*bOverrideParent=*/true, /*bOverwriteIfTypeMismatch=*/false);
			if (!Attribute)
			{
				continue;
			}
			WriteValues<bool>(*Attribute, Selection, NumBones, true, false, bKeepUnselected, NumSelected);
		}
		else
		{
			FPCGMetadataAttribute<int32>* Attribute = Bones->FindOrCreateAttribute<int32>(Name, Settings->UnselectedValue,
				/*bAllowsInterpolation=*/false, /*bOverrideParent=*/true, /*bOverwriteIfTypeMismatch=*/false);
			if (!Attribute)
			{
				continue;
			}
			WriteValues<int32>(*Attribute, Selection, NumBones, Settings->SelectedValue, Settings->UnselectedValue, bKeepUnselected, NumSelected);
		}

		FPCGTaggedData& Output = Context->OutputData.TaggedData.Add_GetRef(Input);
		Output.Data = OutputData;
		Output.Pin = PCGGeometryCollectionWriteAttributeConstants::CollectionOutputPin;

		UE_LOG(LogPCGUtilsGeometryCollection, Log, TEXT("GC | Write Attribute: '%s' written on %d bone(s), %d selected."),
			*Name.ToString(), NumBones, NumSelected);
	}
	return true;
}

#undef LOCTEXT_NAMESPACE
