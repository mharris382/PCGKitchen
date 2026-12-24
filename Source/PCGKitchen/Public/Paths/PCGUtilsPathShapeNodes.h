// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"
#include "Paths/PCGUtilsPathShapeFactory.h"
#include "Paths/PCGUtilsPathShapes.h"

#include "PCGUtilsPathShapeNodes.generated.h"

// One node per shape. The six shapes the Shape Path component has always had use the component's control names,
// defaults and arithmetic (PCGUtilsPathShapes), so a node and a component set alike give the same points.

/** A closed ring. */
UCLASS(BlueprintType, ClassGroup = (Procedural), Category = "PCGKitchen|Paths",
	meta = (Keywords = "path shape circle ring round loop hoop primitive curve create make generate", PCGUtilsDoc = "PCGUtils/PathShapes.md"))
class PCGKITCHEN_API UPCGUtilsPathShapeCircleSettings : public UPCGUtilsPathShapeProviderSettings
{
	GENERATED_BODY()

public:
	/** Radius of the ring. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, ClampMin = "0.0", Units = "cm"))
	float Radius = 100.f;

	/** Number of points, and of straight edges between them. At least 3. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, ClampMin = "3"))
	int32 Segments = 32;

	/** Angle of the first point, from +X toward +Y. Turns the ring without changing its shape. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, Units = "Degrees"))
	float StartAngleDeg = 0.f;

#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("PathShapeCircle"); }
	virtual FText GetUndecoratedNodeTitle() const override;
	virtual FText GetNodeTooltipText() const override;
#endif
	virtual bool BuildBatch(FPCGContext* Context, PCGUtilsPaths::FBatch& OutBatch, FText& OutError, FText& OutWarning) const override;
};

/** A closed rectangle centred on the origin. */
UCLASS(BlueprintType, ClassGroup = (Procedural), Category = "PCGKitchen|Paths",
	meta = (Keywords = "path shape rectangle square box quad frame primitive create make generate", PCGUtilsDoc = "PCGUtils/PathShapes.md"))
class PCGKITCHEN_API UPCGUtilsPathShapeRectangleSettings : public UPCGUtilsPathShapeProviderSettings
{
	GENERATED_BODY()

public:
	/** Size along X. The shape's own size, not Path Width (the section a path stands for). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, ClampMin = "0.0", Units = "cm"))
	float Width = 200.f;

	/** Size along Y. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, ClampMin = "0.0", Units = "cm"))
	float Height = 100.f;

	/** Points on each side, counting its first corner but not its last. 2 puts one extra point in the middle of each side. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, ClampMin = "2"))
	int32 PointsPerSide = 2;

#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("PathShapeRectangle"); }
	virtual FText GetUndecoratedNodeTitle() const override;
	virtual FText GetNodeTooltipText() const override;
#endif
	virtual bool BuildBatch(FPCGContext* Context, PCGUtilsPaths::FBatch& OutBatch, FText& OutError, FText& OutWarning) const override;
};

/** A closed polygon with equal sides. */
UCLASS(BlueprintType, ClassGroup = (Procedural), Category = "PCGKitchen|Paths",
	meta = (Keywords = "path shape regular polygon ngon triangle pentagon hexagon octagon primitive create make generate", PCGUtilsDoc = "PCGUtils/PathShapes.md"))
class PCGKITCHEN_API UPCGUtilsPathShapeRegularPolygonSettings : public UPCGUtilsPathShapeProviderSettings
{
	GENERATED_BODY()

public:
	/** Distance from the centre to each corner. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, ClampMin = "0.0", Units = "cm"))
	float Radius = 100.f;

	/** Number of sides. At least 3. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, ClampMin = "3"))
	int32 Sides = 6;

	/** Angle of the first corner, from +X toward +Y. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, Units = "Degrees"))
	float StartAngleDeg = 0.f;

#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("PathShapeRegularPolygon"); }
	virtual FText GetUndecoratedNodeTitle() const override;
	virtual FText GetNodeTooltipText() const override;
	virtual FString GetAdditionalTitleInformation() const override;
#endif
	virtual bool BuildBatch(FPCGContext* Context, PCGUtilsPaths::FBatch& OutBatch, FText& OutError, FText& OutWarning) const override;
};

/** Part of a ring: open, closed by a chord, or closed through the centre as a pie slice. */
UCLASS(BlueprintType, ClassGroup = (Procedural), Category = "PCGKitchen|Paths",
	meta = (Keywords = "path shape arc semicircle semi circle half pie slice sector chord arch primitive create make generate", PCGUtilsDoc = "PCGUtils/PathShapes.md"))
class PCGKITCHEN_API UPCGUtilsPathShapeArcSettings : public UPCGUtilsPathShapeProviderSettings
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, ClampMin = "0.0", Units = "cm"))
	float Radius = 100.f;

	/** How much of the ring the arc covers. 180 is a half circle. 1 to 360. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, ClampMin = "1.0", ClampMax = "360.0", Units = "Degrees"))
	float ArcDeg = 180.f;

	/** Angle of the first point, from +X toward +Y. -90 with a 180 degree arc gives an arch open toward -X. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, Units = "Degrees"))
	float StartAngleDeg = -90.f;

	/** Number of straight edges along the arc. At least 2. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, ClampMin = "2"))
	int32 Segments = 16;

	/** Join the arc's last point back to its first: a chord, or a pie slice with Pie Slice on. A closed arc can be filled. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable))
	bool bIsClosedLoop = false;

	/** Close through the centre instead of straight across, so the shape is a slice of pie. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, EditCondition = "bIsClosedLoop"))
	bool bPieSlice = false;

#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("PathShapeArc"); }
	virtual FText GetUndecoratedNodeTitle() const override;
	virtual FText GetNodeTooltipText() const override;
#endif
	virtual bool BuildBatch(FPCGContext* Context, PCGUtilsPaths::FBatch& OutBatch, FText& OutError, FText& OutWarning) const override;
};

/** A closed star. */
UCLASS(BlueprintType, ClassGroup = (Procedural), Category = "PCGKitchen|Paths",
	meta = (Keywords = "path shape star pointed spikes burst rosette primitive create make generate", PCGUtilsDoc = "PCGUtils/PathShapes.md"))
class PCGKITCHEN_API UPCGUtilsPathShapeStarSettings : public UPCGUtilsPathShapeProviderSettings
{
	GENERATED_BODY()

public:
	/** Distance from the centre to each tip. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, ClampMin = "0.0", Units = "cm"))
	float OuterRadius = 100.f;

	/** Distance from the centre to the corners between the tips. Nearer Outer Radius gives a blunter star. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, ClampMin = "0.0", Units = "cm"))
	float InnerRadius = 50.f;

	/** Number of tips. At least 3. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, ClampMin = "3"))
	int32 Points = 5;

	/** Angle of the first tip, from +X toward +Y. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, Units = "Degrees"))
	float StartAngleDeg = -90.f;

#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("PathShapeStar"); }
	virtual FText GetUndecoratedNodeTitle() const override;
	virtual FText GetNodeTooltipText() const override;
#endif
	virtual bool BuildBatch(FPCGContext* Context, PCGUtilsPaths::FBatch& OutBatch, FText& OutError, FText& OutWarning) const override;
};

/** An open spiral: flat, a helix, a shell, over a sphere or round a torus. */
UCLASS(BlueprintType, ClassGroup = (Procedural), Category = "PCGKitchen|Paths",
	meta = (Keywords = "path shape spiral helix coil spring wrap archimedean logarithmic shell spherical sphere torus donut winding screw thread curl primitive create make generate",
		PCGUtilsDoc = "PCGUtils/PathShapes.md"))
class PCGKITCHEN_API UPCGUtilsPathShapeSpiralSettings : public UPCGUtilsPathShapeProviderSettings
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, ShowOnlyInnerProperties))
	FPCGUtilsSpiralShape Shape;

#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("PathShapeSpiral"); }
	virtual FText GetUndecoratedNodeTitle() const override;
	virtual FText GetNodeTooltipText() const override;
	virtual FString GetAdditionalTitleInformation() const override;
	virtual TArray<FPCGPreConfiguredSettingsInfo> GetPreconfiguredInfo() const override;
	virtual bool OnlyExposePreconfiguredSettings() const override { return true; }
	virtual bool GroupPreconfiguredSettings() const override { return false; }
#endif
	virtual void ApplyPreconfiguredSettings(const FPCGPreConfiguredSettingsInfo& PreconfiguredInfo) override;
	virtual bool BuildBatch(FPCGContext* Context, PCGUtilsPaths::FBatch& OutBatch, FText& OutError, FText& OutWarning) const override;
};

/** A knot wound round a torus: one closed loop, or several linked ones. */
UCLASS(BlueprintType, ClassGroup = (Procedural), Category = "PCGKitchen|Paths",
	meta = (Keywords = "path shape torus knot trefoil cinquefoil link linked loops rope celtic ornament donut primitive create make generate", PCGUtilsDoc = "PCGUtils/PathShapes.md"))
class PCGKITCHEN_API UPCGUtilsPathShapeTorusKnotSettings : public UPCGUtilsPathShapeProviderSettings
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, ShowOnlyInnerProperties))
	FPCGUtilsTorusKnotShape Shape;

#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("PathShapeTorusKnot"); }
	virtual FText GetUndecoratedNodeTitle() const override;
	virtual FText GetNodeTooltipText() const override;
	virtual FString GetAdditionalTitleInformation() const override;
#endif
	virtual bool BuildBatch(FPCGContext* Context, PCGUtilsPaths::FBatch& OutBatch, FText& OutError, FText& OutWarning) const override;
};

/** Strands woven over and under each other: a ring, a flat plait, or a plait wrapped round a handle. */
UCLASS(BlueprintType, ClassGroup = (Procedural), Category = "PCGKitchen|Paths",
	meta = (Keywords = "path shape braid plait weave woven strands rope cord grip wrap band interlace ornament primitive create make generate", PCGUtilsDoc = "PCGUtils/PathShapes.md"))
class PCGKITCHEN_API UPCGUtilsPathShapeBraidSettings : public UPCGUtilsPathShapeProviderSettings
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, ShowOnlyInnerProperties))
	FPCGUtilsBraidShape Shape;

#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("PathShapeBraid"); }
	virtual FText GetUndecoratedNodeTitle() const override;
	virtual FText GetNodeTooltipText() const override;
	virtual FString GetAdditionalTitleInformation() const override;
	virtual TArray<FPCGPreConfiguredSettingsInfo> GetPreconfiguredInfo() const override;
	virtual bool OnlyExposePreconfiguredSettings() const override { return true; }
	virtual bool GroupPreconfiguredSettings() const override { return false; }
#endif
	virtual void ApplyPreconfiguredSettings(const FPCGPreConfiguredSettingsInfo& PreconfiguredInfo) override;
	virtual bool BuildBatch(FPCGContext* Context, PCGUtilsPaths::FBatch& OutBatch, FText& OutError, FText& OutWarning) const override;
};
