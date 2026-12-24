// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"
#include "Data/PCGPathPoint.h"
#include "Details/PCGUtilsFittingDetails.h"

/**
 * Paths as plain values, and everything Path | Create and Path | Create Along Path do to them before any PCG data is
 * made: frames, the bounds a set of paths fits by, the fit itself, sampling a target path by distance, bending and the
 * parallel placement passes. No UObject is read or made here, so all of it is safe on worker threads and can be tested
 * without a graph.
 *
 * Axes of a path frame: X along the path, Y across it (width), Z up from it (height). Y = Z x X, as in every Unreal
 * rotation.
 */
namespace PCGUtilsPaths
{
	/** One path, in the space of whatever holds it. */
	struct FEvaluatedPath
	{
		TArray<FPCGPathPoint> Points;
		bool bClosed = false;
		/** False when the points carry curve tangents that mean something (a curve-fitted image outline). */
		bool bLinear = true;
		/** This path's place in the shape that made it: the value written as the path index. */
		int32 SourceIndex = 0;
		/** True for the boundary of a hole in another path of the same shape. */
		bool bIsHole = false;
		/** SourceIndex of the path this one is a hole of, or an island inside; INDEX_NONE for an outermost path. */
		int32 ParentIndex = INDEX_NONE;
	};

	/** Every path of one shape, in one shared space. They are placed together and never joined to each other. */
	struct FBatch
	{
		TArray<FEvaluatedPath> Paths;
		/** True when the shape is a set of paths by nature (a braid, an image), even when it happens to hold one. Decides whether a path index is written. */
		bool bMultiPath = false;

		int32 NumPoints() const;
	};

	/** A path through Positions with identity rotations, the given density and colour. */
	PCGKITCHEN_API FEvaluatedPath MakeLinearPath(TConstArrayView<FVector> Positions, bool bClosed, int32 SourceIndex, float Density = 1.f, const FVector4& Color = FVector4(1, 1, 1, 1));

	/**
	 * Makes a batch usable: drops a closed path's last point when it repeats the first, and points that repeat the one
	 * before. False, naming the path, when a position is not finite or a path is left with too few points (3 closed,
	 * 2 open).
	 */
	PCGKITCHEN_API bool SanitizeBatch(FBatch& InOutBatch, FText& OutError);

	/** Hash of every position, tangent and flag, for change detection. */
	PCGKITCHEN_API uint32 HashBatch(const FBatch& Batch);

	/**
	 * One frame per point by parallel transport: X follows the path, Z starts as close to PreferredUp as the first
	 * direction allows (world X when the path starts straight along PreferredUp) and is then carried along with the
	 * least possible twist. On a closed path the roll left over at the seam is spread evenly, so the last frame meets the
	 * first.
	 */
	PCGKITCHEN_API void ComputeFrames(TConstArrayView<FPCGPathPoint> Points, bool bClosed, const FVector& PreferredUp, TArray<FQuat>& OutFrames);

	/**
	 * Bounds of every path in the batch. With a Width or Height above 0 each point also counts the four corners of its
	 * section, P +- Y * Width / 2 +- Z * Height / 2, with the point's own Y and Z scale applied once. This is the box of a
	 * rectangular section; a profile that sticks out further, or a mitred corner, is not covered.
	 */
	PCGKITCHEN_API FBox ComputeEnvelope(const FBatch& Batch, double Width, double Height);

	/** A source axis at or below this size (cm) is flat: it takes no part in a fit and cannot be scaled into thickness. */
	inline constexpr double FlatTolerance = 1.e-4;

	/**
	 * The existing box fit (orientation, padding, scale to fit, justification, local transform) for paths. Differences
	 * from fitting a mesh, all about flat shapes: an Envelope axis within FlatTolerance is treated as exactly flat, so
	 * Fill leaves it flat and Min, Max and Average ignore it. False, saying which axis and value, when padding is larger
	 * than the target, the orientation is invalid, or a fit would squash a shape with size onto a target without any.
	 */
	PCGKITCHEN_API bool ComputeFit(const FPCGUtilsFittingDetails& Fitting, const FTransform& Seed, const FBox& SeedBounds,
		const FBox& Envelope, FTransform& OutTransform, FText& OutError);

	/** How a path's section size follows a fit. */
	struct FSectionCarry
	{
		/** Off: point scale is left alone (a fit of the centre line only). On: point Y and Z scale take the section's fitted size. */
		bool bCarry = false;
		double Width = 0.0;
		double Height = 0.0;
	};

	/**
	 * Source placed by Transform. Positions are transformed as positions and tangents as directions with length. With
	 * bWriteFrames each point's rotation is its path frame, rebuilt after the transform so it stays square under uneven
	 * scale and mirroring; without, the rotation is the transform's applied to the point's own. Point scale: see
	 * FSectionCarry. Under uneven scale a section becomes a parallelogram, which two numbers cannot hold: the scale
	 * written is the smallest that covers it on each axis.
	 */
	PCGKITCHEN_API void TransformPath(const FEvaluatedPath& Source, const FTransform& Transform, const FSectionCarry& Carry,
		bool bWriteFrames, FEvaluatedPath& OutPath);

	// ---------------------------------------------------------------------------------------------------------------
	// Target paths

	/** A target path: what Path | Create Along Path places copies along. Filled in two steps, see the members. */
	struct FTargetPath
	{
		// Step 1, by whoever reads the PCG data (game or PCG thread): the path as a polyline.
		TArray<FVector> Positions;
		/** Up direction per point (the point's own Z axis). Empty: world up everywhere. */
		TArray<FVector> Ups;
		/** Per-point width and height (cm). Empty: use DataWidth / DataHeight. */
		TArray<double> Widths;
		TArray<double> Heights;
		double DataWidth = 0.0;
		double DataHeight = 0.0;
		bool bClosed = false;

		// Step 2, BuildTargetTables (any thread): zero-length segments removed, lengths and frames.
		/** Positions with repeats removed. */
		TArray<FVector> Points;
		/** Index into Positions of each Points entry. */
		TArray<int32> SourceIndices;
		/** Distance along the path of each Points entry; one more entry than Points on a closed path, the whole length. */
		TArray<double> Distances;
		/** Unit direction of each segment. A closed path has as many segments as points. */
		TArray<FVector> SegmentDirections;
		/** Unit up per point, square to nothing in particular: made square to the direction where it is used. */
		TArray<FVector> PointUps;
		/** Unit horizontal direction of each segment; a vertical segment takes the one before it (or the first valid one after). */
		TArray<FVector> SegmentHeadings;
		/** Per point: the path turns here by more than the hard corner angle, so the two sides keep their own directions. */
		TArray<bool> HardCorners;
		TArray<bool> HardHeadingCorners;
		double Length = 0.0;
		/** True when no segment has a horizontal direction: Fixed Z Up then heads along world X. */
		bool bAllVertical = false;
		bool bValid = false;
		FText Error;

		int32 NumSegments() const { return SegmentDirections.Num(); }
	};

	/** Step 2 of FTargetPath. Leaves bValid false, with Error, when the path has no length. */
	PCGKITCHEN_API void BuildTargetTables(FTargetPath& InOutTarget);

	/** A place on a target path. */
	struct FTargetSample
	{
		FVector Position = FVector::ZeroVector;
		int32 Segment = 0;
		/** 0 to 1 along Segment. */
		double Alpha = 0.0;
		double Width = 0.0;
		double Height = 0.0;
	};

	/** The place Distance along the path. A closed path wraps; an open one runs on straight past its ends. */
	PCGKITCHEN_API FTargetSample SampleTarget(const FTargetPath& Target, double Distance);

	// ---------------------------------------------------------------------------------------------------------------
	// Placement

	/** One shape to place: a batch with the settings that decide its fit. All pointers must outlive the run. */
	struct FShapeSource
	{
		const FBatch* Batch = nullptr;
		FPCGUtilsFittingDetails Fitting;
		/** Enabled path width and height (cm); 0 when the shape does not set one. */
		double Width = 0.0;
		double Height = 0.0;
		/** Fit the centre line only: Width and Height take no part in the bounds and are not scaled. */
		bool bIgnoreSizeForFitting = false;
		/** Bounds the shape is fitted by: ComputeEnvelope with or without the section. Filled by PrepareShape. */
		FBox Envelope = FBox(ForceInit);
		FSectionCarry Carry;
	};

	/** Fills Envelope and Carry from the other members. */
	PCGKITCHEN_API void PrepareShape(FShapeSource& InOutShape);

	enum class EDistribution : uint8 { FixedCount, FixedDistance };

	/**
	 * How many copies fit on a path of Length and how long each one's stretch of path is. Fixed Count: Count equal
	 * stretches. Fixed Distance with bFitLength: the whole number of stretches nearest Length / Distance (at least 1),
	 * resized to use the whole path. Without: as many whole Distance stretches as fit, centred, which can be none.
	 * A ratio within rounding error of a whole number counts as that number. False, with the reason, on a bad value.
	 */
	PCGKITCHEN_API bool ResolveDistribution(EDistribution Mode, int64 Count, double Distance, bool bFitLength, double Length,
		int32& OutCount, double& OutSpan, double& OutStart, FText& OutError);

	struct FAlongPathOptions
	{
		EDistribution Distribution = EDistribution::FixedCount;
		bool bFitTargetLength = true;
		FPCGUtilsFittingOrientation Orientation;
		bool bFixedZUp = false;
		bool bAllowBending = false;
		bool bAllowSubdivision = false;
		/** Subdivision: a bent edge is split while its middle is further than this (cm) from the bent curve. */
		double ChordTolerance = 1.0;
		/** Subdivision: most times one edge is halved. */
		int32 MaxSubdivisionDepth = 6;
		bool bWriteFrames = true;
		/** Most points all results together may have. */
		int64 MaxTotalPoints = 20 * 1000 * 1000;
		bool bAllowParallel = true;
	};

	/** Per target: the count and distance its copies use (already read from the node or the target's @Data). */
	struct FTargetAllocation
	{
		int64 Count = 1;
		double Distance = 100.0;
	};

	/** One copy of one shape on one target. */
	struct FPlacement
	{
		int32 Shape = INDEX_NONE;
		int32 Target = INDEX_NONE;
		/** Target dataset and point (Path | Create), or copy index along the target (Path | Create Along Path). */
		int32 Copy = INDEX_NONE;
		/** Distance along the target of the middle of this copy's stretch, and the stretch's length. */
		double Anchor = 0.0;
		double Span = 0.0;
		/** Shape space to world, for a copy placed whole. */
		FTransform Transform = FTransform::Identity;
		/** Shape space to the stretch's own space (X along it, from its middle), for a bent copy. */
		FTransform LocalFit = FTransform::Identity;
		bool bBend = false;
		bool bValid = false;
		/** Why bValid is false, or a warning about a valid placement. */
		FText Message;
		/** First result slot of this placement; it has one slot per path of its shape, in path order. */
		int32 FirstResult = INDEX_NONE;
	};

	/** What a run did, for tests and for timing a graph. */
	struct FRunStats
	{
		int32 TargetJobs = 0;
		int32 PlacementJobs = 0;
		int32 PathJobs = 0;
		bool bTargetsParallel = false;
		bool bPlacementsParallel = false;
		bool bPathsParallel = false;
		/** Distinct threads that ran at least one job of the pass. */
		int32 TargetThreads = 0;
		int32 PathThreads = 0;
		double TargetSeconds = 0.0;
		double PlanSeconds = 0.0;
		double PathSeconds = 0.0;
	};

	struct FRunResult
	{
		TArray<FPlacement> Placements;
		/** One per (placement, path of its shape), in placement order then path order. Empty Points: not produced. */
		TArray<FEvaluatedPath> Paths;
		/** Problems that stopped a whole target or the whole run, in stable order. */
		TArray<FText> Errors;
		TArray<FText> Warnings;
		FRunStats Stats;
	};

	/**
	 * Path | Create Along Path, without the PCG data: places every shape along every target. Order of the result: shape,
	 * then target, then copy, then path. Targets must have had BuildTargetTables skipped: this runs it, one job per
	 * target. Allocations has one entry per target. ShouldStop is polled between jobs; a stopped run returns false.
	 */
	PCGKITCHEN_API bool RunAlongPath(TArrayView<FShapeSource> Shapes, TArrayView<FTargetPath> Targets, TConstArrayView<FTargetAllocation> Allocations,
		const FAlongPathOptions& Options, FRunResult& OutResult, TFunctionRef<bool()> ShouldStop);

	/** A seed for Path | Create: where and how big. */
	struct FSeed
	{
		FTransform Transform = FTransform::Identity;
		FBox Bounds = FBox(FVector(-50.0), FVector(50.0));
		/** True for the single placement of a node with nothing connected to Targets: the shape as authored, at Transform. */
		bool bAuthored = false;
		int32 Dataset = 0;
		int32 Point = 0;
	};

	/** Path | Create, without the PCG data: every shape fitted to every seed. Order: shape, then seed, then path. */
	PCGKITCHEN_API bool RunOnSeeds(TArrayView<FShapeSource> Shapes, TConstArrayView<FSeed> Seeds, bool bWriteFrames, bool bAllowParallel,
		int64 MaxTotalPoints, FRunResult& OutResult, TFunctionRef<bool()> ShouldStop);

	/** Smallest amount of work (source points times copies) worth sending to other threads. */
	inline constexpr int64 MinParallelWork = 2048;
}
