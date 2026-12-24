#pragma once

#include "Modules/ModuleManager.h"

class FPCGUtilsEditor : public IModuleInterface
{
public:
    virtual void StartupModule() override;
    virtual void ShutdownModule() override;

private:
	void RegisterPinIcons();
	void UnregisterPinIcons();
	/** Takes the engine nodes PCGKitchen replaces out of the palette (see PCGUtilsEditor.cpp, HiddenEngineNodes). */
	void HideEngineNodes();
	void RestoreEngineNodes();
	FDelegateHandle ModulesChangedHandle;

	bool bPinIconsRegistered = false;
};
