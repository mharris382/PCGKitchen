#include "ComponentsEditor/PCGMarkerComponentVisualizer.h"
#include "Materials/Material.h"
#include "Components/PCGMarkerComponent.h"
#include "EditorModes.h"
#include "EditorViewportClient.h"
#include "Engine/Engine.h"
#include "PrimitiveDrawingUtils.h"

IMPLEMENT_HIT_PROXY(HPCGMarkerProxy, HComponentVisProxy)

namespace
{
	FBox MakeMarkerLocalBox(const UPCGMarkerComponent& MarkerComp)
	{
		FBox LocalBox(ForceInit);
		LocalBox += MarkerComp.BoundsMin;
		LocalBox += MarkerComp.BoundsMax;
		return LocalBox;
	}

	FLinearColor GetMarkerLineColor(const UPCGMarkerComponent& MarkerComp, const bool bSelected)
	{
		return bSelected ? MarkerComp.EditorSelectedMarkerColor : MarkerComp.EditorUnselectedMarkerColor;
	}

	FLinearColor GetMarkerFillColor(const UPCGMarkerComponent& MarkerComp, const bool bSelected)
	{
		FLinearColor FillColor = GetMarkerLineColor(MarkerComp, bSelected);
		if (MarkerComp.PointData.bSetPointColor && MarkerComp.bUsePointColorAsEditorColor)
		{
			FillColor = MarkerComp.PointData.PointColor;
		}

		FillColor.A = FMath::Clamp(FillColor.A * MarkerComp.EditorFillOpacity, 0.0f, 1.0f);
		return FillColor;
	}
	
	bool ShouldDrawMarkerAsWireframe(const UPCGMarkerComponent& MarkerComp, const bool bSelected)
	{
		return bSelected
			? MarkerComp.bDrawSelectedAsWireframe
			: MarkerComp.bDrawUnselectedAsWireframe;
	}

	/** Lines that honour the color's alpha when asked: PDI DrawLine always draws opaque, DrawTranslucentLine does not. */
	struct FMarkerLines
	{
		FPrimitiveDrawInterface* PDI = nullptr;
		bool bTranslucent = false;

		void Line(const FVector& Start, const FVector& End, const FLinearColor& Color, float Thickness) const
		{
			if (bTranslucent && Color.A < 1.0f)
			{
				PDI->DrawTranslucentLine(Start, End, Color, SDPG_Foreground, Thickness);
			}
			else
			{
				PDI->DrawLine(Start, End, Color, SDPG_Foreground, Thickness);
			}
		}

		void Box(const FTransform& Transform, const FBox& LocalBox, const FLinearColor& Color, float Thickness) const
		{
			FVector Corners[8];
			for (int32 Index = 0; Index < 8; ++Index)
			{
				const FVector Local(
					(Index & 1) ? LocalBox.Max.X : LocalBox.Min.X,
					(Index & 2) ? LocalBox.Max.Y : LocalBox.Min.Y,
					(Index & 4) ? LocalBox.Max.Z : LocalBox.Min.Z);
				Corners[Index] = Transform.TransformPosition(Local);
			}
			for (int32 Index = 0; Index < 8; ++Index)
			{
				for (const int32 Bit : {1, 2, 4})
				{
					if (!(Index & Bit))
					{
						Line(Corners[Index], Corners[Index | Bit], Color, Thickness);
					}
				}
			}
		}

		/** Three great circles of the unit sphere under Transform, like DrawWireSphere. */
		void Ellipsoid(const FTransform& Transform, const FLinearColor& Color, float Thickness, int32 Segments = 32) const
		{
			const FVector Axes[3][2] = {
				{FVector::XAxisVector, FVector::YAxisVector},
				{FVector::XAxisVector, FVector::ZAxisVector},
				{FVector::YAxisVector, FVector::ZAxisVector}};
			for (const auto& Plane : Axes)
			{
				FVector Previous = Transform.TransformPosition(Plane[0]);
				for (int32 Step = 1; Step <= Segments; ++Step)
				{
					const double Angle = UE_TWO_PI * Step / Segments;
					const FVector Next = Transform.TransformPosition(Plane[0] * FMath::Cos(Angle) + Plane[1] * FMath::Sin(Angle));
					Line(Previous, Next, Color, Thickness);
					Previous = Next;
				}
			}
		}
	};

	FTransform MakeMarkerEllipsoidTransform(
		const FTransform& ComponentTransform,
		const FVector& LocalCenter,
		const FVector& LocalExtent)
	{
		return FTransform(
			ComponentTransform.GetRotation(),
			ComponentTransform.TransformPosition(LocalCenter),
			ComponentTransform.GetScale3D() * LocalExtent);
	}
}

void FPCGMarkerComponentVisualizer::DrawVisualization(
	const UActorComponent* Component,
	const FSceneView* View,
	FPrimitiveDrawInterface* PDI)
{
	const UPCGMarkerComponent* MarkerComp = Cast<UPCGMarkerComponent>(Component);
	if (!MarkerComp || !PDI)
	{
		return;
	}
	// A marker switched to not visible draws nothing, like any other component.
	if (!MarkerComp->IsVisible())
	{
		return;
	}

	const FBox LocalBox = MakeMarkerLocalBox(*MarkerComp);
	if (!LocalBox.IsValid)
	{
		return;
	}

	const bool bSelected = MarkerComp->IsSelectedInEditor();

	const bool bDrawAsWireframe = ShouldDrawMarkerAsWireframe(*MarkerComp, bSelected);
	const FLinearColor LineColor = GetMarkerLineColor(*MarkerComp, bSelected);
	const FLinearColor FillColor = GetMarkerFillColor(*MarkerComp, bSelected);
	const FTransform& ComponentTransform = MarkerComp->GetComponentTransform();

	PDI->SetHitProxy(new HPCGMarkerProxy(MarkerComp));
	TObjectPtr<UMaterial> EditedMaterial;
	if (GEngine)
	{
		EditedMaterial = bDrawAsWireframe ? GEngine->WireframeMaterial : GEngine->GeomMaterial; 
	}
	
	if (FillColor.A > 0.0f && GEngine && EditedMaterial)
	{
		const FVector LocalCenter = LocalBox.GetCenter();
		const FVector LocalExtent = LocalBox.GetExtent();
		FDynamicColoredMaterialRenderProxy* MaterialProxy =
			new FDynamicColoredMaterialRenderProxy(EditedMaterial->GetRenderProxy(), FillColor);
		PDI->RegisterDynamicResource(MaterialProxy);

		if (MarkerComp->bDrawAsEllipsoid)
		{
			const FVector WorldRadii = LocalExtent * ComponentTransform.GetScale3D().GetAbs();
			DrawSphere(
				PDI,
				ComponentTransform.TransformPosition(LocalCenter),
				ComponentTransform.Rotator(),
				WorldRadii,
				32,
				16,
				MaterialProxy,
				SDPG_World);
		}
		else
		{
			const FTransform BoxTransform(
				ComponentTransform.GetRotation(),
				ComponentTransform.TransformPosition(LocalCenter),
				ComponentTransform.GetScale3D());
			DrawBox(PDI, BoxTransform.ToMatrixWithScale(), LocalExtent, MaterialProxy, SDPG_World);
		}
	}

	const FMarkerLines Lines{PDI, MarkerComp->bUseEditorColorOpacityForLines};
	const float LineThickness = FMath::Max(0.0f, bSelected ? MarkerComp->EditorSelectedLineThickness : MarkerComp->EditorLineThickness);
	if (MarkerComp->bDrawAsEllipsoid)
	{
		Lines.Ellipsoid(MakeMarkerEllipsoidTransform(ComponentTransform, LocalBox.GetCenter(), LocalBox.GetExtent()), LineColor, LineThickness);
	}
	else
	{
		Lines.Box(ComponentTransform, LocalBox, LineColor, LineThickness);
	}

	const float Steepness = FMath::Clamp(MarkerComp->PointData.Steepness, 0.0f, 1.0f);
	if (Steepness < 1.0f - KINDA_SMALL_NUMBER)
	{
		const FVector SoftCoreExtent = LocalBox.GetExtent() * Steepness;
		FLinearColor SoftCoreColor = LineColor;
		SoftCoreColor.A = FMath::Clamp(LineColor.A * 0.35f, 0.05f, 0.35f);
		// The soft core is a faint, thinner copy of the outline, faint only when the outline uses color opacity.
		const FMarkerLines& CoreLines = Lines;
		const float CoreThickness = LineThickness * 0.75f;
		if (MarkerComp->bDrawAsEllipsoid)
		{
			CoreLines.Ellipsoid(MakeMarkerEllipsoidTransform(ComponentTransform, LocalBox.GetCenter(), SoftCoreExtent), SoftCoreColor, CoreThickness);
		}
		else
		{
			const FVector SoftCoreCenter = LocalBox.GetCenter();
			const FBox SoftCoreBox(SoftCoreCenter - SoftCoreExtent, SoftCoreCenter + SoftCoreExtent);
			CoreLines.Box(ComponentTransform, SoftCoreBox, SoftCoreColor, CoreThickness);
		}
	}

	PDI->SetHitProxy(nullptr);
}

bool FPCGMarkerComponentVisualizer::VisProxyHandleClick(
	FEditorViewportClient* InViewportClient,
	HComponentVisProxy* VisProxy,
	const FViewportClick& Click)
{
	if (!VisProxy || !VisProxy->IsA(HPCGMarkerProxy::StaticGetType()))
	{
		return false;
	}

	const UPCGMarkerComponent* Comp = Cast<UPCGMarkerComponent>(VisProxy->Component.Get());
	if (!Comp)
	{
		return false;
	}

	// Component selection itself is handled by FComponentVisualizerManager via
	// ShouldAutoSelectElementOnHandleClick() once this returns true. We only need to
	// acknowledge the hit; we don't own any transform/editing state.
	if (InViewportClient)
	{
		InViewportClient->Invalidate();
	}

	return true;
}

bool FPCGMarkerComponentVisualizer::ShouldAutoSelectElementOnHandleClick() const
{
	return true;
}
