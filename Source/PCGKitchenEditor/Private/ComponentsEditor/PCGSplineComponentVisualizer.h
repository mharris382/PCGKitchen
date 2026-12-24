// Copyright Max Harris
#pragma once

#include "SplineComponentVisualizer.h"

/**
 * The engine's spline visualizer, for PCG splines (and Shape splines), with one change: a spline whose component is not
 * visible takes no part in viewport editing, so a tool can hide the controls it is not using (Visible off, or
 * SetVisibility from a construction script). Everything else, editing included, is the engine's.
 *
 * "Takes no part" is more than not drawing. A point of the spline can still be the selected point when the spline is
 * hidden (it was selected before the spline was hidden, or an undo brought the selection back), and the engine would go
 * on putting the transform gizmo on that point and sending drags and keys to it. So while the edited spline is hidden
 * this visualizer reports no edited component, gives no gizmo location and handles no input, and it drops the point
 * selection as soon as it gets the chance.
 */
class PCGKITCHENEDITOR_API FPCGSplineComponentVisualizer : public FSplineComponentVisualizer
{
public:
	//~ Begin FComponentVisualizer Interface
	virtual void DrawVisualization(const UActorComponent* Component, const FSceneView* View, FPrimitiveDrawInterface* PDI) override;
	virtual void DrawVisualizationHUD(const UActorComponent* Component, const FViewport* Viewport, const FSceneView* View, FCanvas* Canvas) override;
	virtual bool VisProxyHandleClick(FEditorViewportClient* InViewportClient, HComponentVisProxy* VisProxy, const FViewportClick& Click) override;
	virtual bool GetWidgetLocation(const FEditorViewportClient* ViewportClient, FVector& OutLocation) const override;
	virtual bool GetCustomInputCoordinateSystem(const FEditorViewportClient* ViewportClient, FMatrix& OutMatrix) const override;
	virtual bool HandleInputDelta(FEditorViewportClient* ViewportClient, FViewport* Viewport, FVector& DeltaTranslate, FRotator& DeltaRotate, FVector& DeltaScale) override;
	virtual bool HandleInputKey(FEditorViewportClient* ViewportClient, FViewport* Viewport, FKey Key, EInputEvent Event) override;
	virtual bool HandleModifiedClick(FEditorViewportClient* InViewportClient, HHitProxy* HitProxy, const FViewportClick& Click) override;
	virtual bool HandleBoxSelect(const FBox& InBox, FEditorViewportClient* InViewportClient, FViewport* InViewport) override;
	virtual bool HandleFrustumSelect(const FConvexVolume& InFrustum, FEditorViewportClient* InViewportClient, FViewport* InViewport) override;
	virtual bool HasFocusOnSelectionBoundingBox(FBox& OutBoundingBox) override;
	virtual bool HandleSnapTo(const bool bInAlign, const bool bInUseLineTrace, const bool bInUseBounds, const bool bInUsePivot, AActor* InDestination) override;
	virtual UActorComponent* GetEditedComponent() const override;
	virtual TSharedPtr<SWidget> GenerateContextMenu() const override;
	//~ End FComponentVisualizer Interface

	/** False for a spline component the user has switched to not visible. */
	static bool ShouldDraw(const UActorComponent* Component);

	/** True while the spline whose points are selected is hidden: nothing of it may be edited from the viewport. */
	bool IsEditingHiddenSpline() const;

protected:
	/** Drops the point selection if it is on a hidden spline. Returns true if it was. */
	bool EndEditingIfHidden();
};
