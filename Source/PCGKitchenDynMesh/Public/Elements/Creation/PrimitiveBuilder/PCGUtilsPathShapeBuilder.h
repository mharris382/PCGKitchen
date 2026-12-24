// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"
#include "Elements/Creation/PrimitiveBuilder/PCGPrimitiveBuilderFactory.h"

#include "PCGUtilsPathShapeBuilder.generated.h"

/** How Builder | Path Sweep / Path Fill turns a Path Shape into a mesh. */
UENUM(BlueprintType)
enum class EPCGUtilsPathShapeBuilderMode : uint8
{
	/** A round or many-sided section is swept along every path of the shape: a cord, a rail, a knot. What DynMesh | Extrude Along Path makes. */
	Sweep,
	/** The shape's closed paths are filled and given a thickness, its hole paths cut out: a plate, an emblem. What DynMesh | Path To Mesh makes. */
	Fill
};

/**
 * Builder | Path Sweep and Builder | Path Fill: a Path Shape as a Builder, with no path data in between. The mesh is
 * made by the code of DynMesh | Extrude Along Path (Sweep) or DynMesh | Path To Mesh (Fill), from the shape in its own
 * space, and then behaves like any other Builder: fitted to seeds, refitted, used in a Boolean, realised.
 */
UCLASS(BlueprintType, ClassGroup = (Procedural), Category = "PCGUtils|DynMesh|Creation",
	meta = (Keywords = "DynMesh Builder Build Builders deferred path shape sweep fill extrude along path to mesh cord rope knot braid plate emblem ornament circle spiral star",
		PCGUtilsDoc = "PCGUtils/PathShapes.md"))
class PCGKITCHENDYNMESH_API UPCGUtilsPathShapeBuilderSettings : public UPCGPrimitiveBuilderProviderSettingsBase
{
	GENERATED_BODY()

public:
	/** The mesh is made here from paths, never as authored primitive data: there is no separate DynMesh output. Use Builder | To DynMesh. */
	virtual bool OffersDynMeshOutput() const override { return false; }

	/** Sweep: a section along every path. Fill: closed paths filled, holes cut. Set by the palette entry. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings")
	EPCGUtilsPathShapeBuilderMode Mode = EPCGUtilsPathShapeBuilderMode::Sweep;

	/**
	 * Width of the swept section in cm, across the path. Used when the shape does not enable Path Width; a shape that
	 * does supplies its own. Above 0.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings",
		meta = (PCG_Overridable, ClampMin = "0.001", Units = "cm", EditCondition = "Mode == EPCGUtilsPathShapeBuilderMode::Sweep", EditConditionHides))
	double SectionWidth = 10.0;

	/** Height of the swept section in cm, along the path's up. Used when the shape does not enable Path Height. Above 0. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings",
		meta = (PCG_Overridable, ClampMin = "0.001", Units = "cm", EditCondition = "Mode == EPCGUtilsPathShapeBuilderMode::Sweep", EditConditionHides))
	double SectionHeight = 10.0;

	/** Sides of the swept section: 8 is an octagonal cord, 4 a square bar (turn it with Section Angle), 24 reads as round. At least 3. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings",
		meta = (PCG_Overridable, ClampMin = "3", ClampMax = "256", EditCondition = "Mode == EPCGUtilsPathShapeBuilderMode::Sweep", EditConditionHides))
	int32 SectionSides = 8;

	/** Turns the section about the path, in degrees. 45 lays a 4-sided section flat. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings",
		meta = (PCG_Overridable, Units = "deg", EditCondition = "Mode == EPCGUtilsPathShapeBuilderMode::Sweep", EditConditionHides))
	double SectionAngle = 0.0;

	/** Close the two ends of an open path's sweep. A closed path has no ends. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings",
		meta = (PCG_Overridable, EditCondition = "Mode == EPCGUtilsPathShapeBuilderMode::Sweep", EditConditionHides))
	bool bCapEnds = true;

	/** Edges sharper than this many degrees are hard; the rest shade smooth. 0 to 180. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings",
		meta = (PCG_Overridable, ClampMin = "0.0", ClampMax = "180.0", Units = "deg", EditCondition = "Mode == EPCGUtilsPathShapeBuilderMode::Sweep", EditConditionHides))
	double HardEdgeAngle = 60.0;

	/**
	 * Thickness of the filled shape in cm, along its normal (+Z for a shape drawn in XY). 0 makes a flat sheet, which
	 * has no volume: give it a thickness before a Boolean. Used when the shape does not enable Path Height; a shape that
	 * does supplies its own. 0 or more.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings",
		meta = (PCG_Overridable, ClampMin = "0.0", Units = "cm", EditCondition = "Mode == EPCGUtilsPathShapeBuilderMode::Fill", EditConditionHides))
	double Thickness = 5.0;

	/**
	 * Off (default): the Builder is fitted to each seed by this node's Fitting, like every other Builder. On: by the
	 * Fitting set on the Path Shape node, so one shape fits the same way whether it becomes paths or a mesh. Either way
	 * the finished mesh is what is fitted: a cord's thickness is inside the fitted bounds.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Fitting", meta = (PCG_Overridable))
	bool bUseShapeFitting = false;

#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("BuilderFromPathShape"); }
	virtual FText GetDefaultNodeTitle() const override;
	virtual FText GetNodeTooltipText() const override;
	virtual TArray<FPCGPreConfiguredSettingsInfo> GetPreconfiguredInfo() const override;
	virtual bool OnlyExposePreconfiguredSettings() const override { return true; }
	virtual void ApplyPreconfiguredSettings(const FPCGPreConfiguredSettingsInfo& PreconfiguredInfo) override;
#endif

	/** Each Builder keeps the tags of the shape it was made from. */
	virtual FName GetOutputSourcePin() const override;
	/** The sweep and fill code reads the owner and may load assets. */
	virtual bool RequiresMainThread(FPCGContext* InContext) const override { return true; }

	virtual UPCGUtilsDynMeshFactoryData* CreateFactory(FPCGContext* InContext, UPCGUtilsDynMeshFactoryData* InFactory = nullptr) const override;
	/** One Builder per Path Shape on the Shapes pin, in order. */
	virtual void CreateFactoriesBase(FPCGContext* InContext, TArray<UPCGUtilsFactoryData*>& OutFactories) const override;

protected:
	virtual TArray<FPCGPinProperties> InputPinProperties() const override;
	/** Unused: this node makes one mesh per shape. */
	virtual UPCGCreatePrimitiveSettingsBase* CreatePrimitiveSettings(FPCGContext* InContext) const override { return nullptr; }
};
