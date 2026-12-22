#pragma once

#include "CoreMinimal.h"

class FSlateStyleSet;
class ISlateStyle;

/** Slate resources used by PCGUtils editor integrations. */
class PCGKITCHENEDITOR_API FPCGUtilsEditorStyle
{
public:
	static void Initialize();
	static void Shutdown();
	static FName GetStyleSetName();
	static const ISlateStyle& Get();

	static const FName SelectionFactoryInputPinIcon;
	static const FName SelectionFactoryOutputPinIcon;
	/** A Bound Selector (a Selector that carries its geometry): the solid box. Both directions, both connection states. */
	static const FName BoundSelectionPinIcon;
	static const FName PainterFactoryInputPinIcon;
	static const FName PainterFactoryOutputPinIcon;
	static const FName PrimitiveFactoryInputPinIcon;
	static const FName PrimitiveFactoryOutputPinIcon;
	static const FName PrimitiveFactoriesInputPinIcon;
	static const FName PrimitiveFactoriesOutputPinIcon;

	// PCGUtilsFracture. The GC selection glyph is the same shape as the DynMesh selection one on purpose:
	// the domain colour is what separates them, so a blue selection icon reads as "Geometry Collection bones"
	// and a purple one as "DynMesh elements" without inventing a second symbol.
	static const FName FractureFactoryInputPinIcon;
	static const FName FractureFactoryOutputPinIcon;
	static const FName GCSelectionFactoryInputPinIcon;
	/** A Selector pin that takes DynMesh Selectors and GC Selectors (a DynMesh process fed a GC). */
	static const FName MixedSelectorPinIcon;
	static const FName GCSelectionFactoryOutputPinIcon;

	// PCGUtilsVoxel. One glyph for both directions.

	/**
	 * Compact-node icons (the node body glyph of a node that ShouldDrawNodeCompact). The PCG editor resolves these in
	 * its own style set, not ours, so Initialize also adds each of them to "PCGEditorStyle". Returns the names, for
	 * the test that checks every one resolves there.
	 */
	static TArray<FName> GetCompactNodeIconNames();

	/**
	 * The mesh glyph beside DynMesh / Builder inputs (PCGUtilsDynMeshPinBadge), one tinted brush per state. SPCGEditorGraphNodePin
	 * resolves extra pin icons in FAppStyle only, so Initialize adds them there, once.
	 */
	static TArray<FName> GetPinBadgeBrushNames();

private:
	static void RegisterCompactNodeIcons(const TSharedRef<FSlateStyleSet>& Style);
	static void AddCompactNodeIconsToPCGEditorStyle();
	static void AddPinBadgesToAppStyle();
	static TSharedRef<FSlateStyleSet> Create();
	static void RegisterActionIcons(const TSharedRef<FSlateStyleSet>& Style);
	static TSharedPtr<FSlateStyleSet> StyleInstance;
};
