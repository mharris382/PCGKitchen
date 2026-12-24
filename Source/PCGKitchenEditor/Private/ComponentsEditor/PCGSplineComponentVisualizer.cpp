// Copyright Max Harris

#include "ComponentsEditor/PCGSplineComponentVisualizer.h"

#include "Components/SceneComponent.h"
#include "Components/SplineComponent.h"
#include "HitProxies.h"
#include "Widgets/SWidget.h"

bool FPCGSplineComponentVisualizer::ShouldDraw(const UActorComponent* Component)
{
	const USceneComponent* SceneComponent = Cast<USceneComponent>(Component);
	return !SceneComponent || SceneComponent->IsVisible();
}

bool FPCGSplineComponentVisualizer::IsEditingHiddenSpline() const
{
	const USplineComponent* Edited = GetEditedSplineComponent();
	return Edited && !ShouldDraw(Edited);
}

bool FPCGSplineComponentVisualizer::EndEditingIfHidden()
{
	if (!IsEditingHiddenSpline())
	{
		return false;
	}
	EndEditing();
	return true;
}

void FPCGSplineComponentVisualizer::DrawVisualization(
	const UActorComponent* Component,
	const FSceneView* View,
	FPrimitiveDrawInterface* PDI)
{
	// A hidden spline draws nothing, so it offers no points or handles to click, and it gives up a point selection it
	// still holds: without that the gizmo would stay on a point nobody can see.
	if (!ShouldDraw(Component))
	{
		if (Component && GetEditedSplineComponent() == Component)
		{
			EndEditing();
		}
		return;
	}
	FSplineComponentVisualizer::DrawVisualization(Component, View, PDI);
}

void FPCGSplineComponentVisualizer::DrawVisualizationHUD(
	const UActorComponent* Component,
	const FViewport* Viewport,
	const FSceneView* View,
	FCanvas* Canvas)
{
	if (ShouldDraw(Component))
	{
		FSplineComponentVisualizer::DrawVisualizationHUD(Component, Viewport, View, Canvas);
	}
}

bool FPCGSplineComponentVisualizer::VisProxyHandleClick(
	FEditorViewportClient* InViewportClient,
	HComponentVisProxy* VisProxy,
	const FViewportClick& Click)
{
	// A click target drawn just before the spline was hidden can still be under the cursor for a frame.
	if (VisProxy && !ShouldDraw(VisProxy->Component.Get()))
	{
		return false;
	}
	return FSplineComponentVisualizer::VisProxyHandleClick(InViewportClient, VisProxy, Click);
}

bool FPCGSplineComponentVisualizer::GetWidgetLocation(const FEditorViewportClient* ViewportClient, FVector& OutLocation) const
{
	return !IsEditingHiddenSpline() && FSplineComponentVisualizer::GetWidgetLocation(ViewportClient, OutLocation);
}

bool FPCGSplineComponentVisualizer::GetCustomInputCoordinateSystem(const FEditorViewportClient* ViewportClient, FMatrix& OutMatrix) const
{
	return !IsEditingHiddenSpline() && FSplineComponentVisualizer::GetCustomInputCoordinateSystem(ViewportClient, OutMatrix);
}

bool FPCGSplineComponentVisualizer::HandleInputDelta(
	FEditorViewportClient* ViewportClient,
	FViewport* Viewport,
	FVector& DeltaTranslate,
	FRotator& DeltaRotate,
	FVector& DeltaScale)
{
	// Not handled: the drag goes on to move what is selected in the level, which is what the gizmo is shown on.
	if (EndEditingIfHidden())
	{
		return false;
	}
	return FSplineComponentVisualizer::HandleInputDelta(ViewportClient, Viewport, DeltaTranslate, DeltaRotate, DeltaScale);
}

bool FPCGSplineComponentVisualizer::HandleInputKey(FEditorViewportClient* ViewportClient, FViewport* Viewport, FKey Key, EInputEvent Event)
{
	if (EndEditingIfHidden())
	{
		return false;
	}
	return FSplineComponentVisualizer::HandleInputKey(ViewportClient, Viewport, Key, Event);
}

bool FPCGSplineComponentVisualizer::HandleModifiedClick(FEditorViewportClient* InViewportClient, HHitProxy* HitProxy, const FViewportClick& Click)
{
	if (EndEditingIfHidden())
	{
		return false;
	}
	return FSplineComponentVisualizer::HandleModifiedClick(InViewportClient, HitProxy, Click);
}

bool FPCGSplineComponentVisualizer::HandleBoxSelect(const FBox& InBox, FEditorViewportClient* InViewportClient, FViewport* InViewport)
{
	if (EndEditingIfHidden())
	{
		return false;
	}
	return FSplineComponentVisualizer::HandleBoxSelect(InBox, InViewportClient, InViewport);
}

bool FPCGSplineComponentVisualizer::HandleFrustumSelect(const FConvexVolume& InFrustum, FEditorViewportClient* InViewportClient, FViewport* InViewport)
{
	if (EndEditingIfHidden())
	{
		return false;
	}
	return FSplineComponentVisualizer::HandleFrustumSelect(InFrustum, InViewportClient, InViewport);
}

bool FPCGSplineComponentVisualizer::HasFocusOnSelectionBoundingBox(FBox& OutBoundingBox)
{
	return !IsEditingHiddenSpline() && FSplineComponentVisualizer::HasFocusOnSelectionBoundingBox(OutBoundingBox);
}

bool FPCGSplineComponentVisualizer::HandleSnapTo(
	const bool bInAlign,
	const bool bInUseLineTrace,
	const bool bInUseBounds,
	const bool bInUsePivot,
	AActor* InDestination)
{
	if (EndEditingIfHidden())
	{
		return false;
	}
	return FSplineComponentVisualizer::HandleSnapTo(bInAlign, bInUseLineTrace, bInUseBounds, bInUsePivot, InDestination);
}

UActorComponent* FPCGSplineComponentVisualizer::GetEditedComponent() const
{
	// The editor makes a visualizer the active one again whenever it reports an edited component (after an undo, or a
	// selection change). A hidden spline must not get the gizmo back that way.
	return IsEditingHiddenSpline() ? nullptr : FSplineComponentVisualizer::GetEditedComponent();
}

TSharedPtr<SWidget> FPCGSplineComponentVisualizer::GenerateContextMenu() const
{
	return IsEditingHiddenSpline() ? TSharedPtr<SWidget>() : FSplineComponentVisualizer::GenerateContextMenu();
}
