// Copyright Max Harris

#include "MeshTarget/PCGUtilsFeatherSelectorOutput.h"

#include "Factories/PCGUtilsDynMeshSelectorOutputs.h"
#include "MeshTarget/PCGUtilsMeshTargetTypes.h"
#include "PCGSettings.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "PCGUtilsFeatherSelectorOutput"

bool PCGUtilsDynMeshFeatherOutput::IsFeathered(const FPCGUtilsSelectionBlendOptions& Blend)
{
	return Blend.Mode == EPCGUtilsSelectionBlendMode::Feathered;
}

bool PCGUtilsDynMeshFeatherOutput::IsEnabled(const FPCGUtilsDynMeshSelectorOutputSettings& Output, const FPCGUtilsSelectionBlendOptions& Blend)
{
	return Output.bEnabled && IsFeathered(Blend);
}

FPCGUtilsDynMeshSelectorOutputDeclaration PCGUtilsDynMeshFeatherOutput::MakeDeclaration(
	const FPCGUtilsDynMeshSelectorOutputSettings& Output, const FPCGUtilsSelectionBlendOptions& Blend, FName WeightLayerName)
{
	FPCGUtilsDynMeshSelectorOutputDeclaration Declaration;
	Declaration.Id = PinLabel;
	Declaration.PinLabel = PinLabel;
	Declaration.Tooltip = LOCTEXT("FeatheredOut",
		"Bound Selector: the vertices inside the feather, moved part of the way (weight above 0 and below 1). Vertices natively; "
		"edges and faces are those touching one. The selection's border vertices have weight 0 and did not move, so they are not included.");
	Declaration.Settings = &Output;
	Declaration.bAvailable = IsFeathered(Blend);
	Declaration.Rule.AddPartialWeights(WeightLayerName);
	return Declaration;
}

FName PCGUtilsDynMeshFeatherOutput::ResolveLayerName(const UPCGSettings& Settings, FName LayerName, const TCHAR* NodeName)
{
	if (!LayerName.IsNone()) { return LayerName; }
	// Property overrides duplicate settings into the transient package. Always derive identity from the authoring node.
	const UPCGSettings* Source = Settings.OriginalSettings ? Settings.OriginalSettings : &Settings;
	return FName(*FString::Printf(TEXT("PCGUtils.%s.Feather.%s"), NodeName, *Source->GetPathName()));
}

bool PCGUtilsDynMeshFeatherOutput::IsPinChange(const FPropertyChangedEvent& PropertyChangedEvent)
{
	const FStructProperty* Member = CastField<FStructProperty>(PropertyChangedEvent.MemberProperty);
	return Member && Member->Struct == FPCGUtilsSelectionBlendOptions::StaticStruct() &&
		(PropertyChangedEvent.GetPropertyName() == GET_MEMBER_NAME_CHECKED(FPCGUtilsSelectionBlendOptions, Mode) ||
		 // Reset To Default on the whole row names the struct, not Mode.
		 PropertyChangedEvent.Property == PropertyChangedEvent.MemberProperty);
}

#undef LOCTEXT_NAMESPACE
