// Copyright Max Harris

#include "Details/PCGUtilsPlanarFitting.h"

#include "Serialization/ArchiveCrc32.h"

#define LOCTEXT_NAMESPACE "PCGUtilsPlanarFitting"

namespace
{
	void AddDistanceToCrc(FArchiveCrc32& Ar, const FPCGUtilsPlanarDistance& Distance)
	{
		double Fraction = Distance.Fraction;
		double Offset = Distance.Offset;
		Ar << Fraction << Offset;
	}
}

void FPCGUtilsPlanarPlacementDetails::AddToCrc(FArchiveCrc32& Ar) const
{
	FVector LocalAxis = Axis;
	Ar << LocalAxis;
	AddDistanceToCrc(Ar, Start);
}

void FPCGUtilsPlanarRangeDetails::AddToCrc(FArchiveCrc32& Ar) const
{
	FVector LocalAxis = Axis;
	Ar << LocalAxis;
	AddDistanceToCrc(Ar, Start);
	uint8 Mode = static_cast<uint8>(End.Mode);
	double Fraction = End.Fraction;
	double Offset = End.Offset;
	double Length = End.Length;
	Ar << Mode << Fraction << Offset << Length;
}

namespace PCGUtilsPlanarFitting
{
	bool NormalizeAxis(const FVector& Axis, FVector& OutNormal)
	{
		const FVector Normal = Axis.GetSafeNormal(UE_DOUBLE_SMALL_NUMBER, FVector::ZeroVector);
		if (Normal.IsZero())
		{
			return false;
		}
		OutNormal = Normal;
		return true;
	}

	FSpan ProjectBox(const FBox& Box, const FVector& Normal)
	{
		FSpan Span;
		if (!Box.IsValid)
		{
			return Span;
		}
		// The centre's projection plus or minus the extent's reach along Normal: the same as projecting all eight corners.
		const double Centre = FVector::DotProduct(Box.GetCenter(), Normal);
		const FVector Extent = Box.GetExtent();
		const double Reach = FMath::Abs(Extent.X * Normal.X) + FMath::Abs(Extent.Y * Normal.Y) + FMath::Abs(Extent.Z * Normal.Z);
		Span.Add(Centre - Reach);
		Span.Add(Centre + Reach);
		return Span;
	}

	FSpan ProjectPoints(TConstArrayView<FVector> Positions, const FVector& Normal)
	{
		FSpan Span;
		for (const FVector& Position : Positions)
		{
			Span.Add(FVector::DotProduct(Position, Normal));
		}
		return Span;
	}

	double ResolveDistance(const FSpan& Span, const FPCGUtilsPlanarDistance& Distance)
	{
		return Span.Low + Distance.Fraction * Span.Size() + Distance.Offset;
	}

	void ResolveRange(const FSpan& Span, const FPCGUtilsPlanarDistance& Start, const FPCGUtilsPlanarEnd& End,
		double& OutStart, double& OutEnd)
	{
		OutStart = ResolveDistance(Span, Start);
		OutEnd = End.Mode == EPCGUtilsPlanarEndMode::FixedLength
			? OutStart + End.Length
			: Span.Low + End.Fraction * Span.Size() + End.Offset;
	}

	double LayerFraction(int32 Index, int32 Count)
	{
		return Count > 1 ? static_cast<double>(Index) / static_cast<double>(Count - 1) : 0.0;
	}

	double Interpolate(double Start, double End, int32 Index, int32 Count)
	{
		return FMath::Lerp(Start, End, LayerFraction(Index, Count));
	}

	FTransform MakePlaneFrame(const FVector& Normal, double Distance, const FVector& Through)
	{
		const FVector Reference = FMath::Abs(Normal.X) < 0.999 ? FVector::XAxisVector : FVector::YAxisVector;
		const FQuat Rotation = FRotationMatrix::MakeFromZX(Normal, Reference).ToQuat();
		const FVector Origin = Through + Normal * (Distance - FVector::DotProduct(Through, Normal));
		return FTransform(Rotation, Origin);
	}

	bool ValidateAxis(const FVector& Axis, const FText& AxisName, FText& OutError)
	{
		FVector Unused;
		if (NormalizeAxis(Axis, Unused))
		{
			return true;
		}
		OutError = FText::Format(LOCTEXT("ZeroAxis", "{0} is ({1}, {2}, {3}); it must have a direction."), AxisName,
			FText::AsNumber(Axis.X), FText::AsNumber(Axis.Y), FText::AsNumber(Axis.Z));
		return false;
	}

	bool ValidateSpan(const FSpan& Span, const FText& ReferenceName, FText& OutError)
	{
		if (Span.bValid)
		{
			return true;
		}
		OutError = FText::Format(LOCTEXT("NoReference", "{0} has no geometry to measure along the axis (empty or invalid bounds)."),
			ReferenceName);
		return false;
	}

	bool ValidateRange(double Start, double End, FText& OutError)
	{
		if (!FMath::IsNearlyEqual(Start, End, UE_DOUBLE_KINDA_SMALL_NUMBER))
		{
			return true;
		}
		OutError = FText::Format(LOCTEXT("CollapsedRange",
			"Start and End both resolve to {0} cm along the axis; the range has no thickness. Move End, or give Fixed Length a "
			"Length other than 0."), FText::AsNumber(Start));
		return false;
	}
}

#undef LOCTEXT_NAMESPACE
