// Copyright Max Harris

#include "Elements/Painters/PCGDynMeshCurvaturePainter.h"
#include "Helpers/PCGUtilsParallelInputs.h"

#include "Async/ParallelFor.h"
#include "Data/PCGDynamicMeshData.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "Elements/Painters/PCGUtilsPainterShorthandHelpers.h"
#include "Elements/Painters/PCGUtilsPainterVertexValues.h"
#include "PCGContext.h"
#include "Serialization/ArchiveCrc32.h"
#include "Utils/PCGLogErrors.h"
#include "VectorUtil.h"

#define LOCTEXT_NAMESPACE "PCGDynMeshCurvaturePainter"

/**
 * The measure. The mean curvature of a triangle mesh sits on its edges: over a region it is the sum of
 * (length of the edge inside the region) x (signed angle between its two faces), the normal cycle measure of
 * Cohen-Steiner and Morvan. Dividing that by the size of the region gives an angle, which is what a user can set a
 * range for: a fold of 90 degrees measures 90 at any subdivision, because splitting the edge or the flat faces next to
 * it adds no angle, and a round bevel narrower than the region measures close to the fold it replaces. The engine's
 * UE::MeshCurvature divides by the area around the vertex instead, so on a sharp edge it grows without limit as the
 * mesh is subdivided; it is not used for that reason.
 *
 * An edge's weight falls from 1 at the vertex to 0 at Radius as 1 - (d / Radius)^2, so the mask fades out smoothly.
 */
namespace PCGUtilsPainterCurvature
{
	using namespace UE::Geometry;

	/** Integral of the weight 1 - |p - Center|^2 / Radius^2 over the part of segment A-B inside the ball. */
	double WeightedLengthInBall(const FVector3d& A, const FVector3d& B, const FVector3d& Center, double Radius)
	{
		FVector3d Along = B - A;
		const double Length = Along.Length();
		if (Length <= UE_DOUBLE_SMALL_NUMBER)
		{
			return 0.0;
		}
		Along /= Length;
		const double RadiusSq = Radius * Radius;
		const double Closest = (Center - A).Dot(Along);
		const double OffsetSq = FMath::Max(0.0, (Center - A).SquaredLength() - Closest * Closest);
		if (OffsetSq >= RadiusSq)
		{
			return 0.0;
		}
		const double Half = FMath::Sqrt(RadiusSq - OffsetSq);
		const double Start = FMath::Max(-Closest, -Half);
		const double End = FMath::Min(Length - Closest, Half);
		if (End <= Start)
		{
			return 0.0;
		}
		return (1.0 - OffsetSq / RadiusSq) * (End - Start)
			- (End * End * End - Start * Start * Start) / (3.0 * RadiusSq);
	}

	/** Integral of the same weight over the part of a triangle inside the ball. */
	double WeightedAreaInBall(const FVector3d (&Corners)[3], const FVector3d& Center, double Radius)
	{
		FVector3d Normal = (Corners[1] - Corners[0]).Cross(Corners[2] - Corners[0]);
		if (!Normal.Normalize())
		{
			return 0.0;
		}
		const double RadiusSq = Radius * Radius;
		const double Height = (Corners[0] - Center).Dot(Normal);
		const double DiscSq = RadiusSq - Height * Height;
		if (DiscSq <= 0.0)
		{
			return 0.0;
		}
		const FVector3d DiscCenter = Center + Normal * Height;
		const double AtCenter = DiscSq / RadiusSq;
		// The integral over a full sector of the disc, per radian.
		const double PerRadian = AtCenter * DiscSq * 0.5 - DiscSq * DiscSq / (4.0 * RadiusSq);

		// Sum of signed wedges from the disc's center, one per triangle side.
		double Sum = 0.0;
		for (int32 Side = 0; Side < 3; ++Side)
		{
			const FVector3d From = Corners[Side] - DiscCenter;
			const FVector3d Along = Corners[(Side + 1) % 3] - Corners[Side];
			const double A = Along.SquaredLength();
			if (A <= UE_DOUBLE_SMALL_NUMBER)
			{
				continue;
			}
			// Where the side enters and leaves the disc; both 0 when it stays outside.
			double Enter = 0.0;
			double Leave = 0.0;
			const double B = From.Dot(Along) / A;
			const double Discriminant = B * B - (From.SquaredLength() - DiscSq) / A;
			if (Discriminant > 0.0)
			{
				const double Root = FMath::Sqrt(Discriminant);
				Enter = FMath::Clamp(-B - Root, 0.0, 1.0);
				Leave = FMath::Clamp(-B + Root, 0.0, 1.0);
			}
			auto Sector = [&](double T0, double T1)
			{
				if (T1 > T0)
				{
					const FVector3d P = From + Along * T0;
					const FVector3d Q = From + Along * T1;
					Sum += PerRadian * FMath::Atan2(P.Cross(Q).Dot(Normal), P.Dot(Q));
				}
			};
			if (Leave > Enter)
			{
				Sector(0.0, Enter);
				const FVector3d P = From + Along * Enter;
				const FVector3d Q = From + Along * Leave;
				const double Cross = P.Cross(Q).Dot(Normal);
				Sum += Cross * AtCenter * 0.5
					- Cross * (P.SquaredLength() + Q.SquaredLength() + P.Dot(Q)) / (12.0 * RadiusSq);
				Sector(Leave, 1.0);
			}
			else
			{
				Sector(0.0, 1.0);
			}
		}
		return FMath::Abs(Sum);
	}

	class FCurvaturePainterOperation final : public FPCGUtilsPainterVertexValuesOperation
	{
	public:
		explicit FCurvaturePainterOperation(const UPCGDynMeshCurvaturePainterFactoryData* InFactory)
			: Factory(InFactory)
		{
		}

		virtual bool Prepare(const FPCGUtilsDynMeshPainterEvaluationContext& InPainterContext) override
		{
			const FDynamicMesh3& Mesh = *InPainterContext.Mesh;

			// Point data (Point | Paint) is vertices without triangles: there is no surface to bend.
			if (!InPainterContext.bIsNativeDynMeshTarget && Mesh.TriangleCount() == 0 && Mesh.VertexCount() > 0)
			{
				PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("NoTriangles",
					"Painter | Curvature needs a target with triangles; this target has {0} vertices and no triangles (point data has no surface)."),
					FText::AsNumber(Mesh.VertexCount())), Context);
				return false;
			}
			double Radius = 0.0;
			if (!ReadLength(Factory->Radius, LOCTEXT("RadiusLabel", "Painter | Curvature: Radius"), false, InPainterContext, Radius))
			{
				return false;
			}

			const TArray<int32> VertexIDs = InitializeValues(Mesh, ToValue(0.0));

			const bool bWorld = Factory->Space == EPCGUtilsDynMeshSpace::World;
			// A mirrored target turns every triangle's winding round, and with it the side its normal is on.
			const double Mirror = bWorld && InPainterContext.LocalToWorld.GetDeterminant() < 0.0 ? -1.0 : 1.0;
			TArray<FVector3d> Positions;
			Positions.SetNumZeroed(Mesh.MaxVertexID());
			ParallelFor(VertexIDs.Num(), [&](int32 Index)
			{
				const int32 VertexID = VertexIDs[Index];
				const FVector3d Local = Mesh.GetVertex(VertexID);
				Positions[VertexID] = bWorld ? FVector3d(InPainterContext.LocalToWorld.TransformPosition(FVector(Local))) : Local;
			});

			// The signed angle between the two faces of every edge, in radians: convex is positive.
			TArray<double> EdgeAngles;
			EdgeAngles.SetNumZeroed(Mesh.MaxEdgeID());
			ParallelFor(Mesh.MaxEdgeID(), [&](int32 EdgeID)
			{
				if (Mesh.IsEdge(EdgeID) && !Mesh.IsBoundaryEdge(EdgeID))
				{
					EdgeAngles[EdgeID] = Mirror * SignedAngle(Mesh, Positions, EdgeID);
				}
			});

			struct FScratch
			{
				TSet<int32> Edges;
				TArray<int32> Triangles;
			};
			TArray<FScratch> Scratches;
			ParallelForWithTaskContext(Scratches, VertexIDs.Num(), [&](FScratch& Scratch, int32 Index)
			{
				const int32 VertexID = VertexIDs[Index];
				Values[VertexID] = ToValue(MeasureVertex(Mesh, Positions, EdgeAngles, VertexID, Radius, Scratch.Edges, Scratch.Triangles));
			});
			return true;
		}

	private:
		static double SignedAngle(const FDynamicMesh3& Mesh, const TArray<FVector3d>& Positions, int32 EdgeID)
		{
			const FIndex2i Triangles = Mesh.GetEdgeT(EdgeID);
			const FIndex2i Opposite = Mesh.GetEdgeOpposingV(EdgeID);
			auto TriangleNormal = [&](int32 TriangleID)
			{
				const FIndex3i Corners = Mesh.GetTriangle(TriangleID);
				return VectorUtil::Normal(Positions[Corners.A], Positions[Corners.B], Positions[Corners.C]);
			};
			const FVector3d NormalA = TriangleNormal(Triangles.A);
			const FVector3d NormalB = TriangleNormal(Triangles.B);
			// A zero-area triangle has no normal, so nothing can be said about a bend at its edges.
			if (NormalA.IsZero() || NormalB.IsZero())
			{
				return 0.0;
			}
			const double Angle = FMath::Atan2(NormalA.Cross(NormalB).Length(), NormalA.Dot(NormalB));
			// Concave when the second face rises above the first. Two faces folded flat onto each other count as convex.
			const FVector3d Across = Positions[Opposite.B] - Positions[Mesh.GetEdgeV(EdgeID).A];
			return NormalA.Dot(Across) > 0.0 ? -Angle : Angle;
		}

		/**
		 * The angle, in radians, the surface turns through around one vertex. Walks out over the surface from the vertex,
		 * crossing only edges that reach into the ball, so the other side of a thin wall is never measured.
		 */
		double MeasureVertex(const FDynamicMesh3& Mesh, const TArray<FVector3d>& Positions, const TArray<double>& EdgeAngles,
			int32 VertexID, double Radius, TSet<int32>& VisitedEdges, TArray<int32>& Triangles) const
		{
			VisitedEdges.Reset();
			Triangles.Reset();
			Mesh.EnumerateVertexTriangles(VertexID, [&Triangles](int32 TriangleID) { Triangles.Add(TriangleID); });

			const FVector3d Center = Positions[VertexID];
			double Bend = 0.0;
			double OpenLength = 0.0;
			for (int32 Next = 0; Next < Triangles.Num(); ++Next)
			{
				const int32 TriangleID = Triangles[Next];
				const FIndex3i Edges = Mesh.GetTriEdges(TriangleID);
				for (int32 Side = 0; Side < 3; ++Side)
				{
					const int32 EdgeID = Edges[Side];
					bool bVisited = false;
					VisitedEdges.Add(EdgeID, &bVisited);
					if (bVisited)
					{
						continue;
					}
					const FIndex2i Ends = Mesh.GetEdgeV(EdgeID);
					const double Length = WeightedLengthInBall(Positions[Ends.A], Positions[Ends.B], Center, Radius);
					if (Length <= 0.0)
					{
						continue;
					}
					const FIndex2i Faces = Mesh.GetEdgeT(EdgeID);
					if (Faces.B == FDynamicMesh3::InvalidID)
					{
						OpenLength += Length;
						continue;
					}
					Bend += Length * EdgeAngles[EdgeID];
					Triangles.Add(Faces.A == TriangleID ? Faces.B : Faces.A);
				}
			}

			if (OpenLength > 0.0 && Bend != 0.0)
			{
				// Part of the ball is past the border. Compare with the surface that is there, so a crease running into
				// the border does not fade. The floor keeps a sliver of surface from being blown up.
				double Area = 0.0;
				Triangles.Sort();
				for (int32 Index = 0; Index < Triangles.Num(); ++Index)
				{
					if (Index == 0 || Triangles[Index] != Triangles[Index - 1])
					{
						const FIndex3i Corners = Mesh.GetTriangle(Triangles[Index]);
						Area += WeightedAreaInBall({Positions[Corners.A], Positions[Corners.B], Positions[Corners.C]}, Center, Radius);
					}
				}
				const double FullDisc = UE_DOUBLE_PI * Radius * Radius * 0.5;
				Bend /= FMath::Clamp(Area / FullDisc, 0.1, 1.0);
			}
			if (Factory->bOpenEdgesAreConvex)
			{
				Bend += OpenLength * UE_DOUBLE_PI;
			}
			// A straight fold through the vertex has this weighted length, so it measures exactly its own angle.
			return Bend / (Radius * 4.0 / 3.0);
		}

		float ToValue(double Radians) const
		{
			const double Degrees = FMath::RadiansToDegrees(FMath::Abs(Radians));
			const double Amount = FMath::Clamp((Degrees - Factory->MinAngle) / (Factory->MaxAngle - Factory->MinAngle), 0.0, 1.0);
			switch (Factory->Output)
			{
			case EPCGUtilsPainterCurvatureOutput::Concave: return static_cast<float>(Radians < 0.0 ? Amount : 0.0);
			case EPCGUtilsPainterCurvatureOutput::Signed: return static_cast<float>(0.5 + (Radians < 0.0 ? -0.5 : 0.5) * Amount);
			case EPCGUtilsPainterCurvatureOutput::Absolute: return static_cast<float>(Amount);
			case EPCGUtilsPainterCurvatureOutput::Convex:
			default: return static_cast<float>(Radians > 0.0 ? Amount : 0.0);
			}
		}

		TObjectPtr<const UPCGDynMeshCurvaturePainterFactoryData> Factory;
	};
}

TSharedPtr<FPCGUtilsDynMeshPainterOperation> UPCGDynMeshCurvaturePainterFactoryData::CreateOperationInternal() const
{
	return MakeShared<PCGUtilsPainterCurvature::FCurvaturePainterOperation>(this);
}

void UPCGDynMeshCurvaturePainterFactoryData::AddToCrc(FArchiveCrc32& Ar, bool bFullDataCrc) const
{
	Super::AddToCrc(Ar, bFullDataCrc);
	if (!bFullDataCrc)
	{
		return;
	}
	uint8 OutputValue = static_cast<uint8>(Output);
	uint8 SpaceValue = static_cast<uint8>(Space);
	double MinValue = MinAngle, MaxValue = MaxAngle;
	bool bOpen = bOpenEdgesAreConvex;
	Ar << OutputValue << SpaceValue << MinValue << MaxValue << bOpen;
	PCGUtilsPainterShorthands::AddToCrc(Ar, Radius, Radius.Constant);
}

#if WITH_EDITOR
FText UPCGDynMeshCurvaturePainterProviderSettings::GetDefaultNodeTitle() const
{
	return LOCTEXT("Title", "Painter | Curvature");
}

FText UPCGDynMeshCurvaturePainterProviderSettings::GetNodeTooltipText() const
{
	return LOCTEXT("Tooltip",
		"Paints each vertex by how far the surface bends within Radius of it. Convex gives exposed edges (edge wear), "
		"Concave gives cavities (dirt), Signed gives both with 0.5 as flat. The result does not depend on how finely the "
		"mesh is divided, but a value needs a vertex to sit on: subdivide large faces so the mask can fade across them.");
}

FString UPCGDynMeshCurvaturePainterProviderSettings::GetAdditionalTitleInformation() const
{
	return FString::Printf(TEXT("%s, %s"),
		*StaticEnum<EPCGUtilsPainterCurvatureOutput>()->GetDisplayNameTextByValue(static_cast<int64>(Output)).ToString(),
		Radius.IsAttribute() ? *Radius.Attribute.ToString() : *FString::SanitizeFloat(Radius.Constant, 0));
}
#endif

FName UPCGDynMeshCurvaturePainterProviderSettings::GetMainOutputPin() const
{
	return PCGUtilsDynMeshPainterConstants::OutputPin;
}

const FPCGDataTypeBaseId& UPCGDynMeshCurvaturePainterProviderSettings::GetFactoryTypeId() const
{
	return FPCGUtilsDynMeshPainterFactoryDataTypeInfo::AsId();
}

UPCGUtilsDynMeshFactoryData* UPCGDynMeshCurvaturePainterProviderSettings::CreateFactory(
	FPCGContext* InContext, UPCGUtilsDynMeshFactoryData* InFactory) const
{
	if (!FMath::IsFinite(MinAngle))
	{
		PCGLog::LogErrorOnGraph(LOCTEXT("NonFiniteMinAngle", "Painter | Curvature: Min Angle is not a finite number."), InContext);
		return nullptr;
	}
	if (!FMath::IsFinite(MaxAngle))
	{
		PCGLog::LogErrorOnGraph(LOCTEXT("NonFiniteMaxAngle", "Painter | Curvature: Max Angle is not a finite number."), InContext);
		return nullptr;
	}
	if (MinAngle < 0.0)
	{
		PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("NegativeMinAngle",
			"Painter | Curvature: Min Angle is {0}; it must be 0 or more."), FText::AsNumber(MinAngle)), InContext);
		return nullptr;
	}
	if (MaxAngle <= MinAngle)
	{
		PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("MaxNotAboveMin",
			"Painter | Curvature: Max Angle ({0}) must be greater than Min Angle ({1})."),
			FText::AsNumber(MaxAngle), FText::AsNumber(MinAngle)), InContext);
		return nullptr;
	}

	UPCGDynMeshCurvaturePainterFactoryData* Factory = InFactory
		? Cast<UPCGDynMeshCurvaturePainterFactoryData>(InFactory)
		: PCGUtilsAsyncObjects::NewObject<UPCGDynMeshCurvaturePainterFactoryData>(InContext);
	if (!Factory)
	{
		return nullptr;
	}
	Factory->Priority = Priority;
	Factory->Output = Output;
	Factory->Radius = Radius;
	Factory->Space = Space;
	Factory->MinAngle = MinAngle;
	Factory->MaxAngle = MaxAngle;
	Factory->bOpenEdgesAreConvex = bOpenEdgesAreConvex;
	return Super::CreateFactory(InContext, Factory);
}

#undef LOCTEXT_NAMESPACE
