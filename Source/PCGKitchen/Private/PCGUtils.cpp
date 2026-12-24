#include "PCGUtils.h"
#if WITH_EDITOR
#include "HAL/IConsoleManager.h"
#include "Misc/CoreDelegates.h"
#include "Paths/PCGUtilsPathShapeFactory.h"
#include "PCGModule.h"
#include "PCGUtilsAutoRegen.h"
#include "Settings/PCGUtilsSettings.h"
#endif
#define LOCTEXT_NAMESPACE "FPCGUtilsModule"

void FPCGUtils::StartupModule()
{
#if WITH_EDITOR
	if (FPCGModule::IsPCGModuleLoaded())
	{
		ApplyEditorSettings();
	}
	else
	{
		FModuleManager::Get().OnModulesChanged().AddRaw(this, &FPCGUtils::OnModulesChanged);
	}
#endif
}

void FPCGUtils::ShutdownModule()
{
#if WITH_EDITOR
	FModuleManager::Get().OnModulesChanged().RemoveAll(this);
	if (bRegisteredAutoRegenTracker)
	{
		FPCGUtilsAutoRegen::UnregisterChangeTracker();
		bRegisteredAutoRegenTracker = false;
	}
#endif
}

#if WITH_EDITOR
void FPCGUtils::ApplyEditorSettings()
{
	if (!bRegisteredAutoRegenTracker)
	{
		FPCGUtilsAutoRegen::RegisterChangeTracker();
		bRegisteredAutoRegenTracker = true;
	}

	// Path Shape pins: a blue-green, apart from the Builder copper and the Selector yellows, so "a path not yet
	// placed" reads apart from "a mesh not yet made". Registered once the PCG registry exists.
	static bool bPathShapePinColorRegistered = false;
	if (!bPathShapePinColorRegistered)
	{
		bPathShapePinColorRegistered = true;
		static const FLinearColor PathShapePinColor = FLinearColor::FromSRGBColor(FColor::FromHex(TEXT("3FBFB0FF")));
		FPCGModule::GetMutableDataTypeRegistry().RegisterPinColorFunction(
			FPCGUtilsPathShapeFactoryDataTypeInfo::AsId(),
			[](const FPCGDataTypeIdentifier&) { return PathShapePinColor; });
		// The registry lives in the PCG module and module shutdown order is not guaranteed: clean up on PreExit, as PCGEditor does.
		FCoreDelegates::OnPreExit.AddLambda([]()
		{
			if (FPCGModule::IsPCGModuleLoaded())
			{
				FPCGModule::GetMutableDataTypeRegistry().UnregisterPinColorFunction(FPCGUtilsPathShapeFactoryDataTypeInfo::AsId());
			}
		});
	}

	const UPCGUtilsSettings* Settings = GetDefault<UPCGUtilsSettings>();

	if (Settings && Settings->bAutoDisablePCGEditorCache)
	{
		if (IConsoleVariable* CacheCVar =
			IConsoleManager::Get().FindConsoleVariable(TEXT("pcg.cache.editor.enabled")))
		{
			CacheCVar->Set(0, ECVF_SetByProjectSetting);
		}
	}
}

void FPCGUtils::OnModulesChanged(FName ModuleName, EModuleChangeReason ChangeReason)
{
	if (ModuleName == FName(TEXT("PCG")) && ChangeReason == EModuleChangeReason::ModuleLoaded)
	{
		ApplyEditorSettings();
		FModuleManager::Get().OnModulesChanged().RemoveAll(this);
	}
}
#endif

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FPCGUtils, PCGKitchen)
