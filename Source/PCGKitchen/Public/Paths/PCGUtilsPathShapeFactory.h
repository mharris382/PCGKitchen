// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"
#include "Data/PCGUtilsComponentData.h"
#include "Details/PCGUtilsFittingDetails.h"
#include "Factories/PCGUtilsFactoryData.h"
#include "Factories/PCGUtilsFactoryProvider.h"
#include "Paths/PCGUtilsPathBatch.h"
#include "PCGUtilsSettingsCategories.h"

#include "PCGUtilsPathShapeFactory.generated.h"

namespace PCGUtilsPathShapeConstants
{
	/** Output pin of every Path Shape node. */
	inline const FName OutputPin = TEXT("Shape");
	/** Input pin of the nodes that place or build Path Shapes. */
	inline const FName ShapesPin = TEXT("Shapes");
}

USTRUCT(meta = (PCG_DataTypeDisplayName = "Path Shape"))
struct FPCGUtilsPathShapeFactoryDataTypeInfo : public FPCGDataTypeInfo
{
	GENERATED_BODY()

	PCG_DECLARE_TYPE_INFO(PCGKITCHEN_API);
};

/**
 * A Path Shape: the paths a Path Shape node describes, already worked out in the shape's own space, with the path
 * values and fitting they carry. It is to paths what a Builder is to meshes: a description that says nothing about
 * where it goes or what is made from it. Path | Create and Path | Create Along Path place it; Builder | From Path Shape
 * turns it into a mesh Builder.
 *
 * Immutable once its node has made it, and holds only plain values, so any number of nodes may read one at once from
 * any thread. A shape may hold no path, one, or many (a braid's strands, an image's outlines and holes); they are
 * always placed together and never joined end to end.
 */
UCLASS(BlueprintType, ClassGroup = (Procedural), Category = "PCGKitchen|Paths")
class PCGKITCHEN_API UPCGUtilsPathShapeFactoryData : public UPCGUtilsFactoryData
{
	GENERATED_BODY()

public:
	PCG_ASSIGN_TYPE_INFO(FPCGUtilsPathShapeFactoryDataTypeInfo)

	/** The paths, in the shape's own space (cm; flat shapes lie in XY, facing +Z). Not reflected: plain values. */
	PCGUtilsPaths::FBatch Batch;

	/** Hash of Batch, so the Crc changes with the paths. */
	UPROPERTY()
	uint32 ContentHash = 0;

	/** The values every path of this shape is written with: group, name, width, height, colour, density, processor. */
	UPROPERTY()
	FPathComponentData PathData;

	/** How the shape is fitted to a target: by Path | Create per target point, by Path | Create Along Path per stretch. */
	UPROPERTY()
	FPCGUtilsFittingDetails Fitting;

	/** Fit the centre lines only: Path Width and Path Height take no part in the fitted bounds and are not scaled. */
	UPROPERTY()
	bool bIgnoreSizeForFitting = false;

	/** The node's title, for messages ("Path Shape | Spiral"). */
	UPROPERTY()
	FText ShapeName;

	/** This shape as the placement code takes it. The result points into this object: keep it alive while it is used. */
	PCGUtilsPaths::FShapeSource MakeSource() const;

	/** Enabled Path Width, or 0. */
	double GetEnabledWidth() const { return PathData.bHasPathWidth ? FMath::Max(PathData.PathWidth, 0.f) : 0.0; }
	double GetEnabledHeight() const { return PathData.bHasPathHeight ? FMath::Max(PathData.Height, 0.f) : 0.0; }

protected:
	virtual void AddToCrc(FArchiveCrc32& Ar, bool bFullDataCrc) const override;
};

namespace PCGUtilsPathShapes
{
	/** The Path Shapes connected to PinLabel, in connection order. False when none is; that is reported only when bRequired. */
	PCGKITCHEN_API bool GetInputShapes(FPCGContext* Context, FName PinLabel, TArray<TObjectPtr<const UPCGUtilsPathShapeFactoryData>>& OutShapes, bool bRequired = true);

	/** Pin for Path Shapes, required, any number of connections. */
	PCGKITCHEN_API FPCGPinProperties MakeShapesPin(const FText& Tooltip);
}

/**
 * Base of every Path Shape node. A derived node declares its shape controls as ordinary overridable properties and
 * fills the batch in BuildBatch; everything shared (path values, fitting, checks, the output) is here.
 */
UCLASS(Abstract, BlueprintType, ClassGroup = (Procedural), Category = "PCGKitchen|Paths")
class PCGKITCHEN_API UPCGUtilsPathShapeProviderSettings : public UPCGUtilsFactoryProviderSettings
{
	GENERATED_BODY()

public:
	UPCGUtilsPathShapeProviderSettings();

	/**
	 * Values written on every path made from this shape. Path Width and Path Height are the size of the section a path
	 * stands for, in cm (a cord's thickness, a moulding's size): when enabled they count toward the bounds the shape is
	 * fitted by, so a cord fitted to a handle ends up touching it and not sunk half into it. They are not the shape's own
	 * size: a rectangle's Width is a shape control.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Path Data", meta = (PCG_Overridable))
	FPathComponentData PathData;

	/**
	 * How the shape is fitted to each target by Path | Create and Path | Create Along Path. Ignored where there is no
	 * target (Path | Create with nothing connected to Targets), except Local Transform. Builder | From Path Shape can also
	 * take it for the Builder it makes; it then fits the finished mesh, not the paths.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Fitting", meta = (PCG_Overridable, ShowOnlyInnerProperties))
	FPCGUtilsFittingDetails Fitting;

	/**
	 * Off: an enabled Path Width or Path Height is part of what is fitted, and is scaled with the shape (through each
	 * point's scale). On: only the centre lines are fitted and the section keeps its authored size, which is what you want
	 * for a cord of fixed gauge that is swept after the fit.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Fitting", meta = (PCG_Overridable, DisplayName = "Ignore Path Width and Height for Fitting"))
	bool bIgnorePathSizeForFitting = false;

#if WITH_EDITOR
	virtual EPCGSettingsType GetType() const override { return PCGUtilsSettingsCategories::AsSettingsType(PCGUtilsSettingsCategories::EValue::Paths); }
#endif

	virtual FName GetMainOutputPin() const override { return PCGUtilsPathShapeConstants::OutputPin; }

	/**
	 * Fills OutBatch with the shape's paths in its own space. False with OutError naming the setting and value that
	 * broke a rule. OutWarning: something the user should know about a shape that was still made.
	 */
	virtual bool BuildBatch(FPCGContext* Context, PCGUtilsPaths::FBatch& OutBatch, FText& OutError, FText& OutWarning) const
		PURE_VIRTUAL(UPCGUtilsPathShapeProviderSettings::BuildBatch, return false;);

	/** The shape this node makes with its settings as they stand, or null with the reason logged. What the node's run puts on its pin. */
	UPCGUtilsPathShapeFactoryData* MakeShape(FPCGContext* Context) const;

protected:
	virtual UPCGUtilsFactoryData* CreateFactoryBase(FPCGContext* InContext) const override;
	virtual const FPCGDataTypeBaseId& GetFactoryTypeId() const override;

	/** Adds one path through Positions, with this node's path density and colour on its points. */
	void AddPath(PCGUtilsPaths::FBatch& Batch, TConstArrayView<FVector> Positions, bool bClosed) const;
};
