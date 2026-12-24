// Copyright Max Harris

#include "Paths/PCGUtilsPathShapes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PCGUtilsPathShapes)

#define LOCTEXT_NAMESPACE "PCGUtilsPathShapes"

namespace PCGUtilsPathShapes
{
	namespace
	{
		bool PathShapeIsFinite(float Value) { return FMath::IsFinite(Value); }

		/** False, with the message, when Count is above the shape budget. Checked before any allocation. */
		bool PathShapeCheckBudget(int64 Count, FText& OutError)
		{
			if (Count > MaxShapePoints)
			{
				OutError = FText::Format(LOCTEXT("TooManyPoints",
					"the settings ask for {0} points; one shape may have at most {1}. Lower the turns, cycles or segment counts."),
					FText::AsNumber(Count), FText::AsNumber(MaxShapePoints));
				return false;
			}
			return true;
		}

		bool PathShapeCheckFinite(const TCHAR* Name, float Value, FText& OutError)
		{
			if (!PathShapeIsFinite(Value))
			{
				OutError = FText::Format(LOCTEXT("NotFinite", "{0} is not a finite number."), FText::FromString(Name));
				return false;
			}
			return true;
		}

		int64 PathShapeGcd(int64 A, int64 B)
		{
			while (B != 0)
			{
				const int64 T = A % B;
				A = B;
				B = T;
			}
			return A;
		}

		bool PathShapeIsWhole(double Value)
		{
			return FMath::IsNearlyEqual(Value, FMath::RoundToDouble(Value), 1.e-4);
		}
	}

	// The six functions below keep the Shape Path component's float arithmetic, operation for operation. Changing a type
	// or the order of a multiplication moves the points of every existing component by a few bits: do not tidy them.

	void Circle(float Radius, int32 Segments, float StartAngleDeg, TArray<FVector>& OutPoints)
	{
		const int32 N = FMath::Max(Segments, 3);
		OutPoints.Reset(N);
		const float StartRad = FMath::DegreesToRadians(StartAngleDeg);
		const float Step = 2.f * PI / N;
		for (int32 i = 0; i < N; ++i)
		{
			const float Angle = StartRad + Step * i;
			OutPoints.Add(FVector(Radius * FMath::Cos(Angle), Radius * FMath::Sin(Angle), 0.f));
		}
	}

	void Rectangle(float Width, float Height, int32 PointsPerSide, TArray<FVector>& OutPoints)
	{
		const float HW = Width * 0.5f;
		const float HH = Height * 0.5f;
		const FVector Corners[4] = {
			FVector(-HW, -HH, 0.f),
			FVector( HW, -HH, 0.f),
			FVector( HW,  HH, 0.f),
			FVector(-HW,  HH, 0.f),
		};

		const int32 PPS = FMath::Max(PointsPerSide, 2);
		OutPoints.Reset(4 * PPS);
		for (int32 Side = 0; Side < 4; ++Side)
		{
			const FVector& A = Corners[Side];
			const FVector& B = Corners[(Side + 1) % 4];
			for (int32 p = 0; p < PPS; ++p)
			{
				const float T = static_cast<float>(p) / static_cast<float>(PPS);
				OutPoints.Add(FMath::Lerp(A, B, T));
			}
		}
	}

	void RegularPolygon(float Radius, int32 Sides, float StartAngleDeg, TArray<FVector>& OutPoints)
	{
		const int32 N = FMath::Max(Sides, 3);
		OutPoints.Reset(N);
		const float StartRad = FMath::DegreesToRadians(StartAngleDeg);
		const float Step = 2.f * PI / N;
		for (int32 i = 0; i < N; ++i)
		{
			const float Angle = StartRad + Step * i;
			OutPoints.Add(FVector(Radius * FMath::Cos(Angle), Radius * FMath::Sin(Angle), 0.f));
		}
	}

	void Arc(float Radius, float ArcDeg, float StartAngleDeg, int32 Segments, bool bPieSlice, TArray<FVector>& OutPoints)
	{
		const int32 N = FMath::Max(Segments, 2);
		OutPoints.Reset(N + 1);
		const float StartRad = FMath::DegreesToRadians(StartAngleDeg);
		const float ArcRad   = FMath::DegreesToRadians(FMath::Clamp(ArcDeg, 1.f, 360.f));
		const float Step     = ArcRad / N;
		for (int32 i = 0; i <= N; ++i)
		{
			const float Angle = StartRad + Step * i;
			OutPoints.Add(FVector(Radius * FMath::Cos(Angle), Radius * FMath::Sin(Angle), 0.f));
		}
		if (bPieSlice)
		{
			// The closing segment then runs arc end -> centre -> arc start.
			OutPoints.Add(FVector::ZeroVector);
		}
	}

	void Star(float OuterRadius, float InnerRadius, int32 Points, float StartAngleDeg, TArray<FVector>& OutPoints)
	{
		const int32 N = FMath::Max(Points, 3);
		const int32 Total = N * 2;
		OutPoints.Reset(Total);
		const float StartRad = FMath::DegreesToRadians(StartAngleDeg);
		const float Step = PI / N;
		for (int32 i = 0; i < Total; ++i)
		{
			const float Angle = StartRad + Step * i;
			const float R = (i % 2 == 0) ? OuterRadius : InnerRadius;
			OutPoints.Add(FVector(R * FMath::Cos(Angle), R * FMath::Sin(Angle), 0.f));
		}
	}

	void ArchimedeanSpiral(float StartRadius, float EndRadius, float Turns, int32 SegmentsPerTurn, float Height,
		float StartAngleDeg, bool bClockwise, TArray<FVector>& OutPoints)
	{
		const float SafeTurns = FMath::Max(Turns, 0.01f);
		const int32 SegmentCount = FMath::Max(1, FMath::RoundToInt(SafeTurns * FMath::Max(1, SegmentsPerTurn)));
		OutPoints.Reset(SegmentCount + 1);
		const float StartAngle = FMath::DegreesToRadians(StartAngleDeg);
		const float Direction = bClockwise ? -1.f : 1.f;

		for (int32 PointIndex = 0; PointIndex <= SegmentCount; ++PointIndex)
		{
			const float Alpha = static_cast<float>(PointIndex) / static_cast<float>(SegmentCount);
			const float Radius = FMath::Lerp(StartRadius, EndRadius, Alpha);
			const float Angle = StartAngle + Direction * Alpha * SafeTurns * 2.f * PI;
			OutPoints.Emplace(
				Radius * FMath::Cos(Angle),
				Radius * FMath::Sin(Angle),
				Height * Alpha);
		}
	}

	bool Spiral(const FPCGUtilsSpiralShape& Shape, TArray<FVector>& OutPoints, bool& bOutClosed, FText& OutError, FText* OutWarning)
	{
		bOutClosed = false;
		OutPoints.Reset();

		if (!PathShapeCheckFinite(TEXT("Start Radius"), Shape.StartRadius, OutError) || !PathShapeCheckFinite(TEXT("End Radius"), Shape.EndRadius, OutError)
			|| !PathShapeCheckFinite(TEXT("Turns"), Shape.Turns, OutError) || !PathShapeCheckFinite(TEXT("Height"), Shape.Height, OutError)
			|| !PathShapeCheckFinite(TEXT("Start Angle"), Shape.StartAngleDeg, OutError))
		{
			return false;
		}

		const double SafeTurns = FMath::Max(static_cast<double>(Shape.Turns), 0.01);
		const int64 SegmentCount64 = FMath::Max<int64>(1, FMath::RoundToInt64(SafeTurns * FMath::Max(1, Shape.SegmentsPerTurn)));
		if (!PathShapeCheckBudget(SegmentCount64 + 1, OutError))
		{
			return false;
		}

		if (Shape.Mode == EPCGUtilsSpiralShapeMode::Archimedean)
		{
			ArchimedeanSpiral(Shape.StartRadius, Shape.EndRadius, Shape.Turns, Shape.SegmentsPerTurn, Shape.Height,
				Shape.StartAngleDeg, Shape.bClockwise, OutPoints);
			return true;
		}

		const int32 SegmentCount = static_cast<int32>(SegmentCount64);
		const double StartAngle = FMath::DegreesToRadians(static_cast<double>(Shape.StartAngleDeg));
		const double Direction = Shape.bClockwise ? -1.0 : 1.0;
		const double Sweep = Direction * SafeTurns * UE_DOUBLE_TWO_PI;

		switch (Shape.Mode)
		{
		case EPCGUtilsSpiralShapeMode::Logarithmic:
		{
			if (Shape.StartRadius <= 0.f)
			{
				OutError = FText::Format(LOCTEXT("LogStartRadius", "Start Radius is {0}; a Logarithmic spiral needs it above 0."), FText::AsNumber(Shape.StartRadius));
				return false;
			}
			if (Shape.EndRadius <= 0.f)
			{
				OutError = FText::Format(LOCTEXT("LogEndRadius", "End Radius is {0}; a Logarithmic spiral needs it above 0."), FText::AsNumber(Shape.EndRadius));
				return false;
			}
			const double Log0 = FMath::Loge(static_cast<double>(Shape.StartRadius));
			const double Log1 = FMath::Loge(static_cast<double>(Shape.EndRadius));
			OutPoints.Reserve(SegmentCount + 1);
			for (int32 Index = 0; Index <= SegmentCount; ++Index)
			{
				const double T = static_cast<double>(Index) / SegmentCount;
				const double Radius = FMath::Exp(FMath::Lerp(Log0, Log1, T));
				const double Angle = StartAngle + Sweep * T;
				OutPoints.Emplace(Radius * FMath::Cos(Angle), Radius * FMath::Sin(Angle), Shape.Height * T);
			}
			return true;
		}
		case EPCGUtilsSpiralShapeMode::Spherical:
		{
			if (Shape.StartRadius <= 0.f)
			{
				OutError = FText::Format(LOCTEXT("SphereRadius", "Start Radius is {0}; a Spherical spiral uses it as the sphere's radius and needs it above 0."), FText::AsNumber(Shape.StartRadius));
				return false;
			}
			if (!PathShapeCheckFinite(TEXT("Start Latitude"), Shape.StartLatitudeDeg, OutError) || !PathShapeCheckFinite(TEXT("End Latitude"), Shape.EndLatitudeDeg, OutError))
			{
				return false;
			}
			if (Shape.StartLatitudeDeg < -90.f || Shape.StartLatitudeDeg > 90.f)
			{
				OutError = FText::Format(LOCTEXT("StartLatitude", "Start Latitude is {0}; it must be from -90 to 90 degrees."), FText::AsNumber(Shape.StartLatitudeDeg));
				return false;
			}
			if (Shape.EndLatitudeDeg < -90.f || Shape.EndLatitudeDeg > 90.f)
			{
				OutError = FText::Format(LOCTEXT("EndLatitude", "End Latitude is {0}; it must be from -90 to 90 degrees."), FText::AsNumber(Shape.EndLatitudeDeg));
				return false;
			}
			const double Lat0 = FMath::DegreesToRadians(static_cast<double>(Shape.StartLatitudeDeg));
			const double Lat1 = FMath::DegreesToRadians(static_cast<double>(Shape.EndLatitudeDeg));
			const double R = Shape.StartRadius;
			OutPoints.Reserve(SegmentCount + 1);
			for (int32 Index = 0; Index <= SegmentCount; ++Index)
			{
				const double T = static_cast<double>(Index) / SegmentCount;
				const double Latitude = FMath::Lerp(Lat0, Lat1, T);
				const double Angle = StartAngle + Sweep * T;
				const double Ring = R * FMath::Cos(Latitude);
				OutPoints.Emplace(Ring * FMath::Cos(Angle), Ring * FMath::Sin(Angle), R * FMath::Sin(Latitude));
			}
			return true;
		}
		case EPCGUtilsSpiralShapeMode::Torus:
		{
			if (!PathShapeCheckFinite(TEXT("Tube Radius"), Shape.TubeRadius, OutError) || !PathShapeCheckFinite(TEXT("Tube Wraps"), Shape.TubeWraps, OutError)
				|| !PathShapeCheckFinite(TEXT("Tube Phase"), Shape.TubePhaseDeg, OutError))
			{
				return false;
			}
			if (Shape.TubeRadius <= 0.f)
			{
				OutError = FText::Format(LOCTEXT("TorusTube", "Tube Radius is {0}; a Torus spiral needs it above 0."), FText::AsNumber(Shape.TubeRadius));
				return false;
			}
			if (Shape.StartRadius <= Shape.TubeRadius)
			{
				OutError = FText::Format(LOCTEXT("TorusRing",
					"Start Radius (the ring radius) is {0} and Tube Radius is {1}; the ring radius must be the larger, or the tube passes through the ring's centre."),
					FText::AsNumber(Shape.StartRadius), FText::AsNumber(Shape.TubeRadius));
				return false;
			}
			const bool bMeets = PathShapeIsWhole(SafeTurns) && PathShapeIsWhole(Shape.TubeWraps);
			bOutClosed = Shape.bCloseLoop && bMeets;
			if (Shape.bCloseLoop && !bMeets && OutWarning)
			{
				*OutWarning = FText::Format(LOCTEXT("TorusNotClosed",
					"Close Loop is on but Turns ({0}) and Tube Wraps ({1}) are not both whole numbers, so the curve does not end where it starts; the path was left open."),
					FText::AsNumber(Shape.Turns), FText::AsNumber(Shape.TubeWraps));
			}
			const double Phase = FMath::DegreesToRadians(static_cast<double>(Shape.TubePhaseDeg));
			const double R = Shape.StartRadius;
			const double r = Shape.TubeRadius;
			const int32 NumPoints = bOutClosed ? SegmentCount : SegmentCount + 1;
			OutPoints.Reserve(NumPoints);
			for (int32 Index = 0; Index < NumPoints; ++Index)
			{
				const double T = static_cast<double>(Index) / SegmentCount;
				const double Angle = StartAngle + Sweep * T;
				const double Minor = Phase + UE_DOUBLE_TWO_PI * Shape.TubeWraps * T;
				const double Ring = R + r * FMath::Cos(Minor);
				OutPoints.Emplace(Ring * FMath::Cos(Angle), Ring * FMath::Sin(Angle), r * FMath::Sin(Minor));
			}
			return true;
		}
		default:
			OutError = FText::Format(LOCTEXT("SpiralMode", "Mode is {0}; it is not one of the spiral modes."), FText::AsNumber(static_cast<int32>(Shape.Mode)));
			return false;
		}
	}

	bool TorusKnot(const FPCGUtilsTorusKnotShape& Shape, TArray<TArray<FVector>>& OutLoops, FText& OutError)
	{
		OutLoops.Reset();
		if (!PathShapeCheckFinite(TEXT("Ring Radius"), Shape.RingRadius, OutError) || !PathShapeCheckFinite(TEXT("Tube Radius"), Shape.TubeRadius, OutError)
			|| !PathShapeCheckFinite(TEXT("Start Angle"), Shape.StartAngleDeg, OutError) || !PathShapeCheckFinite(TEXT("Tube Phase"), Shape.TubePhaseDeg, OutError)
			|| !PathShapeCheckFinite(TEXT("Vertical Scale"), Shape.VerticalScale, OutError))
		{
			return false;
		}
		if (Shape.RingTurns < 1)
		{
			OutError = FText::Format(LOCTEXT("KnotP", "Ring Turns (P) is {0}; it must be at least 1."), FText::AsNumber(Shape.RingTurns));
			return false;
		}
		if (Shape.TubeTurns < 1)
		{
			OutError = FText::Format(LOCTEXT("KnotQ", "Tube Turns (Q) is {0}; it must be at least 1."), FText::AsNumber(Shape.TubeTurns));
			return false;
		}
		if (Shape.TubeRadius <= 0.f)
		{
			OutError = FText::Format(LOCTEXT("KnotTube", "Tube Radius is {0}; it must be above 0."), FText::AsNumber(Shape.TubeRadius));
			return false;
		}
		if (Shape.RingRadius <= Shape.TubeRadius)
		{
			OutError = FText::Format(LOCTEXT("KnotRing",
				"Ring Radius is {0} and Tube Radius is {1}; Ring Radius must be the larger, or the knot passes through the ring's centre."),
				FText::AsNumber(Shape.RingRadius), FText::AsNumber(Shape.TubeRadius));
			return false;
		}
		if (Shape.SegmentsPerTurn < 3)
		{
			OutError = FText::Format(LOCTEXT("KnotSegments", "Segments Per Turn is {0}; it must be at least 3."), FText::AsNumber(Shape.SegmentsPerTurn));
			return false;
		}

		const int64 NumLoops = PathShapeGcd(Shape.RingTurns, Shape.TubeTurns);
		const int64 LoopRingTurns = Shape.RingTurns / NumLoops;
		const int64 LoopTubeTurns = Shape.TubeTurns / NumLoops;
		const int64 PointsPerLoop = LoopRingTurns * Shape.SegmentsPerTurn;
		if (!PathShapeCheckBudget(PointsPerLoop * NumLoops, OutError))
		{
			return false;
		}

		const double StartAngle = FMath::DegreesToRadians(static_cast<double>(Shape.StartAngleDeg));
		const double Phase = FMath::DegreesToRadians(static_cast<double>(Shape.TubePhaseDeg));
		const double Hand = Shape.bLeftHanded ? -1.0 : 1.0;
		const double R = Shape.RingRadius;
		const double r = Shape.TubeRadius;

		OutLoops.SetNum(static_cast<int32>(NumLoops));
		for (int32 Loop = 0; Loop < OutLoops.Num(); ++Loop)
		{
			TArray<FVector>& Points = OutLoops[Loop];
			Points.Reserve(static_cast<int32>(PointsPerLoop));
			const double LoopPhase = Phase + UE_DOUBLE_TWO_PI * Loop / Shape.RingTurns;
			for (int64 Index = 0; Index < PointsPerLoop; ++Index)
			{
				const double T = static_cast<double>(Index) / PointsPerLoop;
				const double Angle = StartAngle + UE_DOUBLE_TWO_PI * LoopRingTurns * T;
				const double Minor = LoopPhase + Hand * UE_DOUBLE_TWO_PI * LoopTubeTurns * T;
				const double Ring = R + r * FMath::Cos(Minor);
				Points.Emplace(Ring * FMath::Cos(Angle), Ring * FMath::Sin(Angle), r * FMath::Sin(Minor) * Shape.VerticalScale);
			}
		}
		return true;
	}

	bool Braid(const FPCGUtilsBraidShape& Shape, TArray<TArray<FVector>>& OutStrands, bool& bOutClosed, FText& OutError)
	{
		OutStrands.Reset();
		bOutClosed = Shape.Carrier == EPCGUtilsBraidCarrier::Circle;

		if (!PathShapeCheckFinite(TEXT("Carrier Radius"), Shape.CarrierRadius, OutError) || !PathShapeCheckFinite(TEXT("Length"), Shape.Length, OutError)
			|| !PathShapeCheckFinite(TEXT("Carrier Turns"), Shape.CarrierTurns, OutError) || !PathShapeCheckFinite(TEXT("Weave Width"), Shape.WeaveWidth, OutError)
			|| !PathShapeCheckFinite(TEXT("Weave Depth"), Shape.WeaveDepth, OutError) || !PathShapeCheckFinite(TEXT("Phase"), Shape.PhaseDeg, OutError)
			|| !PathShapeCheckFinite(TEXT("Start Angle"), Shape.StartAngleDeg, OutError))
		{
			return false;
		}
		if (Shape.Strands < 3)
		{
			OutError = FText::Format(LOCTEXT("BraidStrandsMin", "Strands is {0}; a braid needs at least 3."), FText::AsNumber(Shape.Strands));
			return false;
		}
		if (Shape.Strands % 2 == 0)
		{
			OutError = FText::Format(LOCTEXT("BraidStrandsOdd",
				"Strands is {0}; it must be odd (3, 5, 7...). With an even count this weave makes strands pass through each other where they cross."),
				FText::AsNumber(Shape.Strands));
			return false;
		}
		if (Shape.Cycles < 1)
		{
			OutError = FText::Format(LOCTEXT("BraidCycles", "Cycles is {0}; it must be at least 1."), FText::AsNumber(Shape.Cycles));
			return false;
		}
		if (Shape.SegmentsPerCycle < 4)
		{
			OutError = FText::Format(LOCTEXT("BraidSegments", "Segments Per Cycle is {0}; it must be at least 4 for the weave to show."), FText::AsNumber(Shape.SegmentsPerCycle));
			return false;
		}
		if (Shape.WeaveWidth <= 0.f)
		{
			OutError = FText::Format(LOCTEXT("BraidWidth", "Weave Width is {0}; it must be above 0."), FText::AsNumber(Shape.WeaveWidth));
			return false;
		}
		if (Shape.WeaveDepth <= 0.f)
		{
			OutError = FText::Format(LOCTEXT("BraidDepth", "Weave Depth is {0}; it must be above 0, or the strands cross in one plane and pass through each other."), FText::AsNumber(Shape.WeaveDepth));
			return false;
		}
		if (Shape.Carrier != EPCGUtilsBraidCarrier::Straight && Shape.CarrierRadius <= Shape.WeaveWidth)
		{
			OutError = FText::Format(LOCTEXT("BraidRadius",
				"Carrier Radius is {0} and Weave Width is {1}; Carrier Radius must be the larger, or the strands swing through the carrier's centre."),
				FText::AsNumber(Shape.CarrierRadius), FText::AsNumber(Shape.WeaveWidth));
			return false;
		}
		if (Shape.Carrier != EPCGUtilsBraidCarrier::Circle && Shape.Length <= 0.f)
		{
			OutError = FText::Format(LOCTEXT("BraidLength", "Length is {0}; an open braid needs it above 0."), FText::AsNumber(Shape.Length));
			return false;
		}
		if (Shape.Carrier == EPCGUtilsBraidCarrier::Helix && Shape.CarrierTurns < 0.f)
		{
			OutError = FText::Format(LOCTEXT("BraidTurns", "Carrier Turns is {0}; it must be 0 or more."), FText::AsNumber(Shape.CarrierTurns));
			return false;
		}

		const int64 Segments = static_cast<int64>(Shape.Cycles) * Shape.SegmentsPerCycle;
		const int64 PointsPerStrand = bOutClosed ? Segments : Segments + 1;
		if (!PathShapeCheckBudget(PointsPerStrand * Shape.Strands, OutError))
		{
			return false;
		}

		const double Phase = FMath::DegreesToRadians(static_cast<double>(Shape.PhaseDeg));
		const double StartAngle = FMath::DegreesToRadians(static_cast<double>(Shape.StartAngleDeg));
		const double Direction = Shape.bClockwise ? -1.0 : 1.0;
		const double A = Shape.WeaveWidth;
		const double B = Shape.WeaveDepth;
		const double R = Shape.CarrierRadius;
		const double Length = Shape.Length;
		const double HelixSweep = Direction * UE_DOUBLE_TWO_PI * Shape.CarrierTurns;

		OutStrands.SetNum(Shape.Strands);
		for (int32 Strand = 0; Strand < Shape.Strands; ++Strand)
		{
			TArray<FVector>& Points = OutStrands[Strand];
			Points.Reserve(static_cast<int32>(PointsPerStrand));
			for (int64 Index = 0; Index < PointsPerStrand; ++Index)
			{
				const double T = static_cast<double>(Index) / Segments;
				const double Weave = UE_DOUBLE_TWO_PI * (Shape.Cycles * T + static_cast<double>(Strand) / Shape.Strands) + Phase;
				const double Side = A * FMath::Cos(Weave);
				const double Lift = B * FMath::Sin(2.0 * Weave);

				switch (Shape.Carrier)
				{
				case EPCGUtilsBraidCarrier::Circle:
				{
					const double Angle = StartAngle + Direction * UE_DOUBLE_TWO_PI * T;
					const double Ring = R + Side;
					Points.Emplace(Ring * FMath::Cos(Angle), Ring * FMath::Sin(Angle), Lift);
					break;
				}
				case EPCGUtilsBraidCarrier::Straight:
					Points.Emplace(Side, Lift, Length * T);
					break;
				default:
				{
					// The weave is laid on the handle: side to side along the carrier's binormal (on the cylinder's
					// surface, square to the carrier), over and under along its normal (away from the axis).
					const double Angle = StartAngle + HelixSweep * T;
					const FVector Normal(FMath::Cos(Angle), FMath::Sin(Angle), 0.0);
					const FVector Carrier(R * Normal.X, R * Normal.Y, Length * T);
					const FVector Tangent = FVector(-R * HelixSweep * Normal.Y, R * HelixSweep * Normal.X, Length).GetSafeNormal();
					const FVector Binormal = FVector::CrossProduct(Tangent, Normal);
					Points.Add(Carrier + Binormal * Side + Normal * Lift);
					break;
				}
				}
			}
		}
		return true;
	}
}

#undef LOCTEXT_NAMESPACE
