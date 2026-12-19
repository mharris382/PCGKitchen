// Copyright Max Harris

#include "Elements/Painters/PCGDynMeshSelectionPainterSwitch.h"
#include "Helpers/PCGUtilsParallelInputs.h"

#include "Data/PCGDynamicMeshData.h"
#include "Elements/Painters/PCGUtilsPainterConstantOperation.h"
#include "Elements/Painters/PCGUtilsPainterShorthandHelpers.h"
#include "Factories/PCGUtilsDynMeshFactories.h"
#include "Factories/PCGUtilsDynMeshResultSelectionFactory.h"
#include "Factories/PCGUtilsDynMeshSelectionFactory.h"

#include "DynamicMesh/DynamicMesh3.h"
#include "PCGContext.h"
#include "PCGNode.h"
#include "PCGPin.h"
#include "Selections/GeometrySelection.h"
#include "Serialization/ArchiveCrc32.h"
#include "Utils/PCGLogErrors.h"

#define LOCTEXT_NAMESPACE "PCGDynMeshSelectionPainterSwitch"

namespace
{
	const FName SelectorPin = TEXT("Selector");
	const FName SelectedPainterPin = TEXT("Selected Painter");
	const FName UnselectedPainterPin = TEXT("Unselected Painter");

	class FSelectionPainterSwitchOperation final : public FPCGUtilsDynMeshPainterOperation
	{
	public:
		explicit FSelectionPainterSwitchOperation(const UPCGDynMeshSelectionPainterSwitchFactoryData* InFactory)
			: Factory(InFactory)
		{
		}

		virtual bool Initialize(const FPCGUtilsDynMeshPainterEvaluationContext& InPainterContext) override
		{
			if (!FPCGUtilsDynMeshPainterOperation::Initialize(InPainterContext) || !Factory)
			{
				return false;
			}
			if (!Factory->Selector)
			{
				PCGLog::LogErrorOnGraph(
					LOCTEXT("NoSelector", "Selection Painter Switch requires a Selector on its Selector pin."), Context);
				return false;
			}

			// A branch with a Painter is that Painter. One without is its value, read in Prepare: that is the first point
			// that sees the real target (see Painter | Constant).
			SelectedBranch = Factory->SelectedPainter ? Factory->SelectedPainter->CreateOperation(Context) : nullptr;
			UnselectedBranch = Factory->UnselectedPainter ? Factory->UnselectedPainter->CreateOperation(Context) : nullptr;
			return (Factory->SelectedPainter ? SelectedBranch && SelectedBranch->Initialize(InPainterContext) : true)
				&& (Factory->UnselectedPainter ? UnselectedBranch && UnselectedBranch->Initialize(InPainterContext) : true);
		}

		virtual bool Prepare(const FPCGUtilsDynMeshPainterEvaluationContext& InPainterContext) override
		{
			using namespace UE::Geometry;

			if (!PrepareBranch(InPainterContext, Factory->SelectedPainter, Factory->SelectedValue,
					LOCTEXT("SelectedValueLabel", "Painter selection: Selected Value"), SelectedBranch)
				|| !PrepareBranch(InPainterContext, Factory->UnselectedPainter, Factory->UnselectedValue,
					LOCTEXT("UnselectedValueLabel", "Painter selection: Unselected Value"), UnselectedBranch))
			{
				return false;
			}

			if (!InPainterContext.Mesh || !InPainterContext.MeshData)
			{
				PCGLog::LogErrorOnGraph(
					LOCTEXT("NoCanonicalView", "Selection Painter Switch needs a canonical Dynamic Mesh (with a DynMesh view) to evaluate its Selector."),
					Context);
				return false;
			}

			// Selectors classify mesh elements; a non-native target with vertices but no triangles is point data
			// (Point | Paint), where they would quietly select nothing and paint every point Unselected.
			if (!InPainterContext.bIsNativeDynMeshTarget && InPainterContext.Mesh->TriangleCount() == 0
				&& InPainterContext.Mesh->VertexCount() > 0)
			{
				PCGLog::LogErrorOnGraph(FText::Format(
					LOCTEXT("NoTriangles", "Selection Painter Switch needs a mesh target for its Selector; this target has {0} vertices and no triangles (point data cannot be classified by a DynMesh Selector)."),
					FText::AsNumber(InPainterContext.Mesh->VertexCount())), Context);
				return false;
			}

			// The Value Selection is evaluated over the COMPLETE canonical mesh, in the element type the Selector is
			// about. A face rule asked for vertices directly tests something else (By Normal: averaged vertex normals)
			// and misses faces, so its vertices are always taken from its faces.
			const FDynamicMesh3& Mesh = *InPainterContext.Mesh;
			const EGeometryElementType OwnType = PCGUtilsDynMeshBoundSelectors::GetOwnElementType(Factory->Selector)
				.Get(EGeometryElementType::Face);
			const bool bIsFaceRule = PCGUtilsDynMeshBoundSelectors::GetOwnElementType(Factory->Selector).IsSet()
				&& OwnType == EGeometryElementType::Face;
			bPerTriangle = Factory->Element == EPCGUtilsPainterSelectionElement::Triangles
				|| (Factory->Element == EPCGUtilsPainterSelectionElement::FromSelector && OwnType == EGeometryElementType::Face);

			if ((bPerTriangle || bIsFaceRule)
				&& !Select(InPainterContext, EGeometryElementType::Face, Mesh.MaxTriangleID(), SelectedTriangles))
			{
				return false;
			}
			if (!bIsFaceRule)
			{
				return Select(InPainterContext, EGeometryElementType::Vertex, Mesh.MaxVertexID(), SelectedVertices);
			}
			SelectedVertices.Init(false, Mesh.MaxVertexID());
			for (const int32 TriangleID : Mesh.TriangleIndicesItr())
			{
				if (!SelectedTriangles[TriangleID]) { continue; }
				const FIndex3i Corners = Mesh.GetTriangle(TriangleID);
				for (int32 Corner = 0; Corner < 3; ++Corner) { SelectedVertices[Corners[Corner]] = true; }
			}
			return true;
		}

		virtual bool UsesTriangles() const override
		{
			return bPerTriangle || (SelectedBranch && SelectedBranch->UsesTriangles()) || (UnselectedBranch && UnselectedBranch->UsesTriangles());
		}

		virtual EPCGUtilsDynMeshPainterValueType GetOutputType() const override
		{
			// A branch without an operation yet is a value, which is scalar.
			return ((SelectedBranch && SelectedBranch->GetOutputType() == EPCGUtilsDynMeshPainterValueType::Color)
				|| (UnselectedBranch && UnselectedBranch->GetOutputType() == EPCGUtilsDynMeshPainterValueType::Color))
				? EPCGUtilsDynMeshPainterValueType::Color
				: EPCGUtilsDynMeshPainterValueType::Scalar;
		}

		virtual FPCGUtilsDynMeshPainterValue Evaluate(
			const FPCGUtilsDynMeshPainterSample& Sample) const override
		{
			const bool bSelected = bPerTriangle && Sample.TriangleID != INDEX_NONE
				? SelectedTriangles.IsValidIndex(Sample.TriangleID) && SelectedTriangles[Sample.TriangleID]
				: SelectedVertices.IsValidIndex(Sample.VertexID) && SelectedVertices[Sample.VertexID];
			// Only the active branch is evaluated — no evaluate-both-and-lerp.
			return bSelected ? SelectedBranch->Evaluate(Sample) : UnselectedBranch->Evaluate(Sample);
		}

	private:
		bool Select(const FPCGUtilsDynMeshPainterEvaluationContext& InPainterContext,
			UE::Geometry::EGeometryElementType ElementType, int32 NumIDs, TBitArray<>& OutSelected) const
		{
			using namespace UE::Geometry;
			FPCGUtilsDynMeshSelectionDomain Domain;
			Domain.ElementType = ElementType;
			Domain.TopologyType = EGeometryTopologyType::Triangle;
			const FPCGUtilsDynMeshSelectionEvaluationContext SelectionContext(InPainterContext.MeshData, *InPainterContext.Mesh, Domain);
			FGeometrySelection Selection;
			if (!PCGUtilsDynMeshSelectionFactories::EvaluateFactory(Factory->Selector, SelectionContext, Context, Selection))
			{
				PCGLog::LogErrorOnGraph(FText::Format(
					LOCTEXT("SelectorEvalFailed", "Selection Painter Switch could not evaluate its Selector '{0}' in the {1} domain."),
					FText::FromString(Factory->Selector->GetClass()->GetName()),
					ElementType == EGeometryElementType::Face ? LOCTEXT("TriangleDomain", "triangle") : LOCTEXT("VertexDomain", "vertex")), Context);
				return false;
			}
			OutSelected.Init(false, NumIDs);
			for (const uint64 Encoded : Selection.Selection)
			{
				const int32 ID = static_cast<int32>(FGeoSelectionID(Encoded).GeometryID);
				if (OutSelected.IsValidIndex(ID)) { OutSelected[ID] = true; }
			}
			return true;
		}

		/** Prepares the branch's Painter, or makes the operation of its value for this target. */
		bool PrepareBranch(const FPCGUtilsDynMeshPainterEvaluationContext& InPainterContext, const UPCGUtilsDynMeshPainterFactoryData* Painter,
			const FPCGUtilsInputShorthandFloat& Value, const FText& ValueLabel, TSharedPtr<FPCGUtilsDynMeshPainterOperation>& Branch) const
		{
			if (Painter)
			{
				return Branch && Branch->Prepare(InPainterContext);
			}
			float Scalar = 0.0f;
			FText Error;
			if (!Value.TryReadDataValue(InPainterContext.MeshData, Scalar, Error, ValueLabel, InPainterContext.DataSetIndex))
			{
				PCGLog::LogErrorOnGraph(Error, Context);
				return false;
			}
			if (!FMath::IsFinite(Scalar))
			{
				PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("NonFiniteValue", "{0} (input {1}) is not a finite number."),
					ValueLabel, FText::AsNumber(InPainterContext.DataSetIndex)), Context);
				return false;
			}
			Branch = MakeShared<FPCGUtilsPainterConstantOperation>(Scalar);
			return Branch->Initialize(InPainterContext) && Branch->Prepare(InPainterContext);
		}

		TObjectPtr<const UPCGDynMeshSelectionPainterSwitchFactoryData> Factory;
		TSharedPtr<FPCGUtilsDynMeshPainterOperation> SelectedBranch;
		TSharedPtr<FPCGUtilsDynMeshPainterOperation> UnselectedBranch;
		TBitArray<> SelectedVertices;
		TBitArray<> SelectedTriangles;
		bool bPerTriangle = false;
	};
}

TSharedPtr<FPCGUtilsDynMeshPainterOperation>
UPCGDynMeshSelectionPainterSwitchFactoryData::CreateOperationInternal() const
{
	return MakeShared<FSelectionPainterSwitchOperation>(this);
}

void UPCGDynMeshSelectionPainterSwitchFactoryData::AddToCrc(FArchiveCrc32& Ar, bool bFullDataCrc) const
{
	Super::AddToCrc(Ar, bFullDataCrc);
	if (!bFullDataCrc)
	{
		return;
	}
	uint32 SelectorCrc = Selector ? Selector->GetOrComputeCrc(true).GetValue() : 0;
	uint32 SelPainterCrc = SelectedPainter ? SelectedPainter->GetOrComputeCrc(true).GetValue() : 0;
	uint32 UnselPainterCrc = UnselectedPainter ? UnselectedPainter->GetOrComputeCrc(true).GetValue() : 0;
	uint8 ElementValue = static_cast<uint8>(Element);
	Ar << ElementValue << SelectorCrc << SelPainterCrc << UnselPainterCrc;
	PCGUtilsPainterShorthands::AddToCrc(Ar, SelectedValue, SelectedValue.Constant);
	PCGUtilsPainterShorthands::AddToCrc(Ar, UnselectedValue, UnselectedValue.Constant);
}

// --- Shared provider base --------------------------------------------------------------------------------

FName UPCGDynMeshSelectionPainterSwitchProviderSettingsBase::GetMainOutputPin() const
{
	return PCGUtilsDynMeshPainterConstants::OutputPin;
}

const FPCGDataTypeBaseId& UPCGDynMeshSelectionPainterSwitchProviderSettingsBase::GetFactoryTypeId() const
{
	return FPCGUtilsDynMeshPainterFactoryDataTypeInfo::AsId();
}

TArray<FPCGPinProperties> UPCGDynMeshSelectionPainterSwitchProviderSettingsBase::InputPinProperties() const
{
	TArray<FPCGPinProperties> Pins;
	Pins.Emplace_GetRef(SelectorPin, FPCGUtilsDynMeshSelectionFactoryDataTypeInfo::AsId(), false, false)
		.SetRequiredPin();
	if (ExposesPainterBranchPins())
	{
		Pins.Emplace(SelectedPainterPin, FPCGUtilsDynMeshPainterFactoryDataTypeInfo::AsId(), false, false);
		Pins.Emplace(UnselectedPainterPin, FPCGUtilsDynMeshPainterFactoryDataTypeInfo::AsId(), false, false);
	}
	return Pins;
}

UPCGUtilsDynMeshFactoryData* UPCGDynMeshSelectionPainterSwitchProviderSettingsBase::CreateFactory(
	FPCGContext* InContext, UPCGUtilsDynMeshFactoryData* InFactory) const
{
	TArray<TObjectPtr<const UPCGUtilsDynMeshSelectionFactoryData>> Selectors;
	if (!PCGUtilsDynMeshFactories::GetInputFactories(
		InContext, SelectorPin, Selectors, PCGUtilsDynMeshFactories::GetSelectionFactoryTypes(), true))
	{
		return nullptr;
	}
	if (Selectors.Num() != 1)
	{
		PCGLog::LogErrorOnGraph(
			LOCTEXT("OneSelector", "Selection Painter Switch accepts exactly one Selector."), InContext);
		return nullptr;
	}

	const UPCGUtilsDynMeshPainterFactoryData* SelectedPainter = nullptr;
	const UPCGUtilsDynMeshPainterFactoryData* UnselectedPainter = nullptr;
	if (ExposesPainterBranchPins())
	{
		if (!PCGUtilsDynMeshPainterFactories::GetSinglePainter(InContext, SelectedPainterPin, SelectedPainter, false)
			|| !PCGUtilsDynMeshPainterFactories::GetSinglePainter(InContext, UnselectedPainterPin, UnselectedPainter, false))
		{
			return nullptr;
		}
	}

	UPCGDynMeshSelectionPainterSwitchFactoryData* Factory = InFactory
		? Cast<UPCGDynMeshSelectionPainterSwitchFactoryData>(InFactory)
		: PCGUtilsAsyncObjects::NewObject<UPCGDynMeshSelectionPainterSwitchFactoryData>(InContext);
	if (!Factory)
	{
		return nullptr;
	}

	Factory->Priority = Priority;
	Factory->Selector = Selectors[0];
	Factory->Element = PaintPer;
	Factory->SelectedPainter = SelectedPainter;
	Factory->UnselectedPainter = UnselectedPainter;
	Factory->SelectedValue = SelectedValue;
	Factory->UnselectedValue = UnselectedValue;
	return Super::CreateFactory(InContext, Factory);
}

#if WITH_EDITOR
TArray<FPCGSettingsOverridableParam> UPCGDynMeshSelectionPainterSwitchProviderSettingsBase::GatherOverridableParams() const
{
	TArray<FPCGSettingsOverridableParam> Params = Super::GatherOverridableParams();
	PCGUtilsInputShorthands::ApplyOverrideLabels(Params);
	return Params;
}
#endif

// --- Selection to Painter (mask of two values) --------------------------------------------------------------

#if WITH_EDITOR
FText UPCGDynMeshSelectionToPainterProviderSettings::GetDefaultNodeTitle() const
{
	return LOCTEXT("SelToPainterTitle", "Painter | From Selection");
}

FText UPCGDynMeshSelectionToPainterProviderSettings::GetNodeTooltipText() const
{
	return LOCTEXT("SelToPainterTooltip",
		"Converts a DynMesh selection into a scalar mask Painter: what the Selector selects returns Selected Value (default 1), the rest returns Unselected Value (default 0). Each value is a constant or is read from each mesh's @Data. Selected triangles are painted with a hard border; set Paint Per to Vertices for a border that fades. To give a branch a Painter instead of a value, use Painter | Selection Switch.");
}
#endif

// --- Selection Painter Switch (full multiplexer) -----------------------------------------------------

#if WITH_EDITOR
FText UPCGDynMeshSelectionPainterSwitchProviderSettings::GetDefaultNodeTitle() const
{
	return LOCTEXT("SwitchTitle", "Painter | Selection Switch");
}

FText UPCGDynMeshSelectionPainterSwitchProviderSettings::GetNodeTooltipText() const
{
	return LOCTEXT("SwitchTooltip",
		"Binary Painter multiplexer driven by a DynMesh Selector. Selected triangles take the Selected branch and the rest the Unselected branch, with a hard border (set Paint Per to Vertices for one that fades); each branch is the Painter wired to its pin, or Selected Value / Unselected Value (a constant, or read from each mesh's @Data) while nothing is wired. Only the chosen branch is evaluated. The Selector classifies the whole canonical mesh and is independent of the outer paint Write Selection.");
}

bool UPCGDynMeshSelectionPainterSwitchProviderSettings::CanEditChange(const FProperty* InProperty) const
{
	if (!Super::CanEditChange(InProperty))
	{
		return false;
	}
	const FName Name = InProperty ? InProperty->GetFName() : NAME_None;
	const FName Pin = Name == GET_MEMBER_NAME_CHECKED(UPCGDynMeshSelectionPainterSwitchProviderSettings, SelectedValue) ? SelectedPainterPin
		: Name == GET_MEMBER_NAME_CHECKED(UPCGDynMeshSelectionPainterSwitchProviderSettings, UnselectedValue) ? UnselectedPainterPin
		: FName(NAME_None);
	const UPCGNode* Node = Pin.IsNone() ? nullptr : Cast<UPCGNode>(GetOuter());
	const UPCGPin* BranchPin = Node ? Node->GetInputPin(Pin) : nullptr;
	return !BranchPin || BranchPin->EdgeCount() == 0;
}
#endif

bool UPCGDynMeshSelectionPainterSwitchFactoryData::CanEvaluateDeferred(FText& OutReason) const
{
	for (const UPCGUtilsDynMeshPainterFactoryData* Branch : { SelectedPainter.Get(), UnselectedPainter.Get() })
	{
		if (Branch && !Branch->CanEvaluateDeferred(OutReason)) { return false; }
	}
	return true;
}

#undef LOCTEXT_NAMESPACE
