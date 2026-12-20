// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"
#include "DataVisualizations/PCGSpatialDataVisualization.h"

/**
 * Debug (D, or a Debug node) for plain DynMesh data. DynMesh data is in its target actor's space, but the engine's
 * display keeps world rotation and scale and follows only the actor's location, so on a turned or scaled actor the
 * preview does not line up with the spawned mesh or with the points it was made from. This one draws the mesh at the
 * actor's full transform, as DynMesh | Spawn does.
 *
 * pcgutils.DebugDynMeshAtActorTransform 0 goes back to the engine's placement. Inspect (A) is the same as the engine's.
 */
class FPCGUtilsDynMeshDebugVisualization : public IPCGSpatialDataVisualization
{
public:
	virtual void ExecuteDebugDisplay(FPCGContext* Context, const UPCGSettingsInterface* SettingsInterface, const UPCGData* Data, AActor* TargetActor) const override;
	virtual FPCGSetupSceneFunc GetViewportSetupFunc(const UPCGSettingsInterface* SettingsInterface, const UPCGData* Data) const override;

	/** Takes the place of the engine's display for DynMesh data (one display is allowed per data class). */
	static void Register();
	static void Unregister();
};
