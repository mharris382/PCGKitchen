// Copyright Max Harris

#include "Paths/PCGUtilsPathBatch.h"

#include "Algo/BinarySearch.h"
#include "Async/ParallelFor.h"
#include "Misc/Crc.h"
#include "HAL/PlatformTLS.h"
#include "HAL/PlatformTime.h"
#include "Helpers/PCGUtilsParallelInputs.h"

#include <atomic>

#define LOCTEXT_NAMESPACE "PCGUtilsPathBatch"

namespace PCGUtilsPaths
{
	namespace
	{
		const TCHAR* const PathAxisNames[3] = {TEXT("X"), TEXT("Y"), TEXT("Z")};

		bool PathVectorIsFinite(const FVector& V)
		{
			return FMath::IsFinite(V.X) && FMath::IsFinite(V.Y) && FMath::IsFinite(V.Z);
		}

		/** Up made square to Tangent. When they are parallel, Fallback is used instead, then a world axis. */
		FVector PathSquareUp(const FVector& Tangent, const FVector& Up, const FVector& Fallback)
		{
			FVector Z = Up - Tangent * FVector::DotProduct(Up, Tangent);
			if (Z.SizeSquared() < 1.e-6)
			{
				Z = Fallback - Tangent * FVector::DotProduct(Fallback, Tangent);
			}
			if (Z.SizeSquared() < 1.e-6)
			{
				const FVector Axis = FMath::Abs(Tangent.Z) < 0.9 ? FVector::UpVector : FVector::ForwardVector;
				Z = Axis - Tangent * FVector::DotProduct(Axis, Tangent);
			}
			return Z.GetSafeNormal(UE_DOUBLE_SMALL_NUMBER, FVector::UpVector);
		}

		void PathTangents(TConstArrayView<FPCGPathPoint> Points, bool bClosed, TArray<FVector>& OutTangents)
		{
			const int32 Num = Points.Num();
			OutTangents.SetNumUninitialized(Num);
			FVector Last = FVector::ForwardVector;
			// A first pass finds any usable direction, so leading repeats take the first real one.
			for (int32 Index = 0; Index + 1 < Num; ++Index)
			{
				const FVector Delta = Points[Index + 1].Transform.GetLocation() - Points[Index].Transform.GetLocation();
				if (Delta.SizeSquared() > UE_DOUBLE_SMALL_NUMBER)
				{
					Last = Delta.GetUnsafeNormal();
					break;
				}
			}
			for (int32 Index = 0; Index < Num; ++Index)
			{
				const int32 Prev = bClosed ? (Index + Num - 1) % Num : FMath::Max(Index - 1, 0);
				const int32 Next = bClosed ? (Index + 1) % Num : FMath::Min(Index + 1, Num - 1);
				const FVector P = Points[Index].Transform.GetLocation();
				const FVector In = (P - Points[Prev].Transform.GetLocation()).GetSafeNormal();
				const FVector Out = (Points[Next].Transform.GetLocation() - P).GetSafeNormal();
				// The bisector of the two unit directions, so a corner between a long and a short edge is not pulled to the long one.
				FVector Tangent = In + Out;
				if (Tangent.SizeSquared() < 1.e-8)
				{
					Tangent = !Out.IsNearlyZero() ? Out : In;
				}
				if (Tangent.SizeSquared() < 1.e-8)
				{
					Tangent = Last;
				}
				Tangent = Tangent.GetSafeNormal(UE_DOUBLE_SMALL_NUMBER, Last);
				OutTangents[Index] = Tangent;
				Last = Tangent;
			}
		}

		void PathFrameAxes(TConstArrayView<FPCGPathPoint> Points, bool bClosed, const FVector& PreferredUp, TArray<FVector>& OutTangents, TArray<FVector>& OutUps)
		{
			const int32 Num = Points.Num();
			PathTangents(Points, bClosed, OutTangents);
			OutUps.SetNumUninitialized(Num);
			if (Num == 0)
			{
				return;
			}
			const FVector Up = PreferredUp.GetSafeNormal(UE_DOUBLE_SMALL_NUMBER, FVector::UpVector);
			OutUps[0] = PathSquareUp(OutTangents[0], Up, FVector::ForwardVector);
			for (int32 Index = 1; Index < Num; ++Index)
			{
				const FQuat Turn = FQuat::FindBetweenNormals(OutTangents[Index - 1], OutTangents[Index]);
				OutUps[Index] = PathSquareUp(OutTangents[Index], Turn.RotateVector(OutUps[Index - 1]), OutUps[Index - 1]);
			}
			if (bClosed && Num > 2)
			{
				const FQuat Turn = FQuat::FindBetweenNormals(OutTangents[Num - 1], OutTangents[0]);
				const FVector Arrived = PathSquareUp(OutTangents[0], Turn.RotateVector(OutUps[Num - 1]), OutUps[0]);
				const double Roll = FMath::Atan2(
					FVector::DotProduct(FVector::CrossProduct(Arrived, OutUps[0]), OutTangents[0]), FVector::DotProduct(Arrived, OutUps[0]));
				if (FMath::Abs(Roll) > 1.e-9)
				{
					for (int32 Index = 1; Index < Num; ++Index)
					{
						OutUps[Index] = FQuat(OutTangents[Index], Roll * Index / Num).RotateVector(OutUps[Index]);
					}
				}
			}
		}

		FPCGPathPoint PathLerpPoint(const FPCGPathPoint& A, const FPCGPathPoint& B, double T)
		{
			FPCGPathPoint Out;
			Out.Seed = T < 0.5 ? A.Seed : B.Seed;
			Out.Transform.SetLocation(FMath::Lerp(A.Transform.GetLocation(), B.Transform.GetLocation(), T));
			Out.Transform.SetRotation(FQuat::Slerp(A.Transform.GetRotation(), B.Transform.GetRotation(), T));
			Out.Transform.SetScale3D(FMath::Lerp(A.Transform.GetScale3D(), B.Transform.GetScale3D(), T));
			Out.Density = FMath::Lerp(A.Density, B.Density, static_cast<float>(T));
			Out.Steepness = FMath::Lerp(A.Steepness, B.Steepness, static_cast<float>(T));
			Out.Color = FMath::Lerp(A.Color, B.Color, T);
			Out.ArriveTangent = FMath::Lerp(A.ArriveTangent, B.ArriveTangent, T);
			Out.LeaveTangent = FMath::Lerp(A.LeaveTangent, B.LeaveTangent, T);
			return Out;
		}

		int32 PathCountThreads(const TArray<uint32>& ThreadIds)
		{
			TSet<uint32> Distinct;
			for (const uint32 Id : ThreadIds)
			{
				if (Id != 0)
				{
					Distinct.Add(Id);
				}
			}
			return Distinct.Num();
		}

		/** Runs Body for every index, on several threads when bParallel. Returns how many distinct threads took part. */
		int32 PathRunPass(int32 Num, bool bParallel, TFunctionRef<void(int32)> Body)
		{
			TArray<uint32> ThreadIds;
			ThreadIds.SetNumZeroed(Num);
			if (bParallel)
			{
				ParallelFor(Num, [&ThreadIds, &Body](int32 Index)
				{
					ThreadIds[Index] = FPlatformTLS::GetCurrentThreadId();
					Body(Index);
				}, EParallelForFlags::Unbalanced);
			}
			else
			{
				for (int32 Index = 0; Index < Num; ++Index)
				{
					ThreadIds[Index] = FPlatformTLS::GetCurrentThreadId();
					Body(Index);
				}
			}
			return PathCountThreads(ThreadIds);
		}
	}

	int32 FBatch::NumPoints() const
	{
		int32 Num = 0;
		for (const FEvaluatedPath& Path : Paths)
		{
			Num += Path.Points.Num();
		}
		return Num;
	}

	FEvaluatedPath MakeLinearPath(TConstArrayView<FVector> Positions, bool bClosed, int32 SourceIndex, float Density, const FVector4& Color)
	{
		FEvaluatedPath Path;
		Path.bClosed = bClosed;
		Path.bLinear = true;
		Path.SourceIndex = SourceIndex;
		Path.Points.Reserve(Positions.Num());
		for (const FVector& Position : Positions)
		{
			FPCGPathPoint& Point = Path.Points.Emplace_GetRef();
			Point.Transform = FTransform(Position);
			Point.Density = Density;
			Point.Color = Color;
			Point.ArriveTangent = FVector::ZeroVector;
			Point.LeaveTangent = FVector::ZeroVector;
		}
		return Path;
	}

	bool SanitizeBatch(FBatch& InOutBatch, FText& OutError)
	{
		for (int32 PathIndex = 0; PathIndex < InOutBatch.Paths.Num(); ++PathIndex)
		{
			FEvaluatedPath& Path = InOutBatch.Paths[PathIndex];
			for (int32 Index = 0; Index < Path.Points.Num(); ++Index)
			{
				if (!PathVectorIsFinite(Path.Points[Index].Transform.GetLocation()))
				{
					OutError = FText::Format(LOCTEXT("NotFinitePoint", "path {0}, point {1}: the position is not a finite number."),
						FText::AsNumber(PathIndex), FText::AsNumber(Index));
					return false;
				}
			}

			// Straight paths only: on a curve two points in one place can be a deliberate cusp with different tangents.
			if (Path.bLinear)
			{
				int32 Write = 0;
				for (int32 Index = 0; Index < Path.Points.Num(); ++Index)
				{
					if (Write > 0 && Path.Points[Index].Transform.GetLocation().Equals(Path.Points[Write - 1].Transform.GetLocation(), UE_DOUBLE_KINDA_SMALL_NUMBER))
					{
						continue;
					}
					if (Write != Index)
					{
						Path.Points[Write] = Path.Points[Index];
					}
					++Write;
				}
				Path.Points.SetNum(Write);
				if (Path.bClosed && Path.Points.Num() > 1
					&& Path.Points.Last().Transform.GetLocation().Equals(Path.Points[0].Transform.GetLocation(), UE_DOUBLE_KINDA_SMALL_NUMBER))
				{
					Path.Points.Pop();
				}
			}

			const int32 Needed = Path.bClosed ? 3 : 2;
			if (Path.Points.Num() < Needed)
			{
				OutError = FText::Format(LOCTEXT("TooFewPoints",
					"path {0} has {1} distinct points; {2} path needs at least {3}."),
					FText::AsNumber(PathIndex), FText::AsNumber(Path.Points.Num()),
					Path.bClosed ? LOCTEXT("AClosed", "a closed") : LOCTEXT("AnOpen", "an open"), FText::AsNumber(Needed));
				return false;
			}
		}
		return true;
	}

	uint32 HashBatch(const FBatch& Batch)
	{
		uint32 Hash = GetTypeHash(Batch.Paths.Num());
		Hash = HashCombineFast(Hash, GetTypeHash(Batch.bMultiPath));
		for (const FEvaluatedPath& Path : Batch.Paths)
		{
			Hash = HashCombineFast(Hash, GetTypeHash(Path.Points.Num()));
			Hash = HashCombineFast(Hash, (Path.bClosed ? 1u : 0u) | (Path.bLinear ? 2u : 0u) | (Path.bIsHole ? 4u : 0u));
			Hash = HashCombineFast(Hash, GetTypeHash(Path.SourceIndex));
			Hash = HashCombineFast(Hash, GetTypeHash(Path.ParentIndex));
			for (const FPCGPathPoint& Point : Path.Points)
			{
				const FVector Location = Point.Transform.GetLocation();
				const FQuat Rotation = Point.Transform.GetRotation();
				const FVector Scale = Point.Transform.GetScale3D();
				Hash = FCrc::MemCrc32(&Location, sizeof(Location), Hash);
				Hash = FCrc::MemCrc32(&Rotation, sizeof(Rotation), Hash);
				Hash = FCrc::MemCrc32(&Scale, sizeof(Scale), Hash);
				Hash = FCrc::MemCrc32(&Point.Density, sizeof(Point.Density), Hash);
				Hash = FCrc::MemCrc32(&Point.Color, sizeof(Point.Color), Hash);
				if (!Path.bLinear)
				{
					Hash = FCrc::MemCrc32(&Point.ArriveTangent, sizeof(Point.ArriveTangent), Hash);
					Hash = FCrc::MemCrc32(&Point.LeaveTangent, sizeof(Point.LeaveTangent), Hash);
				}
			}
		}
		return Hash;
	}

	void ComputeFrames(TConstArrayView<FPCGPathPoint> Points, bool bClosed, const FVector& PreferredUp, TArray<FQuat>& OutFrames)
	{
		TArray<FVector> Tangents, Ups;
		PathFrameAxes(Points, bClosed, PreferredUp, Tangents, Ups);
		OutFrames.SetNumUninitialized(Points.Num());
		for (int32 Index = 0; Index < Points.Num(); ++Index)
		{
			OutFrames[Index] = FRotationMatrix::MakeFromXZ(Tangents[Index], Ups[Index]).ToQuat();
		}
	}

	FBox ComputeEnvelope(const FBatch& Batch, double Width, double Height)
	{
		FBox Bounds(ForceInit);
		const bool bSection = Width > 0.0 || Height > 0.0;
		TArray<FVector> Tangents, Ups;
		for (const FEvaluatedPath& Path : Batch.Paths)
		{
			if (!bSection)
			{
				for (const FPCGPathPoint& Point : Path.Points)
				{
					Bounds += Point.Transform.GetLocation();
				}
				continue;
			}
			PathFrameAxes(Path.Points, Path.bClosed, FVector::UpVector, Tangents, Ups);
			for (int32 Index = 0; Index < Path.Points.Num(); ++Index)
			{
				const FVector P = Path.Points[Index].Transform.GetLocation();
				const FVector Scale = Path.Points[Index].Transform.GetScale3D();
				const FVector Z = Ups[Index];
				const FVector Y = FVector::CrossProduct(Z, Tangents[Index]);
				const FVector HalfY = Y * (0.5 * Width * FMath::Abs(Scale.Y));
				const FVector HalfZ = Z * (0.5 * Height * FMath::Abs(Scale.Z));
				Bounds += P + HalfY + HalfZ;
				Bounds += P + HalfY - HalfZ;
				Bounds += P - HalfY + HalfZ;
				Bounds += P - HalfY - HalfZ;
			}
		}
		return Bounds;
	}

	bool ComputeFit(const FPCGUtilsFittingDetails& InFitting, const FTransform& Seed, const FBox& SeedBounds,
		const FBox& InEnvelope, FTransform& OutTransform, FText& OutError)
	{
		FString OrientationError;
		if (!InFitting.Orientation.Validate(OrientationError))
		{
			OutError = FText::FromString(OrientationError);
			return false;
		}

		const FVector SeedSize = SeedBounds.GetSize();
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			const double Padding = InFitting.PaddingMin[Axis] + InFitting.PaddingMax[Axis];
			if (Padding > SeedSize[Axis] + FlatTolerance)
			{
				OutError = FText::Format(LOCTEXT("PaddingInverts",
					"Padding Min {0} ({1}) plus Padding Max {0} ({2}) is {3} cm, more than the target's {4} cm on that axis, so nothing is left to fit to."),
					FText::FromString(PathAxisNames[Axis]), FText::AsNumber(InFitting.PaddingMin[Axis]), FText::AsNumber(InFitting.PaddingMax[Axis]),
					FText::AsNumber(Padding), FText::AsNumber(SeedSize[Axis]));
				return false;
			}
		}

		// An axis within tolerance of flat is made exactly flat: the fit's own guards test for exactly 0.
		FBox Envelope = InEnvelope.IsValid ? InEnvelope : FBox(FVector::ZeroVector, FVector::ZeroVector);
		const FVector EnvelopeSize = Envelope.GetSize();
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			if (EnvelopeSize[Axis] <= FlatTolerance)
			{
				const double Middle = 0.5 * (Envelope.Min[Axis] + Envelope.Max[Axis]);
				Envelope.Min[Axis] = Envelope.Max[Axis] = Middle;
			}
		}

		FPCGUtilsFittingDetails Fitting = InFitting;
		Fitting.ScaleToFit.bIgnoreFlatAxes = true;

		// A mirrored target (negative scale) is fitted by size, then mirrored: the sign must not turn Min into Max.
		const FVector SeedScale = Seed.GetScale3D();
		const FVector Sign(SeedScale.X < 0.0 ? -1.0 : 1.0, SeedScale.Y < 0.0 ? -1.0 : 1.0, SeedScale.Z < 0.0 ? -1.0 : 1.0);
		const bool bMirrored = Sign.X < 0.0 || Sign.Y < 0.0 || Sign.Z < 0.0;
		FTransform PositiveSeed = Seed;
		PositiveSeed.SetScale3D(SeedScale.GetAbs());

		Fitting.ComputeLocalTransform(PositiveSeed, SeedBounds, Envelope, OutTransform);

		// The shape's size in the fit's own axes (after Local Transform's scale, which the fit measures it by).
		const FVector ShapeSize = Envelope.GetSize() * Fitting.LocalTransform.GetScale3D().GetAbs();
		const FVector FitScale = OutTransform.GetScale3D();
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			if (!FMath::IsFinite(FitScale[Axis]))
			{
				OutError = FText::Format(LOCTEXT("FitNotFinite", "the fit gave a scale on the shape's {0} axis that is not a finite number."),
					FText::FromString(PathAxisNames[Axis]));
				return false;
			}
			if (ShapeSize[Axis] > FlatTolerance && FMath::Abs(FitScale[Axis]) * ShapeSize[Axis] <= FlatTolerance && Fitting.ScaleToFit.IsAxisFitted(Axis))
			{
				OutError = FText::Format(LOCTEXT("FitCollapses",
					"the shape is {0} cm along its {1} axis but the fit scales that axis to nothing, because the target has no size there. "
					"Give the target size on that axis, or do not fit that axis."),
					FText::AsNumber(ShapeSize[Axis]), FText::FromString(PathAxisNames[Axis]));
				return false;
			}
		}

		if (bMirrored)
		{
			// Mirror about the seed's own planes: the placement's offset from the seed and its axes both flip.
			const FQuat SeedRotation = Seed.GetRotation();
			const FVector LocalOffset = SeedRotation.UnrotateVector(OutTransform.GetLocation() - Seed.GetLocation());
			OutTransform.SetLocation(Seed.GetLocation() + SeedRotation.RotateVector(LocalOffset * Sign));
			if (InFitting.Orientation.GetRotation().IsIdentity() && Fitting.LocalTransform.GetRotation().IsIdentity())
			{
				OutTransform.SetScale3D(FitScale * Sign);
			}
		}
		return true;
	}

	void TransformPath(const FEvaluatedPath& Source, const FTransform& Transform, const FSectionCarry& Carry, bool bWriteFrames, FEvaluatedPath& OutPath)
	{
		OutPath.bClosed = Source.bClosed;
		OutPath.bLinear = Source.bLinear;
		OutPath.SourceIndex = Source.SourceIndex;
		OutPath.bIsHole = Source.bIsHole;
		OutPath.ParentIndex = Source.ParentIndex;
		const int32 Num = Source.Points.Num();
		OutPath.Points.SetNum(Num);

		const FQuat Rotation = Transform.GetRotation();
		for (int32 Index = 0; Index < Num; ++Index)
		{
			const FPCGPathPoint& In = Source.Points[Index];
			FPCGPathPoint& Out = OutPath.Points[Index];
			Out = In;
			Out.Transform.SetLocation(Transform.TransformPosition(In.Transform.GetLocation()));
			Out.Transform.SetRotation(Rotation * In.Transform.GetRotation());
			Out.ArriveTangent = Source.bLinear ? FVector::ZeroVector : Transform.TransformVector(In.ArriveTangent);
			Out.LeaveTangent = Source.bLinear ? FVector::ZeroVector : Transform.TransformVector(In.LeaveTangent);
		}

		const bool bCarry = Carry.bCarry && (Carry.Width > 0.0 || Carry.Height > 0.0);
		if (!bWriteFrames && !bCarry)
		{
			return;
		}

		const FVector UpAfter = Transform.TransformVector(FVector::UpVector).GetSafeNormal(UE_DOUBLE_SMALL_NUMBER, FVector::UpVector);
		TArray<FVector> TangentsAfter, UpsAfter;
		PathFrameAxes(OutPath.Points, OutPath.bClosed, UpAfter, TangentsAfter, UpsAfter);

		if (bCarry)
		{
			TArray<FVector> TangentsBefore, UpsBefore;
			PathFrameAxes(Source.Points, Source.bClosed, FVector::UpVector, TangentsBefore, UpsBefore);
			for (int32 Index = 0; Index < Num; ++Index)
			{
				const FVector Z0 = UpsBefore[Index];
				const FVector Y0 = FVector::CrossProduct(Z0, TangentsBefore[Index]);
				const FVector SectionY = Transform.TransformVector(Y0);
				const FVector SectionZ = Transform.TransformVector(Z0);
				const FVector Z1 = UpsAfter[Index];
				const FVector Y1 = FVector::CrossProduct(Z1, TangentsAfter[Index]);
				// Half extents of the transformed section (a parallelogram) along the rebuilt axes.
				const double AcrossY = FMath::Abs(FVector::DotProduct(SectionY, Y1));
				const double AcrossZ = FMath::Abs(FVector::DotProduct(SectionZ, Y1));
				const double UpY = FMath::Abs(FVector::DotProduct(SectionY, Z1));
				const double UpZ = FMath::Abs(FVector::DotProduct(SectionZ, Z1));
				const double ScaleY = Carry.Width > 0.0 ? (Carry.Width * AcrossY + Carry.Height * AcrossZ) / Carry.Width : AcrossY;
				const double ScaleZ = Carry.Height > 0.0 ? (Carry.Height * UpZ + Carry.Width * UpY) / Carry.Height : UpZ;
				FVector Scale = OutPath.Points[Index].Transform.GetScale3D();
				Scale.Y *= ScaleY;
				Scale.Z *= ScaleZ;
				OutPath.Points[Index].Transform.SetScale3D(Scale);
			}
		}

		if (bWriteFrames)
		{
			for (int32 Index = 0; Index < Num; ++Index)
			{
				OutPath.Points[Index].Transform.SetRotation(FRotationMatrix::MakeFromXZ(TangentsAfter[Index], UpsAfter[Index]).ToQuat());
			}
		}
	}

	// ---------------------------------------------------------------------------------------------------------------
	// Target paths

	namespace
	{
		/** A path turning by more than this at a point is a corner there: the two sides keep their own directions. */
		constexpr double PathHardCornerCos = 0.8660254037844387; // cos(30 degrees)
		/** A direction whose horizontal part is shorter than this has no heading. */
		constexpr double PathVerticalTolerance = 1.e-3;

		void PathMarkCorners(const TArray<FVector>& Directions, bool bClosed, int32 NumPoints, TArray<bool>& OutHard)
		{
			OutHard.Init(false, NumPoints);
			const int32 NumSegments = Directions.Num();
			for (int32 Point = 0; Point < NumPoints; ++Point)
			{
				const int32 Prev = bClosed ? (Point + NumSegments - 1) % NumSegments : Point - 1;
				const int32 Next = Point;
				if (Prev < 0 || Next >= NumSegments)
				{
					continue;
				}
				OutHard[Point] = FVector::DotProduct(Directions[Prev], Directions[Next]) < PathHardCornerCos;
			}
		}

		/** Local frame of a place on a target. Y carries a mitre stretch at a hard corner. */
		struct FPathBasis
		{
			FVector Origin = FVector::ZeroVector;
			FVector X = FVector::ForwardVector;
			FVector Y = FVector::RightVector;
			FVector Z = FVector::UpVector;
		};

		/** Direction at a point of the target: the bisector of the segments meeting there. OutCos is cos of half the turn. */
		FVector PathPointDirection(const FTargetPath& Target, const TArray<FVector>& Directions, int32 Point, double& OutCos)
		{
			const int32 NumSegments = Directions.Num();
			const int32 Prev = Target.bClosed ? (Point + NumSegments - 1) % NumSegments : Point - 1;
			const int32 Next = Target.bClosed ? Point % NumSegments : Point;
			OutCos = 1.0;
			if (Prev < 0)
			{
				return Directions[0];
			}
			if (Next >= NumSegments)
			{
				return Directions[NumSegments - 1];
			}
			FVector Bisector = Directions[Prev] + Directions[Next];
			if (Bisector.SizeSquared() < 1.e-8)
			{
				return Directions[Next];
			}
			Bisector = Bisector.GetUnsafeNormal();
			OutCos = FVector::DotProduct(Bisector, Directions[Next]);
			return Bisector;
		}

		/**
		 * The frame Distance along the target that a bent copy is laid out in. bLevel: horizontal heading, world up, and
		 * the height LevelZ. Between points the direction turns evenly from one point's to the next; a hard corner keeps
		 * each side straight and is mitred exactly at the point.
		 */
		FPathBasis PathBendBasis(const FTargetPath& Target, double Distance, bool bLevel, double LevelZ)
		{
			const FTargetSample Sample = SampleTarget(Target, Distance);
			const TArray<FVector>& Directions = bLevel ? Target.SegmentHeadings : Target.SegmentDirections;
			const TArray<bool>& Hard = bLevel ? Target.HardHeadingCorners : Target.HardCorners;
			const int32 NumPoints = Target.Points.Num();
			const int32 Segment = Sample.Segment;
			const int32 Point0 = Segment;
			const int32 Point1 = Target.bClosed ? (Segment + 1) % NumPoints : Segment + 1;
			const double SegmentLength = Target.Distances[Segment + 1] - Target.Distances[Segment];
			const double Alpha = FMath::Clamp(Sample.Alpha, 0.0, 1.0);

			FPathBasis Basis;
			Basis.Origin = Sample.Position;
			if (bLevel)
			{
				Basis.Origin.Z = LevelZ;
			}

			double Mitre = 1.0;
			const bool bInside = Sample.Alpha >= 0.0 && Sample.Alpha <= 1.0;
			const bool bAtPoint0 = bInside && Alpha * SegmentLength < 1.e-5;
			const bool bAtPoint1 = bInside && (1.0 - Alpha) * SegmentLength < 1.e-5;
			double Cos0 = 1.0, Cos1 = 1.0;
			const FVector Direction0 = PathPointDirection(Target, Directions, Point0, Cos0);
			const FVector Direction1 = PathPointDirection(Target, Directions, Point1, Cos1);
			if (bAtPoint0 && Hard[Point0])
			{
				Basis.X = Direction0;
				Mitre = 1.0 / FMath::Max(Cos0, 0.25);
			}
			else if (bAtPoint1 && Hard[Point1])
			{
				Basis.X = Direction1;
				Mitre = 1.0 / FMath::Max(Cos1, 0.25);
			}
			else if (!bInside)
			{
				Basis.X = Directions[Segment];
			}
			else
			{
				const FVector From = Hard[Point0] ? Directions[Segment] : Direction0;
				const FVector To = Hard[Point1] ? Directions[Segment] : Direction1;
				Basis.X = FMath::Lerp(From, To, Alpha).GetSafeNormal(UE_DOUBLE_SMALL_NUMBER, Directions[Segment]);
			}

			if (bLevel)
			{
				Basis.Z = FVector::UpVector;
			}
			else
			{
				const FVector Up = FMath::Lerp(Target.PointUps[Point0], Target.PointUps[Point1], Alpha);
				// Straight up or down: the natural up of a path that pitched up from its heading points back along it.
				const FVector Fallback = Target.SegmentHeadings[Segment] * (Basis.X.Z >= 0.0 ? -1.0 : 1.0);
				Basis.Z = PathSquareUp(Basis.X, Up.GetSafeNormal(UE_DOUBLE_SMALL_NUMBER, FVector::UpVector), Fallback);
			}
			Basis.Y = FVector::CrossProduct(Basis.Z, Basis.X) * Mitre;
			return Basis;
		}

		/** The frame a copy placed whole takes: its direction is the chord across the middle half of its stretch. */
		FPathBasis PathAnchorBasis(const FTargetPath& Target, double Anchor, double Span, bool bLevel)
		{
			const FTargetSample Middle = SampleTarget(Target, Anchor);
			FPathBasis Basis = PathBendBasis(Target, Anchor, bLevel, Middle.Position.Z);
			Basis.Origin = Middle.Position;

			double From = Anchor - 0.25 * Span;
			double To = Anchor + 0.25 * Span;
			if (!Target.bClosed)
			{
				From = FMath::Clamp(From, 0.0, Target.Length);
				To = FMath::Clamp(To, 0.0, Target.Length);
			}
			FVector Chord = SampleTarget(Target, To).Position - SampleTarget(Target, From).Position;
			if (bLevel)
			{
				Chord.Z = 0.0;
			}
			if (Chord.SizeSquared() > FMath::Square(1.e-4 * FMath::Max(Span, 1.0)))
			{
				Basis.X = Chord.GetUnsafeNormal();
			}
			else if (!bLevel)
			{
				Basis.X = Target.SegmentDirections[Middle.Segment];
			}
			else
			{
				Basis.X = Target.SegmentHeadings[Middle.Segment];
			}
			const FVector Fallback = Target.SegmentHeadings[Middle.Segment] * (Basis.X.Z >= 0.0 ? -1.0 : 1.0);
			Basis.Z = bLevel ? FVector::UpVector : PathSquareUp(Basis.X, Basis.Z, Fallback);
			Basis.Y = FVector::CrossProduct(Basis.Z, Basis.X);
			return Basis;
		}

		FVector PathBendPosition(const FTargetPath& Target, const FVector& Local, double Anchor, bool bLevel, double LevelZ)
		{
			const FPathBasis Basis = PathBendBasis(Target, Anchor + Local.X, bLevel, LevelZ);
			return Basis.Origin + Basis.Y * Local.Y + Basis.Z * Local.Z;
		}

		/** Target point distances strictly between From and To (From < To), as distances along the unwrapped path. */
		void PathCollectBreaks(const FTargetPath& Target, double From, double To, TArray<double>& OutBreaks, int32 MaxBreaks)
		{
			const int32 NumPoints = Target.Points.Num();
			const TConstArrayView<double> Distances(Target.Distances.GetData(), NumPoints);
			const int64 FirstLap = Target.bClosed ? FMath::FloorToInt64(From / Target.Length) : 0;
			const int64 LastLap = Target.bClosed ? FMath::FloorToInt64(To / Target.Length) : 0;
			for (int64 Lap = FirstLap; Lap <= LastLap && OutBreaks.Num() < MaxBreaks; ++Lap)
			{
				const double Base = Lap * Target.Length;
				for (int32 Index = Algo::UpperBound(Distances, From - Base); Index < NumPoints && OutBreaks.Num() < MaxBreaks; ++Index)
				{
					const double Distance = Distances[Index] + Base;
					if (Distance >= To)
					{
						break;
					}
					if (Distance > From)
					{
						OutBreaks.Add(Distance);
					}
				}
			}
		}

		struct FPathBendContext
		{
			const FTargetPath* Target = nullptr;
			double Anchor = 0.0;
			bool bLevel = false;
			double LevelZ = 0.0;
			double ChordTolerance = 1.0;
			int32 MaxDepth = 6;
			int32 MaxPoints = 0;
			std::atomic<bool>* Stop = nullptr;
		};

		void PathRefineEdge(const FPathBendContext& Bend, const FPCGPathPoint& A, const FPCGPathPoint& B, double T0, double T1,
			const FVector& World0, const FVector& World1, int32 Depth, TArray<FPCGPathPoint>& OutPoints)
		{
			if (Depth >= Bend.MaxDepth || OutPoints.Num() >= Bend.MaxPoints || (Bend.Stop && Bend.Stop->load(std::memory_order_relaxed)))
			{
				return;
			}
			const double Mid = 0.5 * (T0 + T1);
			const FVector LocalMid = FMath::Lerp(A.Transform.GetLocation(), B.Transform.GetLocation(), Mid);
			const FVector WorldMid = PathBendPosition(*Bend.Target, LocalMid, Bend.Anchor, Bend.bLevel, Bend.LevelZ);
			if (FVector::DistSquared(WorldMid, 0.5 * (World0 + World1)) <= FMath::Square(Bend.ChordTolerance))
			{
				return;
			}
			PathRefineEdge(Bend, A, B, T0, Mid, World0, WorldMid, Depth + 1, OutPoints);
			OutPoints.Add(PathLerpPoint(A, B, Mid));
			PathRefineEdge(Bend, A, B, Mid, T1, WorldMid, World1, Depth + 1, OutPoints);
		}

		/** Adds points to a path laid out in its stretch's space, where bending would otherwise cut a corner or a curve. */
		void PathSubdivideForBend(const FPathBendContext& Bend, const FEvaluatedPath& Local, TArray<FPCGPathPoint>& OutPoints)
		{
			const int32 Num = Local.Points.Num();
			const int32 NumEdges = Local.bClosed ? Num : Num - 1;
			OutPoints.Reset(Num);
			TArray<double> Breaks;
			TArray<double> Params;
			for (int32 Index = 0; Index < Num; ++Index)
			{
				const FPCGPathPoint& A = Local.Points[Index];
				OutPoints.Add(A);
				if (Index >= NumEdges)
				{
					break;
				}
				const FPCGPathPoint& B = Local.Points[(Index + 1) % Num];
				const double XA = A.Transform.GetLocation().X;
				const double XB = B.Transform.GetLocation().X;

				Params.Reset();
				Params.Add(0.0);
				if (FMath::Abs(XB - XA) > 1.e-6)
				{
					Breaks.Reset();
					PathCollectBreaks(*Bend.Target, Bend.Anchor + FMath::Min(XA, XB), Bend.Anchor + FMath::Max(XA, XB), Breaks, 4096);
					for (const double Break : Breaks)
					{
						const double T = (Break - Bend.Anchor - XA) / (XB - XA);
						if (T > 1.e-4 && T < 1.0 - 1.e-4)
						{
							Params.Add(T);
						}
					}
					Params.Sort();
				}
				Params.Add(1.0);

				FVector WorldFrom = PathBendPosition(*Bend.Target, A.Transform.GetLocation(), Bend.Anchor, Bend.bLevel, Bend.LevelZ);
				for (int32 Piece = 0; Piece + 1 < Params.Num(); ++Piece)
				{
					const double T0 = Params[Piece];
					const double T1 = Params[Piece + 1];
					if (T1 - T0 < 1.e-9)
					{
						continue;
					}
					const FVector WorldTo = PathBendPosition(*Bend.Target,
						FMath::Lerp(A.Transform.GetLocation(), B.Transform.GetLocation(), T1), Bend.Anchor, Bend.bLevel, Bend.LevelZ);
					PathRefineEdge(Bend, A, B, T0, T1, WorldFrom, WorldTo, 0, OutPoints);
					if (T1 < 1.0 && OutPoints.Num() < Bend.MaxPoints)
					{
						OutPoints.Add(PathLerpPoint(A, B, T1));
					}
					WorldFrom = WorldTo;
				}
			}
		}

		/** Source laid along the target: fitted into its stretch's space by LocalFit, then every point carried onto the path. */
		void PathBend(const FEvaluatedPath& Source, const FShapeSource& Shape, const FPlacement& Placement, const FTargetPath& Target,
			const FAlongPathOptions& Options, std::atomic<bool>& Stop, FEvaluatedPath& OutPath)
		{
			FEvaluatedPath Local;
			TransformPath(Source, Placement.LocalFit, Shape.Carry, /*bWriteFrames=*/false, Local);

			FPathBendContext Bend;
			Bend.Target = &Target;
			Bend.Anchor = Placement.Anchor;
			Bend.bLevel = Options.bFixedZUp;
			Bend.LevelZ = SampleTarget(Target, Placement.Anchor).Position.Z;
			Bend.ChordTolerance = FMath::Max(Options.ChordTolerance, 1.e-3);
			Bend.MaxDepth = FMath::Clamp(Options.MaxSubdivisionDepth, 0, 12);
			Bend.MaxPoints = FMath::Max(Local.Points.Num(), FMath::Min<int64>(static_cast<int64>(Local.Points.Num()) * 256, 4 * 1000 * 1000));
			Bend.Stop = &Stop;

			if (Options.bAllowSubdivision && Local.Points.Num() > 1)
			{
				TArray<FPCGPathPoint> Subdivided;
				PathSubdivideForBend(Bend, Local, Subdivided);
				Local.Points = MoveTemp(Subdivided);
			}

			OutPath.bClosed = Local.bClosed;
			OutPath.bLinear = Local.bLinear;
			OutPath.SourceIndex = Local.SourceIndex;
			OutPath.bIsHole = Local.bIsHole;
			OutPath.ParentIndex = Local.ParentIndex;
			OutPath.Points = MoveTemp(Local.Points);
			for (FPCGPathPoint& Point : OutPath.Points)
			{
				const FVector LocalPosition = Point.Transform.GetLocation();
				const FPathBasis Basis = PathBendBasis(Target, Bend.Anchor + LocalPosition.X, Bend.bLevel, Bend.LevelZ);
				Point.Transform.SetLocation(Basis.Origin + Basis.Y * LocalPosition.Y + Basis.Z * LocalPosition.Z);
				const FVector UnitY = FVector::CrossProduct(Basis.Z, Basis.X);
				const FQuat BasisRotation = FRotationMatrix::MakeFromXZ(Basis.X, Basis.Z).ToQuat();
				Point.Transform.SetRotation(BasisRotation * Point.Transform.GetRotation());
				if (!OutPath.bLinear)
				{
					Point.ArriveTangent = Basis.X * Point.ArriveTangent.X + UnitY * Point.ArriveTangent.Y + Basis.Z * Point.ArriveTangent.Z;
					Point.LeaveTangent = Basis.X * Point.LeaveTangent.X + UnitY * Point.LeaveTangent.Y + Basis.Z * Point.LeaveTangent.Z;
				}
			}
			if (Options.bWriteFrames)
			{
				const FPathBasis AnchorBasis = PathBendBasis(Target, Bend.Anchor, Bend.bLevel, Bend.LevelZ);
				// The shape's own up, carried through the fit, decides which way the frames face.
				const FVector LocalUp = Placement.LocalFit.TransformVector(FVector::UpVector).GetSafeNormal(UE_DOUBLE_SMALL_NUMBER, FVector::UpVector);
				const FVector Up = AnchorBasis.X * LocalUp.X + FVector::CrossProduct(AnchorBasis.Z, AnchorBasis.X) * LocalUp.Y + AnchorBasis.Z * LocalUp.Z;
				TArray<FQuat> Frames;
				ComputeFrames(OutPath.Points, OutPath.bClosed, Up, Frames);
				for (int32 Index = 0; Index < OutPath.Points.Num(); ++Index)
				{
					OutPath.Points[Index].Transform.SetRotation(Frames[Index]);
				}
			}
		}

		/** How far the target runs horizontally over [From, To], measured in eight steps. */
		double PathHorizontalRun(const FTargetPath& Target, double From, double To)
		{
			constexpr int32 Steps = 8;
			double Run = 0.0;
			FVector Previous = SampleTarget(Target, From).Position;
			for (int32 Step = 1; Step <= Steps; ++Step)
			{
				const FVector Next = SampleTarget(Target, FMath::Lerp(From, To, static_cast<double>(Step) / Steps)).Position;
				Run += FVector::Dist2D(Previous, Next);
				Previous = Next;
			}
			return Run;
		}

		bool PathParallelAllowed(bool bAllowParallel, int32 NumJobs, int64 Work)
		{
			return bAllowParallel && NumJobs >= 2 && Work >= MinParallelWork && PCGUtilsParallelInputs::IsEnabledGlobally();
		}

		/** Sizes OutResult.Paths and gives every placement its first slot. False, with an error, when over a budget. */
		bool PathPlanResults(TConstArrayView<FShapeSource> Shapes, int64 MaxTotalPoints, FRunResult& OutResult, int64& OutWork)
		{
			int64 NumResults = 0;
			int64 NumPoints = 0;
			for (FPlacement& Placement : OutResult.Placements)
			{
				const FBatch& Batch = *Shapes[Placement.Shape].Batch;
				Placement.FirstResult = static_cast<int32>(NumResults);
				NumResults += Batch.Paths.Num();
				NumPoints += Batch.NumPoints();
				if (NumResults > MAX_int32 / 2 || NumPoints > MaxTotalPoints)
				{
					OutResult.Errors.Add(FText::Format(LOCTEXT("OverBudget",
						"the settings ask for more than {0} points in all (the limit), reached at placement {1} of {2}. Nothing was made; lower the counts or the shapes' resolution."),
						FText::AsNumber(MaxTotalPoints), FText::AsNumber(&Placement - OutResult.Placements.GetData()), FText::AsNumber(OutResult.Placements.Num())));
					OutResult.Placements.Reset();
					return false;
				}
			}
			OutResult.Paths.SetNum(static_cast<int32>(NumResults));
			OutWork = NumPoints;
			return true;
		}
	}

	void BuildTargetTables(FTargetPath& Target)
	{
		Target.bValid = false;
		Target.Points.Reset(Target.Positions.Num());
		Target.SourceIndices.Reset(Target.Positions.Num());
		for (int32 Index = 0; Index < Target.Positions.Num(); ++Index)
		{
			if (!PathVectorIsFinite(Target.Positions[Index]))
			{
				Target.Error = FText::Format(LOCTEXT("TargetNotFinite", "point {0} has a position that is not a finite number."), FText::AsNumber(Index));
				return;
			}
			if (Target.Points.Num() > 0 && Target.Positions[Index].Equals(Target.Points.Last(), UE_DOUBLE_KINDA_SMALL_NUMBER))
			{
				continue;
			}
			Target.Points.Add(Target.Positions[Index]);
			Target.SourceIndices.Add(Index);
		}
		if (Target.bClosed && Target.Points.Num() > 1 && Target.Points.Last().Equals(Target.Points[0], UE_DOUBLE_KINDA_SMALL_NUMBER))
		{
			Target.Points.Pop();
			Target.SourceIndices.Pop();
		}

		const int32 NumPoints = Target.Points.Num();
		if (NumPoints < 2)
		{
			Target.Error = FText::Format(LOCTEXT("TargetNoLength",
				"it has {0} points and {1} of them in different places, so it has no length to place anything along."),
				FText::AsNumber(Target.Positions.Num()), FText::AsNumber(NumPoints));
			return;
		}

		const int32 NumSegments = Target.bClosed ? NumPoints : NumPoints - 1;
		Target.Distances.SetNumUninitialized(NumSegments + 1);
		Target.SegmentDirections.SetNumUninitialized(NumSegments);
		Target.Distances[0] = 0.0;
		for (int32 Segment = 0; Segment < NumSegments; ++Segment)
		{
			const FVector Delta = Target.Points[(Segment + 1) % NumPoints] - Target.Points[Segment];
			const double SegmentLength = Delta.Size();
			Target.SegmentDirections[Segment] = Delta / SegmentLength;
			Target.Distances[Segment + 1] = Target.Distances[Segment] + SegmentLength;
		}
		Target.Length = Target.Distances[NumSegments];
		if (!FMath::IsFinite(Target.Length) || Target.Length <= UE_DOUBLE_KINDA_SMALL_NUMBER)
		{
			Target.Error = FText::Format(LOCTEXT("TargetBadLength", "its length is {0} cm; it must be a finite number above 0."), FText::AsNumber(Target.Length));
			return;
		}

		Target.PointUps.SetNumUninitialized(NumPoints);
		for (int32 Point = 0; Point < NumPoints; ++Point)
		{
			const int32 Source = Target.SourceIndices[Point];
			Target.PointUps[Point] = Target.Ups.IsValidIndex(Source)
				? Target.Ups[Source].GetSafeNormal(UE_DOUBLE_SMALL_NUMBER, FVector::UpVector) : FVector::UpVector;
		}

		// Headings in path order only, so the result never depends on which thread got here first.
		Target.SegmentHeadings.SetNumUninitialized(NumSegments);
		int32 FirstValid = INDEX_NONE;
		for (int32 Segment = 0; Segment < NumSegments; ++Segment)
		{
			const FVector Flat(Target.SegmentDirections[Segment].X, Target.SegmentDirections[Segment].Y, 0.0);
			if (Flat.SizeSquared() > FMath::Square(PathVerticalTolerance))
			{
				Target.SegmentHeadings[Segment] = Flat.GetUnsafeNormal();
				if (FirstValid == INDEX_NONE)
				{
					FirstValid = Segment;
				}
			}
			else
			{
				Target.SegmentHeadings[Segment] = FirstValid != INDEX_NONE ? Target.SegmentHeadings[Segment - 1] : FVector::ZeroVector;
			}
		}
		Target.bAllVertical = FirstValid == INDEX_NONE;
		for (int32 Segment = 0; Segment < (Target.bAllVertical ? NumSegments : FirstValid); ++Segment)
		{
			Target.SegmentHeadings[Segment] = Target.bAllVertical ? FVector::ForwardVector : Target.SegmentHeadings[FirstValid];
		}

		PathMarkCorners(Target.SegmentDirections, Target.bClosed, NumPoints, Target.HardCorners);
		PathMarkCorners(Target.SegmentHeadings, Target.bClosed, NumPoints, Target.HardHeadingCorners);
		Target.bValid = true;
	}

	FTargetSample SampleTarget(const FTargetPath& Target, double Distance)
	{
		FTargetSample Sample;
		const int32 NumSegments = Target.NumSegments();
		const int32 NumPoints = Target.Points.Num();
		if (Target.bClosed)
		{
			Distance = FMath::Fmod(Distance, Target.Length);
			if (Distance < 0.0)
			{
				Distance += Target.Length;
			}
		}

		int32 Segment = 0;
		if (Distance >= Target.Length)
		{
			Segment = NumSegments - 1;
		}
		else if (Distance > 0.0)
		{
			const TConstArrayView<double> Starts(Target.Distances.GetData(), NumSegments);
			Segment = FMath::Clamp(Algo::UpperBound(Starts, Distance) - 1, 0, NumSegments - 1);
		}
		const double SegmentStart = Target.Distances[Segment];
		const double SegmentLength = Target.Distances[Segment + 1] - SegmentStart;
		Sample.Segment = Segment;
		Sample.Alpha = (Distance - SegmentStart) / SegmentLength;
		Sample.Position = Target.Points[Segment] + Target.SegmentDirections[Segment] * (Distance - SegmentStart);

		const int32 Source0 = Target.SourceIndices[Segment];
		const int32 Source1 = Target.SourceIndices[(Segment + 1) % NumPoints];
		const double Alpha = FMath::Clamp(Sample.Alpha, 0.0, 1.0);
		Sample.Width = Target.Widths.IsValidIndex(Source0) && Target.Widths.IsValidIndex(Source1)
			? FMath::Lerp(Target.Widths[Source0], Target.Widths[Source1], Alpha) : Target.DataWidth;
		Sample.Height = Target.Heights.IsValidIndex(Source0) && Target.Heights.IsValidIndex(Source1)
			? FMath::Lerp(Target.Heights[Source0], Target.Heights[Source1], Alpha) : Target.DataHeight;
		return Sample;
	}

	// ---------------------------------------------------------------------------------------------------------------
	// Placement

	void PrepareShape(FShapeSource& Shape)
	{
		const double Width = Shape.bIgnoreSizeForFitting ? 0.0 : FMath::Max(Shape.Width, 0.0);
		const double Height = Shape.bIgnoreSizeForFitting ? 0.0 : FMath::Max(Shape.Height, 0.0);
		Shape.Envelope = ComputeEnvelope(*Shape.Batch, Width, Height);
		Shape.Carry.bCarry = Width > 0.0 || Height > 0.0;
		Shape.Carry.Width = Width;
		Shape.Carry.Height = Height;
	}

	bool ResolveDistribution(EDistribution Mode, int64 Count, double Distance, bool bFitLength, double Length,
		int32& OutCount, double& OutSpan, double& OutStart, FText& OutError)
	{
		/** Copies of one shape on one path. Far above any real use; keeps every later product inside 64 bits. */
		constexpr int64 MaxCopies = 10 * 1000 * 1000;
		OutCount = 0;
		OutSpan = 0.0;
		OutStart = 0.0;
		if (!FMath::IsFinite(Length) || Length <= 0.0)
		{
			OutError = FText::Format(LOCTEXT("BadLength", "the path's length is {0} cm; it must be a finite number above 0."), FText::AsNumber(Length));
			return false;
		}
		if (Mode == EDistribution::FixedCount)
		{
			if (Count < 1)
			{
				OutError = FText::Format(LOCTEXT("BadCount", "Count is {0}; it must be at least 1."), FText::AsNumber(Count));
				return false;
			}
			if (Count > MaxCopies)
			{
				OutError = FText::Format(LOCTEXT("CountTooLarge", "Count is {0}; the most copies on one path is {1}."), FText::AsNumber(Count), FText::AsNumber(MaxCopies));
				return false;
			}
			OutCount = static_cast<int32>(Count);
			OutSpan = Length / OutCount;
			return true;
		}

		if (!FMath::IsFinite(Distance) || Distance <= 0.0)
		{
			OutError = FText::Format(LOCTEXT("BadDistance", "Distance is {0} cm; it must be a finite number above 0."), FText::AsNumber(Distance));
			return false;
		}
		double Ratio = Length / Distance;
		if (Ratio > static_cast<double>(MaxCopies))
		{
			OutError = FText::Format(LOCTEXT("DistanceTooSmall",
				"Distance is {0} cm on a path {1} cm long, which is {2} copies; the most copies on one path is {3}."),
				FText::AsNumber(Distance), FText::AsNumber(Length), FText::AsNumber(Ratio), FText::AsNumber(MaxCopies));
			return false;
		}
		// 3 x 100 measured as 299.99999999 must still be three copies.
		const double Rounded = FMath::RoundToDouble(Ratio);
		if (FMath::Abs(Ratio - Rounded) <= 1.e-9 * FMath::Max(1.0, Rounded))
		{
			Ratio = Rounded;
		}
		if (bFitLength)
		{
			OutCount = FMath::Max(1, static_cast<int32>(FMath::FloorToDouble(Ratio + 0.5)));
			OutSpan = Length / OutCount;
			OutStart = 0.0;
		}
		else
		{
			OutCount = static_cast<int32>(FMath::FloorToDouble(Ratio));
			OutSpan = Distance;
			OutStart = 0.5 * (Length - OutCount * OutSpan);
		}
		return true;
	}

	bool RunAlongPath(TArrayView<FShapeSource> Shapes, TArrayView<FTargetPath> Targets, TConstArrayView<FTargetAllocation> Allocations,
		const FAlongPathOptions& Options, FRunResult& OutResult, TFunctionRef<bool()> ShouldStop)
	{
		OutResult = FRunResult();
		const int32 NumShapes = Shapes.Num();
		const int32 NumTargets = Targets.Num();
		check(Allocations.Num() == NumTargets);
		for (FShapeSource& Shape : Shapes)
		{
			PrepareShape(Shape);
		}

		// Pass 1, one job per target: lengths, frames and how many copies of each shape it takes.
		struct FAllocation
		{
			int32 Count = 0;
			double Span = 0.0;
			double Start = 0.0;
			FText Error;
		};
		TArray<FAllocation> Allocated;
		Allocated.SetNum(NumTargets * NumShapes);
		int64 TargetWork = 0;
		for (const FTargetPath& Target : Targets)
		{
			TargetWork += Target.Positions.Num();
		}

		double PassStart = FPlatformTime::Seconds();
		OutResult.Stats.TargetJobs = NumTargets;
		OutResult.Stats.bTargetsParallel = PathParallelAllowed(Options.bAllowParallel, NumTargets, TargetWork * 4);
		OutResult.Stats.TargetThreads = PathRunPass(NumTargets, OutResult.Stats.bTargetsParallel, [&](int32 TargetIndex)
		{
			FTargetPath& Target = Targets[TargetIndex];
			BuildTargetTables(Target);
			if (!Target.bValid)
			{
				return;
			}
			for (int32 ShapeIndex = 0; ShapeIndex < NumShapes; ++ShapeIndex)
			{
				FAllocation& Allocation = Allocated[TargetIndex * NumShapes + ShapeIndex];
				ResolveDistribution(Options.Distribution, Allocations[TargetIndex].Count, Allocations[TargetIndex].Distance, Options.bFitTargetLength,
					Target.Length, Allocation.Count, Allocation.Span, Allocation.Start, Allocation.Error);
			}
		});
		OutResult.Stats.TargetSeconds = FPlatformTime::Seconds() - PassStart;
		if (ShouldStop())
		{
			return false;
		}

		// Plan: every placement gets its slot before any is computed. Shape, then target, then copy.
		PassStart = FPlatformTime::Seconds();
		for (int32 TargetIndex = 0; TargetIndex < NumTargets; ++TargetIndex)
		{
			if (!Targets[TargetIndex].bValid)
			{
				OutResult.Errors.Add(FText::Format(LOCTEXT("TargetInvalid", "Target path {0}: {1} It was skipped."),
					FText::AsNumber(TargetIndex), Targets[TargetIndex].Error));
				continue;
			}
			if (Options.bFixedZUp && Targets[TargetIndex].bAllVertical)
			{
				OutResult.Warnings.Add(FText::Format(LOCTEXT("TargetAllVertical",
					"Target path {0} runs straight up or down everywhere, so Fixed Z Up has no heading to take from it; its copies face world +X."),
					FText::AsNumber(TargetIndex)));
			}
		}

		int64 NumPlacements = 0;
		for (int32 ShapeIndex = 0; ShapeIndex < NumShapes; ++ShapeIndex)
		{
			for (int32 TargetIndex = 0; TargetIndex < NumTargets; ++TargetIndex)
			{
				if (!Targets[TargetIndex].bValid)
				{
					continue;
				}
				const FAllocation& Allocation = Allocated[TargetIndex * NumShapes + ShapeIndex];
				if (!Allocation.Error.IsEmpty())
				{
					// The same for every shape: said once.
					if (ShapeIndex == 0)
					{
						OutResult.Errors.Add(FText::Format(LOCTEXT("AllocationFailed", "Target path {0}: {1} It was skipped."),
							FText::AsNumber(TargetIndex), Allocation.Error));
					}
					continue;
				}
				NumPlacements += Allocation.Count;
			}
		}
		constexpr int64 MaxPlacements = 20 * 1000 * 1000;
		if (NumPlacements > MaxPlacements)
		{
			OutResult.Errors.Add(FText::Format(LOCTEXT("TooManyPlacements",
				"the settings ask for {0} copies in all; the limit is {1}. Nothing was made."), FText::AsNumber(NumPlacements), FText::AsNumber(MaxPlacements)));
			return true;
		}

		OutResult.Placements.Reserve(static_cast<int32>(NumPlacements));
		for (int32 ShapeIndex = 0; ShapeIndex < NumShapes; ++ShapeIndex)
		{
			for (int32 TargetIndex = 0; TargetIndex < NumTargets; ++TargetIndex)
			{
				const FAllocation& Allocation = Allocated[TargetIndex * NumShapes + ShapeIndex];
				if (!Targets[TargetIndex].bValid || !Allocation.Error.IsEmpty())
				{
					continue;
				}
				for (int32 Copy = 0; Copy < Allocation.Count; ++Copy)
				{
					FPlacement& Placement = OutResult.Placements.Emplace_GetRef();
					Placement.Shape = ShapeIndex;
					Placement.Target = TargetIndex;
					Placement.Copy = Copy;
					Placement.Span = Allocation.Span;
					Placement.Anchor = Allocation.Start + (Copy + 0.5) * Allocation.Span;
				}
			}
		}

		int64 PathWork = 0;
		if (!PathPlanResults(Shapes, Options.MaxTotalPoints, OutResult, PathWork))
		{
			return true;
		}

		// The fit of each placement, once, shared by every path of its shape.
		OutResult.Stats.PlacementJobs = OutResult.Placements.Num();
		OutResult.Stats.bPlacementsParallel = PathParallelAllowed(Options.bAllowParallel, OutResult.Placements.Num(), static_cast<int64>(OutResult.Placements.Num()) * 64);
		PathRunPass(OutResult.Placements.Num(), OutResult.Stats.bPlacementsParallel, [&](int32 PlacementIndex)
		{
			FPlacement& Placement = OutResult.Placements[PlacementIndex];
			const FShapeSource& Shape = Shapes[Placement.Shape];
			const FTargetPath& Target = Targets[Placement.Target];
			const FTargetSample Middle = SampleTarget(Target, Placement.Anchor);

			// The stretch as a box in its own space: X along the path, Y the target's width, Z its height.
			const FVector HalfSize(0.5 * Placement.Span, 0.5 * FMath::Max(Middle.Width, 0.0), 0.5 * FMath::Max(Middle.Height, 0.0));
			FPCGUtilsFittingDetails Fitting = Shape.Fitting;
			Fitting.Orientation = Options.Orientation;
			if (!ComputeFit(Fitting, FTransform::Identity, FBox(-HalfSize, HalfSize), Shape.Envelope, Placement.LocalFit, Placement.Message))
			{
				return;
			}

			Placement.bBend = Options.bAllowBending;
			if (Placement.bBend && Options.bFixedZUp
				&& PathHorizontalRun(Target, Placement.Anchor - 0.5 * Placement.Span, Placement.Anchor + 0.5 * Placement.Span) < 1.e-3 * Placement.Span)
			{
				Placement.bBend = false;
				Placement.Message = LOCTEXT("BendCollapsed",
					"the path runs straight up or down over this copy's whole stretch, so with Fixed Z Up there is nothing to bend it along; it was placed unbent.");
			}

			const FPathBasis Basis = PathAnchorBasis(Target, Placement.Anchor, Placement.Span, Options.bFixedZUp);
			const FTransform Frame(FRotationMatrix::MakeFromXZ(Basis.X, Basis.Z).ToQuat(), Basis.Origin);
			Placement.Transform = Placement.LocalFit * Frame;
			Placement.bValid = true;
		});
		OutResult.Stats.PlanSeconds = FPlatformTime::Seconds() - PassStart;
		if (ShouldStop())
		{
			return false;
		}

		// Pass 2, one job per path of every copy.
		PassStart = FPlatformTime::Seconds();
		TArray<int32> JobPlacement;
		JobPlacement.SetNumUninitialized(OutResult.Paths.Num());
		for (int32 PlacementIndex = 0; PlacementIndex < OutResult.Placements.Num(); ++PlacementIndex)
		{
			const FPlacement& Placement = OutResult.Placements[PlacementIndex];
			for (int32 Member = 0; Member < Shapes[Placement.Shape].Batch->Paths.Num(); ++Member)
			{
				JobPlacement[Placement.FirstResult + Member] = PlacementIndex;
			}
		}

		std::atomic<bool> Stop{false};
		std::atomic<int64> ProducedPoints{0};
		OutResult.Stats.PathJobs = JobPlacement.Num();
		OutResult.Stats.bPathsParallel = PathParallelAllowed(Options.bAllowParallel, JobPlacement.Num(), PathWork);
		OutResult.Stats.PathThreads = PathRunPass(JobPlacement.Num(), OutResult.Stats.bPathsParallel, [&](int32 Job)
		{
			if (Stop.load(std::memory_order_relaxed))
			{
				return;
			}
			const FPlacement& Placement = OutResult.Placements[JobPlacement[Job]];
			if (!Placement.bValid)
			{
				return;
			}
			const FShapeSource& Shape = Shapes[Placement.Shape];
			const FEvaluatedPath& Source = Shape.Batch->Paths[Job - Placement.FirstResult];
			FEvaluatedPath& Out = OutResult.Paths[Job];
			if (Placement.bBend)
			{
				PathBend(Source, Shape, Placement, Targets[Placement.Target], Options, Stop, Out);
			}
			else
			{
				TransformPath(Source, Placement.Transform, Shape.Carry, Options.bWriteFrames, Out);
			}
			if (ProducedPoints.fetch_add(Out.Points.Num(), std::memory_order_relaxed) + Out.Points.Num() > Options.MaxTotalPoints)
			{
				Stop.store(true, std::memory_order_relaxed);
			}
		});
		OutResult.Stats.PathSeconds = FPlatformTime::Seconds() - PassStart;

		if (Stop.load())
		{
			OutResult.Errors.Add(FText::Format(LOCTEXT("OverBudgetSubdivided",
				"subdivision took the result past {0} points in all (the limit). Nothing was made; raise Chord Tolerance, lower Max Subdivision Depth or the counts."),
				FText::AsNumber(Options.MaxTotalPoints)));
			OutResult.Paths.Reset();
			OutResult.Placements.Reset();
			return true;
		}
		return !ShouldStop();
	}

	bool RunOnSeeds(TArrayView<FShapeSource> Shapes, TConstArrayView<FSeed> Seeds, bool bWriteFrames, bool bAllowParallel,
		int64 MaxTotalPoints, FRunResult& OutResult, TFunctionRef<bool()> ShouldStop)
	{
		OutResult = FRunResult();
		for (FShapeSource& Shape : Shapes)
		{
			PrepareShape(Shape);
		}

		double PassStart = FPlatformTime::Seconds();
		OutResult.Placements.Reserve(Shapes.Num() * Seeds.Num());
		for (int32 ShapeIndex = 0; ShapeIndex < Shapes.Num(); ++ShapeIndex)
		{
			for (int32 SeedIndex = 0; SeedIndex < Seeds.Num(); ++SeedIndex)
			{
				FPlacement& Placement = OutResult.Placements.Emplace_GetRef();
				Placement.Shape = ShapeIndex;
				Placement.Target = Seeds[SeedIndex].Dataset;
				Placement.Copy = SeedIndex;
			}
		}
		int64 PathWork = 0;
		if (!PathPlanResults(Shapes, MaxTotalPoints, OutResult, PathWork))
		{
			return true;
		}

		OutResult.Stats.PlacementJobs = OutResult.Placements.Num();
		OutResult.Stats.bPlacementsParallel = PathParallelAllowed(bAllowParallel, OutResult.Placements.Num(), static_cast<int64>(OutResult.Placements.Num()) * 64);
		PathRunPass(OutResult.Placements.Num(), OutResult.Stats.bPlacementsParallel, [&](int32 PlacementIndex)
		{
			FPlacement& Placement = OutResult.Placements[PlacementIndex];
			const FShapeSource& Shape = Shapes[Placement.Shape];
			const FSeed& Seed = Seeds[Placement.Copy];
			if (Seed.bAuthored)
			{
				Shape.Fitting.ComputeAuthoredTransform(Seed.Transform, Placement.Transform);
				Placement.bValid = true;
				return;
			}
			Placement.bValid = ComputeFit(Shape.Fitting, Seed.Transform, Seed.Bounds, Shape.Envelope, Placement.Transform, Placement.Message);
		});
		OutResult.Stats.PlanSeconds = FPlatformTime::Seconds() - PassStart;
		if (ShouldStop())
		{
			return false;
		}

		PassStart = FPlatformTime::Seconds();
		TArray<int32> JobPlacement;
		JobPlacement.SetNumUninitialized(OutResult.Paths.Num());
		for (int32 PlacementIndex = 0; PlacementIndex < OutResult.Placements.Num(); ++PlacementIndex)
		{
			const FPlacement& Placement = OutResult.Placements[PlacementIndex];
			for (int32 Member = 0; Member < Shapes[Placement.Shape].Batch->Paths.Num(); ++Member)
			{
				JobPlacement[Placement.FirstResult + Member] = PlacementIndex;
			}
		}
		OutResult.Stats.PathJobs = JobPlacement.Num();
		OutResult.Stats.bPathsParallel = PathParallelAllowed(bAllowParallel, JobPlacement.Num(), PathWork);
		OutResult.Stats.PathThreads = PathRunPass(JobPlacement.Num(), OutResult.Stats.bPathsParallel, [&](int32 Job)
		{
			const FPlacement& Placement = OutResult.Placements[JobPlacement[Job]];
			if (!Placement.bValid)
			{
				return;
			}
			const FShapeSource& Shape = Shapes[Placement.Shape];
			// A shape placed as authored is not fitted, so its section keeps its authored size.
			const FSectionCarry Carry = Seeds[Placement.Copy].bAuthored ? FSectionCarry() : Shape.Carry;
			TransformPath(Shape.Batch->Paths[Job - Placement.FirstResult], Placement.Transform, Carry, bWriteFrames, OutResult.Paths[Job]);
		});
		OutResult.Stats.PathSeconds = FPlatformTime::Seconds() - PassStart;
		return !ShouldStop();
	}
}

#undef LOCTEXT_NAMESPACE
