// Copyright Max Harris

#pragma once

// DynMesh | Offset Surface on the pieces of a GC: which faces of a piece lie against which other pieces, and what that
// does to how far each face moves (2026-12-21). Private to the node; Docs/PCGUtilsDynMesh/OffsetSurface.md has the rules.

#include "CoreMinimal.h"
#include "Elements/Deform/PCGDynMeshOffsetSurface.h"
#include "Elements/PCGUtilsDynMeshProcessOperation.h"

namespace UE::Geometry { class FDynamicMesh3; }

namespace PCGDynMeshOffsetSurfacePrivate
{
	/** The faces around one vertex group that moves, for Keep Their Planes and for contact seams. */
	struct FOffsetSurfaceRim
	{
		struct FFace
		{
			FVector3d Normal;
			double Angle = 0.0;
			/** Moving faces: how far the face moves along its normal. */
			double Target = 0.0;
		};
		TArray<FFace, TInlineAllocator<8>> Moving;
		TArray<FFace, TInlineAllocator<8>> Kept;
	};

	/** Defined in PCGDynMeshOffsetSurface.cpp. */
	FVector3d OffsetSurfaceMaskedOffset(const FVector3d& Unit, int32 Directions, double Amount, const FVector& Scale);
	double OffsetSurfaceFaceDistance(const FVector3d& Normal, int32 Directions, double Amount, const FVector& Scale);
	FVector3d OffsetSurfaceSolveRim(const FOffsetSurfaceRim& Rim, double ToleranceRadians, double MaxCornerStretch);

	/** What PreparePieceSet worked out for one GC input, read by every piece's Execute. Immutable once made. */
	struct FOffsetSurfacePieceSet final : public FPCGUtilsDynMeshPieceSetContext
	{
		/** A setting was invalid and the error was logged: every piece fails without another message. */
		bool bInvalid = false;
		/** Contacts were computed: one entry per session index. */
		bool bHasContacts = false;
		TArray<FPCGUtilsDynMeshPieceContacts> Contacts;
		/** Each piece's own Amount and Amount Scale, read from its @Data before anything ran. */
		TArray<double> Amounts;
		TArray<FVector> Scales;
		TArray<bool> bRead;
		/** Each piece's name for messages ("bone 12"). */
		TArray<FText> Labels;
	};

	/** How one face of a piece moves, from its contact. */
	enum class EOffsetSurfaceFaceRule : uint8
	{
		/** No contact that changes it: it moves as it would without contacts. */
		Free,
		/** It stays in its plane: against a piece that is not processed, or growth it may not make. */
		Fixed,
		/** It moves, but by Target rather than the node's own distance. */
		Held,
	};

	struct FOffsetSurfaceFaceRules
	{
		/** By triangle ID. Empty: no face has a contact that changes it. */
		TArray<EOffsetSurfaceFaceRule> Rules;
		TArray<double> Targets;
		bool bAnyChanged = false;
	};

	/** The values the face rule reads for one piece, resolved by Execute. */
	struct FOffsetSurfaceContactInputs
	{
		const FOffsetSurfacePieceSet* PieceSet = nullptr;
		int32 PieceIndex = INDEX_NONE;
		int32 Directions = 0;
		double Amount = 0.0;
		FVector Scale = FVector::OneVector;
		bool bHoldUnselected = true;
		bool bAllowOverlap = false;
		EPCGUtilsDynMeshOffsetNeighbourGrowth NeighbourGrowth = EPCGUtilsDynMeshOffsetNeighbourGrowth::SameAsThisPiece;
	};

	/** The rule for every face of the piece's working mesh. */
	void OffsetSurfaceComputeFaceRules(const UE::Geometry::FDynamicMesh3& Mesh, const FOffsetSurfaceContactInputs& Inputs,
		FOffsetSurfaceFaceRules& Out);

	/**
	 * Vertex Normals mode at a seam: Offset with the parts along the fixed (and held) face normals taken out, then each held
	 * plane's own distance added back. Normals are grouped into planes within ToleranceRadians.
	 */
	FVector3d OffsetSurfaceBlockVertexNormal(const FVector3d& Offset, const FOffsetSurfaceRim& Rim, double ToleranceRadians);
}
