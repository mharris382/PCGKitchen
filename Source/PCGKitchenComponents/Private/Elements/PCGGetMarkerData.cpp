// Fill out your copyright notice in the Description page of Project Settings.

#include "Elements/PCGGetMarkerData.h"

#include "Modifiers/PCGUtilsModifierStack.h"
#include "Components/PCGMarkerComponent.h"
#include "Data/PCGPointData.h"
#include "Points/PCGUtilsPointArray.h"
#include "Data/PCGPointArrayData.h"
#include "Metadata/PCGMetadata.h"
#include "Metadata/Accessors/PCGAttributeAccessorHelpers.h"
#include "Metadata/PCGMetadataCommon.h"
#include "Data/PCGBasePointData.h"

#include "GameFramework/Actor.h"
#include "Algo/Transform.h"
#define LOCTEXT_NAMESPACE "PCGGetMarkerDataElement"

UPCGGetMarkerDataSettings::UPCGGetMarkerDataSettings()
{
	Mode = EPCGGetDataFromActorMode::ParseActorComponents;
	
	bAlwaysRequeryActors = true;
}

#if WITH_EDITOR
FText UPCGGetMarkerDataSettings::GetDefaultNodeTitle() const
{
	return NSLOCTEXT("PCGGetMarkerDataElement", "NodeTitle", "Get Marker Data");
}

FText UPCGGetMarkerDataSettings::GetNodeTooltipText() const
{
	return NSLOCTEXT("PCGGetMarkerDataElement", "NodeTooltip",
		"Collects UPCGMarkerComponents as individual point data from actors and outputs them as PCG PointData. "
		"Optionally outputs actor and component references as well. Marker Name Pins adds a pin per name: markers "
		"with that Marker Name go out on it, all others on Out.");
}

EPCGChangeType UPCGGetMarkerDataSettings::GetChangeTypeForProperty(FPropertyChangedEvent& PropertyChangedEvent) const
{
	EPCGChangeType ChangeType = Super::GetChangeTypeForProperty(PropertyChangedEvent);
	if (PropertyChangedEvent.GetMemberPropertyName() == GET_MEMBER_NAME_CHECKED(UPCGGetMarkerDataSettings, MarkerNamePins))
	{
		// Adds, removes or renames output pins.
		ChangeType |= EPCGChangeType::Structural;
	}
	return ChangeType;
}
#endif

TArray<FName> UPCGGetMarkerDataSettings::GetMarkerNamePinLabels() const
{
	TArray<FName> Labels;
	for (const FName Name : MarkerNamePins)
	{
		if (!Name.IsNone() && Name != PCGPinConstants::DefaultOutputLabel)
		{
			Labels.AddUnique(Name);
		}
	}
	return Labels;
}

TArray<FPCGPinProperties> UPCGGetMarkerDataSettings::OutputPinProperties() const
{
	TArray<FPCGPinProperties> PinProperties;
	PinProperties.Emplace(PCGPinConstants::DefaultOutputLabel, EPCGDataType::Point);
	for (const FName Label : GetMarkerNamePinLabels())
	{
		FPCGPinProperties& Pin = PinProperties.Emplace_GetRef(Label, EPCGDataType::Point);
#if WITH_EDITOR
		Pin.Tooltip = FText::Format(NSLOCTEXT("PCGGetMarkerDataElement", "MarkerNamePinTooltip",
			"Markers whose Marker Name is {0}."), FText::FromName(Label));
#endif
	}
	return PinProperties;
}

FPCGElementPtr UPCGGetMarkerDataSettings::CreateElement() const
{
	return MakeShared<FPCGGetMarkerDataElement>();
}
void FPCGGetMarkerDataElement::ProcessActor(
	FPCGContext* Context,
	const UPCGDataFromActorSettings* Settings,
	AActor* FoundActor) const
{
	check(Context && Settings);
	const UPCGGetMarkerDataSettings* ShapeSettings = CastChecked<UPCGGetMarkerDataSettings>(Settings);
	const FPCGDataFromActorContext* ActorContext = static_cast<const FPCGDataFromActorContext*>(Context);
	check(ShapeSettings);
	
	if (!FoundActor || !IsValid(FoundActor))
	{
		return;
	}
	auto NameToString = [](const FName& N) { return N.ToString(); };
	TSet<FString> ActorTags;
	Algo::Transform(FoundActor->Tags, ActorTags, NameToString);
	
	const TArray<FName> NamedPins = ShapeSettings->GetMarkerNamePinLabels();

	TInlineComponentArray<UPCGMarkerComponent*, 4> ShapeComps;
	FoundActor->GetComponents(ShapeComps);
	for (UPCGMarkerComponent* ShapeComp : ShapeComps)
	{
		if (!IsValid(ShapeComp)
			|| !ActorContext->ComponentSelector.FilterComponent(ShapeComp)
			|| !ShouldFilterMarker(ShapeSettings, ShapeComp))
		{
			continue;
		}
		UPCGPointData* PointData = FPCGContext::NewObject_AnyThread<UPCGPointData>(Context);
		TArray<FPCGPoint>& PCGPoints = PointData->GetMutablePoints();
		PCGPoints.Reserve(1);
		FPCGPoint& Point = PCGPoints.Emplace_GetRef();
		
		Point.Transform = ShapeComp->GetComponentTransform();
		Point.BoundsMin = ShapeComp->BoundsMin;
		Point.BoundsMax = ShapeComp->BoundsMax;
		Point.Density = ShapeComp->PointData.GetPointDensity();
		Point.Steepness = ShapeComp->PointData.Steepness;
		Point.Color = ShapeComp->PointData.GetPointColor();
		
		if (UPCGMetadata* Meta = PointData->MutableMetadata())
		{
			UPCGUtilPathDataLibrary::GetComponentDataFromSettings(
				Meta, &ShapeSettings->ComponentSettings, ShapeComp);
			

			const bool bUseElementsDomain =
				ShapeSettings->PointSettings.AttributeDomain == EPCGUtilsMetadataDomain::Elements;
			const FPCGMetadataDomainID& AttributeDomain = bUseElementsDomain
				? PCGMetadataDomainID::Elements
				: PCGMetadataDomainID::Data;
			const PCGMetadataEntryKey AttributeKey = bUseElementsDomain
				? Meta->AddEntry()
				: PCGInvalidEntryKey;

			if (bUseElementsDomain)
			{
				Point.MetadataEntry = AttributeKey;
			}

			UPCGUtilPathDataLibrary::GetPointDataFromSettings(
				Meta, &ShapeSettings->PointSettings, &ShapeComp->PointData, AttributeDomain, AttributeKey);
			
			AddMetadataFromMarker(Context, ShapeSettings, FoundActor, ShapeComp, Meta);
		}
		
		// A marker named in Marker Name Pins goes out on its own pin, everything else on Out.
		const FName OutputPin = NamedPins.Contains(ShapeComp->PointData.MarkerName)
			? ShapeComp->PointData.MarkerName : PCGPinConstants::DefaultOutputLabel;

		// The marker's modifier stack decides what PCG actually receives (one marker can become many).
		for (UPCGBasePointData* Result : FPCGUtilsModifierHelpers::ApplyOwnerStackToPoints(Context, ShapeComp, PCGUtilsPointArray::ToPointArray(Context, PointData),
			!ShapeSettings->ComponentSettings.bSuppressWarnings))
		{
			FPCGTaggedData& TaggedData = Context->OutputData.TaggedData.Emplace_GetRef();
			TaggedData.Data = Result;
			TaggedData.Pin = OutputPin;
			Algo::Transform(ShapeComp->ComponentTags, TaggedData.Tags, NameToString);
			TaggedData.Tags.Append(ActorTags);
		}
	}
}

void FPCGGetMarkerDataElement::AddMetadataFromMarker(
	FPCGContext* context,
	const UPCGGetMarkerDataSettings* settings,
	const AActor* actor,
	const UPCGMarkerComponent* marker,
	UPCGMetadata* mutableMetadata) const
{
}



#undef LOCTEXT_NAMESPACE
