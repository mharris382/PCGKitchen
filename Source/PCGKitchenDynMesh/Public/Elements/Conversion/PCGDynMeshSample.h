#pragma once

#include "CoreMinimal.h"
#include "Details/PCGUtilsCurveControls.h"
#include "Details/PCGUtilsInputShorthands.h"
#include "Elements/PCGUtilsDynMeshProcessBase.h"
#include "Elements/PCGMeshSampler.h"
#include "GeometryScript/MeshSamplingFunctions.h"

#include "PCGUtilsDynMeshNodeColor.h"
#include "Types/PCGUtilsDynMeshVertexScaleModifier.h"
#include "PCGDynMeshSample.generated.h"

/** Where Poisson Sampling takes its radius from. */
UENUM(BlueprintType)
enum class EPCGUtilsDynMeshSampleRadiusMode : uint8
{
	Single UMETA(ToolTip="One Sampling Radius for the whole mesh."),
	PainterRange UMETA(DisplayName="Painter Range", ToolTip="Each sample's radius is between Radius Min and Radius Max, set by the Painter on the Painter pin: 0 is Radius Min, 1 is Radius Max.")
};

/** Where the Painter is evaluated on each triangle to give the radius. */
UENUM(BlueprintType)
enum class EPCGUtilsDynMeshSamplePainterEvaluation : uint8
{
	Barycentric UMETA(ToolTip="Evaluated at the three corners and interpolated to every candidate sample, so the radius changes smoothly across a triangle."),
	Corners UMETA(DisplayName="Corner Average", ToolTip="Evaluated at the three corners and averaged: one radius per triangle."),
	Center UMETA(DisplayName="Triangle Center", ToolTip="Evaluated once, at the triangle's centre: one radius per triangle. Copies the mesh to do it. A Painter that looks values up by vertex ID has none at a centre: use one of the corner modes with it.")
};

/** How sample density changes toward the edge of the selection. */
UENUM(BlueprintType)
enum class EPCGUtilsDynMeshSampleFalloffMode : uint8
{
	None UMETA(ToolTip="Full density up to the boundary."),
	Constant UMETA(ToolTip="One density, Falloff Density, everywhere within Falloff Distance of the boundary."),
	Distance UMETA(ToolTip="Density goes from 0 at the boundary to full at Falloff Distance, along Falloff Shape.")
};

/**
 * Samples PCG Points from the surface of a PCGUtilsDynMesh DynMesh, or from only the geometry referenced by a
 * DynMesh Selection (see FPCGUtilsMeshTargetFunctions for the shared Mesh/Selection input pin).
 *
 * Mirrors the sampling-stage behavior of Unreal's vanilla PCGGeometryScriptInterop Mesh Sampler node (sampling
 * method, color/density, UV, triangle id, material info, voxelization) so graphs can swap "Mesh Sampler" for
 * "Sample DynMesh" without learning a new metadata convention. It intentionally does not expose the vanilla
 * node's mesh-acquisition settings (Mesh/InputSource/RequestedLODType/RequestedLODIndex/SynchronousLoad) since
 * the source geometry is always resolved directly from PCGUtilsDynMesh data, never loaded/converted from a
 * Static/Skeletal Mesh.
 */
UCLASS(BlueprintType, ClassGroup=(Procedural), Category="PCGUtils|DynMesh", meta=(Keywords="DynMesh mesh sample surface selection selector point sampling non uniform compute"))
class PCGKITCHENDYNMESH_API UPCGDynMeshSampleSettings : public UPCGUtilsDynMeshProcessBaseSettings
{
	GENERATED_BODY()

public:
	/** This node's element runs its own loop over the inputs, not the process base's, so it has no Cache Result. */
	virtual bool SupportsResultCache() const override { return false; }

	/** Own executor: it samples every input in parallel itself. True so the node shows Disable Parallel, which that loop honours. */
	virtual bool SupportsParallelInputs() const override { return true; }

	/** Reads the mesh and emits points, so it can take the mesh and the selection from one bound Selector. */
	virtual bool OffersBoundSelectorInput() const override { return true; }

#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("DynMesh|Sample"); }
	virtual FText GetDefaultNodeTitle() const override;
	virtual FText GetNodeTooltipText() const override;
	virtual FLinearColor GetNodeTitleColor() const override { return PCGUtilsDynMeshNodeColor::Title; }

	/** The mesh is in the target actor's space; the sampled points are world space. */
	virtual bool UsesLocalSpaceConversion() const override { return true; }

	// Native "Add Node" categorization only offers the fixed EPCGSettingsType buckets (no free-form category
	// string is available to a native C++ element) - DynamicMesh is the closest match to "Utils DynMesh|Sampling".
#endif

	virtual void PostLoad() override;

#if WITH_EDITOR
	using Super::GetChangeTypeForProperty;
	/** Structural for Sampling Method and Radius Mode: together they add or remove the Painter pin. */
	virtual EPCGChangeType GetChangeTypeForProperty(FPropertyChangedEvent& PropertyChangedEvent) const override;
	virtual void GetStaticTrackedKeys(FPCGSelectionKeyToSettingsMap& OutKeysToSettings, TArray<TObjectPtr<const UPCGGraph>>& OutVisitedGraphs) const override;
	virtual bool CanDynamicallyTrackKeys() const override { return true; }
#endif

	/** True when the node samples with a Painter-driven radius, which is when it has the required Painter pin. */
	bool UsesPainterRadius() const
	{
		return SamplingMethod == EPCGMeshSamplingMethod::PoissonSampling && RadiusMode == EPCGUtilsDynMeshSampleRadiusMode::PainterRange;
	}

	/** Copies SamplingOptions_DEPRECATED into the settings that replaced it. PostLoad calls it for older saves. */
	void MigrateLegacySamplingOptions();

	virtual bool UseSeed() const override { return true; }

	/** Matches the vanilla Mesh Sampler's One Point Per Triangle / One Point Per Vertex / Poisson Sampling modes. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (PCG_Overridable))
	EPCGMeshSamplingMethod SamplingMethod = EPCGMeshSamplingMethod::OnePointPerTriangle;

	/** One radius for the mesh, or a range a Painter chooses from. Not overridable: it adds or removes the Painter pin. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (EditCondition = "SamplingMethod == EPCGMeshSamplingMethod::PoissonSampling", EditConditionHides))
	EPCGUtilsDynMeshSampleRadiusMode RadiusMode = EPCGUtilsDynMeshSampleRadiusMode::Single;

	/**
	 * Radius of a sample, in the mesh's own units. Samples are at least twice this far apart. Must be above 0.
	 * @Data: a number (Integer32, Integer64, Float or Double) read from each mesh's @Data domain, default attribute
	 * 'SamplingRadius'. Required in that mode; the constant is not a fallback.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (PCG_Overridable, EditCondition = "SamplingMethod == EPCGMeshSamplingMethod::PoissonSampling && RadiusMode == EPCGUtilsDynMeshSampleRadiusMode::Single", EditConditionHides))
	FPCGUtilsInputShorthandDoubleAbs SamplingRadius = FPCGUtilsInputShorthandDoubleAbs(10.0, TEXT("SamplingRadius"));

	/**
	 * Radius where the Painter gives 0, in the mesh's own units. Must be above 0.
	 * @Data: a number (Integer32, Integer64, Float or Double) read from each mesh's @Data domain, default attribute
	 * 'RadiusMin'. Required in that mode; the constant is not a fallback.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (PCG_Overridable, EditCondition = "SamplingMethod == EPCGMeshSamplingMethod::PoissonSampling && RadiusMode == EPCGUtilsDynMeshSampleRadiusMode::PainterRange", EditConditionHides))
	FPCGUtilsInputShorthandDoubleAbs RadiusMin = FPCGUtilsInputShorthandDoubleAbs(10.0, TEXT("RadiusMin"));

	/**
	 * Radius where the Painter gives 1, in the mesh's own units. Must be at least Radius Min. Two samples are never closer
	 * than the sum of their radii.
	 * @Data: a number (Integer32, Integer64, Float or Double) read from each mesh's @Data domain, default attribute
	 * 'RadiusMax'. Required in that mode; the constant is not a fallback.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (PCG_Overridable, EditCondition = "SamplingMethod == EPCGMeshSamplingMethod::PoissonSampling && RadiusMode == EPCGUtilsDynMeshSampleRadiusMode::PainterRange", EditConditionHides))
	FPCGUtilsInputShorthandDoubleAbs RadiusMax = FPCGUtilsInputShorthandDoubleAbs(50.0, TEXT("RadiusMax"));

	/** Where the Painter is evaluated on each triangle. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (PCG_Overridable, EditCondition = "SamplingMethod == EPCGMeshSamplingMethod::PoissonSampling && RadiusMode == EPCGUtilsDynMeshSampleRadiusMode::PainterRange", EditConditionHides))
	EPCGUtilsDynMeshSamplePainterEvaluation PainterEvaluation = EPCGUtilsDynMeshSamplePainterEvaluation::Barycentric;

	/** Which channel of a color Painter sets the radius. A scalar Painter ignores it. A channel the Painter leaves undefined reads 0. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (PCG_Overridable, EditCondition = "SamplingMethod == EPCGMeshSamplingMethod::PoissonSampling && RadiusMode == EPCGUtilsDynMeshSampleRadiusMode::PainterRange", EditConditionHides))
	EPCGUtilsDynMeshVertexScaleChannel PainterChannel = EPCGUtilsDynMeshVertexScaleChannel::Red;

	/** Maximum number of samples per mesh. 0 is no limit. Applied before Falloff, which can only remove samples. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (PCG_Overridable, EditCondition = "SamplingMethod == EPCGMeshSamplingMethod::PoissonSampling", EditConditionHides))
	int32 MaxNumSamples = 0;

	/** Combined with the node's seed to choose the sample positions. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (PCG_Overridable, EditCondition = "SamplingMethod == EPCGMeshSamplingMethod::PoissonSampling", EditConditionHides))
	int32 RandomSeed = 0;

	/** How many candidate positions are tried per sample. Larger packs the samples more evenly and is slower. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (PCG_Overridable, EditCondition = "SamplingMethod == EPCGMeshSamplingMethod::PoissonSampling", EditConditionHides))
	double SubSampleDensity = 10.0;

	/**
	 * Version of the engine's sampler, for results that stay the same across engine versions. Below 0: the newest.
	 * 0: UE 5.5 and earlier. 1: samples are dropped in a fixed order whatever the seed. 2: the current default.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", AdvancedDisplay, meta = (PCG_Overridable, EditCondition = "SamplingMethod == EPCGMeshSamplingMethod::PoissonSampling && RadiusMode == EPCGUtilsDynMeshSampleRadiusMode::Single", EditConditionHides))
	int32 SamplingMethodVersion = INDEX_NONE;

	/** Random variation of the radius, from Sampling Radius up to Max Sampling Radius when that is larger. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (PCG_Overridable, EditCondition = "SamplingMethod == EPCGMeshSamplingMethod::PoissonSampling && RadiusMode == EPCGUtilsDynMeshSampleRadiusMode::Single", EditConditionHides))
	FGeometryScriptNonUniformPointSamplingOptions NonUniformSamplingOptions;

	/**
	 * Fades the density of samples toward the edge of the selection, by removing samples at random (repeatable for a seed).
	 * Works with every Sampling Method. The edge is where selected triangles meet unselected ones, so it does nothing
	 * without a Selection or Selector.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Falloff", meta = (PCG_Overridable))
	EPCGUtilsDynMeshSampleFalloffMode FalloffMode = EPCGUtilsDynMeshSampleFalloffMode::None;

	/**
	 * How far inside the edge the falloff reaches, in the mesh's own units, measured straight to the nearest boundary edge
	 * (not along the surface). 0 is no falloff.
	 * @Data: a number (Integer32, Integer64, Float or Double) read from each mesh's @Data domain, default attribute
	 * 'FalloffDistance'. Required in that mode; the constant is not a fallback.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Falloff", meta = (PCG_Overridable, EditCondition = "FalloffMode != EPCGUtilsDynMeshSampleFalloffMode::None", EditConditionHides))
	FPCGUtilsInputShorthandDoubleAbs FalloffDistance = FPCGUtilsInputShorthandDoubleAbs(100.0, TEXT("FalloffDistance"));

	/** Constant: the share of samples kept within Falloff Distance of the edge. 0 keeps none, 1 keeps all. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Falloff", meta = (PCG_Overridable, ClampMin = "0", ClampMax = "1", EditCondition = "FalloffMode == EPCGUtilsDynMeshSampleFalloffMode::Constant", EditConditionHides))
	double FalloffDensity = 0.5;

	/** Distance: the density from the edge (0) to Falloff Distance (1). Linear by default. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Falloff", meta = (PCG_Overridable, EditCondition = "FalloffMode == EPCGUtilsDynMeshSampleFalloffMode::Distance", EditConditionHides))
	FPCGUtilsCurveControls FalloffShape;

	/**
	 * Scale Falloff Distance by whether a sample is above or below the edge (world up), so the fade can reach further
	 * downhill than uphill. A sample level with the edge uses Falloff Distance as it is; one straight above or below uses
	 * the full scale, and slopes between blend.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Falloff", meta = (PCG_Overridable, EditCondition = "FalloffMode != EPCGUtilsDynMeshSampleFalloffMode::None", EditConditionHides))
	bool bVaryFalloffByAngle = false;

	/** Falloff Distance multiplier for samples straight above the edge. 0 or more; 0 is no falloff in that direction. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Falloff", meta = (PCG_Overridable, ClampMin = "0", EditCondition = "FalloffMode != EPCGUtilsDynMeshSampleFalloffMode::None && bVaryFalloffByAngle", EditConditionHides))
	double FalloffUpScale = 1.0;

	/** Falloff Distance multiplier for samples straight below the edge. 0 or more; 0 is no falloff in that direction. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Falloff", meta = (PCG_Overridable, ClampMin = "0", EditCondition = "FalloffMode != EPCGUtilsDynMeshSampleFalloffMode::None && bVaryFalloffByAngle", EditConditionHides))
	double FalloffDownScale = 1.0;

	/**
	 * Also fade from the mesh's own open edges where the selection reaches them. Off by default: an unwelded seam inside
	 * the selection is an open edge too, and would get a faded line along it.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Falloff", meta = (PCG_Overridable, EditCondition = "FalloffMode != EPCGUtilsDynMeshSampleFalloffMode::None", EditConditionHides))
	bool bFalloffFromOpenEdges = false;

	/** Enable voxelization as a preparation pass before sampling. Can be more expensive given the VoxelSize.
	 *  Note: voxelization regenerates the mesh, so bOutputTriangleIds cannot refer back to the source DynMesh
	 *  when this is enabled (same limitation as the vanilla Mesh Sampler). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Voxelize", meta = (PCG_Overridable))
	bool bVoxelize = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Voxelize", meta = (PCG_Overridable, EditCondition = "bVoxelize"))
	float VoxelSize = 100.0f;

	/** Post-processing pass after voxelization to remove hidden triangles. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Voxelize", meta = (PCG_Overridable, EditCondition = "bVoxelize"))
	bool bRemoveHiddenTriangles = true;

	/** Will extract the color channel into the density. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Color & Density", meta = (PCG_Overridable, InlineEditConditionToggle))
	bool bUseColorChannelAsDensity = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Color & Density", meta = (PCG_Overridable, EditCondition = "bUseColorChannelAsDensity"))
	EPCGColorChannel ColorChannelAsDensity = EPCGColorChannel::Red;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Color & Density", meta = (PCG_Overridable, InlineEditConditionToggle))
	bool bHasDefaultColorOverride = true;

	/** When the sampled geometry has no vertex color, use this color instead. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Color & Density", meta = (PCG_Overridable, EditCondition = "bHasDefaultColorOverride"))
	FLinearColor DefaultColorOverride = FLinearColor::White;

	/** Each PCG point represents a discretized, volumetric region of world space. The points' Steepness value
	 *  [0.0 to 1.0] establishes how "hard" or "soft" that volume will be represented. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Output", meta = (ClampMin = "0", ClampMax = "1", PCG_Overridable))
	float PointSteepness = 1.0f;

	/**
	 * Copies the input's @Data attributes onto the sampled points' @Data. For a Selection input, the source
	 * DynMesh's @Data is copied first and the Selection's own @Data on top, so a Selection value wins on a clash.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Output", meta = (PCG_Overridable))
	bool bCopyDataAttributes = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Output", meta = (PCG_Overridable, EditCondition = "SamplingMethod != EPCGMeshSamplingMethod::OnePointPerVertex", EditConditionHides))
	bool bExtractUVAsAttribute = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Output", meta = (PCG_Overridable, EditCondition = "SamplingMethod != EPCGMeshSamplingMethod::OnePointPerVertex && bExtractUVAsAttribute", EditConditionHides))
	FName UVAttributeName = TEXT("UV");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Output", meta = (PCG_Overridable, EditCondition = "SamplingMethod != EPCGMeshSamplingMethod::OnePointPerVertex && bExtractUVAsAttribute", EditConditionHides))
	int32 UVChannel = 0;

	/** Not available for One Point Per Vertex: a mesh vertex may belong to several triangles, so there is no
	 *  single triangle id to report (matches vanilla Mesh Sampler behavior). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Output", meta = (PCG_Overridable, EditCondition = "SamplingMethod != EPCGMeshSamplingMethod::OnePointPerVertex", EditConditionHides))
	bool bOutputTriangleIds = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Output", meta = (PCG_Overridable, EditCondition = "SamplingMethod != EPCGMeshSamplingMethod::OnePointPerVertex && bOutputTriangleIds", EditConditionHides))
	FName TriangleIdAttributeName = TEXT("TriangleId");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Output", meta = (PCG_Overridable, EditCondition = "SamplingMethod != EPCGMeshSamplingMethod::OnePointPerVertex", EditConditionHides))
	bool bOutputMaterialInfo = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Output", meta = (PCG_Overridable, EditCondition = "SamplingMethod != EPCGMeshSamplingMethod::OnePointPerVertex && bOutputMaterialInfo", EditConditionHides))
	FName MaterialIdAttributeName = TEXT("MaterialId");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Output", meta = (PCG_Overridable, EditCondition = "SamplingMethod != EPCGMeshSamplingMethod::OnePointPerVertex && bOutputMaterialInfo", EditConditionHides))
	FName MaterialAttributeName = TEXT("Material");

	/** Before Convert To Local Space moved to the top of the panel (2026-12-15). Loaded into it by PostLoad. */
	UPROPERTY()
	bool bTransformToWorldSpace = true;

	/** Before 2026-12-23: the Poisson options, now separate settings. Copied by PostLoad; never saved again. */
	UPROPERTY()
	FGeometryScriptMeshPointSamplingOptions SamplingOptions_DEPRECATED;

protected:
	virtual TArray<FPCGPinProperties> InputPinProperties() const override;
	virtual TArray<FPCGPinProperties> OutputPinProperties() const override;
	virtual FPCGElementPtr CreateElement() const override;
};

class PCGKITCHENDYNMESH_API FPCGDynMeshSampleElement : public FPCGUtilsDynMeshProcessBaseElement
{
public:
	// Loading target-actor transforms and reading from the source DynMesh should stay on the main thread,
	// matching the other PCGUtilsDynMesh Dynamic Mesh elements.
	virtual bool CanExecuteOnlyOnMainThread(FPCGContext* Context) const override { return true; }

protected:
	virtual bool ExecuteInternal(FPCGContext* Context) const override;
};
