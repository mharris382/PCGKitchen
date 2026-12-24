// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"
#include "PCGContext.h"
#include "PCGSettings.h"

#include "BuilderAssembly/PCGUtilsBuilderAssembly.h"
#include "PCGUtilsSettingsBase.h"
#include "PCGGetBuilderAssembly.generated.h"

class UPCGParamData;

/**
 * The attributes Builder | Get Assembly writes on each entry row. Every one is written on every row, so the graphs
 * that read them never meet a missing attribute; a name set to None is not written. A disabled override group is
 * written as its neutral values (nothing ticked, identity, None), so a graph can apply it without a branch.
 *
 * The Fitting names default to the override names of Builder | Refit, so a row connected to that node's Overrides pin
 * sets it up. PCGUtils.BuilderAssembly.FittingNamesMatchRefit checks they still match.
 */
USTRUCT(BlueprintType)
struct PCGKITCHEN_API FPCGUtilsBuilderAssemblyAttributeNames
{
	GENERATED_BODY()

	/** Name. The part the row belongs to: the Part Name setting, or the property's own name. Always written. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Entry")
	FName Part = TEXT("Part");

	/** Integer32. -1 on the main entry's row, otherwise the layer's index in Layers (disabled layers keep their index). Always written. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Entry")
	FName LayerIndex = TEXT("LayerIndex");

	/** Soft Object Path. The graph or graph instance to run; a graph instance is given as the instance. Always written, never empty. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Entry")
	FName Graph = TEXT("Graph");

	/** Name. Main on the main row; Separate, Union, Subtract or Intersect on a layer row. Always written. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Entry")
	FName Operation = TEXT("Operation");

	/**
	 * Integer64. The layer's operation as DynMesh | Boolean's Operation value: 0 Union, 1 Intersect, 2 Subtract.
	 * 0 on a main or Separate row, which never reach a Boolean. Always written.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Entry")
	FName BooleanOperation = TEXT("BooleanOperation");

	/** Name. Marker, Main or Accumulated. Marker on the main row. Always written. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Entry")
	FName FitTarget = TEXT("FitTarget");

	/** Boolean. Builder | Refit's Scale To Fit tick. False while the Fitting group is off. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Fitting")
	FName OverrideScaleToFit = TEXT("bOverrideScaleToFit");

	/** Integer64. Scale To Fit Mode (EPCGUtilsFitMode). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Fitting")
	FName ScaleToFitMode = TEXT("ScaleToFitMode");

	/** Integer64. The Uniform mode's Scale To Fit (EPCGUtilsScaleToFit). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Fitting")
	FName ScaleToFit = TEXT("ScaleToFit");

	/** Integer64. The Individual mode's X (EPCGUtilsScaleToFit). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Fitting")
	FName ScaleToFitX = TEXT("ScaleToFitX");

	/** Integer64. The Individual mode's Y (EPCGUtilsScaleToFit). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Fitting")
	FName ScaleToFitY = TEXT("ScaleToFitY");

	/** Integer64. The Individual mode's Z (EPCGUtilsScaleToFit). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Fitting")
	FName ScaleToFitZ = TEXT("ScaleToFitZ");

	/** Boolean. Builder | Refit's Justification tick. False while the Fitting group is off. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Fitting")
	FName OverrideJustification = TEXT("bOverrideJustification");

	/** Boolean. Override the X axis alignment. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Fitting")
	FName DoJustifyX = TEXT("bDoJustifyX");

	/** Boolean. Override the Y axis alignment. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Fitting")
	FName DoJustifyY = TEXT("bDoJustifyY");

	/** Boolean. Override the Z axis alignment. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Fitting")
	FName DoJustifyZ = TEXT("bDoJustifyZ");

	/**
	 * The start of the twelve per-axis alignment attributes. Each is this text, the axis (X, Y or Z), a slash and the
	 * member: From and To are Integer64 (EPCGUtilsJustifyFrom, EPCGUtilsJustifyTo), FromValue and ToValue are Double.
	 * The default gives RefitSettings/Justification/JustifyX/From and so on, which are Builder | Refit's override names.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Fitting")
	FString JustifyAxisPrefix = TEXT("RefitSettings/Justification/Justify");

	/** Boolean. Builder | Refit's Padding Min tick, under that node's override name. False while the Fitting group is off. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Fitting")
	FName OverridePaddingMin = TEXT("RefitSettings/PaddingMin/bEnabled");

	/** Vector. Padding at the fit target's minimum corner. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Fitting")
	FName PaddingMin = TEXT("RefitSettings/PaddingMin/Padding");

	/** Boolean. Builder | Refit's Padding Max tick, under that node's override name. False while the Fitting group is off. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Fitting")
	FName OverridePaddingMax = TEXT("RefitSettings/PaddingMax/bEnabled");

	/** Vector. Padding at the fit target's maximum corner. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Fitting")
	FName PaddingMax = TEXT("RefitSettings/PaddingMax/Padding");

	/** Boolean. True when the Transform group is on and valid. The six values below are the identity when it is false. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Transform")
	FName TransformEnabled = TEXT("TransformEnabled");

	/** Vector, centimetres. The Transform override's translation, under the override name of Transform Points' Offset Min, so a row connected to that node's Overrides pin moves the fit target. Zero while the group is off. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Transform")
	FName TransformOffsetMin = TEXT("OffsetMin");

	/** Vector. The same translation again, for Transform Points' Offset Max. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Transform")
	FName TransformOffsetMax = TEXT("OffsetMax");

	/** Rotator, degrees. The Transform override's rotation, for Transform Points' Rotation Min. Zero while the group is off. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Transform")
	FName TransformRotationMin = TEXT("RotationMin");

	/** Rotator. The same rotation again, for Transform Points' Rotation Max. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Transform")
	FName TransformRotationMax = TEXT("RotationMax");

	/** Vector. The Transform override's scale, for Transform Points' Scale Min. One while the group is off. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Transform")
	FName TransformScaleMin = TEXT("ScaleMin");

	/** Vector. The same scale again, for Transform Points' Scale Max. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Transform")
	FName TransformScaleMax = TEXT("ScaleMax");

	/** Name. None while the Material group is off or invalid; otherwise Assign, AssignIfUnassigned, FillEmptySlots or WriteAttribute. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material")
	FName MaterialMode = TEXT("MaterialMode");

	/**
	 * Integer64. The mode as DynMesh | Set Material's Mode value: 0 Assign, 1 Assign If Unassigned, 2 Fill Empty Slots.
	 * 0 when Material Mode is None or WriteAttribute, which never reach that node.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material")
	FName MaterialAssignMode = TEXT("MaterialAssignMode");

	/** Soft Object Path. The entry's material. Empty while the group is off. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material")
	FName Material = TEXT("EntryMaterial");

	/** Name. Write Attribute mode: the @Data attribute the material path goes to on the piece. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material")
	FName MaterialAttributeName = TEXT("MaterialAttributeName");

	/** Name. None while the Paint group is off or invalid; otherwise ApplyPainter, WriteScalar, WriteColor or SetVertexColor. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Paint")
	FName PaintMode = TEXT("PaintMode");

	/** Soft Object Path. Apply Painter mode: the graph whose Out pin gives the Painter. Empty otherwise. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Paint")
	FName PainterGraph = TEXT("PainterGraph");

	/** Double. Write Attribute mode, Scalar: the number to write. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Paint")
	FName PaintScalar = TEXT("PaintScalar");

	/** Vector4. Write Attribute mode, Color: the color to write (R, G, B, A). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Paint")
	FName PaintColor = TEXT("PaintColor");

	/** Name. Write Attribute mode: the @Data attribute the number or color goes to on the piece. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Paint")
	FName PaintAttributeName = TEXT("PaintAttributeName");

	/**
	 * Vector4. Set Vertex Color mode: the value for each channel (R, G, B, A). With a Scalar value all four are that
	 * number. Feed it to a Constant Painter's Color.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Paint")
	FName PaintVertexColor = TEXT("PaintVertexColor");

	/** Boolean. Set Vertex Color mode: the red channel is set. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Paint")
	FName PaintRed = TEXT("bPaintRed");

	/** Boolean. Set Vertex Color mode: the green channel is set. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Paint")
	FName PaintGreen = TEXT("bPaintGreen");

	/** Boolean. Set Vertex Color mode: the blue channel is set. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Paint")
	FName PaintBlue = TEXT("bPaintBlue");

	/** Boolean. Set Vertex Color mode: the alpha channel is set. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Paint")
	FName PaintAlpha = TEXT("bPaintAlpha");

	/** Boolean. True on a Separate layer row. Assemble Builders branches on it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Routing")
	FName IsSeparate = TEXT("bIsSeparate");

	/** Boolean. True on a Union layer row: with no part yet, the layer becomes the part. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Routing")
	FName IsUnion = TEXT("bIsUnion");

	/** Integer32. The fit target as a Select (Multi) index: 0 Marker, 1 Main, 2 Accumulated. 0 on the main row. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Routing")
	FName FitTargetIndex = TEXT("FitTargetIndex");

	/** Integer64. DynMesh | Copy Builders' Output Mode for this row: 2 (Per Builder) on a Separate row so each Builder stays its own piece, 1 (Single) otherwise so a Boolean gets one operand. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Routing")
	FName RealizeOutputMode = TEXT("RealizeOutputMode");

	/** Boolean. True when the Material override is on in Assign, Assign If Unassigned or Fill Empty Slots. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Routing")
	FName ApplyMaterial = TEXT("bApplyMaterial");

	/** Boolean. True when the Material override is on in Write Attribute. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Routing")
	FName WriteMaterialAttribute = TEXT("bWriteMaterialAttribute");

	/** String. Where Write Attribute puts the material's path: @Data. followed by the entry's attribute name. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Routing")
	FName MaterialAttributeTarget = TEXT("MaterialAttributeTarget");

	/** Boolean. True when the Paint override is on in Apply Painter. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Routing")
	FName ApplyPainter = TEXT("bApplyPainter");

	/** Boolean. True when the Paint override is on in Write Attribute with a Scalar value. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Routing")
	FName WritePaintScalar = TEXT("bWritePaintScalar");

	/** Boolean. True when the Paint override is on in Write Attribute with a Color value. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Routing")
	FName WritePaintColor = TEXT("bWritePaintColor");

	/** Boolean. True when the Paint override is on in Set Vertex Color. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Routing")
	FName SetVertexColor = TEXT("bSetVertexColor");

	/** String. Where Write Attribute puts the paint value: @Data. followed by the entry's attribute name. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Routing")
	FName PaintAttributeTarget = TEXT("PaintAttributeTarget");

	/** String. The warning Assemble Builders prints when this layer's Fit Target has nothing to fit to; it names the part, the layer and the fit target. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Routing")
	FName MissingFrameMessage = TEXT("MissingFrameMessage");

	/** String. The warning Assemble Builders prints when this layer subtracts from or intersects a part that does not exist; it names the part, the layer and the operation. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Routing")
	FName MissingOperandMessage = TEXT("MissingOperandMessage");
};

/**
 * Reads one Builder Assembly property from the actor that owns the PCG component and hands its runnable entries to
 * the graph: one single-row attribute set per entry, the main entry on Main and the layers, in order, on Layers.
 *
 * Nothing comes out for a disabled assembly, a disabled entry or an entry with no graph, so the graphs after this node
 * never run for them. Each thing wrong with an enabled entry is reported on the node as its own error, naming the
 * part, the entry, the property, its value and what was expected.
 */
UCLASS(BlueprintType, ClassGroup=(Procedural), Category="PCGUtils|Builder",
	meta=(Keywords="DynMesh Builder assembly layers parts main entry graph property actor tool read get"))
class PCGKITCHEN_API UPCGGetBuilderAssemblySettings : public UPCGUtilsSettingsBase
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return FName(TEXT("GetBuilderAssembly")); }
	virtual FText GetDefaultNodeTitle() const override;
	virtual FText GetNodeTooltipText() const override;
	virtual EPCGSettingsType GetType() const override;
#endif
	virtual FString GetAdditionalTitleInformation() const override;

	virtual TArray<FPCGPinProperties> InputPinProperties() const override { return {}; }
	virtual TArray<FPCGPinProperties> OutputPinProperties() const override;

	/**
	 * The Builder Assembly property to read on the actor that owns the PCG component, for example Guard. A dotted path
	 * reaches a property inside a struct or on a component: Parts.Guard, or MyComponent.Guard. Required.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	FName PropertyName = NAME_None;

	/**
	 * The part name written on every row and used in messages. None uses the last name of Property Name. Set it when a
	 * tool keeps a part in a property whose name is not the part's name.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	FName PartName = NAME_None;

	/** The names of the attributes written on each row. Change one to avoid a clash in your graph. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings|Output")
	FPCGUtilsBuilderAssemblyAttributeNames AttributeNames;

	/** The part name a row is given: Part Name, or the last name of Property Name. */
	FName GetEffectivePartName() const;

	/**
	 * What the node does, without a graph: the rows for Assembly. OutMain is null when the main entry does not run.
	 * OutLayers holds one single-row attribute set per layer that runs, in order. Every issue found is added to
	 * OutIssues; an entry or group an issue names is left out or written as off. Context may be null.
	 */
	void BuildRows(const FPCGUtilsBuilderAssembly& Assembly, FPCGContext* Context, UPCGParamData*& OutMain,
		TArray<UPCGParamData*>& OutLayers, TArray<FPCGUtilsBuilderAssemblyIssue>& OutIssues) const;

	/**
	 * Finds the assembly PropertyPath names on Object. Returns null and fills OutError, which names the exact step
	 * that failed, when the path is empty, a name on it is not a property, a step cannot be followed, or the property
	 * found is not a Builder Assembly.
	 */
	static const FPCGUtilsBuilderAssembly* FindAssembly(const UObject* Object, const FString& PropertyPath, FText& OutError);

protected:
	virtual FPCGElementPtr CreateElement() const override;
};

class PCGKITCHEN_API FPCGGetBuilderAssemblyElement : public IPCGElement
{
public:
	/** Reads the actor. */
	virtual bool CanExecuteOnlyOnMainThread(FPCGContext* Context) const override { return true; }
	/** The result depends on the actor's property values, which are no part of the node's settings. */
	virtual bool IsCacheable(const UPCGSettings* InSettings) const override { return false; }

protected:
	virtual bool ExecuteInternal(FPCGContext* InContext) const override;
};
