// Copyright Max Harris

#include "Types/PCGUtilsBuilderFittingSettings.h"

#include "Serialization/ArchiveCrc32.h"

FVector FPCGUtilsPaddingOverride::Apply(const FVector& Current) const
{
	if (!bEnabled)
	{
		return Current;
	}
	FVector Result = Current;
	for (int32 Axis = 0; Axis < 3; ++Axis)
	{
		if (!PCGUtilsBuilderFitting::HasAxis(Axes, Axis))
		{
			continue;
		}
		switch (Operation)
		{
		case EPCGUtilsPaddingOperation::Add: Result[Axis] = Current[Axis] + Padding[Axis]; break;
		case EPCGUtilsPaddingOperation::Subtract: Result[Axis] = Current[Axis] - Padding[Axis]; break;
		case EPCGUtilsPaddingOperation::Multiply: Result[Axis] = Current[Axis] * Padding[Axis]; break;
		case EPCGUtilsPaddingOperation::Set:
		default: Result[Axis] = Padding[Axis]; break;
		}
	}
	return Result;
}

FPCGUtilsPaddingOverride FPCGUtilsPaddingOverride::MakeSet(const bool bInEnabled, const FVector& InPadding)
{
	FPCGUtilsPaddingOverride Result;
	Result.bEnabled = bInEnabled;
	Result.Padding = InPadding;
	return Result;
}

void FPCGUtilsPaddingOverride::AddToCrc(FArchiveCrc32& Ar) const
{
	bool Enabled = bEnabled;
	uint8 Op = static_cast<uint8>(Operation);
	FVector Value = Padding;
	int32 Mask = Axes;
	Ar << Enabled << Op << Value << Mask;
}

FPCGUtilsOptionalFittingSettings FPCGUtilsOptionalFittingSettings::MakeAll()
{
	FPCGUtilsOptionalFittingSettings Result;
	Result.bEnabled = true;
	return Result;
}

bool FPCGUtilsOptionalFittingSettings::AppliesEverything() const
{
	using namespace PCGUtilsBuilderFitting;
	return bEnabled && (ScaleToFitAxes & AllAxes) == AllAxes && (AlignmentAxes & AllAxes) == AllAxes && bApplyPaddingMin && bApplyPaddingMax;
}

FPCGUtilsFittingDetails FPCGUtilsOptionalFittingSettings::Mask(const FPCGUtilsFittingDetails& Fitting) const
{
	using namespace PCGUtilsBuilderFitting;
	FPCGUtilsFittingDetails Result = Fitting;
	const int32 ScaleAxes = bEnabled ? ScaleToFitAxes : 0;
	const int32 JustifyAxes = bEnabled ? AlignmentAxes : 0;

	FPCGUtilsScaleToFitDetails& Scale = Result.ScaleToFit;
	if (Scale.ScaleToFitMode != EPCGUtilsFitMode::None && (ScaleAxes & AllAxes) != AllAxes)
	{
		if (Scale.ScaleToFitMode == EPCGUtilsFitMode::Uniform)
		{
			// Individual with every axis on the uniform strategy is the same fit: Min, Max and Average are taken over all
			// three axes either way, and Fill is per axis in both.
			Scale.ScaleToFitMode = EPCGUtilsFitMode::Individual;
			Scale.ScaleToFitX = Scale.ScaleToFitY = Scale.ScaleToFitZ = Scale.ScaleToFit;
		}
		EPCGUtilsScaleToFit* const PerAxis[3] = { &Scale.ScaleToFitX, &Scale.ScaleToFitY, &Scale.ScaleToFitZ };
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			if (!HasAxis(ScaleAxes, Axis))
			{
				*PerAxis[Axis] = EPCGUtilsScaleToFit::None;
			}
		}
	}

	FPCGUtilsJustificationDetails& Justify = Result.Justification;
	Justify.bDoJustifyX &= HasAxis(JustifyAxes, 0);
	Justify.bDoJustifyY &= HasAxis(JustifyAxes, 1);
	Justify.bDoJustifyZ &= HasAxis(JustifyAxes, 2);

	if (!bEnabled || !bApplyPaddingMin)
	{
		Result.PaddingMin = FVector::ZeroVector;
	}
	if (!bEnabled || !bApplyPaddingMax)
	{
		Result.PaddingMax = FVector::ZeroVector;
	}
	return Result;
}

void FPCGUtilsOptionalFittingSettings::AddToCrc(FArchiveCrc32& Ar) const
{
	bool Enabled = bEnabled, PadMin = bApplyPaddingMin, PadMax = bApplyPaddingMax;
	int32 Scale = ScaleToFitAxes, Align = AlignmentAxes;
	Ar << Enabled << Scale << Align << PadMin << PadMax;
}

FPCGUtilsRefitSettings::FPCGUtilsRefitSettings()
{
	// Nothing is overridden by default, including every Justify axis.
	Justification.bDoJustifyX = Justification.bDoJustifyY = Justification.bDoJustifyZ = false;
}

void FPCGUtilsRefitSettings::AddToCrc(FArchiveCrc32& Ar) const
{
	bool OverrideScale = bOverrideScaleToFit, OverrideJustify = bOverrideJustification;
	Ar << OverrideScale << OverrideJustify;
	FPCGUtilsScaleToFitDetails ScaleCopy = ScaleToFit;
	FPCGUtilsScaleToFitDetails::StaticStruct()->SerializeItem(Ar, &ScaleCopy, nullptr);
	FPCGUtilsJustificationDetails JustifyCopy = Justification;
	FPCGUtilsJustificationDetails::StaticStruct()->SerializeItem(Ar, &JustifyCopy, nullptr);
	PaddingMin.AddToCrc(Ar);
	PaddingMax.AddToCrc(Ar);
}
