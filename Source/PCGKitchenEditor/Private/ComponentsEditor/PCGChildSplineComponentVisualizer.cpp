#include "ComponentsEditor/PCGChildSplineComponentVisualizer.h"
#include "ComponentsEditor/PCGSplineComponentVisualizer.h"

#include "Algo/AnyOf.h"
#include "Components/PCGChildSplineComponent.h"
#include "Editor.h"
#include "EditorViewportClient.h"
#include "Framework/Commands/InputBindingManager.h"
#include "Framework/Commands/UICommandInfo.h"
#include "Framework/Commands/UICommandList.h"
#include "PrimitiveDrawInterface.h"
#include "SceneView.h"
#include "ScopedTransaction.h"
#include "Settings/LevelEditorViewportSettings.h"

#define LOCTEXT_NAMESPACE "PCGChildSplineComponentVisualizer"

namespace PCGChildSplineVisualizer
{
	FPCGChildSplineView MakeView(const FSceneView& View)
	{
		FPCGChildSplineView Result;
		Result.Location = View.ViewLocation;
		Result.Direction = View.GetViewDirection();
		Result.Up = View.GetViewUp();
		Result.bPerspective = View.IsPerspectiveProjection();
		const double ScaledWidth = View.UnscaledViewRect.Width() * FMath::Abs(View.ViewMatrices.GetViewToClip().M[0][0]);
		Result.UnitsPerPixel = ScaledWidth > UE_SMALL_NUMBER ? 2.0 / ScaledWidth : 0.0;
		return Result;
	}

	/** Passes everything on, with lines and points moved off the tracked spline. */
	class FShiftedDrawInterface final : public FPrimitiveDrawInterface
	{
	public:
		FShiftedDrawInterface(FPrimitiveDrawInterface& InInner, const USplineComponent& InTracked, const FPCGChildSplineView& InView, double InPixels)
			: FPrimitiveDrawInterface(InInner.View), Inner(InInner), Tracked(InTracked), ChildView(InView), Pixels(InPixels)
		{
		}

		virtual bool IsHitTesting() override { return Inner.IsHitTesting(); }
		virtual void SetHitProxy(HHitProxy* HitProxy) override { Inner.SetHitProxy(HitProxy); }
		virtual void RegisterDynamicResource(FDynamicPrimitiveResource* DynamicResource) override { Inner.RegisterDynamicResource(DynamicResource); }
		virtual void AddReserveLines(uint8 DepthPriorityGroup, int32 NumLines, bool bDepthBiased, bool bThickLines) override
		{
			Inner.AddReserveLines(DepthPriorityGroup, NumLines, bDepthBiased, bThickLines);
		}
		virtual void DrawSprite(const FVector& Position, float SizeX, float SizeY, const FTexture* Sprite, const FLinearColor& Color,
			uint8 DepthPriorityGroup, float U, float UL, float V, float VL, uint8 BlendMode, float OpacityMaskRefVal) override
		{
			Inner.DrawSprite(Shifted(Position), SizeX, SizeY, Sprite, Color, DepthPriorityGroup, U, UL, V, VL, BlendMode, OpacityMaskRefVal);
		}
		virtual void DrawLine(const FVector& Start, const FVector& End, const FLinearColor& Color, uint8 DepthPriorityGroup,
			float Thickness, float DepthBias, bool bScreenSpace) override
		{
			Inner.DrawLine(Shifted(Start), Shifted(End), Color, DepthPriorityGroup, Thickness, DepthBias, bScreenSpace);
		}
		virtual void DrawTranslucentLine(const FVector& Start, const FVector& End, const FLinearColor& Color, uint8 DepthPriorityGroup,
			float Thickness, float DepthBias, bool bScreenSpace) override
		{
			Inner.DrawTranslucentLine(Shifted(Start), Shifted(End), Color, DepthPriorityGroup, Thickness, DepthBias, bScreenSpace);
		}
		virtual void DrawPoint(const FVector& Position, const FLinearColor& Color, float PointSize, uint8 DepthPriorityGroup) override
		{
			Inner.DrawPoint(Shifted(Position), Color, PointSize, DepthPriorityGroup);
		}
		virtual int32 DrawMesh(const FMeshBatch& Mesh) override { return Inner.DrawMesh(Mesh); }

	private:
		/** Lines share their ends with each other and with the points, so each position is worked out once. */
		FVector Shifted(const FVector& Position)
		{
			if (const FVector* Known = Cache.Find(Position))
			{
				return *Known;
			}
			return Cache.Add(Position, Position + FPCGChildSplineComponentVisualizer::GetDisplayShift(Tracked, ChildView, Position, Pixels));
		}

		FPrimitiveDrawInterface& Inner;
		const USplineComponent& Tracked;
		const FPCGChildSplineView& ChildView;
		const double Pixels;
		TMap<FVector, FVector> Cache;
	};
}

double FPCGChildSplineView::GetUnitsPerPixelAt(const FVector& Position) const
{
	return bPerspective ? UnitsPerPixel * FMath::Max(1.0, FVector::DotProduct(Position - Location, Direction)) : UnitsPerPixel;
}

FVector FPCGChildSplineComponentVisualizer::GetDisplayShift(
	const USplineComponent& Tracked, const FPCGChildSplineView& View, const FVector& Position, double Pixels)
{
	const double UnitsPerPixel = View.GetUnitsPerPixelAt(Position);
	if (Pixels <= 0.0 || UnitsPerPixel <= 0.0 || Tracked.GetNumberOfSplinePoints() == 0)
	{
		return FVector::ZeroVector;
	}
	const float Key = Tracked.FindInputKeyClosestToWorldLocation(Position);
	// Distance as seen on screen: a path far behind the tracked spline can still cover it, one beside it does not.
	const FVector Gap = FVector::VectorPlaneProject(Position - Tracked.GetLocationAtSplineInputKey(Key, ESplineCoordinateSpace::World), View.Direction);
	const double Missing = Pixels - Gap.Size() / UnitsPerPixel;
	if (Missing <= 0.0)
	{
		return FVector::ZeroVector;
	}
	const FVector Tangent = Tracked.GetTangentAtSplineInputKey(Key, ESplineCoordinateSpace::World).GetSafeNormal();
	FVector Sideways = FVector::CrossProduct(View.Direction, Tangent);
	// Looking straight along the spline there is no sideways.
	if (!Sideways.Normalize(0.01))
	{
		Sideways = View.Up;
	}
	return Sideways * (Missing * UnitsPerPixel);
}

UPCGChildSplineComponent* FPCGChildSplineComponentVisualizer::GetTrackingSpline() const
{
	UPCGChildSplineComponent* Spline = Cast<UPCGChildSplineComponent>(GetEditedSplineComponent());
	const USplineComponent* Source = Spline ? Spline->GetSourceSpline() : nullptr;
	return Source && Source->GetNumberOfSplinePoints() > 0 ? Spline : nullptr;
}

void FPCGChildSplineComponentVisualizer::OnRegister()
{
	FSplineComponentVisualizer::OnRegister();

	// The engine's handlers are not virtual, so its commands are mapped again to ours. This covers the keys and the menu.
	auto Remap = [this](const TCHAR* CommandName, void (FPCGChildSplineComponentVisualizer::*Execute)(), bool (FPCGChildSplineComponentVisualizer::*CanExecute)() const)
	{
		const TSharedPtr<FUICommandInfo> Command = FInputBindingManager::Get().FindCommandInContext(TEXT("SplineComponentVisualizer"), CommandName);
		if (ensureMsgf(Command.IsValid(), TEXT("The engine's spline command %s no longer exists."), CommandName))
		{
			SplineComponentVisualizerActions->UnmapAction(Command);
			SplineComponentVisualizerActions->MapAction(Command, FExecuteAction::CreateSP(this, Execute), FCanExecuteAction::CreateSP(this, CanExecute));
		}
	};
	Remap(TEXT("DeleteKey"), &FPCGChildSplineComponentVisualizer::DeletePoints, &FPCGChildSplineComponentVisualizer::CanDeletePoints);
	Remap(TEXT("DuplicateKey"), &FPCGChildSplineComponentVisualizer::DuplicatePoint, &FPCGChildSplineComponentVisualizer::CanDuplicatePoint);
	Remap(TEXT("AddKey"), &FPCGChildSplineComponentVisualizer::AddPointToSegment, &FPCGChildSplineComponentVisualizer::CanAddPointToSegment);
}

void FPCGChildSplineComponentVisualizer::DrawVisualization(
	const UActorComponent* Component,
	const FSceneView* View,
	FPrimitiveDrawInterface* PDI)
{
	// Hidden like any PCG spline: nothing is drawn, and a point selection it still holds is dropped.
	if (!ShouldDraw(Component))
	{
		FPCGSplineComponentVisualizer::DrawVisualization(Component, View, PDI);
		return;
	}
	const UPCGChildSplineComponent* ChildSpline = Cast<UPCGChildSplineComponent>(Component);
	const USplineComponent* Source = ChildSpline ? ChildSpline->GetSourceSpline() : nullptr;
	if (!Source || Source->GetNumberOfSplinePoints() == 0 || !View || !ShouldShowForSelectedSubcomponents(Component))
	{
		FSplineComponentVisualizer::DrawVisualization(Component, View, PDI);
		return;
	}

	const FPCGChildSplineView ChildView = PCGChildSplineVisualizer::MakeView(*View);
	if (View->State)
	{
		LastViews.Add(View->State, ChildView);
	}
	PCGChildSplineVisualizer::FShiftedDrawInterface Shifted(*PDI, *Source, ChildView, ChildSpline->OverlapDisplayOffset);

	// Start and end of the tracked part: a thin coloured rim, in pixels, round the ordinary spline point, which is drawn
	// over it and keeps its selection colour. The rim carries the point's hit proxy, so it selects the point.
	const float MarkSize = 14.0f + GetDefault<ULevelEditorViewportSettings>()->SelectedSplinePointSizeAdjustment;
	auto DrawMark = [&Shifted, ChildSpline, MarkSize](int32 PointIndex, const FLinearColor& Color)
	{
		Shifted.SetHitProxy(new HSplineKeyProxy(ChildSpline, PointIndex));
		Shifted.DrawPoint(ChildSpline->GetLocationAtSplinePoint(PointIndex, ESplineCoordinateSpace::World), Color, MarkSize, SDPG_Foreground);
		Shifted.SetHitProxy(nullptr);
	};
	if (ChildSpline->GetNumberOfSplinePoints() > 0)
	{
		DrawMark(ChildSpline->GetFirstTrackedPointIndex(), FLinearColor::Green);
		DrawMark(ChildSpline->GetLastTrackedPointIndex(), FLinearColor::Red);
	}

	FSplineComponentVisualizer::DrawVisualization(Component, View, &Shifted);
}

bool FPCGChildSplineComponentVisualizer::GetWidgetLocation(const FEditorViewportClient* ViewportClient, FVector& OutLocation) const
{
	if (!FPCGSplineComponentVisualizer::GetWidgetLocation(ViewportClient, OutLocation))
	{
		return false;
	}
	// Surface snapping measures the drag from the gizmo, so there it has to be at the point's real position.
	const UPCGChildSplineComponent* Spline = GetTrackingSpline();
	if (Spline && ViewportClient && !GetDefault<ULevelEditorViewportSettings>()->SnapToSurface.bEnabled)
	{
		if (const FPCGChildSplineView* View = LastViews.Find(const_cast<FEditorViewportClient*>(ViewportClient)->ViewState.GetReference()))
		{
			OutLocation += GetDisplayShift(*Spline->GetSourceSpline(), *View, OutLocation, Spline->OverlapDisplayOffset);
		}
	}
	return true;
}

bool FPCGChildSplineComponentVisualizer::HandleInputKey(FEditorViewportClient* ViewportClient, FViewport* Viewport, FKey Key, EInputEvent Event)
{
	if (FPCGSplineComponentVisualizer::HandleInputKey(ViewportClient, Viewport, Key, Event))
	{
		return true;
	}
	// With a tracked point selected there is nothing to delete, and the key must not go on to delete the component.
	return Key == EKeys::Delete && Event == IE_Pressed && GetTrackingSpline() && GetSelectedKeys().Num() > 0;
}

FVector FPCGChildSplineComponentVisualizer::ApplyLockedAxis(FVector Drag) const
{
	switch (AddKeyLockedAxis)
	{
	case EAxis::X: Drag.X = 0.0; break;
	case EAxis::Y: Drag.Y = 0.0; break;
	case EAxis::Z: Drag.Z = 0.0; break;
	default: break;
	}
	return Drag;
}

bool FPCGChildSplineComponentVisualizer::DuplicateKeyForAltDrag(const FVector& InDrag)
{
	UPCGChildSplineComponent* Spline = GetTrackingSpline();
	if (!Spline)
	{
		return FSplineComponentVisualizer::DuplicateKeyForAltDrag(InDrag);
	}
	const TSet<int32>& Selected = GetSelectedKeys();
	if (Selected.Num() != 1)
	{
		return false;
	}
	const int32 PointIndex = *Selected.CreateConstIterator();
	const FVector Drag = ApplyLockedAxis(InDrag);
	const int32 InsertIndex = Spline->FindInsertIndexForDrag(PointIndex, Drag);
	bDraggingNewPoint = InsertIndex != INDEX_NONE
		&& InsertPoint(*Spline, InsertIndex, Spline->GetLocationAtSplinePoint(PointIndex, ESplineCoordinateSpace::World) + Drag);
	return bDraggingNewPoint;
}

bool FPCGChildSplineComponentVisualizer::UpdateDuplicateKeyForAltDrag(const FVector& InDrag)
{
	if (!GetTrackingSpline())
	{
		return FSplineComponentVisualizer::UpdateDuplicateKeyForAltDrag(InDrag);
	}
	return bDraggingNewPoint && TransformSelectedKeys(EPropertyChangeType::Interactive, ApplyLockedAxis(InDrag));
}

void FPCGChildSplineComponentVisualizer::ResetAllowDuplication()
{
	FSplineComponentVisualizer::ResetAllowDuplication();
	bDraggingNewPoint = false;
}

void FPCGChildSplineComponentVisualizer::SplitSegment(const FVector& InWorldPos, int32 InSegmentIndex, bool bCopyFromSegmentBeginIndex)
{
	if (UPCGChildSplineComponent* Spline = GetTrackingSpline())
	{
		InsertPoint(*Spline, InSegmentIndex + 1, InWorldPos);
		return;
	}
	FSplineComponentVisualizer::SplitSegment(InWorldPos, InSegmentIndex, bCopyFromSegmentBeginIndex);
}

bool FPCGChildSplineComponentVisualizer::InsertPoint(UPCGChildSplineComponent& Spline, int32 InsertIndex, const FVector& WorldLocation)
{
	Spline.Modify();
	if (AActor* Owner = Spline.GetOwner())
	{
		Owner->Modify();
	}
	if (!Spline.InsertFreePoint(InsertIndex, WorldLocation))
	{
		return false;
	}
	FinishPointCountChange(Spline, InsertIndex);
	return true;
}

void FPCGChildSplineComponentVisualizer::FinishPointCountChange(UPCGChildSplineComponent& Spline, int32 SelectIndex)
{
	SelectionState->Modify();
	ChangeSelectionState(SelectIndex, false);
	SelectionState->ClearSelectedSegmentIndex();
	SelectionState->ClearSelectedTangentHandle();
	SelectionState->SetCachedRotation(Spline.GetQuaternionAtSplinePoint(SelectIndex, ESplineCoordinateSpace::World));

	// The counts go first: in a Blueprint each property is copied to the other instances in turn, and the points only
	// make sense with their counts.
	TArray<FProperty*> Properties;
	for (const TCHAR* Name : {TEXT("FreeStartPointCount"), TEXT("FreeEndingPointCount"), TEXT("PreservedFreeStartPointCount"), TEXT("PreservedFreeEndPointCount")})
	{
		FProperty* Property = FindFProperty<FProperty>(UPCGChildSplineComponent::StaticClass(), Name);
		check(Property);
		Properties.Add(Property);
	}
	Properties.Append(SplineProperties);
	NotifyPropertiesModified(&Spline, Properties);
}

void FPCGChildSplineComponentVisualizer::DeletePoints()
{
	UPCGChildSplineComponent* Spline = GetTrackingSpline();
	if (!Spline)
	{
		OnDeleteKey();
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("DeletePoints", "Delete Spline Point"));
	ResetTempModes();
	Spline->Modify();
	AActor* Owner = Spline->GetOwner();
	if (Owner)
	{
		Owner->Modify();
	}
	const TSet<int32> Selected = GetSelectedKeys();
	int32 LowestRemoved = MAX_int32;
	for (const int32 PointIndex : Selected)
	{
		if (Spline->IsFreePoint(PointIndex))
		{
			LowestRemoved = FMath::Min(LowestRemoved, PointIndex);
		}
	}
	if (Spline->RemoveFreePoints(Selected) == 0)
	{
		return;
	}
	// Select the neighbour nearer the tracked part, so pressing Delete again goes on only while extra points are left.
	const int32 SelectIndex = LowestRemoved <= Spline->GetFirstTrackedPointIndex() ? LowestRemoved : LowestRemoved - 1;
	FinishPointCountChange(*Spline, FMath::Clamp(SelectIndex, 0, Spline->GetNumberOfSplinePoints() - 1));
	if (Owner)
	{
		Owner->PostEditMove(true);
	}
	GEditor->RedrawLevelEditingViewports(true);
}

bool FPCGChildSplineComponentVisualizer::CanDeletePoints() const
{
	const UPCGChildSplineComponent* Spline = GetTrackingSpline();
	if (!Spline)
	{
		return CanDeleteKey();
	}
	return Algo::AnyOf(GetSelectedKeys(), [Spline](int32 PointIndex) { return Spline->IsFreePoint(PointIndex); });
}

void FPCGChildSplineComponentVisualizer::DuplicatePoint()
{
	UPCGChildSplineComponent* Spline = GetTrackingSpline();
	if (!Spline)
	{
		OnDuplicateKey();
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("DuplicatePoint", "Duplicate Spline Point"));
	ResetTempModes();
	const int32 PointIndex = *GetSelectedKeys().CreateConstIterator();
	const int32 InsertIndex = Spline->FindInsertIndexForDrag(PointIndex, FVector::ZeroVector);
	AActor* Owner = Spline->GetOwner();
	if (InsertPoint(*Spline, InsertIndex, Spline->GetLocationAtSplinePoint(PointIndex, ESplineCoordinateSpace::World)) && Owner)
	{
		Owner->PostEditMove(true);
	}
	GEditor->RedrawLevelEditingViewports(true);
}

bool FPCGChildSplineComponentVisualizer::CanDuplicatePoint() const
{
	const UPCGChildSplineComponent* Spline = GetTrackingSpline();
	if (!Spline)
	{
		return IsKeySelectionValid();
	}
	const TSet<int32>& Selected = GetSelectedKeys();
	return Selected.Num() == 1 && Spline->FindInsertIndexForDrag(*Selected.CreateConstIterator(), FVector::ZeroVector) != INDEX_NONE;
}

void FPCGChildSplineComponentVisualizer::AddPointToSegment()
{
	// Ends in SplitSegment, which adds an extra point when there is a tracked spline.
	OnAddKeyToSegment();
}

bool FPCGChildSplineComponentVisualizer::CanAddPointToSegment() const
{
	if (!CanAddKeyToSegment())
	{
		return false;
	}
	// A segment can take an extra point if it touches one; the tracked part is never split.
	const UPCGChildSplineComponent* Spline = GetTrackingSpline();
	const int32 SegmentIndex = SelectionState->GetSelectedSegmentIndex();
	return !Spline || Spline->IsFreePoint(SegmentIndex) || Spline->IsFreePoint(SegmentIndex + 1);
}

#undef LOCTEXT_NAMESPACE
