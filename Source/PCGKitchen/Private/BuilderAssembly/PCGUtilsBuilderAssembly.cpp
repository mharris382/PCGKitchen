// Copyright Max Harris

#include "BuilderAssembly/PCGUtilsBuilderAssembly.h"

#include "Materials/MaterialInterface.h"
#include "PCGGraph.h"

#define LOCTEXT_NAMESPACE "PCGUtilsBuilderAssembly"

namespace PCGUtilsBuilderAssemblyValidation
{
	const FName FittingGroup = TEXT("Fitting");
	const FName TransformGroup = TEXT("Transform");
	const FName MaterialGroup = TEXT("Material");
	const FName PaintGroup = TEXT("Paint");

	/** Group None: the whole entry is skipped. */
	void AddIssue(TArray<FPCGUtilsBuilderAssemblyIssue>& OutIssues, int32 LayerIndex, FName Group, const FText& Message)
	{
		FPCGUtilsBuilderAssemblyIssue& Issue = OutIssues.AddDefaulted_GetRef();
		Issue.LayerIndex = LayerIndex;
		Issue.bSkipsEntry = Group.IsNone();
		Issue.SkippedGroup = Group;
		Issue.Message = Message;
	}

	bool IsFiniteVector(const FVector& Value)
	{
		return FMath::IsFinite(Value.X) && FMath::IsFinite(Value.Y) && FMath::IsFinite(Value.Z);
	}

	bool HasAnyOverrideEnabled(const FPCGUtilsBuilderEntry& Entry)
	{
		return Entry.Fitting.bEnabled || Entry.Transform.bEnabled || Entry.Material.bEnabled || Entry.Paint.bEnabled;
	}
}

UPCGGraphInterface* UPCGUtilsBuilderAssemblyLibrary::GetEffectiveGraph(const FPCGUtilsBuilderEntry& Entry)
{
	// V1: the chosen interface, unchanged. Never GetGraph(): that would run an instance's base graph and lose the
	// instance's parameter values.
	return Entry.Graph;
}

FText UPCGUtilsBuilderAssemblyLibrary::DescribeEntry(FName PartName, int32 LayerIndex)
{
	const FText Part = PartName.IsNone() ? LOCTEXT("UnnamedPart", "Assembly") : FText::FromName(PartName);
	return LayerIndex == INDEX_NONE
		? FText::Format(LOCTEXT("MainEntry", "{0}: Main"), Part)
		: FText::Format(LOCTEXT("LayerEntry", "{0}: Layers[{1}]"), Part, FText::AsNumber(LayerIndex));
}

void UPCGUtilsBuilderAssemblyLibrary::ValidateEntry(const FPCGUtilsBuilderEntry& Entry, FName PartName, int32 LayerIndex,
	TArray<FPCGUtilsBuilderAssemblyIssue>& OutIssues)
{
	using namespace PCGUtilsBuilderAssemblyValidation;
	if (!Entry.bEnabled)
	{
		return;
	}
	const FText Where = DescribeEntry(PartName, LayerIndex);

	if (!GetEffectiveGraph(Entry))
	{
		// A main entry left as it is made (on, no graph, no overrides) is how an unused part looks: say nothing.
		if (LayerIndex != INDEX_NONE || HasAnyOverrideEnabled(Entry))
		{
			AddIssue(OutIssues, LayerIndex, NAME_None, FText::Format(LOCTEXT("NoGraph",
				"{0}: Graph is not set, and the entry is enabled. Expected a PCG graph or graph instance whose Out pin gives a Builder; the entry is skipped."),
				Where));
		}
		return;
	}

	if (Entry.Fitting.bEnabled)
	{
		if (Entry.Fitting.bOverridePaddingMin && !IsFiniteVector(Entry.Fitting.PaddingMin))
		{
			AddIssue(OutIssues, LayerIndex, FittingGroup, FText::Format(LOCTEXT("PaddingMinNotFinite",
				"{0}: Fitting.PaddingMin is {1}. Expected three finite numbers; the Fitting override is skipped."),
				Where, FText::FromString(Entry.Fitting.PaddingMin.ToString())));
		}
		if (Entry.Fitting.bOverridePaddingMax && !IsFiniteVector(Entry.Fitting.PaddingMax))
		{
			AddIssue(OutIssues, LayerIndex, FittingGroup, FText::Format(LOCTEXT("PaddingMaxNotFinite",
				"{0}: Fitting.PaddingMax is {1}. Expected three finite numbers; the Fitting override is skipped."),
				Where, FText::FromString(Entry.Fitting.PaddingMax.ToString())));
		}
	}

	if (Entry.Transform.bEnabled)
	{
		const FTransform& Transform = Entry.Transform.Transform;
		if (Transform.ContainsNaN())
		{
			AddIssue(OutIssues, LayerIndex, TransformGroup, FText::Format(LOCTEXT("TransformNaN",
				"{0}: Transform.Transform is {1}. Expected finite numbers; the Transform override is skipped."),
				Where, FText::FromString(Transform.ToHumanReadableString())));
		}
		else
		{
			const FVector Scale = Transform.GetScale3D();
			if (FMath::IsNearlyZero(Scale.X) || FMath::IsNearlyZero(Scale.Y) || FMath::IsNearlyZero(Scale.Z))
			{
				AddIssue(OutIssues, LayerIndex, TransformGroup, FText::Format(LOCTEXT("TransformZeroScale",
					"{0}: Transform.Transform has scale {1}. Expected no axis at zero; the Transform override is skipped."),
					Where, FText::FromString(Scale.ToString())));
			}
		}
	}

	if (Entry.Material.bEnabled)
	{
		const FText ModeText = StaticEnum<EPCGUtilsBuilderMaterialMode>()->GetDisplayNameTextByValue(static_cast<int64>(Entry.Material.Mode));
		if (Entry.Material.Material.IsNull())
		{
			AddIssue(OutIssues, LayerIndex, MaterialGroup, FText::Format(LOCTEXT("MaterialUnset",
				"{0}: Material.Material is not set, and Material.Mode is {1}. Expected a material; the Material override is skipped."),
				Where, ModeText));
		}
		if (Entry.Material.Mode == EPCGUtilsBuilderMaterialMode::WriteAttribute && Entry.Material.AttributeName.IsNone())
		{
			AddIssue(OutIssues, LayerIndex, MaterialGroup, FText::Format(LOCTEXT("MaterialAttributeNone",
				"{0}: Material.AttributeName is None, and Material.Mode is Write Attribute. Expected the name of the @Data attribute to write; the Material override is skipped."),
				Where));
		}
	}

	if (Entry.Paint.bEnabled)
	{
		if (Entry.Paint.Mode == EPCGUtilsBuilderPaintMode::ApplyPainter)
		{
			if (!Entry.Paint.PainterGraph)
			{
				AddIssue(OutIssues, LayerIndex, PaintGroup, FText::Format(LOCTEXT("PainterGraphUnset",
					"{0}: Paint.PainterGraph is not set, and Paint.Mode is Apply Painter. Expected a PCG graph or graph instance whose Out pin gives a Painter; the Paint override is skipped."),
					Where));
			}
		}
		else
		{
			if (Entry.Paint.Mode == EPCGUtilsBuilderPaintMode::SetVertexColor
				&& !Entry.Paint.bRed && !Entry.Paint.bGreen && !Entry.Paint.bBlue && !Entry.Paint.bAlpha)
			{
				AddIssue(OutIssues, LayerIndex, PaintGroup, FText::Format(LOCTEXT("PaintNoChannel",
					"{0}: Paint.Red, Green, Blue and Alpha are all off, and Paint.Mode is Set Vertex Color. Expected at least one channel ticked; the Paint override is skipped."),
					Where));
			}
			if (Entry.Paint.Mode == EPCGUtilsBuilderPaintMode::WriteAttribute && Entry.Paint.AttributeName.IsNone())
			{
				AddIssue(OutIssues, LayerIndex, PaintGroup, FText::Format(LOCTEXT("PaintAttributeNone",
					"{0}: Paint.AttributeName is None, and Paint.Mode is Write Attribute. Expected the name of the @Data attribute to write; the Paint override is skipped."),
					Where));
			}
			if (Entry.Paint.ValueType == EPCGUtilsBuilderPaintValueType::Scalar && !FMath::IsFinite(Entry.Paint.Scalar))
			{
				AddIssue(OutIssues, LayerIndex, PaintGroup, FText::Format(LOCTEXT("PaintScalarNotFinite",
					"{0}: Paint.Scalar is {1}. Expected a finite number; the Paint override is skipped."),
					Where, FText::FromString(FString::SanitizeFloat(Entry.Paint.Scalar))));
			}
		}
	}
}

bool UPCGUtilsBuilderAssemblyLibrary::ValidateAssembly(const FPCGUtilsBuilderAssembly& Assembly, FName PartName,
	TArray<FPCGUtilsBuilderAssemblyIssue>& OutIssues)
{
	const int32 Before = OutIssues.Num();
	if (!Assembly.bEnabled)
	{
		return true;
	}
	ValidateEntry(Assembly.Main, PartName, INDEX_NONE, OutIssues);
	for (int32 LayerIndex = 0; LayerIndex < Assembly.Layers.Num(); ++LayerIndex)
	{
		ValidateEntry(Assembly.Layers[LayerIndex], PartName, LayerIndex, OutIssues);
	}
	return OutIssues.Num() == Before;
}

#undef LOCTEXT_NAMESPACE
