#pragma once

#include "ComponentsEditor/PCGSplineComponentVisualizer.h"

class FSceneViewStateInterface;
class UPCGChildSplineComponent;

/** What is needed to turn pixels into world units at a point in one viewport. */
struct PCGKITCHENEDITOR_API FPCGChildSplineView
{
	FVector Location = FVector::ZeroVector;
	FVector Direction = FVector::ForwardVector;
	FVector Up = FVector::UpVector;
	/** World units per pixel: everywhere in an orthographic view, at one unit of depth in a perspective one. */
	double UnitsPerPixel = 1.0;
	bool bPerspective = true;

	double GetUnitsPerPixelAt(const FVector& Position) const;
};

/**
 * The engine's spline editing, adapted to a spline that tracks another one:
 * - where it lies on the tracked spline it is drawn a few pixels to the side, so the tracked spline can be clicked;
 * - Alt-drag adds extra points, only out of the first, last and extra points;
 * - Delete removes extra points only;
 * - the start and end of the tracked part are marked, and the marks select those points.
 * A child spline with nothing to track is edited like any other spline. Hidden, it takes no part in viewport editing,
 * like any PCG spline (FPCGSplineComponentVisualizer).
 */
class PCGKITCHENEDITOR_API FPCGChildSplineComponentVisualizer : public FPCGSplineComponentVisualizer
{
public:
	//~ Begin FComponentVisualizer Interface
	virtual void OnRegister() override;
	virtual void DrawVisualization(const UActorComponent* Component, const FSceneView* View, FPrimitiveDrawInterface* PDI) override;
	virtual bool GetWidgetLocation(const FEditorViewportClient* ViewportClient, FVector& OutLocation) const override;
	virtual bool HandleInputKey(FEditorViewportClient* ViewportClient, FViewport* Viewport, FKey Key, EInputEvent Event) override;
	//~ End FComponentVisualizer Interface

	//~ Begin FSplineComponentVisualizer Interface (public so tests can drive a drag without a viewport)
	virtual bool DuplicateKeyForAltDrag(const FVector& InDrag) override;
	virtual bool UpdateDuplicateKeyForAltDrag(const FVector& InDrag) override;
	//~ End FSplineComponentVisualizer Interface

	/**
	 * How far to move Position on screen, in world units, so that it is drawn at least Pixels away from Tracked. Zero when
	 * it already is. Sideways to the tracked spline as seen in the view.
	 */
	static FVector GetDisplayShift(
		const USplineComponent& Tracked, const FPCGChildSplineView& View, const FVector& Position, double Pixels);

protected:
	virtual void SplitSegment(const FVector& InWorldPos, int32 InSegmentIndex, bool bCopyFromSegmentBeginIndex = true) override;
	virtual void ResetAllowDuplication() override;

private:
	/** The edited component, if it is a child spline that is tracking something. */
	UPCGChildSplineComponent* GetTrackingSpline() const;

	void DeletePoints();
	bool CanDeletePoints() const;
	void DuplicatePoint();
	bool CanDuplicatePoint() const;
	void AddPointToSegment();
	bool CanAddPointToSegment() const;

	/** Adds an extra point, selects it and reports the change. */
	bool InsertPoint(UPCGChildSplineComponent& Spline, int32 InsertIndex, const FVector& WorldLocation);
	void FinishPointCountChange(UPCGChildSplineComponent& Spline, int32 SelectIndex);

	/** Zeroes the axis locked with the spline menu's Lock Axis. */
	FVector ApplyLockedAxis(FVector Drag) const;

	/** Alt-drag: the new point exists and follows the drag. */
	bool bDraggingNewPoint = false;

	/** The last view drawn for each viewport, so the gizmo can be put where the point is drawn. */
	TMap<const FSceneViewStateInterface*, FPCGChildSplineView> LastViews;
};
