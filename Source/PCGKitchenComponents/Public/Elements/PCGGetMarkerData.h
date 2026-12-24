// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Data/PCGUtilsComponentData.h"
#include "Elements/PCGDataFromActor.h"
#include "PCGGetMarkerData.generated.h"

class UPCGMarkerComponent;

/**
 * 
 */
UCLASS(BlueprintType, ClassGroup=(Procedural), Category="PCGUtils|Interface Data")
class PCGKITCHENCOMPONENTS_API UPCGGetMarkerDataSettings : public UPCGDataFromActorSettings
{
	GENERATED_BODY()
	
public:
	UPCGGetMarkerDataSettings();
	
#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return FName(TEXT("GetMarkerData")); }
	virtual FText GetDefaultNodeTitle() const override;
	virtual FText GetNodeTooltipText() const override;
	virtual EPCGChangeType GetChangeTypeForProperty(FPropertyChangedEvent& PropertyChangedEvent) const override;
	
	//virtual bool DisplayModeSettings() const override { return false; }
#endif
	
protected:
	virtual TArray<FPCGPinProperties> OutputPinProperties() const override;
	virtual FPCGElementPtr CreateElement() const override;

public:
	virtual EPCGDataType GetDataFilter() const override { return EPCGDataType::Point; }

	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (ShowOnlyInnerProperties))
	FGetPointElementSettingsConfiguration PointSettings;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (ShowOnlyInnerProperties))
	FGetComponentDataSettings ComponentSettings;

	/**
	 * One extra output pin per name. A marker whose Marker Name equals a name in this list goes out on that pin; every
	 * other marker, an unnamed one included, goes out on Out. Names are matched exactly. An empty name, a repeated name
	 * and "Out" add no pin. Not overridable: a graph cannot add or remove pins while it runs.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Output", meta = (DisplayName = "Marker Name Pins"))
	TArray<FName> MarkerNamePins;

	/** The pins Marker Name Pins adds, in list order: no empty name, no repeat, not Out. */
	TArray<FName> GetMarkerNamePinLabels() const;

protected:
#if WITH_EDITOR
	virtual bool DisplayModeSettings() const override { return false; }
#endif
};
	

class PCGKITCHENCOMPONENTS_API FPCGGetMarkerDataElement : public FPCGDataFromActorElement
{
protected:
	virtual void ProcessActor(
		FPCGContext* Context,
		const UPCGDataFromActorSettings* Settings,
		AActor* FoundActor) const override;
	
	virtual void AddMetadataFromMarker(FPCGContext* context, 
		const UPCGGetMarkerDataSettings* settings,
		const  AActor* actor,
		const UPCGMarkerComponent* marker, 
		UPCGMetadata* mutableMetadata) const;
	
	virtual bool ShouldFilterMarker(const UPCGGetMarkerDataSettings* settings, const UPCGMarkerComponent* marker ) const { return true; }
};
