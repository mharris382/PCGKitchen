// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"
#include "Details/PCGUtilsFittingDetails.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "UObject/SoftObjectPtr.h"

#include "PCGUtilsBuilderAssembly.generated.h"

class UMaterialInterface;
class UPCGGraphInterface;

/**
 * Builder Assembly V1: how an authoring tool says what a part is made of.
 *
 * The tool supplies where a part goes (a marker). A PCG graph or graph instance supplies what it looks like (it
 * outputs a Builder). An assembly names one main graph and an ordered list of layers combined with it. These types
 * only hold the settings: the work is done by the Resolve Builder and Assemble Builders graphs in the plugin's
 * content, which read an assembly through Builder | Get Assembly. See Docs/PCGUtilsDynMesh/BuilderAssembly.md.
 */

/** How a layer is combined with the part built so far. */
UENUM(BlueprintType)
enum class EPCGUtilsBuilderLayerOperation : uint8
{
	/** Placed on the target as its own piece. It does not change the main part, later cuts or later bounds. */
	Separate UMETA(DisplayName="Separate"),
	/** Fused into the main part. With no main part yet, the layer becomes it. */
	Union UMETA(DisplayName="Union"),
	/** Cut out of the main part. Skipped, with a warning, when there is no main part. */
	Subtract UMETA(DisplayName="Subtract"),
	/** Keeps only where the main part and the layer overlap. Skipped, with a warning, when there is no main part. */
	Intersect UMETA(DisplayName="Intersect")
};

/** What a layer is fitted to. */
UENUM(BlueprintType)
enum class EPCGUtilsBuilderFitTarget : uint8
{
	/** The marker the assembly is placed on: its bounds and orientation, whatever the main part did with them. */
	Marker UMETA(DisplayName="Marker"),
	/** The bounds of the fitted main part, before any layer changed it, in the marker's orientation. Skipped, with a warning, when there is no main part. */
	Main UMETA(DisplayName="Main"),
	/** The bounds of the part as it is just before this layer, in the marker's orientation. Skipped, with a warning, when there is no part yet. */
	Accumulated UMETA(DisplayName="Accumulated")
};

/** What an entry's Material override does. */
UENUM(BlueprintType)
enum class EPCGUtilsBuilderMaterialMode : uint8
{
	/** The whole piece gets Material, replacing what its graph assigned. */
	Assign UMETA(DisplayName="Assign"),
	/** Material is used only when the piece's graph assigned no material at all. */
	AssignIfUnassigned UMETA(DisplayName="Assign If Unassigned"),
	/** Material goes into the piece's material slots that are empty; assigned slots are kept. */
	FillEmptySlots UMETA(DisplayName="Fill Empty Slots"),
	/** The material list is left alone. The material's path is written on the piece as a @Data attribute for the tool's graph to use. */
	WriteAttribute UMETA(DisplayName="Write Attribute")
};

/** What an entry's Paint override does. */
UENUM(BlueprintType)
enum class EPCGUtilsBuilderPaintMode : uint8
{
	/** Runs the Painter graph and paints the piece's vertex colors with the Painter it outputs. */
	ApplyPainter UMETA(DisplayName="Apply Painter"),
	/** Vertex colors are left alone. A number or color is written on the piece as a @Data attribute for the tool's graph to use. */
	WriteAttribute UMETA(DisplayName="Write Attribute"),
	/**
	 * Sets the ticked vertex color channels of the whole piece to one number or one color. The same as a Constant
	 * Painter applied with DynMesh | Paint Vertex Color, without needing a Painter graph.
	 */
	SetVertexColor UMETA(DisplayName="Set Vertex Color")
};

/** The type of the value a Paint override writes in Write Attribute mode. */
UENUM(BlueprintType)
enum class EPCGUtilsBuilderPaintValueType : uint8
{
	/** A Double attribute, for example a surface id. */
	Scalar UMETA(DisplayName="Scalar"),
	/** A Vector4 attribute (R, G, B, A), for example a tint. */
	Color UMETA(DisplayName="Color")
};

/**
 * Replaces chosen fitting settings of an entry's finished Builder, with Builder | Refit's meaning: only what is ticked
 * is replaced, and everything else, orientation and authored local transforms included, stays as the graph built it.
 * Turning the group on with nothing ticked changes nothing.
 */
USTRUCT(BlueprintType)
struct PCGKITCHEN_API FPCGUtilsBuilderFittingOverride
{
	GENERATED_BODY()

	/** Off: the graph's own fitting is used and the values below are kept but not read. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Fitting")
	bool bEnabled = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Fitting", meta=(InlineEditConditionToggle))
	bool bOverrideScaleToFit = false;

	/** Ticked: replaces how the finished piece is scaled to its fit target. Flat axes follow the existing fitting rules. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Fitting", meta=(EditCondition="bOverrideScaleToFit"))
	FPCGUtilsScaleToFitDetails ScaleToFit;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Fitting", meta=(InlineEditConditionToggle))
	bool bOverrideJustification = false;

	/** Ticked: each ticked axis moves the finished piece so its From point lands on the fit target's To point. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Fitting", meta=(EditCondition="bOverrideJustification"))
	FPCGUtilsJustificationDetails Justification;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Fitting", meta=(InlineEditConditionToggle))
	bool bOverridePaddingMin = false;

	/** Ticked: insets the fit target's minimum corner per axis (positive is inward) before fitting. Must be finite. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Fitting", meta=(EditCondition="bOverridePaddingMin"))
	FVector PaddingMin = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Fitting", meta=(InlineEditConditionToggle))
	bool bOverridePaddingMax = false;

	/** Ticked: insets the fit target's maximum corner per axis (positive is inward) before fitting. Must be finite. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Fitting", meta=(EditCondition="bOverridePaddingMax"))
	FVector PaddingMax = FVector::ZeroVector;
};

/**
 * An extra adjustment applied after fitting, about the fitted piece's pivot, in the fit target's frame: the offset is
 * in Unreal units and turns with the marker. The piece is not fitted again afterwards, so the adjustment is kept.
 */
USTRUCT(BlueprintType)
struct PCGKITCHEN_API FPCGUtilsBuilderTransformOverride
{
	GENERATED_BODY()

	/** Off: no adjustment, and the value below is kept but not read. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Transform")
	bool bEnabled = false;

	/** Offset, rotation and scale added after fitting. Scale must have no zero axis. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Transform")
	FTransform Transform = FTransform::Identity;
};

/** Who decides an entry's material. Off means the graph's own materials are kept. */
USTRUCT(BlueprintType)
struct PCGKITCHEN_API FPCGUtilsBuilderMaterialOverride
{
	GENERATED_BODY()

	/** Off: the materials the graph assigned are kept, and the values below are kept but not read. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material")
	bool bEnabled = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material")
	EPCGUtilsBuilderMaterialMode Mode = EPCGUtilsBuilderMaterialMode::Assign;

	/** The material assigned, used as the fallback, or written as a path, depending on Mode. Required in every mode. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material")
	TSoftObjectPtr<UMaterialInterface> Material;

	/**
	 * Write Attribute only, and required there: the @Data attribute the material's path is written to on the piece, as
	 * a Soft Object Path. The default, Material, is what DynMesh | Set Material and Select | By Material read by default.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material",
		meta=(EditCondition="Mode == EPCGUtilsBuilderMaterialMode::WriteAttribute", EditConditionHides))
	FName AttributeName = TEXT("Material");
};

/** Who decides an entry's vertex colors. Off means the piece's vertex colors and attributes are left as they are. */
USTRUCT(BlueprintType)
struct PCGKITCHEN_API FPCGUtilsBuilderPaintOverride
{
	GENERATED_BODY()

	/** Off: vertex colors and attributes are untouched, and the values below are kept but not read. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Paint")
	bool bEnabled = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Paint")
	EPCGUtilsBuilderPaintMode Mode = EPCGUtilsBuilderPaintMode::ApplyPainter;

	/**
	 * Apply Painter only, and required there: a PCG graph or graph instance whose Out pin gives a Painter. It is run
	 * once for the piece and its Painter is applied with DynMesh | Paint Vertex Color.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Paint",
		meta=(EditCondition="Mode == EPCGUtilsBuilderPaintMode::ApplyPainter", EditConditionHides))
	TObjectPtr<UPCGGraphInterface> PainterGraph = nullptr;

	/** Write Attribute and Set Vertex Color: whether a number or a color is written. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Paint",
		meta=(EditCondition="Mode != EPCGUtilsBuilderPaintMode::ApplyPainter", EditConditionHides))
	EPCGUtilsBuilderPaintValueType ValueType = EPCGUtilsBuilderPaintValueType::Scalar;

	/**
	 * Scalar. Write Attribute: the number written, as a Double. Set Vertex Color: the number every ticked channel is
	 * set to. Must be finite.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Paint",
		meta=(EditCondition="Mode != EPCGUtilsBuilderPaintMode::ApplyPainter && ValueType == EPCGUtilsBuilderPaintValueType::Scalar", EditConditionHides))
	double Scalar = 0.0;

	/**
	 * Color. Write Attribute: the color written, as a Vector4 (R, G, B, A). Set Vertex Color: each ticked channel is
	 * set to this color's value for that channel.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Paint",
		meta=(EditCondition="Mode != EPCGUtilsBuilderPaintMode::ApplyPainter && ValueType == EPCGUtilsBuilderPaintValueType::Color", EditConditionHides))
	FLinearColor Color = FLinearColor::White;

	/** Set Vertex Color only: set the red channel. At least one of the four channels must be ticked. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Paint", meta=(DisplayName="Red",
		EditCondition="Mode == EPCGUtilsBuilderPaintMode::SetVertexColor", EditConditionHides))
	bool bRed = true;

	/** Set Vertex Color only: set the green channel. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Paint", meta=(DisplayName="Green",
		EditCondition="Mode == EPCGUtilsBuilderPaintMode::SetVertexColor", EditConditionHides))
	bool bGreen = true;

	/** Set Vertex Color only: set the blue channel. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Paint", meta=(DisplayName="Blue",
		EditCondition="Mode == EPCGUtilsBuilderPaintMode::SetVertexColor", EditConditionHides))
	bool bBlue = true;

	/** Set Vertex Color only: set the alpha channel. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Paint", meta=(DisplayName="Alpha",
		EditCondition="Mode == EPCGUtilsBuilderPaintMode::SetVertexColor", EditConditionHides))
	bool bAlpha = true;

	/**
	 * Write Attribute only, and required there: the @Data attribute written on the piece. Typical names are SurfaceID
	 * for a Scalar and Tint for a Color.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Paint",
		meta=(EditCondition="Mode == EPCGUtilsBuilderPaintMode::WriteAttribute", EditConditionHides))
	FName AttributeName = TEXT("SurfaceID");
};

/** One graph that outputs a Builder, plus what the owning tool overrides about its result. */
USTRUCT(BlueprintType)
struct PCGKITCHEN_API FPCGUtilsBuilderEntry
{
	GENERATED_BODY()

	/** Off: the graph is not run and nothing of this entry is built. Its settings are kept. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Builder")
	bool bEnabled = true;

	/**
	 * A PCG graph or graph instance whose Out pin gives one or more Builders. An instance is run as the instance, with
	 * its own parameter values. The asset is only referenced: two entries may use the same one with different overrides.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Builder")
	TObjectPtr<UPCGGraphInterface> Graph = nullptr;

	/** Replaces chosen fitting settings of the finished Builder. Off: the graph's own fitting. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Builder")
	FPCGUtilsBuilderFittingOverride Fitting;

	/** An extra offset, rotation and scale after fitting. Off: none. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Builder")
	FPCGUtilsBuilderTransformOverride Transform;

	/** Who decides the material. Off: the graph's own materials. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Builder")
	FPCGUtilsBuilderMaterialOverride Material;

	/** Who decides the vertex colors. Off: left as the graph made them. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Builder")
	FPCGUtilsBuilderPaintOverride Paint;

	/** True when this entry would run its graph: it is on and a graph is assigned. */
	bool IsRunnable() const { return bEnabled && Graph != nullptr; }
};

/** An entry combined with the main part. The entry's own Enabled flag is the layer's checkbox. */
USTRUCT(BlueprintType)
struct PCGKITCHEN_API FPCGUtilsBuilderLayer : public FPCGUtilsBuilderEntry
{
	GENERATED_BODY()

	/** How this layer is combined with the part built so far. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Builder")
	EPCGUtilsBuilderLayerOperation Operation = EPCGUtilsBuilderLayerOperation::Separate;

	/** What this layer is fitted to. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Builder")
	EPCGUtilsBuilderFitTarget FitTarget = EPCGUtilsBuilderFitTarget::Marker;
};

/**
 * One named part: a main graph and the ordered layers combined with it. Give a tool one property of this type per
 * part it exposes (Hilt, Guard, GuardDetail, Blade): the property's name is the part's name.
 */
USTRUCT(BlueprintType)
struct PCGKITCHEN_API FPCGUtilsBuilderAssembly
{
	GENERATED_BODY()

	/** Off: nothing of this part is built and none of its graphs run. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Builder")
	bool bEnabled = true;

	/** The part itself. May be off or unassigned: layers set to Separate are still placed, and a Union layer starts the part. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Builder")
	FPCGUtilsBuilderEntry Main;

	/** Combined with the main part in this order. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Builder")
	TArray<FPCGUtilsBuilderLayer> Layers;
};

/** One thing wrong with an assembly, said so that the place to fix it is unambiguous. */
USTRUCT(BlueprintType)
struct PCGKITCHEN_API FPCGUtilsBuilderAssemblyIssue
{
	GENERATED_BODY()

	/** INDEX_NONE for the main entry, otherwise the index in Layers. */
	UPROPERTY(BlueprintReadOnly, Category="Builder")
	int32 LayerIndex = INDEX_NONE;

	/** True when the entry cannot be built at all and is skipped; false when only the override group below is skipped. */
	UPROPERTY(BlueprintReadOnly, Category="Builder")
	bool bSkipsEntry = false;

	/** The override group that is skipped: Fitting, Transform, Material or Paint. None when the whole entry is. */
	UPROPERTY(BlueprintReadOnly, Category="Builder")
	FName SkippedGroup = NAME_None;

	/** Names the part, the entry, the property, its value and what was expected. */
	UPROPERTY(BlueprintReadOnly, Category="Builder")
	FText Message;
};

UCLASS()
class PCGKITCHEN_API UPCGUtilsBuilderAssemblyLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * The graph an entry runs. The one lookup shared by dispatch (Builder | Get Assembly), validation and the Details
	 * panel. In V1 it is the entry's Graph, unchanged: a graph instance is returned as the instance, never as its base
	 * graph. V2's per-entry graph parameters will change only this function.
	 */
	UFUNCTION(BlueprintPure, Category="PCG|Builder Assembly")
	static UPCGGraphInterface* GetEffectiveGraph(const FPCGUtilsBuilderEntry& Entry);

	/**
	 * Checks every enabled entry and every enabled override group of an enabled assembly. Each condition is checked
	 * on its own and reported with the part name, the entry (Main or Layers[i]), the property, the offending value
	 * and what was expected. A disabled assembly, entry or group is never checked. Returns true when nothing is wrong.
	 */
	UFUNCTION(BlueprintCallable, Category="PCG|Builder Assembly")
	static bool ValidateAssembly(const FPCGUtilsBuilderAssembly& Assembly, FName PartName, TArray<FPCGUtilsBuilderAssemblyIssue>& OutIssues);

	/** ValidateAssembly for one entry. LayerIndex is INDEX_NONE for the main entry. */
	static void ValidateEntry(const FPCGUtilsBuilderEntry& Entry, FName PartName, int32 LayerIndex, TArray<FPCGUtilsBuilderAssemblyIssue>& OutIssues);

	/** "Guard: Main" or "Guard: Layers[2]". */
	static FText DescribeEntry(FName PartName, int32 LayerIndex);
};
