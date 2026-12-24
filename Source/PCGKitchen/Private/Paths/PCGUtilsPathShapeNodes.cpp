// Copyright Max Harris

#include "Paths/PCGUtilsPathShapeNodes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PCGUtilsPathShapeNodes)

#define LOCTEXT_NAMESPACE "PCGUtilsPathShapeNodes"

namespace
{
	constexpr int32 PathShapeSpiralPlain = 0;
	constexpr int32 PathShapeSpiralHelix = 1;
	constexpr int32 PathShapeSpiralLogarithmic = 2;
	constexpr int32 PathShapeSpiralSpherical = 3;
	constexpr int32 PathShapeSpiralTorus = 4;

	constexpr int32 PathShapeBraidRing = 0;
	constexpr int32 PathShapeBraidStraight = 1;
	constexpr int32 PathShapeBraidHelix = 2;

	/** A radius below 0 is the one thing the legacy shapes never checked; a negative radius mirrors the shape silently. */
	bool PathShapeCheckRadius(const FText& Label, float Value, FText& OutError)
	{
		if (!FMath::IsFinite(Value))
		{
			OutError = FText::Format(LOCTEXT("NotFinite", "{0} is not a finite number."), Label);
			return false;
		}
		if (Value < 0.f)
		{
			OutError = FText::Format(LOCTEXT("Negative", "{0} is {1}; it must be 0 or more."), Label, FText::AsNumber(Value));
			return false;
		}
		return true;
	}

	bool PathShapeCheckAngle(const FText& Label, float Value, FText& OutError)
	{
		if (!FMath::IsFinite(Value))
		{
			OutError = FText::Format(LOCTEXT("AngleNotFinite", "{0} is not a finite number."), Label);
			return false;
		}
		return true;
	}

	bool PathShapeCheckCount(const FText& Label, int32 Value, int32 Min, FText& OutError)
	{
		if (Value < Min)
		{
			OutError = FText::Format(LOCTEXT("CountTooSmall", "{0} is {1}; it must be at least {2}."), Label, FText::AsNumber(Value), FText::AsNumber(Min));
			return false;
		}
		if (static_cast<int64>(Value) > PCGUtilsPathShapes::MaxShapePoints / 8)
		{
			OutError = FText::Format(LOCTEXT("CountTooLarge", "{0} is {1}; the most allowed is {2}."), Label, FText::AsNumber(Value),
				FText::AsNumber(PCGUtilsPathShapes::MaxShapePoints / 8));
			return false;
		}
		return true;
	}
}

// ---------------------------------------------------------------------------------------------------------------
// Circle

#if WITH_EDITOR
FText UPCGUtilsPathShapeCircleSettings::GetUndecoratedNodeTitle() const { return LOCTEXT("CircleTitle", "Path Shape | Circle"); }
FText UPCGUtilsPathShapeCircleSettings::GetNodeTooltipText() const
{
	return LOCTEXT("CircleTooltip",
		"A circle as a Path Shape: a description of a path, with no place in the world yet. Wire it to Path | Create to put it "
		"on points, to Path | Create Along Path to repeat it along another path, or to Builder | From Path Shape to fill or sweep it.");
}
#endif

bool UPCGUtilsPathShapeCircleSettings::BuildBatch(FPCGContext*, PCGUtilsPaths::FBatch& OutBatch, FText& OutError, FText&) const
{
	if (!PathShapeCheckRadius(LOCTEXT("Radius", "Radius"), Radius, OutError) || !PathShapeCheckAngle(LOCTEXT("StartAngle", "Start Angle"), StartAngleDeg, OutError)
		|| !PathShapeCheckCount(LOCTEXT("Segments", "Segments"), Segments, 3, OutError))
	{
		return false;
	}
	TArray<FVector> Points;
	PCGUtilsPathShapes::Circle(Radius, Segments, StartAngleDeg, Points);
	AddPath(OutBatch, Points, true);
	return true;
}

// ---------------------------------------------------------------------------------------------------------------
// Rectangle

#if WITH_EDITOR
FText UPCGUtilsPathShapeRectangleSettings::GetUndecoratedNodeTitle() const { return LOCTEXT("RectangleTitle", "Path Shape | Rectangle"); }
FText UPCGUtilsPathShapeRectangleSettings::GetNodeTooltipText() const
{
	return LOCTEXT("RectangleTooltip",
		"A rectangle as a Path Shape, centred on its origin in XY. Raise Points Per Side when the rectangle will be bent along a path, so its sides can follow the curve.");
}
#endif

bool UPCGUtilsPathShapeRectangleSettings::BuildBatch(FPCGContext*, PCGUtilsPaths::FBatch& OutBatch, FText& OutError, FText&) const
{
	if (!PathShapeCheckRadius(LOCTEXT("Width", "Width"), Width, OutError) || !PathShapeCheckRadius(LOCTEXT("Height", "Height"), Height, OutError)
		|| !PathShapeCheckCount(LOCTEXT("PointsPerSide", "Points Per Side"), PointsPerSide, 2, OutError))
	{
		return false;
	}
	TArray<FVector> Points;
	PCGUtilsPathShapes::Rectangle(Width, Height, PointsPerSide, Points);
	AddPath(OutBatch, Points, true);
	return true;
}

// ---------------------------------------------------------------------------------------------------------------
// Regular polygon

#if WITH_EDITOR
FText UPCGUtilsPathShapeRegularPolygonSettings::GetUndecoratedNodeTitle() const { return LOCTEXT("PolygonTitle", "Path Shape | Regular Polygon"); }
FText UPCGUtilsPathShapeRegularPolygonSettings::GetNodeTooltipText() const
{
	return LOCTEXT("PolygonTooltip", "A polygon with equal sides as a Path Shape: a triangle, hexagon, octagon and so on.");
}
FString UPCGUtilsPathShapeRegularPolygonSettings::GetAdditionalTitleInformation() const
{
	return FString::Printf(TEXT("%d sides"), FMath::Max(Sides, 3));
}
#endif

bool UPCGUtilsPathShapeRegularPolygonSettings::BuildBatch(FPCGContext*, PCGUtilsPaths::FBatch& OutBatch, FText& OutError, FText&) const
{
	if (!PathShapeCheckRadius(LOCTEXT("PolygonRadius", "Radius"), Radius, OutError) || !PathShapeCheckAngle(LOCTEXT("PolygonStartAngle", "Start Angle"), StartAngleDeg, OutError)
		|| !PathShapeCheckCount(LOCTEXT("Sides", "Sides"), Sides, 3, OutError))
	{
		return false;
	}
	TArray<FVector> Points;
	PCGUtilsPathShapes::RegularPolygon(Radius, Sides, StartAngleDeg, Points);
	AddPath(OutBatch, Points, true);
	return true;
}

// ---------------------------------------------------------------------------------------------------------------
// Arc

#if WITH_EDITOR
FText UPCGUtilsPathShapeArcSettings::GetUndecoratedNodeTitle() const { return LOCTEXT("ArcTitle", "Path Shape | Arc"); }
FText UPCGUtilsPathShapeArcSettings::GetNodeTooltipText() const
{
	return LOCTEXT("ArcTooltip",
		"Part of a circle as a Path Shape. Open by default (an arch to sweep a moulding along); Is Closed Loop joins its ends with a chord, and Pie Slice joins them through the centre.");
}
#endif

bool UPCGUtilsPathShapeArcSettings::BuildBatch(FPCGContext*, PCGUtilsPaths::FBatch& OutBatch, FText& OutError, FText&) const
{
	if (!PathShapeCheckRadius(LOCTEXT("ArcRadius", "Radius"), Radius, OutError) || !PathShapeCheckAngle(LOCTEXT("ArcStartAngle", "Start Angle"), StartAngleDeg, OutError)
		|| !PathShapeCheckAngle(LOCTEXT("ArcDeg", "Arc"), ArcDeg, OutError) || !PathShapeCheckCount(LOCTEXT("ArcSegments", "Segments"), Segments, 2, OutError))
	{
		return false;
	}
	if (ArcDeg < 1.f || ArcDeg > 360.f)
	{
		OutError = FText::Format(LOCTEXT("ArcRange", "Arc is {0} degrees; it must be from 1 to 360."), FText::AsNumber(ArcDeg));
		return false;
	}
	TArray<FVector> Points;
	PCGUtilsPathShapes::Arc(Radius, ArcDeg, StartAngleDeg, Segments, bIsClosedLoop && bPieSlice, Points);
	AddPath(OutBatch, Points, bIsClosedLoop);
	return true;
}

// ---------------------------------------------------------------------------------------------------------------
// Star

#if WITH_EDITOR
FText UPCGUtilsPathShapeStarSettings::GetUndecoratedNodeTitle() const { return LOCTEXT("StarTitle", "Path Shape | Star"); }
FText UPCGUtilsPathShapeStarSettings::GetNodeTooltipText() const
{
	return LOCTEXT("StarTooltip", "A star as a Path Shape: tips at Outer Radius, the corners between them at Inner Radius.");
}
#endif

bool UPCGUtilsPathShapeStarSettings::BuildBatch(FPCGContext*, PCGUtilsPaths::FBatch& OutBatch, FText& OutError, FText&) const
{
	if (!PathShapeCheckRadius(LOCTEXT("OuterRadius", "Outer Radius"), OuterRadius, OutError) || !PathShapeCheckRadius(LOCTEXT("InnerRadius", "Inner Radius"), InnerRadius, OutError)
		|| !PathShapeCheckAngle(LOCTEXT("StarStartAngle", "Start Angle"), StartAngleDeg, OutError) || !PathShapeCheckCount(LOCTEXT("StarPoints", "Points"), Points, 3, OutError))
	{
		return false;
	}
	TArray<FVector> Positions;
	PCGUtilsPathShapes::Star(OuterRadius, InnerRadius, Points, StartAngleDeg, Positions);
	AddPath(OutBatch, Positions, true);
	return true;
}

// ---------------------------------------------------------------------------------------------------------------
// Spiral

#if WITH_EDITOR
FText UPCGUtilsPathShapeSpiralSettings::GetUndecoratedNodeTitle() const
{
	switch (Shape.Mode)
	{
	case EPCGUtilsSpiralShapeMode::Logarithmic: return LOCTEXT("LogSpiralTitle", "Path Shape | Logarithmic Spiral");
	case EPCGUtilsSpiralShapeMode::Spherical: return LOCTEXT("SphereSpiralTitle", "Path Shape | Spherical Spiral");
	case EPCGUtilsSpiralShapeMode::Torus: return LOCTEXT("TorusSpiralTitle", "Path Shape | Torus Spiral");
	default: return LOCTEXT("SpiralTitle", "Path Shape | Spiral");
	}
}

FText UPCGUtilsPathShapeSpiralSettings::GetNodeTooltipText() const
{
	return LOCTEXT("SpiralTooltip",
		"A spiral as a Path Shape. Mode picks the curve: Archimedean (even spacing; equal radii with a Height make a helix, "
		"for a cord round a handle), Logarithmic (a shell), Spherical (over a sphere) or Torus (round a ring). "
		"One description replaces a hand-placed list of points: change Turns and every use of the shape follows.");
}

FString UPCGUtilsPathShapeSpiralSettings::GetAdditionalTitleInformation() const
{
	return FString::Printf(TEXT("%s turns"), *FString::SanitizeFloat(Shape.Turns, 0));
}

TArray<FPCGPreConfiguredSettingsInfo> UPCGUtilsPathShapeSpiralSettings::GetPreconfiguredInfo() const
{
	return PCGUtilsPaletteSearch::WithClassKeywords(this, {
		{PathShapeSpiralPlain, LOCTEXT("SpiralEntry", "Path Shape | Spiral"),
			LOCTEXT("SpiralEntryTooltip", "A flat spiral whose turns are evenly spaced (Archimedean). Give it a Height to make it rise.")},
		{PathShapeSpiralHelix, LOCTEXT("HelixEntry", "Path Shape | Helix"),
			LOCTEXT("HelixEntryTooltip", "A coil of constant radius that rises along Z: a spring, a thread, a cord wound round a handle. The Spiral node with equal radii and a Height.")},
		{PathShapeSpiralLogarithmic, LOCTEXT("LogSpiralEntry", "Path Shape | Logarithmic Spiral"),
			LOCTEXT("LogSpiralEntryTooltip", "A spiral whose radius grows by the same factor every turn, as in a shell.")},
		{PathShapeSpiralSpherical, LOCTEXT("SphereSpiralEntry", "Path Shape | Spherical Spiral"),
			LOCTEXT("SphereSpiralEntryTooltip", "A spiral over the surface of a sphere, pole to pole by default.")},
		{PathShapeSpiralTorus, LOCTEXT("TorusSpiralEntry", "Path Shape | Torus Spiral"),
			LOCTEXT("TorusSpiralEntryTooltip", "A spiral round the tube of a torus as it goes round the ring; it can stop part way, or close into a loop.")}
	});
}
#endif

void UPCGUtilsPathShapeSpiralSettings::ApplyPreconfiguredSettings(const FPCGPreConfiguredSettingsInfo& PreconfiguredInfo)
{
	switch (PreconfiguredInfo.PreconfiguredIndex)
	{
	case PathShapeSpiralHelix:
		Shape.Mode = EPCGUtilsSpiralShapeMode::Archimedean;
		Shape.StartRadius = 50.f;
		Shape.EndRadius = 50.f;
		Shape.Height = 200.f;
		Shape.Turns = 5.f;
		break;
	case PathShapeSpiralLogarithmic:
		Shape.Mode = EPCGUtilsSpiralShapeMode::Logarithmic;
		Shape.StartRadius = 10.f;
		Shape.EndRadius = 200.f;
		break;
	case PathShapeSpiralSpherical:
		Shape.Mode = EPCGUtilsSpiralShapeMode::Spherical;
		Shape.StartRadius = 100.f;
		Shape.Turns = 8.f;
		break;
	case PathShapeSpiralTorus:
		Shape.Mode = EPCGUtilsSpiralShapeMode::Torus;
		Shape.StartRadius = 100.f;
		Shape.Turns = 1.f;
		Shape.SegmentsPerTurn = 128;
		Shape.bCloseLoop = true;
		break;
	default:
		Shape.Mode = EPCGUtilsSpiralShapeMode::Archimedean;
		break;
	}
}

bool UPCGUtilsPathShapeSpiralSettings::BuildBatch(FPCGContext*, PCGUtilsPaths::FBatch& OutBatch, FText& OutError, FText& OutWarning) const
{
	if (Shape.SegmentsPerTurn < 1)
	{
		OutError = FText::Format(LOCTEXT("SpiralSegments", "Segments Per Turn is {0}; it must be at least 1."), FText::AsNumber(Shape.SegmentsPerTurn));
		return false;
	}
	if (Shape.Turns < 0.01f)
	{
		OutError = FText::Format(LOCTEXT("SpiralTurns", "Turns is {0}; it must be at least 0.01."), FText::AsNumber(Shape.Turns));
		return false;
	}
	if (Shape.StartRadius < 0.f)
	{
		OutError = FText::Format(LOCTEXT("SpiralStartRadius", "Start Radius is {0}; it must be 0 or more."), FText::AsNumber(Shape.StartRadius));
		return false;
	}
	if (Shape.EndRadius < 0.f)
	{
		OutError = FText::Format(LOCTEXT("SpiralEndRadius", "End Radius is {0}; it must be 0 or more."), FText::AsNumber(Shape.EndRadius));
		return false;
	}
	TArray<FVector> Points;
	bool bClosed = false;
	if (!PCGUtilsPathShapes::Spiral(Shape, Points, bClosed, OutError, &OutWarning))
	{
		return false;
	}
	AddPath(OutBatch, Points, bClosed);
	return true;
}

// ---------------------------------------------------------------------------------------------------------------
// Torus knot

#if WITH_EDITOR
FText UPCGUtilsPathShapeTorusKnotSettings::GetUndecoratedNodeTitle() const { return LOCTEXT("KnotTitle", "Path Shape | Torus Knot"); }
FText UPCGUtilsPathShapeTorusKnotSettings::GetNodeTooltipText() const
{
	return LOCTEXT("KnotTooltip",
		"A knot wound round a torus, as a Path Shape: P times round the ring while going Q times round the tube. 2 and 3 make a "
		"trefoil. When P and Q share a factor the result is that many separate linked loops (2 and 4 make two), each its own path. "
		"Sweep it with Builder | From Path Shape to get a knotted cord with no profile to draw.");
}
FString UPCGUtilsPathShapeTorusKnotSettings::GetAdditionalTitleInformation() const
{
	return FString::Printf(TEXT("%d, %d"), Shape.RingTurns, Shape.TubeTurns);
}
#endif

bool UPCGUtilsPathShapeTorusKnotSettings::BuildBatch(FPCGContext*, PCGUtilsPaths::FBatch& OutBatch, FText& OutError, FText&) const
{
	TArray<TArray<FVector>> Loops;
	if (!PCGUtilsPathShapes::TorusKnot(Shape, Loops, OutError))
	{
		return false;
	}
	OutBatch.bMultiPath = Loops.Num() > 1;
	for (const TArray<FVector>& Loop : Loops)
	{
		AddPath(OutBatch, Loop, true);
	}
	return true;
}

// ---------------------------------------------------------------------------------------------------------------
// Braid

#if WITH_EDITOR
FText UPCGUtilsPathShapeBraidSettings::GetUndecoratedNodeTitle() const
{
	switch (Shape.Carrier)
	{
	case EPCGUtilsBraidCarrier::Straight: return LOCTEXT("BraidStraightTitle", "Path Shape | Braid Straight");
	case EPCGUtilsBraidCarrier::Helix: return LOCTEXT("BraidHelixTitle", "Path Shape | Braid Helix");
	default: return LOCTEXT("BraidTitle", "Path Shape | Braid");
	}
}

FText UPCGUtilsPathShapeBraidSettings::GetNodeTooltipText() const
{
	return LOCTEXT("BraidTooltip",
		"A braid as a Path Shape: an odd number of strands woven over and under each other, each strand its own path. Carrier "
		"picks what they run along: a ring (a braided band), a straight line (a flat plait) or a helix (a plait wound round a "
		"handle). The strands are placed and fitted together, never one by one, so the weave stays intact. Keep Weave Depth above "
		"half the thickness of whatever is swept along the strands, or they pass through each other where they cross.");
}

FString UPCGUtilsPathShapeBraidSettings::GetAdditionalTitleInformation() const
{
	return FString::Printf(TEXT("%d strands"), Shape.Strands);
}

TArray<FPCGPreConfiguredSettingsInfo> UPCGUtilsPathShapeBraidSettings::GetPreconfiguredInfo() const
{
	return PCGUtilsPaletteSearch::WithClassKeywords(this, {
		{PathShapeBraidRing, LOCTEXT("BraidEntry", "Path Shape | Braid"),
			LOCTEXT("BraidEntryTooltip", "Strands woven round a closed ring: a braided band or wreath. Each strand is a closed path.")},
		{PathShapeBraidStraight, LOCTEXT("BraidStraightEntry", "Path Shape | Braid Straight"),
			LOCTEXT("BraidStraightEntryTooltip", "A flat plait running straight along Z. Each strand is an open path.")},
		{PathShapeBraidHelix, LOCTEXT("BraidHelixEntry", "Path Shape | Braid Helix"),
			LOCTEXT("BraidHelixEntryTooltip", "A plait wound round the Z axis as a helix: a braided grip. Each strand is an open path.")}
	});
}
#endif

void UPCGUtilsPathShapeBraidSettings::ApplyPreconfiguredSettings(const FPCGPreConfiguredSettingsInfo& PreconfiguredInfo)
{
	switch (PreconfiguredInfo.PreconfiguredIndex)
	{
	case PathShapeBraidStraight:
		Shape.Carrier = EPCGUtilsBraidCarrier::Straight;
		break;
	case PathShapeBraidHelix:
		Shape.Carrier = EPCGUtilsBraidCarrier::Helix;
		Shape.CarrierRadius = 50.f;
		Shape.Cycles = 12;
		break;
	default:
		Shape.Carrier = EPCGUtilsBraidCarrier::Circle;
		break;
	}
}

bool UPCGUtilsPathShapeBraidSettings::BuildBatch(FPCGContext*, PCGUtilsPaths::FBatch& OutBatch, FText& OutError, FText& OutWarning) const
{
	TArray<TArray<FVector>> Strands;
	bool bClosed = false;
	if (!PCGUtilsPathShapes::Braid(Shape, Strands, bClosed, OutError))
	{
		return false;
	}
	OutBatch.bMultiPath = true;
	for (const TArray<FVector>& Strand : Strands)
	{
		AddPath(OutBatch, Strand, bClosed);
	}

	// Strands cross with their centre lines 2 x Weave Depth apart at most; a section thicker than that runs through its neighbour.
	const double Thickness = PathData.bHasPathHeight ? PathData.Height : (PathData.bHasPathWidth ? PathData.PathWidth : 0.0);
	if (Thickness > 2.0 * Shape.WeaveDepth)
	{
		OutWarning = FText::Format(LOCTEXT("BraidTooThick",
			"the path section is {0} cm thick but Weave Depth is {1} cm, so strands are only {2} cm apart where they cross and will pass through each other. Raise Weave Depth to at least {3} cm."),
			FText::AsNumber(Thickness), FText::AsNumber(Shape.WeaveDepth), FText::AsNumber(2.0 * Shape.WeaveDepth), FText::AsNumber(0.5 * Thickness));
	}
	return true;
}

#undef LOCTEXT_NAMESPACE
