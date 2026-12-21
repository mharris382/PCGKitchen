// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"

#include "PCGUtilsPlanarFitting.generated.h"

class FArchiveCrc32;

/**
 * Planar fitting: where a plane, or a pair of planes, sits along one axis of some reference geometry.
 *
 * Builder fitting places a volume in a volume, and Bounds Placement places a whole frame. A plane needs less: moving an
 * infinite plane sideways changes nothing, so once its axis and its distance along that axis are known it is placed.
 * These settings give that distance the same way on every node that uses them - Painter | Linear Gradient, Selector |
 * By Plane, DynMesh | Planar Cut and Plane Slice, Fracture | Planar and Point | Plane Layers - so the same
 * numbers put a gradient, a selection and a cut in the same place.
 *
 * With the reference projected onto the normalized Axis N, L its lowest and H its highest projection and S = H - L:
 *
 *     start        = L + Start.Fraction * S + Start.Offset
 *     end relative = L + End.Fraction   * S + End.Offset
 *     end fixed    = start + End.Length
 *
 * Offsets are signed and never clamped to the reference. A relative End stays put when Start moves; a Fixed Length End
 * moves with it, keeping the band's thickness. End below Start is allowed: the range runs the other way.
 */

/** How the End of a planar range is given. */
UENUM(BlueprintType)
enum class EPCGUtilsPlanarEndMode : uint8
{
	/** End is a Fraction of the reference plus an Offset, as Start is. It stays where it is when Start moves. */
	Relative,
	/** End is Length cm past Start. Moving Start moves the whole band and keeps its thickness. */
	FixedLength UMETA(DisplayName="Fixed Length")
};

/** A distance along the axis: a fraction of the reference's length along it, plus a signed offset in cm. */
USTRUCT(BlueprintType)
struct PCGKITCHENCORE_API FPCGUtilsPlanarDistance
{
	GENERATED_BODY()

	/**
	 * Where along the reference: 0 is its low end along Axis, 1 its high end and 0.5 the middle. Values below 0 or above
	 * 1 are allowed and reach past the reference.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable, UIMin="0", UIMax="1"))
	double Fraction = 0.0;

	/** Signed distance added after Fraction, in cm along Axis. Not clamped to the reference. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable, Units="cm"))
	double Offset = 0.0;
};

/** The far end of a planar range. */
USTRUCT(BlueprintType)
struct PCGKITCHENCORE_API FPCGUtilsPlanarEnd
{
	GENERATED_BODY()

	/** Relative: a Fraction of the reference plus an Offset. Fixed Length: Length cm past Start. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	EPCGUtilsPlanarEndMode Mode = EPCGUtilsPlanarEndMode::Relative;

	/** Where along the reference: 0 its low end along Axis, 1 its high end. Values outside 0 to 1 are allowed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings",
		meta=(PCG_Overridable, UIMin="0", UIMax="1", EditCondition="Mode == EPCGUtilsPlanarEndMode::Relative", EditConditionHides))
	double Fraction = 1.0;

	/** Signed distance added after Fraction, in cm along Axis. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings",
		meta=(PCG_Overridable, Units="cm", EditCondition="Mode == EPCGUtilsPlanarEndMode::Relative", EditConditionHides))
	double Offset = 0.0;

	/** Distance from Start to End along Axis, in cm. Negative runs the range the other way. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings",
		meta=(PCG_Overridable, Units="cm", EditCondition="Mode == EPCGUtilsPlanarEndMode::FixedLength", EditConditionHides))
	double Length = 100.0;
};

/** One plane along an axis of the reference: its normal (Axis) and where it sits (Start). */
USTRUCT(BlueprintType)
struct PCGKITCHENCORE_API FPCGUtilsPlanarPlacementDetails
{
	GENERATED_BODY()

	/** The plane's normal, in the node's coordinate space. Normalized; it must not be zero. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	FVector Axis = FVector::UpVector;

	/** Where the plane sits along Axis: Fraction 0 is the reference's low end, 1 its high end, plus Offset in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	FPCGUtilsPlanarDistance Start;

	void AddToCrc(FArchiveCrc32& Ar) const;
};

/** A directed interval along an axis of the reference: from Start to End. */
USTRUCT(BlueprintType)
struct PCGKITCHENCORE_API FPCGUtilsPlanarRangeDetails
{
	GENERATED_BODY()

	/** The direction the range runs, in the node's coordinate space. Normalized; it must not be zero. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	FVector Axis = FVector::UpVector;

	/** Where the range starts: Fraction 0 is the reference's low end along Axis, 1 its high end, plus Offset in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	FPCGUtilsPlanarDistance Start;

	/** Where the range ends: relative to the reference like Start, or a fixed length past Start. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	FPCGUtilsPlanarEnd End;

	void AddToCrc(FArchiveCrc32& Ar) const;
};

namespace PCGUtilsPlanarFitting
{
	/** Where reference geometry starts and ends along an axis: its lowest and highest projection. */
	struct FSpan
	{
		double Low = 0.0;
		double High = 0.0;
		bool bValid = false;

		double Size() const { return High - Low; }
		void Add(double Value)
		{
			Low = bValid ? FMath::Min(Low, Value) : Value;
			High = bValid ? FMath::Max(High, Value) : Value;
			bValid = true;
		}
	};

	/** Axis normalized into OutNormal. False, and OutNormal unchanged, when Axis has no direction. */
	PCGKITCHENCORE_API bool NormalizeAxis(const FVector& Axis, FVector& OutNormal);

	/** The span of a box's eight corners along Normal: the box's full extent. Invalid when the box is. */
	PCGKITCHENCORE_API FSpan ProjectBox(const FBox& Box, const FVector& Normal);

	/** The span of the positions along Normal. Tighter than their box's on a diagonal axis. Invalid when empty. */
	PCGKITCHENCORE_API FSpan ProjectPoints(TConstArrayView<FVector> Positions, const FVector& Normal);

	/** L + Fraction * S + Offset. */
	PCGKITCHENCORE_API double ResolveDistance(const FSpan& Span, const FPCGUtilsPlanarDistance& Distance);

	/** Start and End of a range on Span, End fixed or relative as End.Mode says. */
	PCGKITCHENCORE_API void ResolveRange(const FSpan& Span, const FPCGUtilsPlanarDistance& Start, const FPCGUtilsPlanarEnd& End,
		double& OutStart, double& OutEnd);

	/** The distance of plane Index of Count planes from Start to End, both included: Start alone when Count is 1. */
	PCGKITCHENCORE_API double Interpolate(double Start, double End, int32 Index, int32 Count);

	/** The interpolation fraction of plane Index of Count: Index / (Count - 1), and 0 for a single plane. */
	PCGKITCHENCORE_API double LayerFraction(int32 Index, int32 Count);

	/**
	 * A plane's frame: local Z along Normal, the origin on the line through Through parallel to Normal, at Distance along
	 * Normal (measured from the space's origin, as the span is). Local X is stable: the space's X axis made perpendicular
	 * to Normal, or its Y axis when Normal is X. A plane along Z is the identity rotation.
	 */
	PCGKITCHENCORE_API FTransform MakePlaneFrame(const FVector& Normal, double Distance, const FVector& Through);

	/** False, with OutError naming AxisName and its value, when Axis has no direction. */
	PCGKITCHENCORE_API bool ValidateAxis(const FVector& Axis, const FText& AxisName, FText& OutError);

	/** False, with OutError, when Span is invalid: the reference had no geometry to measure. */
	PCGKITCHENCORE_API bool ValidateSpan(const FSpan& Span, const FText& ReferenceName, FText& OutError);

	/** False, with OutError giving both values, when Start and End are the same: the range has no thickness. */
	PCGKITCHENCORE_API bool ValidateRange(double Start, double End, FText& OutError);
}
