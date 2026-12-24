// Copyright Max Harris

#include "BuilderAssembly/PCGGetBuilderAssembly.h"

#include "GameFramework/Actor.h"
#include "Helpers/PCGBlueprintHelpers.h"
#include "Materials/MaterialInterface.h"
#include "Metadata/PCGMetadata.h"
#include "PCGComponent.h"
#include "PCGGraph.h"
#include "PCGParamData.h"
#include "PCGPin.h"
#include "PCGUtilsSettingsCategories.h"
#include "Utils/PCGLogErrors.h"

#define LOCTEXT_NAMESPACE "PCGGetBuilderAssembly"

namespace PCGGetBuilderAssemblyConstants
{
	const FName MainPin = TEXT("Main");
	const FName LayersPin = TEXT("Layers");

	const FName OperationMain = TEXT("Main");
	const FName ModeNone = TEXT("None");
	const FName PaintApplyPainter = TEXT("ApplyPainter");
	const FName PaintWriteScalar = TEXT("WriteScalar");
	const FName PaintWriteColor = TEXT("WriteColor");
	const FName PaintSetVertexColor = TEXT("SetVertexColor");

	/** Writes one row. A name set to None is not written. */
	struct FBuilderAssemblyRowWriter
	{
		UPCGMetadata* Metadata = nullptr;
		PCGMetadataEntryKey Key = PCGInvalidEntryKey;

		template <typename T>
		void Set(FName Name, const T& Value) const
		{
			if (Name.IsNone())
			{
				return;
			}
			if (FPCGMetadataAttribute<T>* Attribute = Metadata->FindOrCreateAttribute<T>(Name, T{}, /*bAllowsInterpolation=*/false))
			{
				Attribute->SetValue(Key, Value);
			}
		}
	};

	/** The name of an enum value without its type: Separate, Marker, AssignIfUnassigned. */
	template <typename EnumType>
	FName BuilderAssemblyEnumName(EnumType Value)
	{
		return FName(*StaticEnum<EnumType>()->GetNameStringByValue(static_cast<int64>(Value)));
	}

	int64 BuilderAssemblyBooleanOperation(EPCGUtilsBuilderLayerOperation Operation)
	{
		// EGeometryScriptBooleanOperation: Union 0, Intersection 1, Subtract 2.
		switch (Operation)
		{
		case EPCGUtilsBuilderLayerOperation::Intersect: return 1;
		case EPCGUtilsBuilderLayerOperation::Subtract: return 2;
		default: return 0;
		}
	}
}

#if WITH_EDITOR
FText UPCGGetBuilderAssemblySettings::GetDefaultNodeTitle() const
{
	return LOCTEXT("Title", "Builder | Get Assembly");
}

FText UPCGGetBuilderAssemblySettings::GetNodeTooltipText() const
{
	return LOCTEXT("Tooltip", "Reads one Builder Assembly property from the actor that owns the PCG component. Main gives the main entry's row, Layers gives one attribute set per layer, in order. Disabled entries and entries with no graph give nothing, so the graphs after this node do not run for them. Connect the pins to Assemble Builders.");
}

EPCGSettingsType UPCGGetBuilderAssemblySettings::GetType() const
{
	return PCGUtilsSettingsCategories::AsSettingsType(PCGUtilsSettingsCategories::EValue::Params);
}
#endif

FString UPCGGetBuilderAssemblySettings::GetAdditionalTitleInformation() const
{
	return PropertyName.IsNone() ? FString() : PropertyName.ToString();
}

TArray<FPCGPinProperties> UPCGGetBuilderAssemblySettings::OutputPinProperties() const
{
	using namespace PCGGetBuilderAssemblyConstants;
	TArray<FPCGPinProperties> Pins;
	FPCGPinProperties& Main = Pins.Emplace_GetRef(MainPin, EPCGDataType::Param, /*bAllowMultipleConnections=*/true, /*bAllowMultipleData=*/false);
#if WITH_EDITOR
	Main.Tooltip = LOCTEXT("MainPinTooltip", "One attribute set with one row: the main entry. Nothing when the assembly or the main entry is off, or the main entry has no graph.");
#endif
	FPCGPinProperties& Layers = Pins.Emplace_GetRef(LayersPin, EPCGDataType::Param, /*bAllowMultipleConnections=*/true, /*bAllowMultipleData=*/true);
#if WITH_EDITOR
	Layers.Tooltip = LOCTEXT("LayersPinTooltip", "One attribute set per layer that runs, each with one row, in the order of the Layers array. Disabled layers and layers with no graph are left out.");
#endif
	return Pins;
}

FPCGElementPtr UPCGGetBuilderAssemblySettings::CreateElement() const
{
	return MakeShared<FPCGGetBuilderAssemblyElement>();
}

FName UPCGGetBuilderAssemblySettings::GetEffectivePartName() const
{
	if (!PartName.IsNone())
	{
		return PartName;
	}
	FString Path = PropertyName.ToString();
	int32 LastDot = INDEX_NONE;
	if (Path.FindLastChar(TEXT('.'), LastDot))
	{
		Path.RightChopInline(LastDot + 1);
	}
	return Path.IsEmpty() ? NAME_None : FName(*Path);
}

const FPCGUtilsBuilderAssembly* UPCGGetBuilderAssemblySettings::FindAssembly(const UObject* Object, const FString& PropertyPath, FText& OutError)
{
	if (!Object)
	{
		OutError = LOCTEXT("NoObject", "there is no actor to read from: the graph is not running on a PCG component that has an owner.");
		return nullptr;
	}
	TArray<FString> Names;
	PropertyPath.ParseIntoArray(Names, TEXT("."), /*InCullEmpty=*/true);
	if (Names.IsEmpty() || PropertyPath == TEXT("None"))
	{
		OutError = LOCTEXT("NoPropertyName", "Property Name is None. Expected the name of a Builder Assembly property on the actor.");
		return nullptr;
	}

	const UStruct* Type = Object->GetClass();
	const void* Container = Object;
	FString TypeName = Object->GetClass()->GetName();
	for (int32 Index = 0; Index < Names.Num(); ++Index)
	{
		const FProperty* Property = FindFProperty<FProperty>(Type, FName(*Names[Index]));
		if (!Property)
		{
			OutError = FText::Format(LOCTEXT("NotAProperty", "'{0}' (step {1} of Property Name '{2}') is not a property of {3}."),
				FText::FromString(Names[Index]), FText::AsNumber(Index + 1), FText::FromString(PropertyPath), FText::FromString(TypeName));
			return nullptr;
		}
		const FStructProperty* StructProperty = CastField<FStructProperty>(Property);
		if (Index == Names.Num() - 1)
		{
			if (!StructProperty || !StructProperty->Struct->IsChildOf(FPCGUtilsBuilderAssembly::StaticStruct()))
			{
				OutError = FText::Format(LOCTEXT("NotAnAssembly", "Property '{0}' of {1} is a {2}. Expected a Builder Assembly (FPCGUtilsBuilderAssembly)."),
					FText::FromString(Names[Index]), FText::FromString(TypeName), FText::FromString(Property->GetCPPType()));
				return nullptr;
			}
			return StructProperty->ContainerPtrToValuePtr<FPCGUtilsBuilderAssembly>(Container);
		}
		if (StructProperty)
		{
			Container = StructProperty->ContainerPtrToValuePtr<void>(Container);
			Type = StructProperty->Struct;
			TypeName = StructProperty->Struct->GetName();
		}
		else if (const FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(Property))
		{
			const UObject* Next = ObjectProperty->GetObjectPropertyValue_InContainer(Container);
			if (!Next)
			{
				OutError = FText::Format(LOCTEXT("NullStep", "'{0}' (step {1} of Property Name '{2}') is empty on {3}, so the rest of the path cannot be read."),
					FText::FromString(Names[Index]), FText::AsNumber(Index + 1), FText::FromString(PropertyPath), FText::FromString(TypeName));
				return nullptr;
			}
			Container = Next;
			Type = Next->GetClass();
			TypeName = Next->GetClass()->GetName();
		}
		else
		{
			OutError = FText::Format(LOCTEXT("CannotFollow", "'{0}' (step {1} of Property Name '{2}') is a {3}. Only a struct or an object can be followed by another name."),
				FText::FromString(Names[Index]), FText::AsNumber(Index + 1), FText::FromString(PropertyPath), FText::FromString(Property->GetCPPType()));
			return nullptr;
		}
	}
	return nullptr;
}

void UPCGGetBuilderAssemblySettings::BuildRows(const FPCGUtilsBuilderAssembly& Assembly, FPCGContext* Context,
	UPCGParamData*& OutMain, TArray<UPCGParamData*>& OutLayers, TArray<FPCGUtilsBuilderAssemblyIssue>& OutIssues) const
{
	using namespace PCGGetBuilderAssemblyConstants;
	OutMain = nullptr;
	OutLayers.Reset();
	if (!Assembly.bEnabled)
	{
		return;
	}
	const FName Part = GetEffectivePartName();
	const FPCGUtilsBuilderAssemblyAttributeNames& Names = AttributeNames;

	const auto MakeRow = [this, Context, Part, &Names, &OutIssues](const FPCGUtilsBuilderEntry& Entry, int32 LayerIndex,
		const FPCGUtilsBuilderLayer* Layer) -> UPCGParamData*
	{
		const int32 FirstIssue = OutIssues.Num();
		UPCGUtilsBuilderAssemblyLibrary::ValidateEntry(Entry, Part, LayerIndex, OutIssues);
		if (!Entry.bEnabled)
		{
			return nullptr;
		}
		const UPCGGraphInterface* Graph = UPCGUtilsBuilderAssemblyLibrary::GetEffectiveGraph(Entry);
		if (!Graph)
		{
			return nullptr;
		}
		// The groups an issue named are written as off.
		TSet<FName> Skipped;
		for (int32 Index = FirstIssue; Index < OutIssues.Num(); ++Index)
		{
			Skipped.Add(OutIssues[Index].SkippedGroup);
		}
		const bool bFitting = Entry.Fitting.bEnabled && !Skipped.Contains(TEXT("Fitting"));
		const bool bTransform = Entry.Transform.bEnabled && !Skipped.Contains(TEXT("Transform"));
		const bool bMaterial = Entry.Material.bEnabled && !Skipped.Contains(TEXT("Material"));
		const bool bPaint = Entry.Paint.bEnabled && !Skipped.Contains(TEXT("Paint"));

		UPCGParamData* Data = Context ? FPCGContext::NewObject_AnyThread<UPCGParamData>(Context) : NewObject<UPCGParamData>();
		FBuilderAssemblyRowWriter Row;
		Row.Metadata = Data->MutableMetadata();
		Row.Key = Row.Metadata->AddEntry();

		Row.Set<FName>(Names.Part, Part);
		Row.Set<int32>(Names.LayerIndex, LayerIndex);
		Row.Set<FSoftObjectPath>(Names.Graph, FSoftObjectPath(Graph));
		Row.Set<FName>(Names.Operation, Layer ? BuilderAssemblyEnumName(Layer->Operation) : OperationMain);
		Row.Set<int64>(Names.BooleanOperation, Layer ? BuilderAssemblyBooleanOperation(Layer->Operation) : 0);
		Row.Set<FName>(Names.FitTarget, BuilderAssemblyEnumName(Layer ? Layer->FitTarget : EPCGUtilsBuilderFitTarget::Marker));

		const FPCGUtilsBuilderFittingOverride& Fitting = Entry.Fitting;
		Row.Set<bool>(Names.OverrideScaleToFit, bFitting && Fitting.bOverrideScaleToFit);
		Row.Set<int64>(Names.ScaleToFitMode, static_cast<int64>(Fitting.ScaleToFit.ScaleToFitMode));
		Row.Set<int64>(Names.ScaleToFit, static_cast<int64>(Fitting.ScaleToFit.ScaleToFit));
		Row.Set<int64>(Names.ScaleToFitX, static_cast<int64>(Fitting.ScaleToFit.ScaleToFitX));
		Row.Set<int64>(Names.ScaleToFitY, static_cast<int64>(Fitting.ScaleToFit.ScaleToFitY));
		Row.Set<int64>(Names.ScaleToFitZ, static_cast<int64>(Fitting.ScaleToFit.ScaleToFitZ));
		Row.Set<bool>(Names.OverrideJustification, bFitting && Fitting.bOverrideJustification);
		Row.Set<bool>(Names.DoJustifyX, Fitting.Justification.bDoJustifyX);
		Row.Set<bool>(Names.DoJustifyY, Fitting.Justification.bDoJustifyY);
		Row.Set<bool>(Names.DoJustifyZ, Fitting.Justification.bDoJustifyZ);
		if (!Names.JustifyAxisPrefix.IsEmpty())
		{
			const FPCGUtilsSingleJustifyDetails* Axes[3] = {
				&Fitting.Justification.JustifyX, &Fitting.Justification.JustifyY, &Fitting.Justification.JustifyZ };
			const TCHAR* AxisNames[3] = { TEXT("X"), TEXT("Y"), TEXT("Z") };
			for (int32 Axis = 0; Axis < 3; ++Axis)
			{
				const FString Prefix = Names.JustifyAxisPrefix + AxisNames[Axis] + TEXT("/");
				Row.Set<int64>(FName(*(Prefix + TEXT("From"))), static_cast<int64>(Axes[Axis]->From));
				Row.Set<double>(FName(*(Prefix + TEXT("FromValue"))), Axes[Axis]->FromValue);
				Row.Set<int64>(FName(*(Prefix + TEXT("To"))), static_cast<int64>(Axes[Axis]->To));
				Row.Set<double>(FName(*(Prefix + TEXT("ToValue"))), Axes[Axis]->ToValue);
			}
		}
		Row.Set<bool>(Names.OverridePaddingMin, bFitting && Fitting.bOverridePaddingMin);
		Row.Set<FVector>(Names.PaddingMin, bFitting ? Fitting.PaddingMin : FVector::ZeroVector);
		Row.Set<bool>(Names.OverridePaddingMax, bFitting && Fitting.bOverridePaddingMax);
		Row.Set<FVector>(Names.PaddingMax, bFitting ? Fitting.PaddingMax : FVector::ZeroVector);

		const FTransform Adjust = bTransform ? Entry.Transform.Transform : FTransform::Identity;
		Row.Set<bool>(Names.TransformEnabled, bTransform);
		Row.Set<FVector>(Names.TransformOffsetMin, Adjust.GetTranslation());
		Row.Set<FVector>(Names.TransformOffsetMax, Adjust.GetTranslation());
		Row.Set<FRotator>(Names.TransformRotationMin, Adjust.Rotator());
		Row.Set<FRotator>(Names.TransformRotationMax, Adjust.Rotator());
		Row.Set<FVector>(Names.TransformScaleMin, Adjust.GetScale3D());
		Row.Set<FVector>(Names.TransformScaleMax, Adjust.GetScale3D());

		const bool bSetMaterialMode = bMaterial && Entry.Material.Mode != EPCGUtilsBuilderMaterialMode::WriteAttribute;
		Row.Set<FName>(Names.MaterialMode, bMaterial ? BuilderAssemblyEnumName(Entry.Material.Mode) : ModeNone);
		// EPCGUtilsBuilderMaterialMode's first three values are DynMesh | Set Material's three modes, in its order.
		Row.Set<int64>(Names.MaterialAssignMode, bSetMaterialMode ? static_cast<int64>(Entry.Material.Mode) : 0);
		Row.Set<FSoftObjectPath>(Names.Material, bMaterial ? Entry.Material.Material.ToSoftObjectPath() : FSoftObjectPath());
		Row.Set<FName>(Names.MaterialAttributeName, Entry.Material.AttributeName);

		FName PaintMode = ModeNone;
		if (bPaint)
		{
			PaintMode = Entry.Paint.Mode == EPCGUtilsBuilderPaintMode::ApplyPainter ? PaintApplyPainter
				: Entry.Paint.Mode == EPCGUtilsBuilderPaintMode::SetVertexColor ? PaintSetVertexColor
				: Entry.Paint.ValueType == EPCGUtilsBuilderPaintValueType::Scalar ? PaintWriteScalar : PaintWriteColor;
		}
		Row.Set<FName>(Names.PaintMode, PaintMode);
		Row.Set<FSoftObjectPath>(Names.PainterGraph,
			PaintMode == PaintApplyPainter ? FSoftObjectPath(Entry.Paint.PainterGraph.Get()) : FSoftObjectPath());
		Row.Set<double>(Names.PaintScalar, Entry.Paint.Scalar);
		Row.Set<FVector4>(Names.PaintColor, FVector4(Entry.Paint.Color.R, Entry.Paint.Color.G, Entry.Paint.Color.B, Entry.Paint.Color.A));
		Row.Set<FName>(Names.PaintAttributeName, Entry.Paint.AttributeName);
		// Set Vertex Color: one Vector4 whichever the value type, so the graph needs a single Constant Painter.
		const bool bSetScalar = Entry.Paint.ValueType == EPCGUtilsBuilderPaintValueType::Scalar;
		Row.Set<FVector4>(Names.PaintVertexColor, bSetScalar
			? FVector4(Entry.Paint.Scalar, Entry.Paint.Scalar, Entry.Paint.Scalar, Entry.Paint.Scalar)
			: FVector4(Entry.Paint.Color.R, Entry.Paint.Color.G, Entry.Paint.Color.B, Entry.Paint.Color.A));
		Row.Set<bool>(Names.PaintRed, Entry.Paint.bRed);
		Row.Set<bool>(Names.PaintGreen, Entry.Paint.bGreen);
		Row.Set<bool>(Names.PaintBlue, Entry.Paint.bBlue);
		Row.Set<bool>(Names.PaintAlpha, Entry.Paint.bAlpha);

		// What the graphs branch on, worked out here so they need no comparisons of their own.
		const EPCGUtilsBuilderLayerOperation Operation = Layer ? Layer->Operation : EPCGUtilsBuilderLayerOperation::Union;
		const EPCGUtilsBuilderFitTarget FitTarget = Layer ? Layer->FitTarget : EPCGUtilsBuilderFitTarget::Marker;
		const bool bSeparate = Layer && Operation == EPCGUtilsBuilderLayerOperation::Separate;
		Row.Set<bool>(Names.IsSeparate, bSeparate);
		Row.Set<bool>(Names.IsUnion, Layer && Operation == EPCGUtilsBuilderLayerOperation::Union);
		Row.Set<int32>(Names.FitTargetIndex, static_cast<int32>(FitTarget));
		Row.Set<int64>(Names.RealizeOutputMode, bSeparate ? 2 : 1);
		Row.Set<bool>(Names.ApplyMaterial, bSetMaterialMode);
		Row.Set<bool>(Names.WriteMaterialAttribute, bMaterial && !bSetMaterialMode);
		Row.Set<FString>(Names.MaterialAttributeTarget, TEXT("@Data.") + Entry.Material.AttributeName.ToString());
		Row.Set<bool>(Names.ApplyPainter, PaintMode == PaintApplyPainter);
		Row.Set<bool>(Names.WritePaintScalar, PaintMode == PaintWriteScalar);
		Row.Set<bool>(Names.WritePaintColor, PaintMode == PaintWriteColor);
		Row.Set<bool>(Names.SetVertexColor, PaintMode == PaintSetVertexColor);
		Row.Set<FString>(Names.PaintAttributeTarget, TEXT("@Data.") + Entry.Paint.AttributeName.ToString());
		const FText Described = UPCGUtilsBuilderAssemblyLibrary::DescribeEntry(Part, LayerIndex);
		Row.Set<FString>(Names.MissingFrameMessage, FText::Format(LOCTEXT("MissingFrame",
			"{0}: Fit Target is {1}, but there is nothing to fit to ({2}). The layer was skipped."),
			Described, FText::FromName(BuilderAssemblyEnumName(FitTarget)),
			FitTarget == EPCGUtilsBuilderFitTarget::Marker ? LOCTEXT("MissingFrameMarker", "no target point reached it")
			: FitTarget == EPCGUtilsBuilderFitTarget::Main ? LOCTEXT("MissingFrameMain", "the main entry is off, has no graph or built nothing")
			: LOCTEXT("MissingFrameAccumulated", "no part has been built yet when this layer runs")).ToString());
		Row.Set<FString>(Names.MissingOperandMessage, FText::Format(LOCTEXT("MissingOperand",
			"{0}: Operation is {1}, but there is no part to apply it to, or the layer built nothing. The layer was skipped. Expected a main part, or an earlier Union layer."),
			Described, FText::FromName(BuilderAssemblyEnumName(Operation))).ToString());
		return Data;
	};

	OutMain = MakeRow(Assembly.Main, INDEX_NONE, nullptr);
	for (int32 LayerIndex = 0; LayerIndex < Assembly.Layers.Num(); ++LayerIndex)
	{
		if (UPCGParamData* Row = MakeRow(Assembly.Layers[LayerIndex], LayerIndex, &Assembly.Layers[LayerIndex]))
		{
			OutLayers.Add(Row);
		}
	}
}

bool FPCGGetBuilderAssemblyElement::ExecuteInternal(FPCGContext* InContext) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPCGGetBuilderAssemblyElement::ExecuteInternal);
	check(InContext);
	const UPCGGetBuilderAssemblySettings* Settings = InContext->GetInputSettings<UPCGGetBuilderAssemblySettings>();
	check(Settings);

	const UPCGComponent* Component = UPCGBlueprintHelpers::GetOriginalComponent(*InContext);
	const AActor* Actor = Component ? Component->GetOwner() : InContext->GetTargetActor(nullptr);

	FText FindError;
	const FPCGUtilsBuilderAssembly* Assembly = UPCGGetBuilderAssemblySettings::FindAssembly(Actor, Settings->PropertyName.ToString(), FindError);
	if (!Assembly)
	{
		PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("FindFailed", "Builder | Get Assembly: {0}"), FindError), InContext);
		return true;
	}

	UPCGParamData* Main = nullptr;
	TArray<UPCGParamData*> Layers;
	TArray<FPCGUtilsBuilderAssemblyIssue> Issues;
	Settings->BuildRows(*Assembly, InContext, Main, Layers, Issues);
	for (const FPCGUtilsBuilderAssemblyIssue& Issue : Issues)
	{
		PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("Issue", "Builder | Get Assembly: {0}"), Issue.Message), InContext);
	}

	if (Main)
	{
		FPCGTaggedData& Output = InContext->OutputData.TaggedData.Emplace_GetRef();
		Output.Data = Main;
		Output.Pin = PCGGetBuilderAssemblyConstants::MainPin;
	}
	for (UPCGParamData* Layer : Layers)
	{
		FPCGTaggedData& Output = InContext->OutputData.TaggedData.Emplace_GetRef();
		Output.Data = Layer;
		Output.Pin = PCGGetBuilderAssemblyConstants::LayersPin;
	}
	return true;
}

#undef LOCTEXT_NAMESPACE
