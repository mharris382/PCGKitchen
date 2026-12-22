#include "Elements/PCGUtilsDynMeshPinBadge.h"

#include "Data/PCGDynamicMeshSelectionData.h"
#include "Data/Registry/PCGDataTypeIdentifier.h"
#include "Factories/PCGUtilsDynMeshBuilderFactory.h"
#include "PCGPin.h"
#include "PCGSettings.h"
#include "Pieces/PCGUtilsDynMeshPieceProvider.h"

#define LOCTEXT_NAMESPACE "PCGUtilsDynMeshPinBadge"

namespace PCGUtilsDynMeshPinBadge
{
	namespace Private
	{
		FPCGDataTypeIdentifier MeshTypes()
		{
			FPCGDataTypeIdentifier Types(EPCGDataType::DynamicMesh);
			Types |= FPCGDataTypeIdentifier(UPCGDynamicMeshSelectionData::StaticClass());
			return Types;
		}

		FPCGDataTypeIdentifier BuilderType()
		{
			return FPCGDataTypeIdentifier(FPCGUtilsDynMeshBuilderFactoryDataTypeInfo::AsId());
		}
	}

	FName GetBrushName(EState State)
	{
		switch (State)
		{
		case EState::DynMesh: return TEXT("PCGKitchen.PinBadge.Mesh.DynMesh");
		case EState::Builder: return TEXT("PCGKitchen.PinBadge.Mesh.Builder");
		case EState::Mixed: return TEXT("PCGKitchen.PinBadge.Mesh.Mixed");
		case EState::Unconnected:
		default: return TEXT("PCGKitchen.PinBadge.Mesh.Unconnected");
		}
	}

	TArray<FName> GetAllBrushNames()
	{
		return {GetBrushName(EState::Unconnected), GetBrushName(EState::DynMesh), GetBrushName(EState::Builder), GetBrushName(EState::Mixed)};
	}

	FLinearColor GetTint(EState State)
	{
		switch (State)
		{
		// UPCGEditorSettings::DynamicMeshPinColor's default, the colour of every DynMesh pin.
		case EState::DynMesh: return FLinearColor(0.42f, 0.25f, 1.0f);
		// The Builder pin colour FPCGUtilsDynMeshModule::RegisterPinColors registers.
		case EState::Builder: return FLinearColor::FromSRGBColor(FColor::FromHex(TEXT("D97B3FFF")));
		// Neutral: lighter than the unconnected grey so a wired pin still reads as wired.
		case EState::Mixed: return FLinearColor::FromSRGBColor(FColor::FromHex(TEXT("C8C8C8FF")));
		case EState::Unconnected:
		default: return FLinearColor::FromSRGBColor(FColor::FromHex(TEXT("7C7C7CFF")));
		}
	}

	bool IsMeshOrBuilderPin(const FPCGPinProperties& Properties)
	{
		const FPCGDataTypeIdentifier& Allowed = Properties.AllowedTypes;
		if (!Allowed.IsValid() || !Allowed.Intersects(FPCGDataTypeIdentifier(EPCGDataType::DynamicMesh)) || !Allowed.Intersects(Private::BuilderType()))
		{
			return false;
		}
		// Any (and any other wide type) intersects both, so the pin must also take nothing but mesh-like geometry.
		FPCGDataTypeIdentifier Geometry = Private::MeshTypes() | Private::BuilderType();
		PCGUtilsDynMeshPieceProviders::AddDataTypes(Geometry);
		return Allowed.IsChildOf(Geometry);
	}

	EState Classify(const FPCGDataTypeIdentifier& ConnectedTypes)
	{
		if (!ConnectedTypes.IsValid()) { return EState::Unconnected; }
		if (ConnectedTypes.IsChildOf(Private::MeshTypes())) { return EState::DynMesh; }
		if (ConnectedTypes.IsChildOf(Private::BuilderType())) { return EState::Builder; }
		return EState::Mixed;
	}

#if WITH_EDITOR
	bool GetExtraIcon(const UPCGSettings& Settings, const UPCGPin* Pin, FName& OutExtraIcon, FText& OutTooltip)
	{
		if (!Pin || Pin->IsOutputPin() || !IsMeshOrBuilderPin(Pin->Properties))
		{
			return false;
		}

		const EState State = Classify(Settings.GetTypeUnionIDOfIncidentEdges(Pin->Properties.Label));
		OutExtraIcon = GetBrushName(State);

		const FPCGDataTypeIdentifier& Allowed = Pin->Properties.AllowedTypes;
		FPCGDataTypeIdentifier PieceTypes;
		const bool bPieces = PCGUtilsDynMeshPieceProviders::AddDataTypes(PieceTypes) && Allowed.Intersects(PieceTypes);
		const bool bSelections = Allowed.Intersects(FPCGDataTypeIdentifier(UPCGDynamicMeshSelectionData::StaticClass()));

		FText Accepts;
		if (bSelections && bPieces)
		{
			Accepts = LOCTEXT("AcceptsAll", "Takes DynMesh data, DynMesh Selection data, Builders and GC pieces.");
		}
		else if (bSelections)
		{
			Accepts = LOCTEXT("AcceptsSelections", "Takes DynMesh data, DynMesh Selection data and Builders.");
		}
		else if (bPieces)
		{
			Accepts = LOCTEXT("AcceptsPieces", "Takes DynMesh data, Builders and GC pieces.");
		}
		else
		{
			Accepts = LOCTEXT("AcceptsMeshes", "Takes DynMesh data and Builders.");
		}

		FText Wired;
		switch (State)
		{
		case EState::DynMesh: Wired = LOCTEXT("WiredDynMesh", "Connected: DynMesh."); break;
		case EState::Builder: Wired = LOCTEXT("WiredBuilder", "Connected: Builder."); break;
		case EState::Mixed: Wired = LOCTEXT("WiredMixed", "Connected: mixed, or a type not resolved yet."); break;
		case EState::Unconnected:
		default: Wired = LOCTEXT("WiredNothing", "Not connected."); break;
		}

		OutTooltip = FText::Format(LOCTEXT("Tooltip", "{0}\n{1}"), Accepts, Wired);
		return true;
	}
#endif
}

#undef LOCTEXT_NAMESPACE
