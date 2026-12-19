// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"
#include "Details/PCGUtilsInputShorthands.h"
#include "Factories/PCGUtilsDynMeshFactoryProvider.h"
#include "Factories/PCGUtilsDynMeshPainterFactory.h"

#include "PCGDynMeshSelectionPainterSwitch.generated.h"

class UPCGUtilsDynMeshSelectionFactoryData;

/**
 * Immutable configuration for the binary Painter multiplexer shared by "Selection to Painter" and
 * "Selection Painter Switch": a Value Selection classifies every canonical-mesh triangle (or vertex, see
 * Element), and each triangle corner returns the Selected branch or the Unselected branch. A branch is its Painter when
 * it has one, otherwise its value (a constant, or read from each mesh's @Data). Only the chosen branch is evaluated. A consumer with one value per vertex (a process amount, Blur) gets the vertices of the selection.
 *
 * This "Value Selection" is independent of the outer Paint node's DynMesh "Write Selection": the Value
 * Selection decides *what value* a vertex gets, the Write Selection decides *whether* that vertex is written.
 */
UCLASS(BlueprintType, ClassGroup=(Procedural), Category="PCGUtils|DynMesh|Painters")
class PCGKITCHENPAINTER_API UPCGDynMeshSelectionPainterSwitchFactoryData
	: public UPCGUtilsDynMeshPainterFactoryData
{
	GENERATED_BODY()

public:
	virtual bool CanEvaluateDeferred(FText& OutReason) const override;

	/** The Value Selection predicate. Any DynMesh Selector (including composite Selection Logic) is accepted. */
	UPROPERTY()
	TObjectPtr<const UPCGUtilsDynMeshSelectionFactoryData> Selector;

	UPROPERTY()
	EPCGUtilsPainterSelectionElement Element = EPCGUtilsPainterSelectionElement::FromSelector;

	/** Used while SelectedPainter is null. */
	UPROPERTY()
	FPCGUtilsInputShorthandFloat SelectedValue = FPCGUtilsInputShorthandFloat(1.0f, TEXT("SelectedValue"));

	UPROPERTY()
	TObjectPtr<const UPCGUtilsDynMeshPainterFactoryData> SelectedPainter;

	/** Used while UnselectedPainter is null. */
	UPROPERTY()
	FPCGUtilsInputShorthandFloat UnselectedValue = FPCGUtilsInputShorthandFloat(0.0f, TEXT("UnselectedValue"));

	UPROPERTY()
	TObjectPtr<const UPCGUtilsDynMeshPainterFactoryData> UnselectedPainter;

protected:
	virtual TSharedPtr<FPCGUtilsDynMeshPainterOperation> CreateOperationInternal() const override;
	virtual void AddToCrc(FArchiveCrc32& Ar, bool bFullDataCrc) const override;
};

/** Shared base for both presentations: owns the Selector pin, the branch pins, and one CreateFactory path. */
UCLASS(Abstract, BlueprintType, ClassGroup=(Procedural), Category="PCGUtils|DynMesh|Painters")
class PCGKITCHENPAINTER_API UPCGDynMeshSelectionPainterSwitchProviderSettingsBase
	: public UPCGUtilsDynMeshFactoryProviderSettings
{
	GENERATED_BODY()

public:
	virtual FName GetMainOutputPin() const override;
	virtual UPCGUtilsDynMeshFactoryData* CreateFactory(
		FPCGContext* InContext, UPCGUtilsDynMeshFactoryData* InFactory = nullptr) const override;

#if WITH_EDITOR
	/** Gives the two values their plain override labels (SelectedValue, SelectedValueAttribute, ...). */
	virtual TArray<FPCGSettingsOverridableParam> GatherOverridableParams() const override;
#endif

	/** Whether the selection is painted per triangle, with a hard border, or per vertex, with a soft one. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	EPCGUtilsPainterSelectionElement PaintPer = EPCGUtilsPainterSelectionElement::FromSelector;

	/**
	 * The scalar painted where the Selector selects. On Painter | Selection Switch it is used while nothing is wired to
	 * Selected Painter.
	 *
	 * @Data mode reads one number per target mesh from that mesh's (or Builder's) @Data domain (attribute default
	 * "SelectedValue"): Integer32, Integer64, Float or Double, or an attribute narrowed by an extractor, e.g.
	 * PathColor.R. The @Data. prefix is optional. The attribute is required on every target; a target without it fails
	 * with an error naming the attribute and is not painted.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	FPCGUtilsInputShorthandFloat SelectedValue = FPCGUtilsInputShorthandFloat(1.0f, TEXT("SelectedValue"));

	/**
	 * The scalar painted where the Selector does not select. On Painter | Selection Switch it is used while nothing is
	 * wired to Unselected Painter. @Data mode works as for Selected Value (attribute default "UnselectedValue").
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	FPCGUtilsInputShorthandFloat UnselectedValue = FPCGUtilsInputShorthandFloat(0.0f, TEXT("UnselectedValue"));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", AdvancedDisplay, meta=(PCG_Overridable))
	int32 Priority = 0;

protected:
	virtual const FPCGDataTypeBaseId& GetFactoryTypeId() const override;
	virtual TArray<FPCGPinProperties> InputPinProperties() const override;

	/** Whether the Selected/Unselected Painter branch pins are exposed for this presentation. */
	virtual bool ExposesPainterBranchPins() const { return true; }
};

/**
 * Simple presentation: turns a DynMesh selection into a scalar mask Painter. Both branches are values (Selected Value /
 * Unselected Value, default 1 / 0); the Painter branch pins are hidden.
 */
UCLASS(BlueprintType, ClassGroup=(Procedural), Category="PCGUtils|DynMesh|Painters",
	meta=(Keywords="selection selector painter mask convert to scalar boolean switch multiplexer DynMesh"))
class PCGKITCHENPAINTER_API UPCGDynMeshSelectionToPainterProviderSettings
	: public UPCGDynMeshSelectionPainterSwitchProviderSettingsBase
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("DynMeshSelectionToPainter"); }
	virtual FText GetDefaultNodeTitle() const override;
	virtual FText GetNodeTooltipText() const override;
#endif

protected:
	virtual bool ExposesPainterBranchPins() const override { return false; }
};

/**
 * Full presentation: each branch is whatever Painter is wired to its pin, or its value while nothing is.
 */
UCLASS(BlueprintType, ClassGroup=(Procedural), Category="PCGUtils|DynMesh|Painters",
	meta=(Keywords="selection selector painter mask switch multiplexer branch constant blend if DynMesh"))
class PCGKITCHENPAINTER_API UPCGDynMeshSelectionPainterSwitchProviderSettings
	: public UPCGDynMeshSelectionPainterSwitchProviderSettingsBase
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("DynMeshSelectionPainterSwitch"); }
	virtual FText GetDefaultNodeTitle() const override;
	virtual FText GetNodeTooltipText() const override;
#endif

#if WITH_EDITOR
	/** A value is grayed out while its branch's Painter pin is wired, because the Painter is used instead. */
	virtual bool CanEditChange(const FProperty* InProperty) const override;
#endif
};
