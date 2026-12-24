// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "DynamicMesh/MeshNormals.h"
#include "Helpers/PCGHelpers.h"
#include "VectorUtil.h"

/**
 * What Painter | Ambient Occlusion and Painter | Thickness share around the ray queries themselves, which are
 * PCGUtilsDynMeshOcclusion::FOccluderSet (also behind Select | By Mesh Occlusion).
 */
namespace PCGUtilsPainterRayCasting
{
	/**
	 * One unit normal per vertex ID, in the mesh's own space: the average of a hard edge's split normals, or the
	 * per-vertex normal, or the normal of the surrounding triangles when the mesh stores none.
	 */
	inline TArray<FVector3d> VertexNormals(const UE::Geometry::FDynamicMesh3& Mesh)
	{
		using namespace UE::Geometry;
		TArray<FVector3d> Normals;
		if (Mesh.HasAttributes() && Mesh.Attributes()->PrimaryNormals() && Mesh.Attributes()->PrimaryNormals()->ElementCount() > 0)
		{
			FMeshNormals FromOverlay(&Mesh);
			FromOverlay.GetVertexNormalsFromOverlayNormals(FMeshNormals::ECombineSplitNormalsMethod::Average);
			Normals = FromOverlay.GetNormals();
		}
		Normals.SetNumZeroed(Mesh.MaxVertexID());
		for (const int32 VertexID : Mesh.VertexIndicesItr())
		{
			FVector3d& Normal = Normals[VertexID];
			if (!Normal.ContainsNaN() && Normal.Normalize())
			{
				continue;
			}
			Normal = Mesh.HasVertexNormals() ? FVector3d(Mesh.GetVertexNormal(VertexID)) : FVector3d::Zero();
			if (!Normal.Normalize())
			{
				Normal = FMeshNormals::ComputeVertexNormal(Mesh, VertexID);
				if (!Normal.Normalize())
				{
					Normal = FVector3d::UnitZ();
				}
			}
		}
		return Normals;
	}

	/**
	 * Turns a ray pattern made around +Z to point along Axis, spun by an amount drawn from Seed and the vertex's local
	 * position. The spin breaks up the banding one fixed pattern gives. The position (not the vertex ID) picks it, so
	 * two vertices in one place, as at a split seam, get the same value.
	 */
	struct FPatternFrame
	{
		FPatternFrame(const FVector3d& InAxis, int32 Seed, const FVector3d& LocalPosition)
			: Axis(InAxis)
		{
			FVector3d PerpX, PerpY;
			UE::Geometry::VectorUtil::MakePerpVectors(Axis, PerpX, PerpY);
			const FRandomStream Stream(PCGHelpers::ComputeSeed(Seed, PCGHelpers::ComputeSeedFromPosition(FVector(LocalPosition * 100.0))));
			const double Spin = Stream.FRand() * UE_DOUBLE_TWO_PI;
			X = PerpX * FMath::Cos(Spin) + PerpY * FMath::Sin(Spin);
			Y = PerpY * FMath::Cos(Spin) - PerpX * FMath::Sin(Spin);
		}

		FVector3d Direction(const FVector3d& Pattern) const
		{
			FVector3d Result = X * Pattern.X + Y * Pattern.Y + Axis * Pattern.Z;
			Result.Normalize();
			return Result;
		}

		FVector3d Axis;
		FVector3d X;
		FVector3d Y;
	};
}
