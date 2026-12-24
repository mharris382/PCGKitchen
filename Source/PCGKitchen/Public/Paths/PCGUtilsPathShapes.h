// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"
#include "PCGUtilsPathShapes.generated.h"

/** Which curve Path Shape | Spiral draws. */
UENUM(BlueprintType)
enum class EPCGUtilsSpiralShapeMode : uint8
{
	/** Radius and height change evenly with the angle. Equal radii with a height give a helix. */
	Archimedean,
	/** Radius grows by a constant factor per turn (a shell). Both radii must be above 0. */
	Logarithmic,
	/** Winds over a sphere from Start Latitude to End Latitude. */
	Spherical,
	/** Winds round the tube of a torus while going round its ring. */
	Torus
};

/**
 * Spiral shapes beyond the plain one: the settings of Path Shape | Spiral. One struct so the PCG node and any other
 * caller describe a spiral the same way. Lengths are cm, angles degrees.
 */
USTRUCT(BlueprintType)
struct PCGKITCHEN_API FPCGUtilsSpiralShape
{
	GENERATED_BODY()

	/** Which curve is drawn. Each palette entry of the node sets this. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable))
	EPCGUtilsSpiralShapeMode Mode = EPCGUtilsSpiralShapeMode::Archimedean;

	/** Radius at the start. Spherical: the sphere's radius. Torus: the ring's radius (to the tube's centre). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, ClampMin = "0.0", Units = "cm"))
	float StartRadius = 0.0f;

	/** Radius at the end. Set it equal to Start Radius, with a Height, for a helix. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, ClampMin = "0.0", Units = "cm",
		EditCondition = "Mode == EPCGUtilsSpiralShapeMode::Archimedean || Mode == EPCGUtilsSpiralShapeMode::Logarithmic", EditConditionHides))
	float EndRadius = 500.0f;

	/** How many times the curve goes round. Fractions are allowed (2.5 turns). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, ClampMin = "0.01"))
	float Turns = 3.0f;

	/** Points per turn. More points give a rounder curve and a heavier path. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, ClampMin = "1"))
	int32 SegmentsPerTurn = 16;

	/** How far the curve rises along Z from its first point to its last. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, Units = "cm",
		EditCondition = "Mode == EPCGUtilsSpiralShapeMode::Archimedean || Mode == EPCGUtilsSpiralShapeMode::Logarithmic", EditConditionHides))
	float Height = 0.0f;

	/** Angle of the first point, from +X toward +Y. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, Units = "Degrees"))
	float StartAngleDeg = 0.0f;

	/** Wind clockwise seen from above (+Z) instead of counter-clockwise. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable))
	bool bClockwise = false;

	/** Latitude of the first point: -90 is the south pole, 0 the equator, 90 the north pole. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, ClampMin = "-90.0", ClampMax = "90.0", Units = "Degrees",
		EditCondition = "Mode == EPCGUtilsSpiralShapeMode::Spherical", EditConditionHides))
	float StartLatitudeDeg = -90.0f;

	/** Latitude of the last point. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, ClampMin = "-90.0", ClampMax = "90.0", Units = "Degrees",
		EditCondition = "Mode == EPCGUtilsSpiralShapeMode::Spherical", EditConditionHides))
	float EndLatitudeDeg = 90.0f;

	/** Radius of the torus tube the curve winds round. Must be below the ring radius (Start Radius). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, ClampMin = "0.0", Units = "cm",
		EditCondition = "Mode == EPCGUtilsSpiralShapeMode::Torus", EditConditionHides))
	float TubeRadius = 25.0f;

	/** How many times the curve goes round the tube over the whole path. Fractions are allowed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable,
		EditCondition = "Mode == EPCGUtilsSpiralShapeMode::Torus", EditConditionHides))
	float TubeWraps = 8.0f;

	/** Where on the tube the curve starts: 0 is the outside of the ring, 90 its top. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, Units = "Degrees",
		EditCondition = "Mode == EPCGUtilsSpiralShapeMode::Torus", EditConditionHides))
	float TubePhaseDeg = 0.0f;

	/**
	 * Join the last point to the first. Only applied when the curve ends where it starts (whole Turns and whole Tube
	 * Wraps); otherwise the path stays open and the node says why.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable,
		EditCondition = "Mode == EPCGUtilsSpiralShapeMode::Torus", EditConditionHides))
	bool bCloseLoop = false;
};

/** Settings of Path Shape | Torus Knot. Lengths are cm, angles degrees. */
USTRUCT(BlueprintType)
struct PCGKITCHEN_API FPCGUtilsTorusKnotShape
{
	GENERATED_BODY()

	/** Radius of the ring, to the centre of the tube. Must be above Tube Radius. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, ClampMin = "0.0", Units = "cm"))
	float RingRadius = 100.0f;

	/** Radius of the tube the knot winds round. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, ClampMin = "0.0", Units = "cm"))
	float TubeRadius = 40.0f;

	/** P: times the knot goes round the ring. With Q 3, P 2 is a trefoil. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, ClampMin = "1", DisplayName = "Ring Turns (P)"))
	int32 RingTurns = 2;

	/** Q: times the knot goes round the tube. When P and Q share a factor the result is that many linked loops (2, 4 gives two). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, ClampMin = "1", DisplayName = "Tube Turns (Q)"))
	int32 TubeTurns = 3;

	/** Points per ring turn, on each loop. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, ClampMin = "3"))
	int32 SegmentsPerTurn = 48;

	/** Angle round the ring of the first point. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, Units = "Degrees"))
	float StartAngleDeg = 0.0f;

	/** Where on the tube the knot starts: 0 is the outside of the ring, 90 its top. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, Units = "Degrees"))
	float TubePhaseDeg = 0.0f;

	/** Mirror the knot: wind round the tube the other way. A trefoil and its mirror image are different knots. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable))
	bool bLeftHanded = false;

	/** Multiplies the knot's height (Z) only: below 1 flattens it, above 1 makes it taller. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, ClampMin = "0.0"))
	float VerticalScale = 1.0f;
};

/** What a braid's strands run along. */
UENUM(BlueprintType)
enum class EPCGUtilsBraidCarrier : uint8
{
	/** A closed ring in XY: a braided band. Strands are closed loops. */
	Circle,
	/** A straight line along Z: a flat plait. Strands are open. */
	Straight,
	/** A helix round Z: a plait wrapped round a handle. Strands are open. */
	Helix
};

/** Settings of Path Shape | Braid. Lengths are cm, angles degrees. */
USTRUCT(BlueprintType)
struct PCGKITCHEN_API FPCGUtilsBraidShape
{
	GENERATED_BODY()

	/** What the strands run along. Each palette entry of the node sets this. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable))
	EPCGUtilsBraidCarrier Carrier = EPCGUtilsBraidCarrier::Circle;

	/** Number of strands. Odd and at least 3: with an even count this weave makes strands pass through each other. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, ClampMin = "3"))
	int32 Strands = 3;

	/** How many times each strand weaves side to side over the whole length. Whole numbers only, so a ring closes. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, ClampMin = "1"))
	int32 Cycles = 6;

	/** Circle and Helix: radius of the carrier. Must be above Weave Width. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, ClampMin = "0.0", Units = "cm",
		EditCondition = "Carrier != EPCGUtilsBraidCarrier::Straight", EditConditionHides))
	float CarrierRadius = 100.0f;

	/** Straight and Helix: length of the braid along Z. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, ClampMin = "0.0", Units = "cm",
		EditCondition = "Carrier != EPCGUtilsBraidCarrier::Circle", EditConditionHides))
	float Length = 200.0f;

	/** Helix: times the carrier goes round Z over the length. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, ClampMin = "0.0",
		EditCondition = "Carrier == EPCGUtilsBraidCarrier::Helix", EditConditionHides))
	float CarrierTurns = 3.0f;

	/** How far a strand swings to each side of the carrier: half the braid's width. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, ClampMin = "0.0", Units = "cm"))
	float WeaveWidth = 12.0f;

	/** How far a strand lifts over and dips under the others: half the braid's thickness. Keep it above half the cord's thickness. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, ClampMin = "0.0", Units = "cm"))
	float WeaveDepth = 4.0f;

	/** Points per weave cycle, on each strand. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, ClampMin = "4"))
	int32 SegmentsPerCycle = 16;

	/** Slides the weave along the strands: 360 is one whole cycle. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, Units = "Degrees"))
	float PhaseDeg = 0.0f;

	/** Circle and Helix: angle round Z of the carrier's first point. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable, Units = "Degrees",
		EditCondition = "Carrier != EPCGUtilsBraidCarrier::Straight", EditConditionHides))
	float StartAngleDeg = 0.0f;

	/** Circle and Helix: run the carrier clockwise seen from above (+Z). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Shape", meta = (PCG_Overridable,
		EditCondition = "Carrier != EPCGUtilsBraidCarrier::Straight", EditConditionHides))
	bool bClockwise = false;
};

/**
 * The formula of every path shape, in one place: the Shape Path component's generators and the Path Shape nodes both
 * call these, so a circle is the same circle whichever made it. Plain functions on plain values: no UObject, no world,
 * safe on any thread.
 *
 * Everything is in the shape's own space, in cm: flat shapes lie in XY, facing +Z. The six shapes the component has
 * always had keep their float arithmetic exactly, so existing components give the same points as before.
 *
 * A function that can fail returns false and says which value broke which rule in OutError.
 */
namespace PCGUtilsPathShapes
{
	/** Largest number of points one shape may produce. A request above it is refused before anything is allocated. */
	inline constexpr int64 MaxShapePoints = 4 * 1000 * 1000;

	/** A closed ring of max(Segments, 3) points, counter-clockwise from Start Angle. */
	PCGKITCHEN_API void Circle(float Radius, int32 Segments, float StartAngleDeg, TArray<FVector>& OutPoints);

	/** A closed rectangle centred on the origin, counter-clockwise from (-W/2, -H/2), with max(PointsPerSide, 2) points per side. */
	PCGKITCHEN_API void Rectangle(float Width, float Height, int32 PointsPerSide, TArray<FVector>& OutPoints);

	/** A closed polygon of max(Sides, 3) corners on a circle. */
	PCGKITCHEN_API void RegularPolygon(float Radius, int32 Sides, float StartAngleDeg, TArray<FVector>& OutPoints);

	/**
	 * max(Segments, 2) + 1 points over clamp(ArcDeg, 1, 360) degrees. With bPieSlice the centre is added as a last
	 * point, so a closed arc is a pie slice and not a chord.
	 */
	PCGKITCHEN_API void Arc(float Radius, float ArcDeg, float StartAngleDeg, int32 Segments, bool bPieSlice, TArray<FVector>& OutPoints);

	/** A closed star of max(Points, 3) tips: 2 x that many points, alternating outer and inner radius. */
	PCGKITCHEN_API void Star(float OuterRadius, float InnerRadius, int32 Points, float StartAngleDeg, TArray<FVector>& OutPoints);

	/** The component's spiral: radius and height change evenly with the angle. Open; both ends are sampled. */
	PCGKITCHEN_API void ArchimedeanSpiral(float StartRadius, float EndRadius, float Turns, int32 SegmentsPerTurn, float Height,
		float StartAngleDeg, bool bClockwise, TArray<FVector>& OutPoints);

	/** Any spiral mode. Archimedean gives exactly ArchimedeanSpiral's points. OutClosed is true only for a closed torus spiral. */
	PCGKITCHEN_API bool Spiral(const FPCGUtilsSpiralShape& Shape, TArray<FVector>& OutPoints, bool& bOutClosed, FText& OutError, FText* OutWarning = nullptr);

	/** One closed loop per common factor of P and Q: (2, 3) is one trefoil, (2, 4) two linked loops. */
	PCGKITCHEN_API bool TorusKnot(const FPCGUtilsTorusKnotShape& Shape, TArray<TArray<FVector>>& OutLoops, FText& OutError);

	/** One path per strand, never joined. bOutClosed is true for the Circle carrier. */
	PCGKITCHEN_API bool Braid(const FPCGUtilsBraidShape& Shape, TArray<TArray<FVector>>& OutStrands, bool& bOutClosed, FText& OutError);
}
