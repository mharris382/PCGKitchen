// Copyright Max Harris

#include "Elements/Conversion/PCGBuilderToModuleInfo.h"

#include "Data/PCGDynamicMeshData.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "Elements/Creation/PCGDynMeshRealizeBuilders.h"
#include "Elements/Topology/PCGDynMeshMerge.h"
#include "Factories/PCGUtilsDynMeshBuilderFactory.h"
#include "Factories/PCGUtilsDynMeshProcessBuilderFactory.h"
#include "Factories/PCGUtilsStoredBuilder.h"
#include "Helpers/PCGUtilsDataDomainHelpers.h"
#include "Metadata/PCGMetadata.h"
#include "Metadata/PCGMetadataAttributeTpl.h"
#include "Metadata/PCGMetadataAttributeTraits.h"
#include "Metadata/PCGMetadataDomain.h"
#include "PCGContext.h"
#include "PCGParamData.h"
#include "PCGPin.h"
#include "UDynamicMesh.h"
#include "Utils/PCGLogErrors.h"

#include <type_traits>

#define LOCTEXT_NAMESPACE "PCGBuilderToModuleInfo"

namespace PCGBuilderToModuleInfoHelpers
{
	constexpr int32 ToModuleInfoPreset = 0;
	constexpr int32 SetModuleInfoPreset = 1;

	const TCHAR* AxisLetter(int32 Axis) { return Axis == 0 ? TEXT("X") : Axis == 1 ? TEXT("Y") : TEXT("Z"); }

	TArray<int32> ChosenAxes(uint8 Mask)
	{
		TArray<int32> Axes;
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			if (Mask & (1 << Axis))
			{
				Axes.Add(Axis);
			}
		}
		return Axes;
	}

	/** Base as it is for one axis; Base_X, Base_Y, Base_Z when several are chosen (the PCGEx Get Collection Data rule). */
	FName AxisAttributeName(FName Base, int32 Axis, int32 NumAxes)
	{
		return NumAxes == 1 ? Base : FName(*FString::Printf(TEXT("%s_%s"), *Base.ToString(), AxisLetter(Axis)));
	}

	enum class EBuilderModuleRead : uint8 { Missing, Read, WrongType };

	/** One value from a Builder's @Data, converted where the conversion is lossless in meaning (int to double, String to Name). */
	template <typename T>
	EBuilderModuleRead ReadCarriedValue(const UPCGData* Data, FName Name, T& OutValue, FString& OutTypeName)
	{
		const UPCGMetadata* Metadata = Data ? Data->ConstMetadata() : nullptr;
		const FPCGMetadataDomain* Domain = Metadata ? Metadata->GetConstMetadataDomain(PCGMetadataDomainID::Data) : nullptr;
		const FPCGMetadataAttributeBase* Attribute = Domain ? Domain->GetConstAttribute(Name) : nullptr;
		if (!Attribute)
		{
			return EBuilderModuleRead::Missing;
		}
		const PCGMetadataEntryKey Key = Domain->GetItemCountForChild() > 0 ? PCGFirstEntryKey : PCGInvalidEntryKey;
		OutTypeName = PCG::Private::GetTypeName(Attribute->GetTypeId());
		bool bRead = false;
		PCGMetadataAttribute::CallbackWithRightType(Attribute->GetTypeId(), [&](auto Dummy)
		{
			using A = decltype(Dummy);
			const A Value = static_cast<const FPCGMetadataAttribute<A>*>(Attribute)->GetValueFromItemKey(Key);
			if constexpr (std::is_same_v<T, FName>)
			{
				if constexpr (std::is_same_v<A, FName>) { OutValue = Value; bRead = true; }
				else if constexpr (std::is_same_v<A, FString>) { OutValue = FName(*Value); bRead = true; }
			}
			else if constexpr (std::is_same_v<T, double>)
			{
				if constexpr (std::is_same_v<A, double> || std::is_same_v<A, float> || std::is_same_v<A, int32> || std::is_same_v<A, int64>)
				{
					OutValue = static_cast<double>(Value);
					bRead = true;
				}
			}
			else if constexpr (std::is_same_v<T, bool>)
			{
				if constexpr (std::is_same_v<A, bool>) { OutValue = Value; bRead = true; }
				else if constexpr (std::is_same_v<A, int32> || std::is_same_v<A, int64>) { OutValue = Value != 0; bRead = true; }
			}
			else if constexpr (std::is_same_v<T, FVector4>)
			{
				if constexpr (std::is_same_v<A, FVector4>) { OutValue = Value; bRead = true; }
				else if constexpr (std::is_same_v<A, FVector>) { OutValue = FVector4(Value, 1.0); bRead = true; }
			}
		});
		return bRead ? EBuilderModuleRead::Read : EBuilderModuleRead::WrongType;
	}

	/** The first character the engine's grammar parser does not accept in a symbol, or 0. */
	TCHAR FirstInvalidSymbolCharacter(const FString& Symbol)
	{
		static const FString Invalid = TEXT(" \t,:[]<>{}*+");
		for (const TCHAR Character : Symbol)
		{
			int32 Index = INDEX_NONE;
			if (Invalid.FindChar(Character, Index))
			{
				return Character;
			}
		}
		return 0;
	}

	/** One part of a Builder as Copy Builders places it: a finished mesh with its fitting, or a Builder with none. */
	struct FBuilderModulePart
	{
		const UPCGUtilsDynMeshBuilderFactoryData* Builder = nullptr;
		FPCGUtilsFittingDetails Fitting;
		bool bHasFitting = false;
	};

	/**
	 * A Merge places each of its parts by its own fitting, so they are measured one by one. A process over a Merge (a
	 * Bevel after it) is measured by the Merge's parts. Anything else without one fitting (Retarget, Mirror Object) is
	 * one part with none.
	 */
	void CollectModuleParts(const UPCGUtilsDynMeshBuilderFactoryData* Builder, TArray<FBuilderModulePart>& OutParts)
	{
		if (!Builder)
		{
			return;
		}
		FBuilderModulePart Part;
		Part.Builder = Builder;
		if (Builder->GetCarriedFitting(Part.Fitting))
		{
			Part.bHasFitting = true;
			OutParts.Add(Part);
			return;
		}
		if (const UPCGDynMeshMergeBuilderData* Merge = Cast<UPCGDynMeshMergeBuilderData>(Builder))
		{
			for (const TObjectPtr<const UPCGUtilsDynMeshBuilderFactoryData>& Source : Merge->Sources)
			{
				CollectModuleParts(Source, OutParts);
			}
			return;
		}
		if (const UPCGUtilsDynMeshProcessBuilderFactoryData* Process = Cast<UPCGUtilsDynMeshProcessBuilderFactoryData>(Builder))
		{
			if (Process->ChildBuilder && !Process->ReferenceBuilder)
			{
				CollectModuleParts(Process->ChildBuilder, OutParts);
				return;
			}
		}
		OutParts.Add(Part);
	}

	bool FillsAxis(const FPCGUtilsScaleToFitDetails& ScaleToFit, int32 Axis)
	{
		switch (ScaleToFit.ScaleToFitMode)
		{
		case EPCGUtilsFitMode::Uniform:
			return ScaleToFit.ScaleToFit == EPCGUtilsScaleToFit::Fill;
		case EPCGUtilsFitMode::Individual:
			return (Axis == 0 ? ScaleToFit.ScaleToFitX : Axis == 1 ? ScaleToFit.ScaleToFitY : ScaleToFit.ScaleToFitZ) == EPCGUtilsScaleToFit::Fill;
		default:
			return false;
		}
	}

	struct FPartMeasure
	{
		FVector Length = FVector::ZeroVector;
		bool bFills[3] = {false, false, false};
	};

	/** What one Builder becomes: a row of the table, or the values written to its @Data. */
	struct FBuilderModuleRow
	{
		const FPCGTaggedData* Input = nullptr;
		const UPCGUtilsDynMeshBuilderFactoryData* Builder = nullptr;
		int32 InputIndex = INDEX_NONE;
		FName Symbol;
		double Size[3] = {0.0, 0.0, 0.0};
		bool bScalable[3] = {false, false, false};
		FVector4 DebugColor = FVector4::One();
		bool bValid = false;
	};

	FText Describe(const FText& NodeName, int32 InputIndex)
	{
		return FText::Format(LOCTEXT("BuilderLabel", "{0}: Builders input {1}"), NodeName, FText::AsNumber(InputIndex));
	}

	/** Fills Row for one Builder. False, after logging which invariant failed, when the Builder cannot be a module. */
	bool DescribeBuilder(FPCGContext* Context, const UPCGBuilderToModuleInfoSettings& Settings, const FText& NodeName,
		TConstArrayView<int32> Axes, FBuilderModuleRow& Row)
	{
		const FText Label = Describe(NodeName, Row.InputIndex);
		FString TypeName;

		// Symbol.
		bool bHasSymbol = false;
		if (Settings.bPreserveModuleInfo)
		{
			const EBuilderModuleRead Read = ReadCarriedValue(Row.Builder, Settings.SymbolAttributeName, Row.Symbol, TypeName);
			if (Read == EBuilderModuleRead::WrongType)
			{
				PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("SymbolWrongType",
					"{0}: @Data.{1} is a {2}; a Symbol must be a Name or a String."),
					Label, FText::FromName(Settings.SymbolAttributeName), FText::FromString(TypeName)), Context);
				return false;
			}
			bHasSymbol = Read == EBuilderModuleRead::Read;
		}
		if (!bHasSymbol)
		{
			Row.Symbol = FName(*FString::Printf(TEXT("%s%d"), *Settings.SymbolPrefix, Row.InputIndex));
		}
		const FString SymbolText = Row.Symbol.ToString();
		if (Row.Symbol.IsNone() || SymbolText.IsEmpty())
		{
			PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("SymbolEmpty",
				"{0}: the Symbol is empty. Set @Data.{1} on the Builder, or a Symbol Prefix on this node."),
				Label, FText::FromName(Settings.SymbolAttributeName)), Context);
			return false;
		}
		if (const TCHAR Invalid = FirstInvalidSymbolCharacter(SymbolText))
		{
			PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("SymbolInvalid",
				"{0}: the Symbol '{1}' contains '{2}'. A grammar symbol may not contain spaces, commas, colons, brackets of any kind, * or +."),
				Label, FText::FromString(SymbolText), FText::FromString(FString(1, &Invalid))), Context);
			return false;
		}

		// What the Builder carries, per axis.
		bool bCarriedSize[3] = {false, false, false};
		bool bCarriedScalable[3] = {false, false, false};
		bool bNeedsMeasure = false;
		for (const int32 Axis : Axes)
		{
			if (Settings.bPreserveModuleInfo)
			{
				const FName SizeName = AxisAttributeName(Settings.SizeAttributeName, Axis, Axes.Num());
				const EBuilderModuleRead SizeRead = ReadCarriedValue(Row.Builder, SizeName, Row.Size[Axis], TypeName);
				if (SizeRead == EBuilderModuleRead::WrongType)
				{
					PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("SizeWrongType",
						"{0}: @Data.{1} is a {2}; a Size must be a number (Double, Float, Integer)."),
						Label, FText::FromName(SizeName), FText::FromString(TypeName)), Context);
					return false;
				}
				bCarriedSize[Axis] = SizeRead == EBuilderModuleRead::Read;

				const FName ScalableName = AxisAttributeName(Settings.ScalableAttributeName, Axis, Axes.Num());
				const EBuilderModuleRead ScalableRead = ReadCarriedValue(Row.Builder, ScalableName, Row.bScalable[Axis], TypeName);
				if (ScalableRead == EBuilderModuleRead::WrongType)
				{
					PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("ScalableWrongType",
						"{0}: @Data.{1} is a {2}; Scalable must be a Boolean or an Integer."),
						Label, FText::FromName(ScalableName), FText::FromString(TypeName)), Context);
					return false;
				}
				bCarriedScalable[Axis] = ScalableRead == EBuilderModuleRead::Read;
			}
			bNeedsMeasure |= (!bCarriedSize[Axis] && Settings.SizeSource == EPCGUtilsBuilderModuleSizeSource::FromBuilder) ||
				(!bCarriedScalable[Axis] && Settings.Scalable == EPCGUtilsBuilderModuleScalable::FromFitting);
		}

		// Measure the parts only when something is missing.
		TArray<FPartMeasure> Measures;
		if (bNeedsMeasure)
		{
			TArray<FBuilderModulePart> Parts;
			CollectModuleParts(Row.Builder, Parts);
			for (int32 PartIndex = 0; PartIndex < Parts.Num(); ++PartIndex)
			{
				const FBuilderModulePart& Part = Parts[PartIndex];
				FPCGUtilsDynMeshBuildResult Result;
				if (!PCGUtilsDynMeshBuilderRealization::BuildAuthored(Context, *Part.Builder, EPCGUtilsDynMeshBuilderSpace::ActorLocal, NodeName, Result))
				{
					PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("PartBuildFailed",
						"{0}: part {1} of {2} built nothing, so it cannot be measured. Give the Builder a Size in @Data, or use Size Source Fixed."),
						Label, FText::AsNumber(PartIndex), FText::AsNumber(Parts.Num())), Context);
					return false;
				}
				const FBox Bounds(Result.MeshData->GetDynamicMesh()->GetMeshRef().GetBounds());
				FPartMeasure& Measure = Measures.AddDefaulted_GetRef();
				Measure.Length = Bounds.IsValid ? Bounds.GetSize() : FVector::ZeroVector;
				if (!Part.bHasFitting)
				{
					PCGLog::LogWarningOnGraph(FText::Format(LOCTEXT("PartNoFitting",
						"{0}: part {1} of {2} has no fitting of its own (Retarget, Mirror Object or a Builder lined up with another), so it is measured as authored and counted as not scalable."),
						Label, FText::AsNumber(PartIndex), FText::AsNumber(Parts.Num())), Context);
					continue;
				}
				if (Part.Fitting.Orientation.AxisOrder != EPCGUtilsAxisOrder::XYZ)
				{
					PCGLog::LogWarningOnGraph(FText::Format(LOCTEXT("PartReoriented",
						"{0}: part {1} of {2} is fitted with a changed Axis Order, which this node does not follow: its size and Scalable are read on the unchanged axes."),
						Label, FText::AsNumber(PartIndex), FText::AsNumber(Parts.Num())), Context);
				}
				for (const int32 Axis : Axes)
				{
					// Fitting takes the padding off the seed box, so the module needs it on top of the mesh.
					Measure.Length[Axis] += Part.Fitting.PaddingMin[Axis] + Part.Fitting.PaddingMax[Axis];
					Measure.bFills[Axis] = FillsAxis(Part.Fitting.ScaleToFit, Axis);
					if (!Measure.bFills[Axis] && Part.Fitting.ScaleToFit.IsAxisFitted(Axis) && !bCarriedScalable[Axis] &&
						Settings.Scalable == EPCGUtilsBuilderModuleScalable::FromFitting)
					{
						PCGLog::LogWarningOnGraph(FText::Format(LOCTEXT("PartFitsNotFill",
							"{0}: part {1} of {2} scales to fit {3} with Min, Max or Average, which can leave it shorter than its module. It counts as not scalable; use Fill to make it stretch with the module."),
							Label, FText::AsNumber(PartIndex), FText::AsNumber(Parts.Num()), FText::FromString(AxisLetter(Axis))), Context);
					}
				}
			}
			if (Measures.IsEmpty())
			{
				PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("NoParts",
					"{0}: the Builder has no parts to measure. Give it a Size in @Data, or use Size Source Fixed."), Label), Context);
				return false;
			}
		}

		for (const int32 Axis : Axes)
		{
			if (!bCarriedSize[Axis])
			{
				double Measured = 0.0;
				if (Settings.SizeSource == EPCGUtilsBuilderModuleSizeSource::Fixed)
				{
					Measured = Settings.FixedSize[Axis];
				}
				else
				{
					switch (Settings.MergedSize)
					{
					case EPCGUtilsBuilderModuleMergedSize::First:
						Measured = Measures[0].Length[Axis];
						break;
					case EPCGUtilsBuilderModuleMergedSize::Shortest:
						Measured = TNumericLimits<double>::Max();
						for (const FPartMeasure& Measure : Measures) { Measured = FMath::Min(Measured, Measure.Length[Axis]); }
						break;
					case EPCGUtilsBuilderModuleMergedSize::Average:
						for (const FPartMeasure& Measure : Measures) { Measured += Measure.Length[Axis]; }
						Measured /= Measures.Num();
						break;
					default:
						for (const FPartMeasure& Measure : Measures) { Measured = FMath::Max(Measured, Measure.Length[Axis]); }
						break;
					}
				}
				Row.Size[Axis] = Measured + Settings.Padding[Axis];
				if (Row.Size[Axis] <= 0.0)
				{
					PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("SizeNotPositive",
						"{0} ('{1}'): the size on {2} is {3} ({4} plus Padding {5}). It must be more than 0, or the grammar node stops without a result."),
						Label, FText::FromName(Row.Symbol), FText::FromString(AxisLetter(Axis)), FText::AsNumber(Row.Size[Axis]),
						FText::AsNumber(Measured), FText::AsNumber(Settings.Padding[Axis])), Context);
					return false;
				}
			}
			else if (Row.Size[Axis] <= 0.0)
			{
				PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("CarriedSizeNotPositive",
					"{0} ('{1}'): @Data.{2} is {3}. A size must be more than 0, or the grammar node stops without a result."),
					Label, FText::FromName(Row.Symbol), FText::FromName(AxisAttributeName(Settings.SizeAttributeName, Axis, Axes.Num())),
					FText::AsNumber(Row.Size[Axis])), Context);
				return false;
			}

			if (!bCarriedScalable[Axis])
			{
				switch (Settings.Scalable)
				{
				case EPCGUtilsBuilderModuleScalable::On:
					Row.bScalable[Axis] = true;
					break;
				case EPCGUtilsBuilderModuleScalable::Off:
					Row.bScalable[Axis] = false;
					break;
				default:
					Row.bScalable[Axis] = false;
					if (Settings.MergedSize == EPCGUtilsBuilderModuleMergedSize::First)
					{
						Row.bScalable[Axis] = Measures[0].bFills[Axis];
					}
					else
					{
						for (const FPartMeasure& Measure : Measures) { Row.bScalable[Axis] |= Measure.bFills[Axis]; }
					}
					break;
				}
			}
		}

		if (Settings.bOutputDebugColor)
		{
			bool bHasColor = false;
			if (Settings.bPreserveModuleInfo)
			{
				const EBuilderModuleRead Read = ReadCarriedValue(Row.Builder, Settings.DebugColorAttributeName, Row.DebugColor, TypeName);
				if (Read == EBuilderModuleRead::WrongType)
				{
					PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("ColorWrongType",
						"{0}: @Data.{1} is a {2}; a Debug Color must be a Vector4 or a Vector."),
						Label, FText::FromName(Settings.DebugColorAttributeName), FText::FromString(TypeName)), Context);
					return false;
				}
				bHasColor = Read == EBuilderModuleRead::Read;
			}
			if (!bHasColor)
			{
				const FLinearColor Color = FLinearColor::MakeRandomSeededColor(static_cast<int32>(GetTypeHash(SymbolText)));
				Row.DebugColor = FVector4(Color.R, Color.G, Color.B, 1.0);
			}
		}
		return true;
	}
}

#if WITH_EDITOR
FText UPCGBuilderToModuleInfoSettings::GetDefaultNodeTitle() const
{
	return Output == EPCGUtilsBuilderModuleInfoOutput::Builders
		? LOCTEXT("SetTitle", "Builder | Set Module Info")
		: LOCTEXT("ToTitle", "Builder | To Module Info");
}

FText UPCGBuilderToModuleInfoSettings::GetNodeTooltipText() const
{
	return LOCTEXT("NodeTooltip",
		"Describes Builders to the grammar nodes (Subdivide Segment, Subdivide Spline, Duplicate Cross Sections). To Module Info "
		"gives their Modules Info: a row per Builder with its Symbol, Size and Scalable along each chosen axis and a path to the "
		"Builder, which the grammar's points carry when Forward Attributes From Modules Info is on, for DynMesh | Copy Builders in "
		"Builder On Points mode. Set Module Info writes the same values to each Builder's @Data instead. Values a Builder already "
		"carries are kept.");
}

EPCGChangeType UPCGBuilderToModuleInfoSettings::GetChangeTypeForProperty(const FName& InPropertyName) const
{
	EPCGChangeType ChangeType = Super::GetChangeTypeForProperty(InPropertyName);
	if (InPropertyName == GET_MEMBER_NAME_CHECKED(UPCGBuilderToModuleInfoSettings, Output))
	{
		ChangeType |= EPCGChangeType::Structural | EPCGChangeType::Cosmetic;
	}
	return ChangeType;
}

TArray<FPCGPreConfiguredSettingsInfo> UPCGBuilderToModuleInfoSettings::GetPreconfiguredInfo() const
{
	using namespace PCGBuilderToModuleInfoHelpers;
	return PCGUtilsPaletteSearch::WithClassKeywords(this, {
		{ ToModuleInfoPreset, LOCTEXT("ToPreset", "Builder | To Module Info"),
			LOCTEXT("ToPresetTooltip", "One attribute set with a row per Builder (Symbol, Size, Scalable, a path to the Builder) for a grammar node's Modules Info pin.") },
		{ SetModuleInfoPreset, LOCTEXT("SetPreset", "Builder | Set Module Info"),
			LOCTEXT("SetPresetTooltip", "Writes each Builder's Symbol, Size and Scalable to its @Data, for a To Module Info node to read later.") },
	});
}
#endif

void UPCGBuilderToModuleInfoSettings::ApplyPreconfiguredSettings(const FPCGPreConfiguredSettingsInfo& PreconfiguredInfo)
{
	Super::ApplyPreconfiguredSettings(PreconfiguredInfo);
	Output = PreconfiguredInfo.PreconfiguredIndex == PCGBuilderToModuleInfoHelpers::SetModuleInfoPreset
		? EPCGUtilsBuilderModuleInfoOutput::Builders : EPCGUtilsBuilderModuleInfoOutput::ModuleInfo;
}

FString UPCGBuilderToModuleInfoSettings::GetAdditionalTitleInformation() const
{
	if (Axes == static_cast<uint8>(EPCGUtilsModuleAxes::X))
	{
		return FString();
	}
	TArray<FString> Letters;
	for (const int32 Axis : PCGBuilderToModuleInfoHelpers::ChosenAxes(Axes))
	{
		Letters.Add(PCGBuilderToModuleInfoHelpers::AxisLetter(Axis));
	}
	return FString::Join(Letters, TEXT(", "));
}

TArray<FPCGPinProperties> UPCGBuilderToModuleInfoSettings::InputPinProperties() const
{
	TArray<FPCGPinProperties> Pins;
	Pins.Emplace_GetRef(PCGUtilsDynMeshBuilderFactoryConstants::BuildersInputPin,
		FPCGUtilsDynMeshBuilderFactoryDataTypeInfo::AsId(), true, true).SetRequiredPin();
	return Pins;
}

TArray<FPCGPinProperties> UPCGBuilderToModuleInfoSettings::OutputPinProperties() const
{
	if (Output == EPCGUtilsBuilderModuleInfoOutput::Builders)
	{
		return {FPCGPinProperties(PCGPinConstants::DefaultOutputLabel, FPCGUtilsDynMeshBuilderFactoryDataTypeInfo::AsId(), true, true)};
	}
	return {FPCGPinProperties(PCGPinConstants::DefaultOutputLabel, EPCGDataType::Param, false, false)};
}

FPCGElementPtr UPCGBuilderToModuleInfoSettings::CreateElement() const
{
	return MakeShared<FPCGBuilderToModuleInfoElement>();
}

bool FPCGBuilderToModuleInfoElement::IsCacheable(const UPCGSettings* InSettings) const
{
	const UPCGBuilderToModuleInfoSettings* Settings = Cast<UPCGBuilderToModuleInfoSettings>(InSettings);
	return Settings && Settings->Output == EPCGUtilsBuilderModuleInfoOutput::Builders;
}

bool FPCGBuilderToModuleInfoElement::ExecuteInternal(FPCGContext* Context) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPCGBuilderToModuleInfoElement::ExecuteInternal);
	using namespace PCGBuilderToModuleInfoHelpers;
	check(Context);

	const UPCGBuilderToModuleInfoSettings* Settings = Context->GetInputSettings<UPCGBuilderToModuleInfoSettings>();
	check(Settings);
	const bool bToModuleInfo = Settings->Output == EPCGUtilsBuilderModuleInfoOutput::ModuleInfo;
	const FText NodeName = bToModuleInfo ? LOCTEXT("ToName", "Builder | To Module Info") : LOCTEXT("SetName", "Builder | Set Module Info");

	const TArray<int32> Axes = ChosenAxes(Settings->Axes);
	if (Axes.IsEmpty())
	{
		PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("NoAxes", "{0}: Axes has none of X, Y, Z ticked. Tick at least one."), NodeName), Context);
		return true;
	}

	// Every attribute name, each checked on its own, then for clashes.
	TArray<TPair<FText, FName>> Names;
	Names.Emplace(LOCTEXT("SymbolSetting", "Symbol Attribute Name"), Settings->SymbolAttributeName);
	for (const int32 Axis : Axes)
	{
		Names.Emplace(LOCTEXT("SizeSetting", "Size Attribute Name"), AxisAttributeName(Settings->SizeAttributeName, Axis, Axes.Num()));
		Names.Emplace(LOCTEXT("ScalableSetting", "Scalable Attribute Name"), AxisAttributeName(Settings->ScalableAttributeName, Axis, Axes.Num()));
	}
	if (Settings->bOutputDebugColor)
	{
		Names.Emplace(LOCTEXT("ColorSetting", "Debug Color Attribute Name"), Settings->DebugColorAttributeName);
	}
	if (bToModuleInfo)
	{
		Names.Emplace(LOCTEXT("BuilderSetting", "Builder Attribute Name"), Settings->BuilderAttributeName);
	}
	for (int32 Index = 0; Index < Names.Num(); ++Index)
	{
		if (Names[Index].Value.IsNone())
		{
			PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("NameNone", "{0}: {1} is None. It is required: give it a name."),
				NodeName, Names[Index].Key), Context);
			return true;
		}
		for (int32 Other = 0; Other < Index; ++Other)
		{
			if (Names[Other].Value == Names[Index].Value)
			{
				PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("NameClash",
					"{0}: {1} and {2} are both '{3}'. Each attribute needs a name of its own."),
					NodeName, Names[Other].Key, Names[Index].Key, FText::FromName(Names[Index].Value)), Context);
				return true;
			}
		}
	}

	// GetInputsByPin returns a copy, and the rows point into it until the end: keep it alive here.
	const TArray<FPCGTaggedData> BuilderInputs = Context->InputData.GetInputsByPin(PCGUtilsDynMeshBuilderFactoryConstants::BuildersInputPin);
	TArray<FBuilderModuleRow> Rows;
	int32 InputIndex = 0;
	for (const FPCGTaggedData& Input : BuilderInputs)
	{
		const int32 ThisIndex = InputIndex++;
		const UPCGUtilsDynMeshBuilderFactoryData* Builder = Cast<UPCGUtilsDynMeshBuilderFactoryData>(Input.Data);
		if (!Builder)
		{
			PCGLog::LogWarningOnGraph(FText::Format(LOCTEXT("NotABuilder", "{0}: Builders input {1} is not a Builder and was skipped."),
				NodeName, FText::AsNumber(ThisIndex)), Context);
			continue;
		}
		FBuilderModuleRow& Row = Rows.AddDefaulted_GetRef();
		Row.Input = &Input;
		Row.Builder = Builder;
		Row.InputIndex = ThisIndex;
		Row.bValid = DescribeBuilder(Context, *Settings, NodeName, Axes, Row);
	}

	if (!bToModuleInfo)
	{
		// Each Builder comes out with the values on its @Data. One that failed comes out unchanged (the error says why).
		for (const FBuilderModuleRow& Row : Rows)
		{
			const UPCGUtilsDynMeshBuilderFactoryData* Out = Row.Builder;
			if (Row.bValid)
			{
				UPCGUtilsDynMeshBuilderFactoryData* Copy = Cast<UPCGUtilsDynMeshBuilderFactoryData>(Row.Builder->DuplicateData(Context));
				FPCGMetadataDomain* Domain = PCGUtilsDataDomain::GetMutableDataDomain(Copy);
				if (Copy && Domain)
				{
					PCGUtilsDataDomain::WriteValue<FName>(*Domain, Settings->SymbolAttributeName, Row.Symbol);
					for (const int32 Axis : Axes)
					{
						PCGUtilsDataDomain::WriteValue<double>(*Domain, AxisAttributeName(Settings->SizeAttributeName, Axis, Axes.Num()), Row.Size[Axis]);
						PCGUtilsDataDomain::WriteValue<bool>(*Domain, AxisAttributeName(Settings->ScalableAttributeName, Axis, Axes.Num()), Row.bScalable[Axis]);
					}
					if (Settings->bOutputDebugColor)
					{
						PCGUtilsDataDomain::WriteValue<FVector4>(*Domain, Settings->DebugColorAttributeName, Row.DebugColor);
					}
					Out = Copy;
				}
				else
				{
					PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("CopyFailed",
						"{0}: Builders input {1} could not be copied to write its @Data, so it comes out unchanged."),
						NodeName, FText::AsNumber(Row.InputIndex)), Context);
				}
			}
			FPCGTaggedData& Output = Context->OutputData.TaggedData.Add_GetRef(*Row.Input);
			Output.Data = Out;
			Output.Pin = PCGPinConstants::DefaultOutputLabel;
		}
		return true;
	}

	// One row per symbol: the grammar nodes keep only the first module of a symbol and warn about the rest.
	TMap<FName, int32> FirstInputBySymbol;
	TArray<const FBuilderModuleRow*> Kept;
	for (const FBuilderModuleRow& Row : Rows)
	{
		if (!Row.bValid)
		{
			continue;
		}
		if (const int32* First = FirstInputBySymbol.Find(Row.Symbol))
		{
			PCGLog::LogWarningOnGraph(FText::Format(LOCTEXT("DuplicateSymbol",
				"{0}: Builders inputs {1} and {2} both have the Symbol '{3}'. A grammar takes one module per symbol, so input {2} was left out."),
				NodeName, FText::AsNumber(*First), FText::AsNumber(Row.InputIndex), FText::FromName(Row.Symbol)), Context);
			continue;
		}
		FirstInputBySymbol.Add(Row.Symbol, Row.InputIndex);
		Kept.Add(&Row);
	}

	UPCGParamData* ModuleInfo = FPCGContext::NewObject_AnyThread<UPCGParamData>(Context);
	UPCGMetadata* Metadata = ModuleInfo->MutableMetadata();
	FPCGMetadataAttribute<FName>* SymbolAttribute = Metadata->CreateAttribute<FName>(Settings->SymbolAttributeName, NAME_None, false, true);
	FPCGMetadataAttribute<double>* SizeAttributes[3] = {nullptr, nullptr, nullptr};
	FPCGMetadataAttribute<bool>* ScalableAttributes[3] = {nullptr, nullptr, nullptr};
	for (const int32 Axis : Axes)
	{
		SizeAttributes[Axis] = Metadata->CreateAttribute<double>(AxisAttributeName(Settings->SizeAttributeName, Axis, Axes.Num()), 0.0, false, true);
		ScalableAttributes[Axis] = Metadata->CreateAttribute<bool>(AxisAttributeName(Settings->ScalableAttributeName, Axis, Axes.Num()), false, false, true);
	}
	FPCGMetadataAttribute<FVector4>* ColorAttribute = Settings->bOutputDebugColor
		? Metadata->CreateAttribute<FVector4>(Settings->DebugColorAttributeName, FVector4::One(), false, true) : nullptr;
	FPCGMetadataAttribute<FSoftObjectPath>* BuilderAttribute =
		Metadata->CreateAttribute<FSoftObjectPath>(Settings->BuilderAttributeName, FSoftObjectPath(), false, true);
	if (!SymbolAttribute || !BuilderAttribute)
	{
		PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("AttributeCreateFailed",
			"{0}: the Symbol or Builder attribute could not be created; check that their names are valid attribute names."), NodeName), Context);
		return true;
	}

	TArray<const UPCGUtilsDynMeshBuilderFactoryData*> ToStore;
	ToStore.Reserve(Kept.Num());
	for (const FBuilderModuleRow* Row : Kept)
	{
		ToStore.Add(Row->Builder);
	}
	const TArray<FSoftObjectPath> Paths = PCGUtilsStoredBuilder::Store(Context, ModuleInfo, ToStore);

	for (int32 Index = 0; Index < Kept.Num(); ++Index)
	{
		const FBuilderModuleRow& Row = *Kept[Index];
		const PCGMetadataEntryKey Key = Metadata->AddEntry();
		SymbolAttribute->SetValue(Key, Row.Symbol);
		for (const int32 Axis : Axes)
		{
			if (SizeAttributes[Axis]) { SizeAttributes[Axis]->SetValue(Key, Row.Size[Axis]); }
			if (ScalableAttributes[Axis]) { ScalableAttributes[Axis]->SetValue(Key, Row.bScalable[Axis]); }
		}
		if (ColorAttribute) { ColorAttribute->SetValue(Key, Row.DebugColor); }
		BuilderAttribute->SetValue(Key, Paths[Index]);
	}

	FPCGTaggedData& Output = Context->OutputData.TaggedData.Emplace_GetRef();
	Output.Data = ModuleInfo;
	Output.Pin = PCGPinConstants::DefaultOutputLabel;
	return true;
}

#undef LOCTEXT_NAMESPACE
