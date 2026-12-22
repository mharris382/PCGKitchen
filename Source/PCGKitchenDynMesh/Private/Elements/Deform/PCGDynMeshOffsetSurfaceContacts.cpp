// Copyright Max Harris

#include "Elements/Deform/PCGDynMeshOffsetSurfaceContacts.h"

#include "Data/PCGDynamicMeshData.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "PCGContext.h"
#include "Utils/PCGLogErrors.h"
#include "PCGUtilsDynMesh.h"

#define LOCTEXT_NAMESPACE "PCGDynMeshOffsetSurface"

namespace PCGDynMeshOffsetContactsInfo
{
	/** What the chosen settings did, as they should: the output log, never the graph (warnings are for real problems). */
	inline void Log(const FText& Message, FPCGContext*) { UE_LOG(LogPCGUtilsDynMesh, Log, TEXT("%s"), *Message.ToString()); }
}

namespace PCGDynMeshOffsetSurfacePrivate
{
	void OffsetSurfaceComputeFaceRules(const UE::Geometry::FDynamicMesh3& Mesh, const FOffsetSurfaceContactInputs& Inputs,
		FOffsetSurfaceFaceRules& Out)
	{
		Out = FOffsetSurfaceFaceRules();
		const FOffsetSurfacePieceSet* Set = Inputs.PieceSet;
		if (!Set || !Set->bHasContacts || !Set->Contacts.IsValidIndex(Inputs.PieceIndex))
		{
			return;
		}
		const FPCGUtilsDynMeshPieceContacts& Contacts = Set->Contacts[Inputs.PieceIndex];
		Out.Rules.Init(EOffsetSurfaceFaceRule::Free, Mesh.MaxTriangleID());
		Out.Targets.Init(0.0, Mesh.MaxTriangleID());
		for (const int32 TriangleID : Mesh.TriangleIndicesItr())
		{
			const EPCGUtilsDynMeshPieceFaceContact Contact = Contacts.Faces.IsValidIndex(TriangleID)
				? Contacts.Faces[TriangleID] : EPCGUtilsDynMeshPieceFaceContact::None;
			if (Contact == EPCGUtilsDynMeshPieceFaceContact::None || Contact == EPCGUtilsDynMeshPieceFaceContact::Exposed)
			{
				continue;
			}
			if (Contact == EPCGUtilsDynMeshPieceFaceContact::Other && Inputs.bHoldUnselected)
			{
				// Any covering sample from a piece that is not processed holds the face.
				Out.Rules[TriangleID] = EOffsetSurfaceFaceRule::Fixed;
				Out.bAnyChanged = true;
				continue;
			}
			const FVector3d Normal = Mesh.GetTriNormal(TriangleID);
			if (Normal.SquaredLength() < 0.5) { continue; }
			const double Distance = OffsetSurfaceFaceDistance(Normal, Inputs.Directions, Inputs.Amount, Inputs.Scale);
			if (Inputs.bAllowOverlap || Distance <= 0.0)
			{
				continue; // Shrinking, or overlap allowed: the face moves its own distance.
			}

			// Growth into the piece lying against this face: only into the room that piece leaves.
			double NeighbourDistance = 0.0; // A piece this run does not process does not move.
			if (Contact == EPCGUtilsDynMeshPieceFaceContact::Session)
			{
				double NeighbourAmount = Inputs.Amount;
				FVector NeighbourScale = Inputs.Scale;
				const int32 Neighbour = Contacts.Neighbour.IsValidIndex(TriangleID) ? Contacts.Neighbour[TriangleID] : INDEX_NONE;
				if (Inputs.NeighbourGrowth == EPCGUtilsDynMeshOffsetNeighbourGrowth::NeighbourAmount
					&& Set->bRead.IsValidIndex(Neighbour) && Set->bRead[Neighbour])
				{
					NeighbourAmount = Set->Amounts[Neighbour];
					NeighbourScale = Set->Scales[Neighbour];
				}
				NeighbourDistance = OffsetSurfaceFaceDistance(-Normal, Inputs.Directions, NeighbourAmount, NeighbourScale);
			}
			const double Target = FMath::Min(Distance, FMath::Max(0.0, -NeighbourDistance));
			if (Target == Distance)
			{
				continue;
			}
			Out.Rules[TriangleID] = Target <= 0.0 ? EOffsetSurfaceFaceRule::Fixed : EOffsetSurfaceFaceRule::Held;
			Out.Targets[TriangleID] = FMath::Max(0.0, Target);
			Out.bAnyChanged = true;
		}
		if (!Out.bAnyChanged)
		{
			Out.Rules.Reset();
			Out.Targets.Reset();
		}
	}

	FVector3d OffsetSurfaceBlockVertexNormal(const FVector3d& Offset, const FOffsetSurfaceRim& Rim, double ToleranceRadians)
	{
		struct FPlane
		{
			FVector3d Normal = FVector3d::Zero();
			double Angle = 0.0;
			double Target = 0.0;
			bool bHeld = false;
		};
		TArray<FPlane, TInlineAllocator<8>> Planes;
		const double CosTolerance = FMath::Cos(ToleranceRadians);
		auto AddFace = [&](const FOffsetSurfaceRim::FFace& Face, bool bHeld)
		{
			FPlane* Plane = Planes.FindByPredicate([&](const FPlane& Other)
			{
				return Other.bHeld == bHeld && Other.Normal.GetSafeNormal().Dot(Face.Normal) >= CosTolerance;
			});
			if (!Plane) { Plane = &Planes.AddDefaulted_GetRef(); Plane->bHeld = bHeld; }
			Plane->Normal += Face.Normal * Face.Angle;
			Plane->Angle += Face.Angle;
			Plane->Target += Face.Target * Face.Angle;
		};
		for (const FOffsetSurfaceRim::FFace& Face : Rim.Kept) { AddFace(Face, false); }
		for (const FOffsetSurfaceRim::FFace& Face : Rim.Moving) { AddFace(Face, true); }
		Planes.StableSort([](const FPlane& A, const FPlane& B) { return A.Angle > B.Angle; });

		FVector3d Result = Offset;
		TArray<FVector3d, TInlineAllocator<3>> Basis;
		const double SinTolerance = FMath::Sin(ToleranceRadians);
		for (const FPlane& Plane : Planes)
		{
			FVector3d Rest = Plane.Normal.GetSafeNormal();
			for (const FVector3d& Direction : Basis) { Rest -= Direction * Rest.Dot(Direction); }
			if (Basis.Num() < 3 && Rest.Length() > SinTolerance && Rest.Normalize()) { Basis.Add(Rest); }
		}
		for (const FVector3d& Direction : Basis) { Result -= Direction * Result.Dot(Direction); }
		for (const FPlane& Plane : Planes)
		{
			if (Plane.bHeld && Plane.Angle > 0.0)
			{
				Result += Plane.Normal.GetSafeNormal() * (Plane.Target / Plane.Angle);
			}
		}
		return Result;
	}
}

bool FPCGUtilsDynMeshOffsetSurfaceOperation::WantsPieceContacts(TConstArrayView<FPCGUtilsDynMeshPiece> Pieces,
	bool bHasPieceSelectors, FPCGUtilsDynMeshPieceContactRequest& OutRequest) const
{
	// Invalid tolerances are reported by PreparePieceSet; nothing is asked with them.
	if (!(ContactDistanceTolerance >= 0.0) || !FMath::IsFinite(ContactDistanceTolerance)
		|| !(ContactNormalTolerance >= 0.0 && ContactNormalTolerance <= 90.0)
		|| !(ContactCoverageThreshold >= 0.0 && ContactCoverageThreshold <= 1.0))
	{
		return false;
	}
	bool bWant = PieceContacts == EPCGUtilsDynMeshOffsetPieceContacts::HoldUnselected && bHasPieceSelectors;
	if (!bWant && !bAllowPieceOverlap)
	{
		// Growth that must not reach into neighbours needs to know where they are.
		for (const FPCGUtilsDynMeshPiece& Piece : Pieces)
		{
			double Value = 0.0;
			FText Ignored;
			if (Piece.MeshData && Amount.TryReadDataValue(Piece.MeshData, Value, Ignored, FText::GetEmpty(), 0) && Value > 0.0)
			{
				bWant = true;
				break;
			}
		}
	}
	if (bWant)
	{
		OutRequest.DistanceTolerance = ContactDistanceTolerance;
		OutRequest.NormalToleranceDegrees = ContactNormalTolerance;
		OutRequest.CoverageThreshold = ContactCoverageThreshold;
	}
	return bWant;
}

TSharedPtr<const FPCGUtilsDynMeshPieceSetContext> FPCGUtilsDynMeshOffsetSurfaceOperation::PreparePieceSet(FPCGContext* Context,
	int32 InputIndex, TConstArrayView<FPCGUtilsDynMeshPiece> Pieces, const TArray<FPCGUtilsDynMeshPieceContacts>* Contacts,
	bool bContactsUnavailable) const
{
	using namespace PCGDynMeshOffsetSurfacePrivate;
	const TSharedRef<FOffsetSurfacePieceSet> Set = MakeShared<FOffsetSurfacePieceSet>();

	// Each tolerance on its own, so the message names the one that is wrong.
	auto Invalid = [&](const FText& Message)
	{
		PCGLog::LogErrorOnGraph(Message, Context);
		Set->bInvalid = true;
	};
	if (!(ContactDistanceTolerance >= 0.0) || !FMath::IsFinite(ContactDistanceTolerance))
	{
		Invalid(FText::Format(LOCTEXT("ContactDistanceRange",
			"Offset Surface (input {0}): Contact Distance Tolerance is {1}; it must be 0 or more and finite."),
			FText::AsNumber(InputIndex), FText::FromString(FString::SanitizeFloat(ContactDistanceTolerance))));
	}
	if (!(ContactNormalTolerance >= 0.0 && ContactNormalTolerance <= 90.0))
	{
		Invalid(FText::Format(LOCTEXT("ContactNormalRange",
			"Offset Surface (input {0}): Contact Normal Tolerance is {1}; it must be from 0 to 90 degrees."),
			FText::AsNumber(InputIndex), FText::FromString(FString::SanitizeFloat(ContactNormalTolerance))));
	}
	if (!(ContactCoverageThreshold >= 0.0 && ContactCoverageThreshold <= 1.0))
	{
		Invalid(FText::Format(LOCTEXT("ContactCoverageRange",
			"Offset Surface (input {0}): Contact Coverage Threshold is {1}; it must be from 0 to 1."),
			FText::AsNumber(InputIndex), FText::FromString(FString::SanitizeFloat(ContactCoverageThreshold))));
	}
	// The limit's own settings, checked once for the whole input rather than once per piece.
	if (Limit == EPCGUtilsDynMeshOffsetLimit::Clamp && !(MinEdgeDistance >= 0.0 && FMath::IsFinite(MinEdgeDistance)))
	{
		Invalid(FText::Format(LOCTEXT("MinEdgeDistanceRangePieces",
			"Offset Surface (input {0}): Min Edge Distance is {1}; with Limit Clamp it must be 0 or more and finite."),
			FText::AsNumber(InputIndex), FText::FromString(FString::SanitizeFloat(MinEdgeDistance))));
	}
	if (Limit == EPCGUtilsDynMeshOffsetLimit::Weld && !(MinIslandSize >= 0.0 && FMath::IsFinite(MinIslandSize)))
	{
		Invalid(FText::Format(LOCTEXT("MinIslandSizeRangePieces",
			"Offset Surface (input {0}): Min Island Size is {1}; with Limit Weld it must be 0 or more and finite."),
			FText::AsNumber(InputIndex), FText::FromString(FString::SanitizeFloat(MinIslandSize))));
	}
	if (Set->bInvalid)
	{
		return Set;
	}
	Set->Labels.Reserve(Pieces.Num());
	for (const FPCGUtilsDynMeshPiece& Piece : Pieces) { Set->Labels.Add(Piece.Label); }

	// The amounts every piece will use, read once before anything moves, so a piece reads its neighbour's intent and
	// never its neighbour's result.
	Set->Amounts.Init(0.0, Pieces.Num());
	Set->Scales.Init(FVector::OneVector, Pieces.Num());
	Set->bRead.Init(false, Pieces.Num());
	int32 NumUnread = 0;
	int32 FirstUnread = INDEX_NONE;
	bool bAnyPositive = false;
	for (int32 Index = 0; Index < Pieces.Num(); ++Index)
	{
		FText Ignored;
		const UPCGDynamicMeshData* Data = Pieces[Index].MeshData;
		const bool bRead = Data
			&& Amount.TryReadDataValue(Data, Set->Amounts[Index], Ignored, FText::GetEmpty(), InputIndex)
			&& AmountScale.TryReadDataValue(Data, Set->Scales[Index], Ignored, FText::GetEmpty(), InputIndex)
			&& FMath::IsFinite(Set->Amounts[Index]) && !Set->Scales[Index].ContainsNaN();
		Set->bRead[Index] = bRead;
		bAnyPositive |= bRead && Set->Amounts[Index] > 0.0;
		if (!bRead && NumUnread++ == 0) { FirstUnread = Index; }
	}

	if (Contacts)
	{
		Set->bHasContacts = true;
		Set->Contacts = *Contacts;
	}
	else if (bContactsUnavailable)
	{
		{
			// Asked for, but this data cannot say which pieces touch.
			PCGDynMeshOffsetContactsInfo::Log(FText::Format(LOCTEXT("NoContacts",
				"Offset Surface (input {0}): Piece Contacts is Hold Unselected or Allow Piece Overlap is off, but this data cannot report which pieces lie against each other; every face moves."),
				FText::AsNumber(InputIndex)), Context);
		}
	}

	if (Set->bHasContacts && !bAllowPieceOverlap && NeighbourGrowth == EPCGUtilsDynMeshOffsetNeighbourGrowth::NeighbourAmount && NumUnread > 0)
	{
		PCGLog::LogWarningOnGraph(FText::Format(LOCTEXT("NeighbourUnread",
			"Offset Surface (input {0}): Neighbour Growth is Neighbour Amount, but Amount or Amount Scale could not be read on {1} ({2} {2}|plural(one=piece,other=pieces) in all); its neighbours assume it grows by their own Amount."),
			FText::AsNumber(InputIndex), Pieces[FirstUnread].Label, NumUnread), Context);
	}
	return Set;
}

#undef LOCTEXT_NAMESPACE
