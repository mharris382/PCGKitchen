#include "ShapePath/ShapePathGenerator.h"

#include "Paths/PCGUtilsPathShapes.h"

// The shape math lives in PCGUtilsPathShapes (PCGKitchen module) and is shared with the Path Shape nodes, so a shape
// authored as a component and the same shape made in a graph are the same points. Change a shape there, not here.

void UCircleGenerator::GeneratePoints(TArray<FVector>& OutPoints) const
{
	PCGUtilsPathShapes::Circle(Radius, Segments, StartAngleDeg, OutPoints);
}

void URectangleGenerator::GeneratePoints(TArray<FVector>& OutPoints) const
{
	PCGUtilsPathShapes::Rectangle(Width, Height, PointsPerSide, OutPoints);
}

void URegularPolygonGenerator::GeneratePoints(TArray<FVector>& OutPoints) const
{
	PCGUtilsPathShapes::RegularPolygon(Radius, Sides, StartAngleDeg, OutPoints);
}

void UArcGenerator::GeneratePoints(TArray<FVector>& OutPoints) const
{
	// With Pie Slice the closing segment runs arc end -> centre -> arc start.
	PCGUtilsPathShapes::Arc(Radius, ArcDeg, StartAngleDeg, Segments, bIsClosedLoop && bPieSlice, OutPoints);
}

void UStarGenerator::GeneratePoints(TArray<FVector>& OutPoints) const
{
	PCGUtilsPathShapes::Star(OuterRadius, InnerRadius, Points, StartAngleDeg, OutPoints);
}

void USpiralGenerator::GeneratePoints(TArray<FVector>& OutPoints) const
{
	PCGUtilsPathShapes::ArchimedeanSpiral(StartRadius, EndRadius, Turns, SegmentsPerTurn, Height, StartAngleDeg, bClockwise, OutPoints);
}
