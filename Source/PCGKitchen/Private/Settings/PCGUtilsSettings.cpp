// Fill out your copyright notice in the Description page of Project Settings.


#include "Settings/PCGUtilsSettings.h"

#include "Misc/ConfigCacheIni.h"

void UPCGUtilsSettings::PostInitProperties()
{
	Super::PostInitProperties();
	if (HasAnyFlags(RF_ClassDefaultObject))
	{
		ImportLegacyDynMeshSettings();
	}
}

void UPCGUtilsSettings::ImportLegacyDynMeshSettings()
{
	if (!GConfig)
	{
		return;
	}
	static const TCHAR* LegacySection = TEXT("/Script/PCGKitchenDynMesh.PCGUtilsDynMeshSettings");
	const FString Section = GetClass()->GetPathName();
	static const FName Names[] = {
		GET_MEMBER_NAME_CHECKED(UPCGUtilsSettings, StaticMeshBrushMaterial),
		GET_MEMBER_NAME_CHECKED(UPCGUtilsSettings, bShowConcreteOutputPinTypes),
		GET_MEMBER_NAME_CHECKED(UPCGUtilsSettings, BuilderPreviewMode),
		GET_MEMBER_NAME_CHECKED(UPCGUtilsSettings, BuilderPreviewSeedSize),
		GET_MEMBER_NAME_CHECKED(UPCGUtilsSettings, SelectionMarkerScale)};
	for (const FName Name : Names)
	{
		FString Value;
		FString Existing;
		if (GConfig->GetString(*Section, *Name.ToString(), Existing, GGameIni)
			|| !GConfig->GetString(LegacySection, *Name.ToString(), Value, GEditorIni))
		{
			continue;
		}
		if (const FProperty* Property = GetClass()->FindPropertyByName(Name))
		{
			Property->ImportText_InContainer(*Value, this, this, PPF_None);
		}
	}
}
