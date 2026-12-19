// Copyright Max Harris

#include "Elements/PCGImagePrimitive.h"

#include "ConstrainedDelaunay2.h"
#include "Curve/GeneralPolygon2.h"
#include "Curve/PolygonIntersectionUtils.h"
#include "Curve/PolygonOffsetUtils.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "DynamicMesh/MeshTransforms.h"
#include "DynamicMeshEditor.h"
#include "Elements/Creation/PrimitiveBuilder/PCGStaticMeshPrimitive.h"
#include "Engine/Texture.h"
#include "Helpers/PCGUtilsParallelInputs.h"
#include "PCGContext.h"
#include "UDynamicMesh.h"
#include "Utils/PCGLogErrors.h"
#include "Vectorization/PCGUtilsImagePaths.h"

#define LOCTEXT_NAMESPACE "PCGImagePrimitive"

namespace PCGUtilsImagePrimitive
{
	using namespace UE::Geometry;

	/** Every outer boundary with its holes, in local centimetres. Overlaps and self-crossings are resolved. */
	TArray<FGeneralPolygon2d> MakePolygons(const FPCGUtilsImageTrace& Trace, const FPCGUtilsImageShapeOptions& Options)
	{
		auto ToPolygon = [&Trace, &Options](const FPCGUtilsVectorPath& Path)
		{
			FPolygon2d Polygon;
			for (const FVector2D& Pixel : PCGUtilsImagePaths::Flatten(Path, Options.CurveSteps))
			{
				const FVector Local = PCGUtilsImagePaths::PixelToLocal(Pixel, Trace.Size, Options.ImageWidth);
				Polygon.AppendVertex(FVector2d(Local.X, Local.Y));
			}
			return Polygon;
		};

		TArray<FGeneralPolygon2d> Shapes;
		TMap<int32, int32> ShapeOfPath;
		for (int32 Index = 0; Index < Trace.Paths.Num(); ++Index)
		{
			const FPCGUtilsVectorPath& Path = Trace.Paths[Index];
			if (!Path.bIsHole && Path.bClosed && Path.Points.Num() >= 3)
			{
				FPolygon2d Outer = ToPolygon(Path);
				if (Outer.IsClockwise()) { Outer.Reverse(); }
				ShapeOfPath.Add(Index, Shapes.Emplace(MoveTemp(Outer)));
			}
		}
		for (const FPCGUtilsVectorPath& Path : Trace.Paths)
		{
			const int32* Shape = Path.bIsHole && Path.Points.Num() >= 3 ? ShapeOfPath.Find(Path.ParentIndex) : nullptr;
			if (Shape)
			{
				FPolygon2d Hole = ToPolygon(Path);
				if (!Hole.IsClockwise()) { Hole.Reverse(); }
				Shapes[*Shape].AddHole(MoveTemp(Hole), /*bCheckContainment=*/false, /*bCheckOrientation=*/false);
			}
		}
		TArray<FGeneralPolygon2d> Result;
		PolygonsUnion(Shapes, Result, /*bCopyInputOnFailure=*/true);
		return Result;
	}

	TArray<FGeneralPolygon2d> Offset(const TArray<FGeneralPolygon2d>& Polygons, double Distance)
	{
		TArray<FGeneralPolygon2d> Result;
		// Nothing left after shrinking is a valid answer, not a failure.
		PolygonsOffset(Distance, Polygons, Result, /*bCopyInputOnFailure=*/false, /*MiterLimit=*/2.0,
			EPolygonOffsetJoinType::Miter, EPolygonOffsetEndType::Polygon);
		return Result;
	}

	TArray<FGeneralPolygon2d> MakeRing(const TArray<FGeneralPolygon2d>& Polygons, const FPCGUtilsImageShapeOptions& Options)
	{
		const double Outward = Options.RingSide == EPCGUtilsImageRingSide::Inside ? 0.0
			: Options.RingSide == EPCGUtilsImageRingSide::Outside ? Options.RingWidth : Options.RingWidth * 0.5;
		const double Inward = Options.RingWidth - Outward;
		const TArray<FGeneralPolygon2d> Outer = Outward > 0.0 ? Offset(Polygons, Outward) : Polygons;
		const TArray<FGeneralPolygon2d> Inner = Inward > 0.0 ? Offset(Polygons, -Inward) : Polygons;
		if (Inner.IsEmpty())
		{
			return Outer;
		}
		TArray<FGeneralPolygon2d> Ring;
		PolygonsDifference(Outer, Inner, Ring);
		return Ring;
	}

	TSharedPtr<const FDynamicMesh3> BuildMesh(const FPCGUtilsImageTrace& Trace, const FPCGUtilsImageShapeOptions& Options, FText& OutError)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(PCGUtilsImagePrimitive::BuildMesh);
		if (Trace.Paths.IsEmpty())
		{
			OutError = LOCTEXT("NoShapes", "it has no shape to trace with these Sampling and Vectorize settings");
			return nullptr;
		}
		TArray<FGeneralPolygon2d> Polygons = MakePolygons(Trace, Options);
		if (Options.Shape == EPCGUtilsImageBuilderShape::Ring)
		{
			Polygons = MakeRing(Polygons, Options);
		}

		TSharedPtr<FDynamicMesh3> Mesh = MakeShared<FDynamicMesh3>();
		Mesh->EnableTriangleGroups();
		Mesh->EnableAttributes();
		FDynamicMeshNormalOverlay* Normals = Mesh->Attributes()->PrimaryNormals();
		FDynamicMeshUVOverlay* UVs = Mesh->Attributes()->PrimaryUV();
		const double ImageHeight = Options.ImageWidth * Trace.Size.Y / Trace.Size.X;
		int32 NumFailed = 0;
		int32 Group = 0;
		for (const FGeneralPolygon2d& Polygon : Polygons)
		{
			FConstrainedDelaunay2d Triangulator;
			Triangulator.Add(Polygon);
			if (!Triangulator.Triangulate())
			{
				++NumFailed;
			}
			if (Triangulator.Triangles.IsEmpty())
			{
				continue;
			}
			++Group;
			// Only vertices a triangle uses; vertex, normal and UV share one index.
			TMap<int32, int32> MeshVertex;
			auto Vertex = [&](int32 Index)
			{
				if (const int32* Found = MeshVertex.Find(Index)) { return *Found; }
				const FVector2d Point = Triangulator.Vertices[Index];
				const int32 VertexID = Mesh->AppendVertex(FVector3d(Point.X, Point.Y, 0.0));
				Normals->AppendElement(FVector3f::UnitZ());
				UVs->AppendElement(FVector2f(Point.Y / Options.ImageWidth + 0.5, 0.5 - Point.X / ImageHeight));
				return MeshVertex.Add(Index, VertexID);
			};
			for (const FIndex3i& Triangle : Triangulator.Triangles)
			{
				const FIndex3i Ids(Vertex(Triangle.A), Vertex(Triangle.B), Vertex(Triangle.C));
				const int32 TriangleID = Mesh->AppendTriangle(Ids, Group);
				if (TriangleID >= 0)
				{
					Normals->SetTriangle(TriangleID, Ids);
					UVs->SetTriangle(TriangleID, Ids);
				}
			}
		}
		if (Mesh->TriangleCount() == 0)
		{
			OutError = NumFailed > 0
				? FText::Format(LOCTEXT("TriangulationFailed", "{0} of its {1} traced shapes could not be triangulated"), FText::AsNumber(NumFailed), FText::AsNumber(Polygons.Num()))
				: LOCTEXT("NoTriangles", "its traced shapes enclose no area");
			return nullptr;
		}
		return Mesh;
	}
}

void UPCGCreatePrimitiveImageSettings::AppendPrimitive(UDynamicMesh* TargetMesh, const FTransform& Transform) const
{
	using namespace UE::Geometry;
	if (!TargetMesh)
	{
		return;
	}
	TSharedPtr<const FDynamicMesh3> Source = Mesh;
	if (!Source && IsInGameThread())
	{
		FText Error;
		if (UTexture* Texture = Cast<UTexture>(Image.TryLoad()))
		{
			if (const TSharedPtr<const FPCGUtilsImageTrace> Trace = PCGUtilsImagePaths::FindOrTrace(Texture, Sampling, Vectorization, Error))
			{
				Source = PCGUtilsImagePrimitive::BuildMesh(*Trace, ShapeOptions, Error);
			}
		}
	}
	if (!Source)
	{
		return;
	}

	// The same steps as Geometry Script's ApplyPrimitiveOptionsToMesh (file-static there): transform, PolyGroup mode,
	// flip, material ID, then append.
	FDynamicMesh3 Result(*Source);
	MeshTransforms::ApplyTransform(Result, (FTransformSRT3d)Transform, true);
	if (PrimitiveOptions.PolygroupMode == EGeometryScriptPrimitivePolygroupMode::SingleGroup)
	{
		for (const int32 TriangleID : Result.TriangleIndicesItr())
		{
			Result.SetTriangleGroup(TriangleID, 0);
		}
	}
	if (PrimitiveOptions.bFlipOrientation)
	{
		Result.ReverseOrientation(true);
		FDynamicMeshNormalOverlay* Normals = Result.Attributes()->PrimaryNormals();
		for (const int32 ElementID : Normals->ElementIndicesItr())
		{
			Normals->SetElement(ElementID, -Normals->GetElement(ElementID));
		}
	}
	if (PrimitiveOptions.MaterialID > 0)
	{
		Result.Attributes()->EnableMaterialID();
		FDynamicMeshMaterialAttribute* MaterialIDs = Result.Attributes()->GetMaterialID();
		for (const int32 TriangleID : Result.TriangleIndicesItr())
		{
			MaterialIDs->SetValue(TriangleID, PrimitiveOptions.MaterialID);
		}
	}
	TargetMesh->EditMesh([&Result](FDynamicMesh3& EditMesh)
	{
		if (EditMesh.TriangleCount() == 0 && EditMesh.VertexCount() == 0)
		{
			EditMesh = MoveTemp(Result);
		}
		else
		{
			FMeshIndexMappings Mappings;
			FDynamicMeshEditor(&EditMesh).AppendMesh(&Result, Mappings);
		}
	}, EDynamicMeshChangeType::GeneralEdit, EDynamicMeshAttributeChangeFlags::Unknown, false);
}

UPCGImageBuilderSettings::UPCGImageBuilderSettings()
{
	Fitting.ScaleToFit.bIgnoreFlatAxes = true;
}

#if WITH_EDITOR
FText UPCGImageBuilderSettings::GetDefaultNodeTitle() const
{
	return MakeShapeTitle(LOCTEXT("Title", "Builder | Image"));
}

FText UPCGImageBuilderSettings::GetNodeTooltipText() const
{
	return LOCTEXT("Tooltip",
		"A Builder whose shape is traced from an image: the shapes filled in (Plane) or a band along their outlines (Ring). "
		"Flat in local XY, facing +Z, with the image's top edge toward +X, and UVs that lay the image over it. The Fitting "
		"settings place it in each seed's bounds like any other Builder. Path | From Image gives the outlines as paths.");
}

void UPCGImageBuilderSettings::GetStaticTrackedKeys(
	FPCGSelectionKeyToSettingsMap& OutKeysToSettings, TArray<TObjectPtr<const UPCGGraph>>& OutVisitedGraphs) const
{
	Super::GetStaticTrackedKeys(OutKeysToSettings, OutVisitedGraphs);
	if (!Image.IsNull() && !IsPropertyOverriddenByPin(GET_MEMBER_NAME_CHECKED(UPCGImageBuilderSettings, Image)))
	{
		OutKeysToSettings.FindOrAdd(FPCGSelectionKey::CreateFromPath(Image.ToSoftObjectPath())).Emplace(this, /*bCulling=*/false);
	}
}
#endif

FString UPCGImageBuilderSettings::GetAdditionalTitleInformation() const
{
	return Image.IsNull() ? FString() : Image.GetAssetName();
}

UPCGUtilsDynMeshFactoryData* UPCGImageBuilderSettings::CreateFactory(FPCGContext* InContext, UPCGUtilsDynMeshFactoryData* InFactory) const
{
	auto Fail = [InContext](const FText& Message)
	{
		PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("ErrorPrefix", "Builder | Image: {0}"), Message), InContext);
		return nullptr;
	};
	if (Image.IsNull())
	{
		return Fail(LOCTEXT("NoImage", "Image is not set; choose a texture."));
	}
	if (!(ShapeOptions.ImageWidth > 0.0))
	{
		return Fail(FText::Format(LOCTEXT("BadWidth", "Image Width is {0}; it must be greater than 0."), FText::AsNumber(ShapeOptions.ImageWidth)));
	}
	if (ShapeOptions.Shape == EPCGUtilsImageBuilderShape::Ring && !(ShapeOptions.RingWidth > 0.0))
	{
		return Fail(FText::Format(LOCTEXT("BadRing", "Ring Width is {0}; it must be greater than 0."), FText::AsNumber(ShapeOptions.RingWidth)));
	}
	if (ShapeOptions.CurveSteps < 1)
	{
		return Fail(FText::Format(LOCTEXT("BadSteps", "Curve Steps is {0}; it must be 1 or more."), FText::AsNumber(ShapeOptions.CurveSteps)));
	}
	PCGUtilsImagePaths::TrackImage(InContext, Image.ToSoftObjectPath());
	if (!Image.LoadSynchronous())
	{
		return Fail(FText::Format(LOCTEXT("LoadFailed", "image '{0}' could not be loaded as a texture."), FText::FromString(Image.ToString())));
	}
	return Super::CreateFactory(InContext, InFactory);
}

UPCGCreatePrimitiveSettingsBase* UPCGImageBuilderSettings::CreatePrimitiveSettings(FPCGContext* InContext) const
{
	// CreateFactory has validated the settings; this runs on the game thread (RequiresMainThread).
	FText Error;
	const TSharedPtr<const FPCGUtilsImageTrace> Trace = PCGUtilsImagePaths::FindOrTrace(Image.LoadSynchronous(), Sampling, Vectorization, Error);
	const TSharedPtr<const UE::Geometry::FDynamicMesh3> Mesh = Trace ? PCGUtilsImagePrimitive::BuildMesh(*Trace, ShapeOptions, Error) : nullptr;
	if (!Mesh)
	{
		PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("ReadFailed", "Builder | Image: no shape from image '{0}': {1}."),
			FText::FromString(Image.ToString()), Error), InContext);
		return nullptr;
	}
	UPCGCreatePrimitiveImageSettings* Result = PCGUtilsAsyncObjects::NewObject<UPCGCreatePrimitiveImageSettings>(InContext);
	if (!Result)
	{
		return nullptr;
	}
	Result->PrimitiveOptions = PrimitiveOptions;
	Result->Image = Image.ToSoftObjectPath();
	Result->Sampling = Sampling;
	Result->Vectorization = Vectorization;
	Result->ShapeOptions = ShapeOptions;
	Result->ContentHash = PCGUtilsStaticMeshPrimitive::HashMeshContent(*Mesh);
	Result->Mesh = Mesh;
	return Result;
}

#undef LOCTEXT_NAMESPACE
