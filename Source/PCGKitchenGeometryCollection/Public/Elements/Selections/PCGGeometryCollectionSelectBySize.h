// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"
#include "Factories/PCGUtilsGeometryCollectionSelectionFactory.h"

#include "PCGGeometryCollectionSelectBySize.generated.h"

class FGeometryCollection;

/** The one number a piece is measured by. */
UENUM()
enum class EPCGGeometryCollectionSizeMeasure : uint8
{
	/** Length of the bounding box diagonal, in cm. The box is the piece's own, so turning a piece changes nothing. */
	BoundsSize UMETA(DisplayName="Bounds Size"),

	/** Volume of the bounding box, in cm3. */
	BoundsVolume UMETA(DisplayName="Bounds Volume"),

	/** Surface area of the bounding box, in cm2. */
	BoundsArea UMETA(DisplayName="Bounds Area"),

	/** Volume enclosed by the piece's own faces, in cm3. Meaningful for a closed piece, which a fracture piece is. */
	Volume UMETA(DisplayName="Volume"),

	/** Area of the piece's own faces, in cm2. Surface Faces chooses which faces count. */
	SurfaceArea UMETA(DisplayName="Surface Area"),

	/**
	 * How thick the piece is on average, in cm: twice its volume over its surface area. Close to the real thickness for a
	 * flat piece, about half of it for a long thin one and a third of the side for a cube.
	 */
	Thickness UMETA(DisplayName="Thickness"),

	/**
	 * How compact the piece is, from 0 (a sliver) to 1 (a ball), whatever its size: the surface area of a ball with the
	 * same volume over the piece's own. A cube is 0.81, a plate ten times wider than thick 0.43. Surface noise adds area,
	 * so a noisy cut reads lower.
	 */
	Roundness UMETA(DisplayName="Roundness")
};

/** Which of a piece's faces Surface Area adds up. */
UENUM()
enum class EPCGGeometryCollectionSizeSurfaceFaces : uint8
{
	/** Every face of the piece. */
	All UMETA(DisplayName="Exterior And Interior"),

	/** Only faces that came from the source mesh. */
	Exterior UMETA(DisplayName="Exterior"),

	/** Only faces a fracture cut created. */
	Interior UMETA(DisplayName="Interior")
};

/** How the measure picks pieces. */
UENUM()
enum class EPCGGeometryCollectionSizeMode : uint8
{
	/** The Count pieces with the largest measure. */
	Largest UMETA(DisplayName="Largest"),

	/** The Count pieces with the smallest measure. */
	Smallest UMETA(DisplayName="Smallest"),

	/** Every piece whose measure is at least Threshold. */
	AtLeast UMETA(DisplayName="At Least"),

	/** Every piece whose measure is at most Threshold. */
	AtMost UMETA(DisplayName="At Most"),

	/** The Percent of the pieces with the smallest measure. */
	SmallestPercent UMETA(DisplayName="Smallest Percent"),

	/** The Percent of the pieces with the largest measure. */
	LargestPercent UMETA(DisplayName="Largest Percent")
};

namespace PCGUtilsGeometryCollectionSize
{
	/**
	 * Measures one piece. Bounds measures use the piece's bone-local box scaled by the bone's global scale, so a
	 * turned piece measures the same as an unturned one; face measures are taken under the full global transform.
	 * A bone without geometry measures 0.
	 */
	PCGKITCHENGEOMETRYCOLLECTION_API double MeasureBone(
		const FGeometryCollection& InCollection,
		int32 InBoneIndex,
		const FTransform& InBoneToCollection,
		EPCGGeometryCollectionSizeMeasure InMeasure,
		EPCGGeometryCollectionSizeSurfaceFaces InSurfaceFaces);

	/** How many of InNumPieces a percentage keeps: rounded up, so anything above 0 keeps at least one. */
	PCGKITCHENGEOMETRYCOLLECTION_API int32 CountForPercent(int32 InNumPieces, double InPercent);
}

/** Selects pieces by a measured size: the largest or smallest few, or everything past a threshold. */
UCLASS(BlueprintType, ClassGroup=(Procedural), Category="PCGUtils|Fracture|Selections")
class PCGKITCHENGEOMETRYCOLLECTION_API UPCGGeometryCollectionSelectBySizeFactoryData
	: public UPCGUtilsGeometryCollectionSelectionFactoryData
{
	GENERATED_BODY()

public:
	UPROPERTY()
	EPCGGeometryCollectionSizeMeasure Measure = EPCGGeometryCollectionSizeMeasure::BoundsSize;

	UPROPERTY()
	EPCGGeometryCollectionSizeSurfaceFaces SurfaceFaces = EPCGGeometryCollectionSizeSurfaceFaces::All;

	UPROPERTY()
	EPCGGeometryCollectionSizeMode Mode = EPCGGeometryCollectionSizeMode::Largest;

	UPROPERTY()
	int32 Count = 1;

	UPROPERTY()
	double Threshold = 100.0;

	UPROPERTY()
	double Percent = 1.0;

	virtual bool Evaluate(
		const FPCGUtilsGeometryCollectionSelectionEvaluationContext& InEvaluationContext,
		FPCGContext* InContext,
		FDataflowTransformSelection& OutSelection) const override;
	virtual void ApplyInversion(
		const FPCGUtilsGeometryCollectionSelectionEvaluationContext& InEvaluationContext,
		FDataflowTransformSelection& InOutSelection) const override;

protected:
	virtual void AddToCrc(FArchiveCrc32& Ar, bool bFullDataCrc) const override;
};

/**
 * GC | Select | By Size: picks pieces by how big they are - bounding box size, volume or area, enclosed volume, or
 * surface area (exterior, interior or both).
 *
 * Largest and Smallest rank the pieces and keep a fixed number, so the same node works on any mesh without
 * retuning a threshold: "the one piece with the largest bounds" is the grout of a brick wall whatever the wall's
 * size. Smallest Percent and Largest Percent keep a share of the pieces instead of a number. At Least and At Most
 * compare against a constant instead. The palette entry GC | Select | Slivers is this node set to Roundness At Most 0.5. Only pieces are measured; lift the result to
 * clusters with the hierarchy selectors.
 */
UCLASS(BlueprintType, ClassGroup=(Procedural), Category="PCGUtils|Fracture|Selections",
	meta=(Keywords="Geometry Collection GC Size Physical Trait Bounds Bounding Box Volume Surface Area Largest Smallest Biggest Threshold Percent Percentile Pieces Bones Sliver Slivers Thin Thickness Flat Needle Roundness Sphericity Tiny Small"))
class PCGKITCHENGEOMETRYCOLLECTION_API UPCGGeometryCollectionSelectBySizeSettings
	: public UPCGUtilsGeometryCollectionSelectionFactoryProviderSettings
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("GCSelectBySize"); }
	virtual FText GetUndecoratedNodeTitle() const override;
	virtual FText GetNodeTooltipText() const override;
	virtual FString GetAdditionalTitleInformation() const override;
	virtual TArray<FPCGPreConfiguredSettingsInfo> GetPreconfiguredInfo() const override;
	virtual bool OnlyExposePreconfiguredSettings() const override { return true; }
	virtual bool GroupPreconfiguredSettings() const override { return false; }
	virtual void ApplyPreconfiguredSettings(const FPCGPreConfiguredSettingsInfo& PreconfiguredInfo) override;
#endif

	/** What each piece is measured by. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	EPCGGeometryCollectionSizeMeasure Measure = EPCGGeometryCollectionSizeMeasure::BoundsSize;

	/** Which faces Surface Area adds up: the original outside, the faces cuts created, or both. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings",
		meta=(PCG_Overridable,
			EditCondition="Measure == EPCGGeometryCollectionSizeMeasure::SurfaceArea", EditConditionHides))
	EPCGGeometryCollectionSizeSurfaceFaces SurfaceFaces = EPCGGeometryCollectionSizeSurfaceFaces::All;

	/** Rank the pieces and keep a fixed number or a percentage, or compare each one against a constant. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	EPCGGeometryCollectionSizeMode Mode = EPCGGeometryCollectionSizeMode::Largest;

	/** How many pieces to keep. Pieces with equal measures are kept in bone order. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings",
		meta=(PCG_Overridable, ClampMin="0",
			EditCondition="Mode == EPCGGeometryCollectionSizeMode::Largest || Mode == EPCGGeometryCollectionSizeMode::Smallest",
			EditConditionHides))
	int32 Count = 1;

	/**
	 * The share of all pieces to keep, 0 to 100. Rounded up to whole pieces, so anything above 0 keeps at least one:
	 * 0.1 of 2000 pieces is the 2 smallest, 0.1 of 50 is 1.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings",
		meta=(PCG_Overridable, ClampMin="0", ClampMax="100", Units="Percent",
			EditCondition="Mode == EPCGGeometryCollectionSizeMode::SmallestPercent || Mode == EPCGGeometryCollectionSizeMode::LargestPercent",
			EditConditionHides))
	double Percent = 1.0;

	/** The value each piece's measure is compared against, in the measure's own unit (cm, cm2 or cm3; none for Roundness). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings",
		meta=(PCG_Overridable,
			EditCondition="Mode == EPCGGeometryCollectionSizeMode::AtLeast || Mode == EPCGGeometryCollectionSizeMode::AtMost",
			EditConditionHides))
	double Threshold = 100.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", AdvancedDisplay, meta=(PCG_Overridable))
	int32 Priority = 0;

	virtual FName GetMainOutputPin() const override;
	virtual UPCGUtilsGeometryCollectionFactoryData* CreateFactory(
		FPCGContext* InContext, UPCGUtilsGeometryCollectionFactoryData* InFactory = nullptr) const override;

protected:
	virtual const FPCGDataTypeBaseId& GetFactoryTypeId() const override;
};
