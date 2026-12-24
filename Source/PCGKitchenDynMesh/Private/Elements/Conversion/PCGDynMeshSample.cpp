#include "Elements/Conversion/PCGDynMeshSample.h"
#include "Elements/PCGUtilsDynMeshSpaceHelpers.h"
#include "Helpers/PCGUtilsParallelInputs.h"

#include "Data/PCGDynamicMeshData.h"
#include "Data/PCGDynamicMeshSelectionData.h"
#include "Data/PCGPointArrayData.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "DynamicMesh/MeshNormals.h"
#include "DynamicSubmesh3.h"
#include "Factories/PCGUtilsDynMeshVertexValueFactory.h"
#include "GameFramework/Actor.h"
#include "Geometry/PCGUtilsDynMeshSurfaceSampling.h"
#include "GeometryScript/GeometryScriptSelectionTypes.h"
#include "GeometryScript/MeshRepairFunctions.h"
#include "GeometryScript/MeshVoxelFunctions.h"
#include "Helpers/PCGHelpers.h"
#include "Helpers/PCGUtilsDataDomainHelpers.h"
#include "Materials/MaterialInterface.h"
#include "MeshTarget/PCGUtilsMeshTargetFunctions.h"
#include "Metadata/PCGMetadata.h"
#include "Metadata/PCGMetadataAttributeTpl.h"
#include "PCGContext.h"
#include "PCGPin.h"
#include "PCGUtilsCustomVersion.h"
#include "Sampling/MeshSurfacePointSampling.h"
#include "UDynamicMesh.h"
#include "Utils/PCGLogErrors.h"

#define LOCTEXT_NAMESPACE "PCGDynMeshSample"

using namespace UE::Geometry;

namespace
{
	const FName SampleInputPin = TEXT("Mesh");
	const FName SamplePainterPin = TEXT("Painter");

	/** Keeps the falloff's random numbers apart from the ones that place the samples. */
	constexpr int32 SampleFalloffSeed = 0x5A11F0FF;

	// One generated point's geometry + attributes, always in the source DynMesh's local space. World-space
	// conversion (bConvertWorldToLocal) is applied afterwards as a single, separate pass in ExecuteInternal,
	// so the sampling stage below never needs to know about it.
	struct FSampledPoint
	{
		FVector Position = FVector::ZeroVector;
		FVector Normal = FVector::UpVector;
		FVector TangentX = FVector::ForwardVector;
		FLinearColor Color = FLinearColor::White;
		// Already remapped to the original source DynMesh's triangle id when sampling a Selection, via
		// FDynamicSubmesh3::MapTriangleToBaseMesh (see the RemapTriangleId lambda in ExecuteInternal).
		int32 SourceTriangleId = INDEX_NONE;
		TOptional<FVector2D> UV;
		TOptional<int32> MaterialId;
	};

	void SetFrame(FSampledPoint& Point, const FVector& Position, const FVector& Normal)
	{
		Point.Position = Position;
		FVector SafeNormal = Normal;
		if (!SafeNormal.Normalize())
		{
			SafeNormal = FVector::UpVector;
		}
		Point.Normal = SafeNormal;
		Point.TangentX = FRotationMatrix::MakeFromZ(SafeNormal).GetUnitAxis(EAxis::X);
	}


	FLinearColor InterpolateTriangleColor(const FDynamicMesh3& Mesh, int32 TriangleID, const FVector& Barycentric, const FLinearColor& DefaultColor)
	{
		if (Mesh.HasAttributes())
		{
			if (const FDynamicMeshColorOverlay* Colors = Mesh.Attributes()->PrimaryColors())
			{
				if (Mesh.IsTriangle(TriangleID) && Colors->IsSetTriangle(TriangleID))
				{
					FVector4f A, B, C;
					Colors->GetTriElements(TriangleID, A, B, C);
					const FVector4f Interpolated = (float)Barycentric.X * A + (float)Barycentric.Y * B + (float)Barycentric.Z * C;
					return FLinearColor(Interpolated.X, Interpolated.Y, Interpolated.Z, Interpolated.W);
				}
			}
		}
		return DefaultColor;
	}

	TOptional<FVector2D> InterpolateTriangleUV(const FDynamicMesh3& Mesh, int32 UVChannel, int32 TriangleID, const FVector& Barycentric)
	{
		if (!Mesh.HasAttributes() || UVChannel < 0 || UVChannel >= Mesh.Attributes()->NumUVLayers())
		{
			return {};
		}
		const FDynamicMeshUVOverlay* UVs = Mesh.Attributes()->GetUVLayer(UVChannel);
		if (!UVs || !Mesh.IsTriangle(TriangleID) || !UVs->IsSetTriangle(TriangleID))
		{
			return {};
		}
		FVector2f A, B, C;
		UVs->GetTriElements(TriangleID, A, B, C);
		const FVector2f Interpolated = (float)Barycentric.X * A + (float)Barycentric.Y * B + (float)Barycentric.Z * C;
		return FVector2D(Interpolated);
	}

	TOptional<int32> GetTriangleMaterialId(const FDynamicMesh3& Mesh, int32 TriangleID)
	{
		if (Mesh.HasAttributes() && Mesh.Attributes()->HasMaterialID() && Mesh.IsTriangle(TriangleID))
		{
			return Mesh.Attributes()->GetMaterialID()->GetValue(TriangleID);
		}
		return {};
	}

	float ExtractDensityFromColor(EPCGColorChannel Channel, const FLinearColor& Color)
	{
		switch (Channel)
		{
		case EPCGColorChannel::Red: return Color.R;
		case EPCGColorChannel::Green: return Color.G;
		case EPCGColorChannel::Blue: return Color.B;
		case EPCGColorChannel::Alpha: return Color.A;
		default: return 1.0f;
		}
	}

	// One Point Per Vertex: matches the vanilla Mesh Sampler's restriction that UVs/Triangle Id/Material are not
	// computed for this mode, since a mesh vertex is shared by multiple triangles and has no single triangle id.
	void SampleOnePointPerVertex(const FDynamicMesh3& Mesh, const UPCGDynMeshSampleSettings* Settings, TArray<FSampledPoint>& OutPoints)
	{
		// Match GeometryScript's GetMeshPerVertexNormals default behavior used by the vanilla sampler: split
		// overlay normals are averaged into one normal per source vertex.
		FMeshNormals MeshNormals(&Mesh);
		MeshNormals.GetVertexNormalsFromOverlayNormals(FMeshNormals::ECombineSplitNormalsMethod::Average);
		const TArray<FVector3d>& Normals = MeshNormals.GetNormals();

		// Match GeometryScript's GetMeshPerVertexColors default behavior: split colors are averaged, vertices
		// without a color remain transparent, and the default override is used only when there is no color set.
		TArray<FLinearColor> Colors;
		Colors.Init(FLinearColor::Transparent, Mesh.MaxVertexID());
		bool bHasValidColors = false;
		if (Mesh.HasAttributes())
		{
			if (const FDynamicMeshColorOverlay* ColorOverlay = Mesh.Attributes()->PrimaryColors())
			{
				TArray<int32> ColorCounts;
				ColorCounts.Init(0, Mesh.MaxVertexID());
				for (const int32 TriangleID : Mesh.TriangleIndicesItr())
				{
					if (!ColorOverlay->IsSetTriangle(TriangleID))
					{
						continue;
					}

					const FIndex3i Triangle = Mesh.GetTriangle(TriangleID);
					FVector4f A, B, C;
					ColorOverlay->GetTriElements(TriangleID, A, B, C);
					Colors[Triangle.A] += FLinearColor(A.X, A.Y, A.Z, A.W);
					Colors[Triangle.B] += FLinearColor(B.X, B.Y, B.Z, B.W);
					Colors[Triangle.C] += FLinearColor(C.X, C.Y, C.Z, C.W);
					++ColorCounts[Triangle.A];
					++ColorCounts[Triangle.B];
					++ColorCounts[Triangle.C];
				}

				for (int32 VertexID = 0; VertexID < ColorCounts.Num(); ++VertexID)
				{
					if (ColorCounts[VertexID] > 1)
					{
						Colors[VertexID] *= 1.0f / static_cast<float>(ColorCounts[VertexID]);
					}
				}
				bHasValidColors = true;
			}
		}

		if (!bHasValidColors && Settings->bHasDefaultColorOverride)
		{
			Colors.Init(Settings->DefaultColorOverride, Mesh.MaxVertexID());
		}

		// Vanilla requests positions with bSkipGaps=false, so preserve the MaxVertexID indexing (including
		// zero-valued placeholders for any vertex ID gaps) to keep output count and ordering identical.
		OutPoints.Reserve(OutPoints.Num() + Mesh.MaxVertexID());
		for (int32 VertexID = 0; VertexID < Mesh.MaxVertexID(); ++VertexID)
		{
			FSampledPoint& Point = OutPoints.Emplace_GetRef();
			const FVector Position = Mesh.IsVertex(VertexID) ? FVector(Mesh.GetVertex(VertexID)) : FVector::ZeroVector;
			const FVector Normal = Normals.IsValidIndex(VertexID) ? FVector(Normals[VertexID]) : FVector::UpVector;
			SetFrame(Point, Position, Normal);
			Point.Color = Colors.IsValidIndex(VertexID) ? Colors[VertexID] : FLinearColor::Transparent;
		}
	}

	void SampleOnePointPerTriangle(const FDynamicMesh3& Mesh, const UPCGDynMeshSampleSettings* Settings,
		const TFunction<int32(int32)>& RemapTriangleId, TArray<FSampledPoint>& OutPoints)
	{
		const FVector Barycentric(1.0 / 3.0, 1.0 / 3.0, 1.0 / 3.0);
		const FLinearColor DefaultColor = Settings->bHasDefaultColorOverride ? Settings->DefaultColorOverride : FLinearColor::White;

		OutPoints.Reserve(OutPoints.Num() + Mesh.TriangleCount());
		for (const int32 TriangleID : Mesh.TriangleIndicesItr())
		{
			FVector A, B, C;
			Mesh.GetTriVertices(TriangleID, A, B, C);

			FSampledPoint& Point = OutPoints.Emplace_GetRef();
			SetFrame(Point, (A + B + C) / 3.0, Mesh.GetTriNormal(TriangleID));
			Point.Color = InterpolateTriangleColor(Mesh, TriangleID, Barycentric, DefaultColor);
			Point.SourceTriangleId = RemapTriangleId(TriangleID);
			if (Settings->bExtractUVAsAttribute)
			{
				Point.UV = InterpolateTriangleUV(Mesh, Settings->UVChannel, TriangleID, Barycentric);
			}
			if (Settings->bOutputMaterialInfo)
			{
				Point.MaterialId = GetTriangleMaterialId(Mesh, TriangleID);
			}
		}
	}

	// Reuses UE::Geometry::FMeshSurfacePointSampling directly - the same core Poisson-disk algorithm the vanilla
	// Mesh Sampler calls into - rather than reimplementing surface Poisson sampling.
	void SamplePoisson(const FDynamicMesh3& Mesh, const UPCGDynMeshSampleSettings* Settings, double SamplingRadius, int32 ContextSeed,
		const TFunction<int32(int32)>& RemapTriangleId, TArray<FSampledPoint>& OutPoints)
	{
		FMeshSurfacePointSampling PointSampling;
		// Single precision, as when the radius was a float setting, so a value from an attribute samples the same as before.
		PointSampling.SampleRadius = static_cast<float>(SamplingRadius);
		// GeometryCore treats zero as unlimited after narrowing this value to int32. Passing uint32::Max here
		// narrows to -1 and causes the sampling loops to reject every candidate.
		PointSampling.MaxSamples = Settings->MaxNumSamples;
		PointSampling.RandomSeed = PCGHelpers::ComputeSeed(ContextSeed, Settings->RandomSeed);
		PointSampling.SubSampleDensity = Settings->SubSampleDensity;
		PointSampling.SamplingMethodVersion = Settings->SamplingMethodVersion;

		if (Settings->NonUniformSamplingOptions.MaxSamplingRadius > PointSampling.SampleRadius)
		{
			PointSampling.MaxSampleRadius = Settings->NonUniformSamplingOptions.MaxSamplingRadius;
			PointSampling.SizeDistribution = FMeshSurfacePointSampling::ESizeDistribution(static_cast<int>(Settings->NonUniformSamplingOptions.SizeDistribution));
			PointSampling.SizeDistributionPower = FMath::Clamp(Settings->NonUniformSamplingOptions.SizeDistributionPower, 1.0, 10.0);
		}

		PointSampling.bComputeBarycentrics = true;
		PointSampling.ComputePoissonSampling(Mesh);

		const FLinearColor DefaultColor = Settings->bHasDefaultColorOverride ? Settings->DefaultColorOverride : FLinearColor::White;

		OutPoints.Reserve(OutPoints.Num() + PointSampling.Samples.Num());
		for (int32 SampleIndex = 0; SampleIndex < PointSampling.Samples.Num(); ++SampleIndex)
		{
			const FFrame3d& Frame = PointSampling.Samples[SampleIndex];
			const int32 TriangleID = PointSampling.TriangleIDs[SampleIndex];
			const FVector Barycentric = PointSampling.BarycentricCoords[SampleIndex];

			FSampledPoint& Point = OutPoints.Emplace_GetRef();
			Point.Position = Frame.Origin;
			Point.Normal = Frame.Z();
			Point.TangentX = Frame.X();
			Point.Color = InterpolateTriangleColor(Mesh, TriangleID, Barycentric, DefaultColor);
			Point.SourceTriangleId = RemapTriangleId(TriangleID);
			if (Settings->bExtractUVAsAttribute)
			{
				Point.UV = InterpolateTriangleUV(Mesh, Settings->UVChannel, TriangleID, Barycentric);
			}
			if (Settings->bOutputMaterialInfo)
			{
				Point.MaterialId = GetTriangleMaterialId(Mesh, TriangleID);
			}
		}
	}

	/** Transient graph data around a changed copy of a mesh, with the source's @Data, for a Painter to be evaluated on. */
	UPCGDynamicMeshData* MakePainterMeshData(FPCGContext* Context, const UPCGDynamicMeshData* Source, FDynamicMesh3&& Mesh)
	{
		UPCGDynamicMeshData* Data = PCGUtilsAsyncObjects::NewObject<UPCGDynamicMeshData>(Context);
		Data->Initialize(MoveTemp(Mesh));
		PCGUtilsDataDomain::InheritDataAttributes(Source, Data);
		return Data;
	}

	/**
	 * The Painter's value at each corner of every triangle of WorkingMesh, clamped to 0..1 and indexed by working triangle ID.
	 * The one-value-per-triangle modes give three equal corners. The Painter runs on the whole source mesh, so one that reads
	 * islands or neighbours sees what lies outside the selection, unless the mesh was voxelized: then it runs on the new mesh.
	 * False (OutError set) when the Painter cannot run.
	 */
	bool EvaluateRadiusPainter(FPCGContext* Context, const UPCGDynMeshSampleSettings* Settings,
		const UPCGUtilsDynMeshVertexValueFactoryData& Painter, const UPCGDynamicMeshData* SourceData, const FDynamicMesh3& SourceMesh,
		const FDynamicMesh3& WorkingMesh, const TFunction<int32(int32)>& RemapTriangleId, const FTransform& ToWorld,
		int32 InputIndex, int32 InputCount, TArray<FVector3f>& OutCornerAlphas, int32& OutMissing, int32& OutEvaluated, FText& OutError)
	{
		const bool bVoxelized = Settings->bVoxelize;
		const bool bCenter = Settings->PainterEvaluation == EPCGUtilsDynMeshSamplePainterEvaluation::Center;
		const FDynamicMesh3& BaseMesh = bVoxelized ? WorkingMesh : SourceMesh;

		// The vertices to ask about, per working triangle. RemapTriangleId is the identity for a voxelized mesh.
		TArray<FIndex3i> CornerVertices;
		CornerVertices.Init(FIndex3i::Invalid(), WorkingMesh.MaxTriangleID());

		const UPCGDynamicMeshData* PainterData = SourceData;
		if (bCenter)
		{
			// Painters answer for vertices, so each sampled triangle gets one at its centre, on a copy. Vertex attributes
			// are interpolated by the poke, and the original vertices and triangles keep their IDs.
			FDynamicMesh3 Poked(BaseMesh);
			for (const int32 TriangleID : WorkingMesh.TriangleIndicesItr())
			{
				FDynamicMesh3::FPokeTriangleInfo PokeInfo;
				if (Poked.PokeTriangle(RemapTriangleId(TriangleID), PokeInfo) == EMeshResult::Ok)
				{
					CornerVertices[TriangleID] = FIndex3i(PokeInfo.NewVertex, PokeInfo.NewVertex, PokeInfo.NewVertex);
				}
				else
				{
					CornerVertices[TriangleID] = BaseMesh.GetTriangle(RemapTriangleId(TriangleID));
				}
			}
			PainterData = MakePainterMeshData(Context, SourceData, MoveTemp(Poked));
		}
		else
		{
			for (const int32 TriangleID : WorkingMesh.TriangleIndicesItr())
			{
				CornerVertices[TriangleID] = BaseMesh.GetTriangle(RemapTriangleId(TriangleID));
			}
			if (bVoxelized)
			{
				PainterData = MakePainterMeshData(Context, SourceData, FDynamicMesh3(BaseMesh));
			}
		}
		const FDynamicMesh3& PainterMesh = PainterData->GetDynamicMesh()->GetMeshRef();

		TBitArray<> Used(false, PainterMesh.MaxVertexID());
		TArray<int32> VertexIDs;
		for (const int32 TriangleID : WorkingMesh.TriangleIndicesItr())
		{
			for (int32 Corner = 0; Corner < 3; ++Corner)
			{
				const int32 VertexID = CornerVertices[TriangleID][Corner];
				if (!Used[VertexID])
				{
					Used[VertexID] = true;
					VertexIDs.Add(VertexID);
				}
			}
		}

		const TSharedPtr<IPCGUtilsDynMeshVertexValueEvaluator> Evaluator = Painter.CreateVertexValueEvaluator(Context);
		if (!Evaluator)
		{
			OutError = FText::Format(LOCTEXT("PainterNoEvaluator", "Painter (input {0}): the connected {1} cannot give per-vertex values."),
				FText::AsNumber(InputIndex), FText::FromString(Painter.GetClass()->GetName()));
			return false;
		}
		FPCGUtilsDynMeshVertexValueContext ValueContext;
		ValueContext.Context = Context;
		ValueContext.MeshData = PainterData;
		ValueContext.Mesh = &PainterMesh;
		ValueContext.LocalToWorld = ToWorld;
		ValueContext.DataSetIndex = InputIndex;
		ValueContext.DataSetCount = InputCount;
		if (!Evaluator->Prepare(ValueContext))
		{
			OutError = FText::Format(LOCTEXT("PainterPrepareFailed", "Painter (input {0}): the Painter could not run on this mesh (see the Painter's own error)."),
				FText::AsNumber(InputIndex));
			return false;
		}

		TArray<float> Values;
		TArray<bool> HasValue;
		Values.SetNumZeroed(VertexIDs.Num());
		HasValue.SetNumZeroed(VertexIDs.Num());
		Evaluator->Evaluate(VertexIDs, static_cast<EPCGUtilsDynMeshVertexValueChannel>(Settings->PainterChannel), Values, HasValue);

		TArray<float> VertexAlphas;
		VertexAlphas.Init(0.0f, PainterMesh.MaxVertexID());
		OutMissing = 0;
		OutEvaluated = VertexIDs.Num();
		for (int32 Index = 0; Index < VertexIDs.Num(); ++Index)
		{
			if (HasValue[Index] && FMath::IsFinite(Values[Index]))
			{
				VertexAlphas[VertexIDs[Index]] = FMath::Clamp(Values[Index], 0.0f, 1.0f);
			}
			else
			{
				++OutMissing;
			}
		}

		OutCornerAlphas.Init(FVector3f::ZeroVector, WorkingMesh.MaxTriangleID());
		for (const int32 TriangleID : WorkingMesh.TriangleIndicesItr())
		{
			const FIndex3i& Corners = CornerVertices[TriangleID];
			FVector3f Alphas(VertexAlphas[Corners.A], VertexAlphas[Corners.B], VertexAlphas[Corners.C]);
			if (Settings->PainterEvaluation == EPCGUtilsDynMeshSamplePainterEvaluation::Corners)
			{
				Alphas = FVector3f((Alphas.X + Alphas.Y + Alphas.Z) / 3.0f);
			}
			OutCornerAlphas[TriangleID] = Alphas;
		}
		return true;
	}

	// Poisson sampling with a radius per position (Radius Mode: Painter Range). The engine sampler can weight its radius by
	// vertex values too, but not by one value per triangle, and it tests every candidate against every accepted sample.
	void SamplePoissonPainterRange(const FDynamicMesh3& Mesh, const UPCGDynMeshSampleSettings* Settings, double RadiusMin, double RadiusMax,
		TConstArrayView<FVector3f> CornerAlphas, int32 ContextSeed, const TFunction<int32(int32)>& RemapTriangleId, TArray<FSampledPoint>& OutPoints)
	{
		PCGUtilsDynMeshSurfaceSampling::FVariableRadiusOptions Options;
		Options.RadiusMin = RadiusMin;
		Options.RadiusMax = RadiusMax;
		Options.SubSampleDensity = Settings->SubSampleDensity;
		Options.MaxSamples = Settings->MaxNumSamples;
		Options.RandomSeed = PCGHelpers::ComputeSeed(ContextSeed, Settings->RandomSeed);
		TArray<PCGUtilsDynMeshSurfaceSampling::FVariableRadiusSample> Samples;
		PCGUtilsDynMeshSurfaceSampling::SampleVariableRadius(Mesh, CornerAlphas, Options, Samples);

		const FLinearColor DefaultColor = Settings->bHasDefaultColorOverride ? Settings->DefaultColorOverride : FLinearColor::White;
		OutPoints.Reserve(OutPoints.Num() + Samples.Num());
		for (const PCGUtilsDynMeshSurfaceSampling::FVariableRadiusSample& Sample : Samples)
		{
			const FFrame3d Frame(Sample.Position, Mesh.GetTriNormal(Sample.TriangleID));
			FSampledPoint& Point = OutPoints.Emplace_GetRef();
			Point.Position = Frame.Origin;
			Point.Normal = Frame.Z();
			Point.TangentX = Frame.X();
			Point.Color = InterpolateTriangleColor(Mesh, Sample.TriangleID, Sample.Barycentric, DefaultColor);
			Point.SourceTriangleId = RemapTriangleId(Sample.TriangleID);
			if (Settings->bExtractUVAsAttribute)
			{
				Point.UV = InterpolateTriangleUV(Mesh, Settings->UVChannel, Sample.TriangleID, Sample.Barycentric);
			}
			if (Settings->bOutputMaterialInfo)
			{
				Point.MaterialId = GetTriangleMaterialId(Mesh, Sample.TriangleID);
			}
		}
	}

	/**
	 * Settings that are the same for every input, each checked on its own. False after logging.
	 * OutPainter and OutShape are set only when the node uses them.
	 */
	bool ValidateSampleSettings(FPCGContext* Context, const UPCGDynMeshSampleSettings* Settings,
		const UPCGUtilsDynMeshVertexValueFactoryData*& OutPainter, FPCGUtilsCurveControlsResolved& OutShape)
	{
		if (Settings->UsesPainterRadius())
		{
			const TArray<FPCGTaggedData> Painters = Context->InputData.GetInputsByPin(SamplePainterPin);
			if (Painters.IsEmpty())
			{
				PCGLog::LogErrorOnGraph(LOCTEXT("NoPainter",
					"Painter: Radius Mode is Painter Range but the Painter pin has no input. Connect a Painter, or set Radius Mode to Single."), Context);
				return false;
			}
			if (Painters.Num() > 1)
			{
				PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("TooManyPainters",
					"Painter: the Painter pin has {0} inputs; it takes exactly one (combine several with Painter | Blend)."),
					FText::AsNumber(Painters.Num())), Context);
				return false;
			}
			OutPainter = Cast<UPCGUtilsDynMeshVertexValueFactoryData>(Painters[0].Data);
			if (!OutPainter)
			{
				PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("NotAPainter", "Painter: the Painter pin received {0}, which is not a Painter."),
					FText::FromString(Painters[0].Data ? Painters[0].Data->GetClass()->GetName() : TEXT("null data"))), Context);
				return false;
			}
		}

		if (Settings->FalloffMode == EPCGUtilsDynMeshSampleFalloffMode::Constant && !(Settings->FalloffDensity >= 0.0 && Settings->FalloffDensity <= 1.0))
		{
			PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("BadFalloffDensity", "Falloff Density is {0}; it must be from 0 to 1."),
				FText::AsNumber(Settings->FalloffDensity)), Context);
			return false;
		}
		if (Settings->FalloffMode == EPCGUtilsDynMeshSampleFalloffMode::Distance)
		{
			FText Error;
			if (!PCGUtilsCurveControls::ResolveForExecution(Context, Settings->FalloffShape,
				GET_MEMBER_NAME_CHECKED(UPCGDynMeshSampleSettings, FalloffShape), OutShape, Error, LOCTEXT("FalloffShapeLabel", "Falloff Shape")))
			{
				PCGLog::LogErrorOnGraph(Error, Context);
				return false;
			}
		}
		if (Settings->FalloffMode != EPCGUtilsDynMeshSampleFalloffMode::None && Settings->bVaryFalloffByAngle)
		{
			if (!(Settings->FalloffUpScale >= 0.0) || !FMath::IsFinite(Settings->FalloffUpScale))
			{
				PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("BadFalloffUpScale", "Falloff Up Scale is {0}; it must be a finite number, 0 or more."),
					FText::AsNumber(Settings->FalloffUpScale)), Context);
				return false;
			}
			if (!(Settings->FalloffDownScale >= 0.0) || !FMath::IsFinite(Settings->FalloffDownScale))
			{
				PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("BadFalloffDownScale", "Falloff Down Scale is {0}; it must be a finite number, 0 or more."),
					FText::AsNumber(Settings->FalloffDownScale)), Context);
				return false;
			}
		}
		return true;
	}

	/** The sizes that can differ per input (constant or @Data). */
	struct FSampleSizes
	{
		double SamplingRadius = 0.0;
		double RadiusMin = 0.0;
		double RadiusMax = 0.0;
		double FalloffDistance = 0.0;
	};

	/** Reads one size and checks that it is finite and in range (above 0, or 0 and more with bAllowZero). */
	bool ReadSampleSize(const FPCGUtilsInputShorthandDoubleAbs& Setting, const UPCGData* Data, const FText& Label, int32 InputIndex,
		bool bAllowZero, double& OutValue, FText& OutError)
	{
		if (!Setting.TryReadDataValue(Data, OutValue, OutError, Label, InputIndex))
		{
			return false;
		}
		if (!FMath::IsFinite(OutValue))
		{
			OutError = PCGUtilsInputShorthands::FormatError(Label, InputIndex, LOCTEXT("SizeNotFinite", "the value is not a finite number."));
			return false;
		}
		if (OutValue < 0.0 || (!bAllowZero && OutValue == 0.0))
		{
			OutError = PCGUtilsInputShorthands::FormatError(Label, InputIndex, FText::Format(
				bAllowZero ? LOCTEXT("SizeNegative", "the value is {0}; it must be 0 or more.") : LOCTEXT("SizeNotPositive", "the value is {0}; it must be above 0."),
				FText::AsNumber(OutValue)));
			return false;
		}
		return true;
	}

	/** Reads only the sizes the current modes use. */
	bool ReadSampleSizes(const UPCGDynMeshSampleSettings* Settings, const UPCGData* Data, int32 InputIndex, FSampleSizes& OutSizes, FText& OutError)
	{
		if (Settings->UsesPainterRadius())
		{
			const FText MaxLabel = LOCTEXT("RadiusMaxLabel", "Radius Max");
			if (!ReadSampleSize(Settings->RadiusMin, Data, LOCTEXT("RadiusMinLabel", "Radius Min"), InputIndex, false, OutSizes.RadiusMin, OutError) ||
				!ReadSampleSize(Settings->RadiusMax, Data, MaxLabel, InputIndex, false, OutSizes.RadiusMax, OutError))
			{
				return false;
			}
			if (OutSizes.RadiusMax < OutSizes.RadiusMin)
			{
				OutError = PCGUtilsInputShorthands::FormatError(MaxLabel, InputIndex, FText::Format(
					LOCTEXT("RadiusMaxBelowMin", "the value is {0}; it must be at least Radius Min, which is {1}."),
					FText::AsNumber(OutSizes.RadiusMax), FText::AsNumber(OutSizes.RadiusMin)));
				return false;
			}
		}
		else if (Settings->SamplingMethod == EPCGMeshSamplingMethod::PoissonSampling &&
			!ReadSampleSize(Settings->SamplingRadius, Data, LOCTEXT("SamplingRadiusLabel", "Sampling Radius"), InputIndex, false, OutSizes.SamplingRadius, OutError))
		{
			return false;
		}
		return Settings->FalloffMode == EPCGUtilsDynMeshSampleFalloffMode::None ||
			ReadSampleSize(Settings->FalloffDistance, Data, LOCTEXT("FalloffDistanceLabel", "Falloff Distance"), InputIndex, true, OutSizes.FalloffDistance, OutError);
	}

	/** Removes samples at random by the falloff's density. One random number per sample, in order, so a seed repeats. */
	void ApplySelectionFalloff(const UPCGDynMeshSampleSettings* Settings, const FPCGUtilsCurveControlsResolved& Shape, double FalloffDistance,
		const FDynamicMesh3& SourceMesh, TConstArrayView<int32> SelectedTriangles, const FTransform& ToWorld, int32 ContextSeed, TArray<FSampledPoint>& Points)
	{
		PCGUtilsDynMeshSurfaceSampling::FSelectionFalloffOptions Options;
		Options.Distance = FalloffDistance;
		if (Settings->FalloffMode == EPCGUtilsDynMeshSampleFalloffMode::Constant)
		{
			Options.ConstantDensity = Settings->FalloffDensity;
		}
		Options.Shape = Shape;
		Options.bVaryByAngle = Settings->bVaryFalloffByAngle;
		Options.UpScale = Settings->FalloffUpScale;
		Options.DownScale = Settings->FalloffDownScale;
		Options.bIncludeOpenEdges = Settings->bFalloffFromOpenEdges;

		PCGUtilsDynMeshSurfaceSampling::FSelectionFalloff Falloff;
		Falloff.Build(SourceMesh, SelectedTriangles, ToWorld, Options);
		if (!Falloff.IsActive())
		{
			return;
		}
		FRandomStream Stream(PCGHelpers::ComputeSeed(ContextSeed, SampleFalloffSeed));
		int32 Kept = 0;
		for (int32 Index = 0; Index < Points.Num(); ++Index)
		{
			// GetFraction is below 1, so density 1 always keeps and 0 never does.
			if (Stream.GetFraction() < Falloff.GetDensity(Points[Index].Position))
			{
				if (Kept != Index)
				{
					Points[Kept] = MoveTemp(Points[Index]);
				}
				++Kept;
			}
		}
		Points.SetNum(Kept);
	}

	// Applies bVoxelize as a mutating preparation pass. Requires a real UDynamicMesh (GeometryScript's voxel
	// functions are not FDynamicMesh3-const-friendly), so a temporary copy is unavoidable here - unlike the
	// zero-copy full-mesh path in ExecuteInternal, this is the "required by the underlying API" case called out
	// by the PCGUtilsDynMesh mesh-copy convention. Voxelization regenerates topology, so any Selection
	// triangle-id remapping is intentionally dropped past this point (matches vanilla Mesh Sampler behavior).
	void ApplyVoxelize(const UPCGDynMeshSampleSettings* Settings, FDynamicMesh3& Mesh, FPCGContext* Context)
	{
		UDynamicMesh* Scratch = PCGUtilsAsyncObjects::NewObject<UDynamicMesh>(Context);
		Scratch->SetMesh(MoveTemp(Mesh));

		FGeometryScriptSolidifyOptions SolidifyOptions{};
		SolidifyOptions.GridParameters.GridCellSize = Settings->VoxelSize;
		SolidifyOptions.GridParameters.SizeMethod = EGeometryScriptGridSizingMethod::GridCellSize;
		UGeometryScriptLibrary_MeshVoxelFunctions::ApplyMeshSolidify(Scratch, SolidifyOptions);

		if (Settings->bRemoveHiddenTriangles)
		{
			FGeometryScriptRemoveHiddenTrianglesOptions RemoveOptions{};
			UGeometryScriptLibrary_MeshRepairFunctions::RemoveHiddenTriangles(Scratch, RemoveOptions);
		}

		Mesh = MoveTemp(Scratch->GetMeshRef());
	}

	int32 IdentityRemap(int32 TriangleID)
	{
		return TriangleID;
	}
}

void UPCGDynMeshSampleSettings::PostLoad()
{
	Super::PostLoad();
	MigrateLegacySpaceSwitch(bTransformToWorldSpace, /*bOldDefault=*/true);
	if (!HasAnyFlags(RF_ClassDefaultObject) &&
		GetLinkerCustomVersion(FPCGUtilsCustomVersion::GUID) < FPCGUtilsCustomVersion::SampleRadiusShorthands)
	{
		MigrateLegacySamplingOptions();
	}
}

void UPCGDynMeshSampleSettings::MigrateLegacySamplingOptions()
{
	SamplingRadius.Input = EPCGUtilsInputValueType::Constant;
	SamplingRadius.Constant = SamplingOptions_DEPRECATED.SamplingRadius;
	MaxNumSamples = SamplingOptions_DEPRECATED.MaxNumSamples;
	RandomSeed = SamplingOptions_DEPRECATED.RandomSeed;
	SubSampleDensity = SamplingOptions_DEPRECATED.SubSampleDensity;
	SamplingMethodVersion = SamplingOptions_DEPRECATED.SamplingMethodVersion;
}

#if WITH_EDITOR
EPCGChangeType UPCGDynMeshSampleSettings::GetChangeTypeForProperty(FPropertyChangedEvent& PropertyChangedEvent) const
{
	EPCGChangeType ChangeType = Super::GetChangeTypeForProperty(PropertyChangedEvent);
	const FName Member = PropertyChangedEvent.GetMemberPropertyName();
	if (Member == GET_MEMBER_NAME_CHECKED(UPCGDynMeshSampleSettings, SamplingMethod) ||
		Member == GET_MEMBER_NAME_CHECKED(UPCGDynMeshSampleSettings, RadiusMode))
	{
		ChangeType |= EPCGChangeType::Structural;
	}
	return ChangeType;
}

void UPCGDynMeshSampleSettings::GetStaticTrackedKeys(FPCGSelectionKeyToSettingsMap& OutKeysToSettings,
	TArray<TObjectPtr<const UPCGGraph>>& OutVisitedGraphs) const
{
	Super::GetStaticTrackedKeys(OutKeysToSettings, OutVisitedGraphs);
	if (FalloffMode == EPCGUtilsDynMeshSampleFalloffMode::Distance)
	{
		PCGUtilsCurveControls::AddStaticTrackedKeys(this, FalloffShape,
			GET_MEMBER_NAME_CHECKED(UPCGDynMeshSampleSettings, FalloffShape), OutKeysToSettings);
	}
}

FText UPCGDynMeshSampleSettings::GetDefaultNodeTitle() const
{
	return LOCTEXT("NodeTitle", "DynMesh | Sample");
}

FText UPCGDynMeshSampleSettings::GetNodeTooltipText() const
{
	return LOCTEXT("NodeTooltip",
		"Samples PCG Points from a Dynamic Mesh, or from only the geometry referenced by a Dynamic Mesh Selection. "
		"Equivalent to the vanilla Mesh Sampler node's sampling stage, operating directly on PCGUtilsDynMesh data. "
		"Poisson Sampling can take its radius from a Painter, and Falloff fades the samples out toward the edge of the selection.");
}
#endif

TArray<FPCGPinProperties> UPCGDynMeshSampleSettings::InputPinProperties() const
{
	TArray<FPCGPinProperties> Pins = Super::InputPinProperties();
	Pins[0] = FPCGUtilsMeshTargetFunctions::MakeMeshInputPinProperties(SampleInputPin, true, true);
	ApplyBoundSelectorInputPin(Pins, SampleInputPin);
	Pins[0].SetRequiredPin();
	if (UsesPainterRadius())
	{
		// A required dependency: after the mesh, before the optional Selector.
		FPCGPinProperties PainterPin(SamplePainterPin, FPCGDataTypeIdentifier(FPCGUtilsDynMeshVertexValueFactoryDataTypeInfo::AsId()),
			/*bAllowMultipleConnections*/ false, /*bAllowMultipleData*/ false,
			LOCTEXT("PainterPinTooltip", "One Painter that sets the sampling radius: 0 is Radius Min, 1 is Radius Max, and values outside 0 to 1 are clamped. "
				"Every mesh uses this Painter, and nothing is written to the mesh."));
		PainterPin.SetRequiredPin();
		Pins.Insert(MoveTemp(PainterPin), 1);
	}
	return Pins;
}

TArray<FPCGPinProperties> UPCGDynMeshSampleSettings::OutputPinProperties() const
{
	TArray<FPCGPinProperties> Pins;
	Pins.Emplace(PCGPinConstants::DefaultOutputLabel, EPCGDataType::Point, true, true);
	AppendSelectorOutputPins(Pins);
	return Pins;
}

FPCGElementPtr UPCGDynMeshSampleSettings::CreateElement() const
{
	return MakeShared<FPCGDynMeshSampleElement>();
}

bool FPCGDynMeshSampleElement::ExecuteInternal(FPCGContext* Context) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FPCGDynMeshSampleElement::ExecuteInternal);

	check(Context);
	const UPCGDynMeshSampleSettings* Settings = Context->GetInputSettings<UPCGDynMeshSampleSettings>();
	check(Settings);

	/** One input, from resolve to output. Sampling (the costly middle) runs for every input in parallel. */
	struct FSampleWork
	{
		FPCGTaggedData Input;
		const UPCGDynamicMeshData* SourceData = nullptr;
		const FDynamicMesh3* SourceMesh = nullptr;
		bool bHasSelection = false;
		TArray<int32> SelectedTriangles;
		TUniquePtr<FDynamicSubmesh3> Submesh;
		FDynamicMesh3 VoxelizedMesh;
		TArray<FSampledPoint> SampledPoints;
		/** Mesh space to world, for the output points and for what Painters and the falloff's up direction see. */
		FTransform ToWorld = FTransform::Identity;
		int32 InputIndex = 0;
		FSampleSizes Sizes;
		int32 PainterMissing = 0;
		int32 PainterEvaluated = 0;
		/** Set when sampling failed: logged in stage 3, and the input gives no output. */
		FText Error;
	};
	TArray<FSampleWork> Works;

	const UPCGUtilsDynMeshVertexValueFactoryData* RadiusPainter = nullptr;
	FPCGUtilsCurveControlsResolved FalloffShape;
	if (!ValidateSampleSettings(Context, Settings, RadiusPainter, FalloffShape))
	{
		return true;
	}

	const TArray<FPCGUtilsDynMeshReadInput> ReadInputs = FPCGUtilsDynMeshProcessFunctions::GatherReadInputs(
		Context, Settings, SampleInputPin, LOCTEXT("NodeTitleForErrors", "Sample DynMesh"));

	// Stage 1, serial: resolve each input (PCG data, Selector evaluation).
	for (int32 InputIndex = 0; InputIndex < ReadInputs.Num(); ++InputIndex)
	{
		const FPCGUtilsDynMeshReadInput& ReadInput = ReadInputs[InputIndex];
		const FPCGTaggedData& Input = ReadInput.Tagged;
		// Resolve the source DynMesh and, for a Selection input, the triangle set to restrict sampling to -
		// reusing the same Selection/DynMesh resolution used throughout PCGUtilsDynMesh (see
		// PCGUtilsDynMeshProcessBase) rather than duplicating it here.
		const FPCGUtilsDynMeshResolvedInput ResolvedInput =
			FPCGUtilsDynMeshProcessFunctions::ResolveReadInput(ReadInput, Settings, Context);
		if (!ResolvedInput.IsValid())
		{
			continue;
		}
		const UPCGDynamicMeshSelectionData* SelectionData = ResolvedInput.SelectionData;
		const UPCGDynamicMeshData* SourceData = ResolvedInput.MeshData;

		const UDynamicMesh* SourceObject = SourceData->GetDynamicMesh();
		const FDynamicMesh3* SourceMesh = SourceObject ? SourceObject->GetMeshPtr() : nullptr;
		if (!SourceMesh)
		{
			PCGLog::LogWarningOnGraph(LOCTEXT("MissingSourceMesh", "Sample DynMesh skipped an input with no valid source mesh."), Context);
			continue;
		}

		FSampleSizes Sizes;
		FText SizeError;
		if (!ReadSampleSizes(Settings, SourceData, InputIndex, Sizes, SizeError))
		{
			PCGLog::LogErrorOnGraph(SizeError, Context);
			continue;
		}

		FSampleWork& NewWork = Works.Emplace_GetRef();
		NewWork.InputIndex = InputIndex;
		NewWork.Sizes = Sizes;
		NewWork.ToWorld = PCGUtilsDynMeshSpaceHelpers::ResolveMeshActorTransform(Context, SourceData, Settings->bConvertWorldToLocal);
		NewWork.Input = Input;
		NewWork.SourceData = SourceData;
		NewWork.SourceMesh = SourceMesh;
		if (SelectionData)
		{
			FGeometryScriptMeshSelection GeoSelection;
			GeoSelection.SetSelection(SelectionData->GetSelection());
			GeoSelection.ConvertToMeshIndexArray(*SourceMesh, NewWork.SelectedTriangles, EGeometryScriptIndexType::Triangle);
			NewWork.bHasSelection = true;
		}
	}

	// Stage 2, parallel: region extraction, voxelizing and sampling only read the source mesh and write their own
	// input's result. Objects are allocated through PCGUtilsAsyncObjects, as the parallel helper requires.
	const int32 ContextSeed = Context->GetSeed();
	PCGUtilsParallelInputs::ForEach(Context, Works.Num(), (Settings->AllowsParallelInputs() && PCGUtilsParallelInputs::IsEnabledGlobally()),
		[&Works, Settings, Context, ContextSeed, RadiusPainter, &FalloffShape, InputCount = ReadInputs.Num()](int32 WorkIndex)
	{
		FSampleWork& Work = Works[WorkIndex];
		// An explicit empty selection means no work: the input still gets an (empty) output below.
		if (Work.bHasSelection && Work.SelectedTriangles.IsEmpty())
		{
			return;
		}

		// Extracting a submesh remaps triangle ids, so FDynamicSubmesh3's base<->submesh triangle map is kept
		// alive for the duration of sampling and used to translate ids back to the original source mesh (see
		// section on triangle-id preservation). Full-mesh sampling instead reads SourceMesh directly with no
		// copy at all, since nothing here needs to mutate it.
		const FDynamicMesh3* WorkingMesh = Work.SourceMesh;
		TFunction<int32(int32)> RemapTriangleId = &IdentityRemap;
		if (Work.bHasSelection)
		{
			Work.Submesh = MakeUnique<FDynamicSubmesh3>(Work.SourceMesh, Work.SelectedTriangles);
			WorkingMesh = &Work.Submesh->GetSubmesh();
			RemapTriangleId = [SubmeshPtr = Work.Submesh.Get()](int32 SubTriangleID) { return SubmeshPtr->MapTriangleToBaseMesh(SubTriangleID); };
		}

		if (Settings->bVoxelize)
		{
			Work.VoxelizedMesh = *WorkingMesh;
			ApplyVoxelize(Settings, Work.VoxelizedMesh, Context);
			WorkingMesh = &Work.VoxelizedMesh;
			// Voxelization fully regenerates topology - there is no meaningful source triangle to map back to.
			RemapTriangleId = IdentityRemap;
		}

		switch (Settings->SamplingMethod)
		{
		case EPCGMeshSamplingMethod::OnePointPerVertex:
			SampleOnePointPerVertex(*WorkingMesh, Settings, Work.SampledPoints);
			break;
		case EPCGMeshSamplingMethod::OnePointPerTriangle:
			SampleOnePointPerTriangle(*WorkingMesh, Settings, RemapTriangleId, Work.SampledPoints);
			break;
		case EPCGMeshSamplingMethod::PoissonSampling:
			if (RadiusPainter)
			{
				TArray<FVector3f> CornerAlphas;
				if (!EvaluateRadiusPainter(Context, Settings, *RadiusPainter, Work.SourceData, *Work.SourceMesh, *WorkingMesh, RemapTriangleId,
					Work.ToWorld, Work.InputIndex, InputCount, CornerAlphas, Work.PainterMissing, Work.PainterEvaluated, Work.Error))
				{
					return;
				}
				SamplePoissonPainterRange(*WorkingMesh, Settings, Work.Sizes.RadiusMin, Work.Sizes.RadiusMax, CornerAlphas, ContextSeed,
					RemapTriangleId, Work.SampledPoints);
			}
			else
			{
				SamplePoisson(*WorkingMesh, Settings, Work.Sizes.SamplingRadius, ContextSeed, RemapTriangleId, Work.SampledPoints);
			}
			break;
		default:
			checkNoEntry();
			break;
		}

		if (Work.bHasSelection && Settings->FalloffMode != EPCGUtilsDynMeshSampleFalloffMode::None)
		{
			ApplySelectionFalloff(Settings, FalloffShape, Work.Sizes.FalloffDistance, *Work.SourceMesh, Work.SelectedTriangles, Work.ToWorld,
				ContextSeed, Work.SampledPoints);
		}
	});

	// Stage 3, serial: one output per input, in input order.
	for (FSampleWork& Work : Works)
	{
		if (!Work.Error.IsEmpty())
		{
			PCGLog::LogErrorOnGraph(Work.Error, Context);
			continue;
		}
		if (Work.PainterMissing > 0)
		{
			PCGLog::LogWarningOnGraph(FText::Format(LOCTEXT("PainterMissingValues",
				"Painter (input {0}): it has no value at {1} of the {2} positions asked for; they use Radius Min."),
				FText::AsNumber(Work.InputIndex), FText::AsNumber(Work.PainterMissing), FText::AsNumber(Work.PainterEvaluated)), Context);
		}

		const FPCGTaggedData& Input = Work.Input;
		const UPCGDynamicMeshData* SourceData = Work.SourceData;
		const TArray<FSampledPoint>& SampledPoints = Work.SampledPoints;

		// World-space conversion is a deliberate final pass over already-sampled local-space points, kept
		// separate from the sampling stage above per bConvertWorldToLocal's contract.
		const FTransform& ToWorld = Work.ToWorld;

		UPCGPointArrayData* OutputData = PCGUtilsAsyncObjects::NewObject<UPCGPointArrayData>(Context);
		OutputData->SetNumPoints(SampledPoints.Num(), false);
		OutputData->AllocateProperties(EPCGPointNativeProperties::All);
		FPCGPointValueRanges OutRanges(OutputData, false);

		const bool bWantUV = Settings->bExtractUVAsAttribute && Settings->SamplingMethod != EPCGMeshSamplingMethod::OnePointPerVertex;
		const bool bWantTriangleId = Settings->bOutputTriangleIds && Settings->SamplingMethod != EPCGMeshSamplingMethod::OnePointPerVertex;
		const bool bWantMaterialInfo = Settings->bOutputMaterialInfo && Settings->SamplingMethod != EPCGMeshSamplingMethod::OnePointPerVertex;

		UPCGMetadata* Metadata = OutputData->MutableMetadata();
		FPCGMetadataAttribute<FVector2D>* UVAttribute = (bWantUV && Metadata && !Settings->UVAttributeName.IsNone())
			? Metadata->CreateAttribute<FVector2D>(Settings->UVAttributeName, FVector2D::ZeroVector, true, true) : nullptr;
		FPCGMetadataAttribute<int32>* TriangleIdAttribute = (bWantTriangleId && Metadata && !Settings->TriangleIdAttributeName.IsNone())
			? Metadata->CreateAttribute<int32>(Settings->TriangleIdAttributeName, INDEX_NONE, false, true) : nullptr;
		FPCGMetadataAttribute<int32>* MaterialIdAttribute = (bWantMaterialInfo && Metadata && !Settings->MaterialIdAttributeName.IsNone())
			? Metadata->CreateAttribute<int32>(Settings->MaterialIdAttributeName, INDEX_NONE, false, true) : nullptr;
		FPCGMetadataAttribute<FSoftObjectPath>* MaterialAttribute = (bWantMaterialInfo && Metadata && !Settings->MaterialAttributeName.IsNone())
			? Metadata->CreateAttribute<FSoftObjectPath>(Settings->MaterialAttributeName, FSoftObjectPath(), false, true) : nullptr;

		const TArray<TObjectPtr<UMaterialInterface>>& SourceMaterials = SourceData->GetMaterials();

		for (int32 Index = 0; Index < SampledPoints.Num(); ++Index)
		{
			const FSampledPoint& Point = SampledPoints[Index];
			FTransform FinalTransform = PCGUtilsDynMeshSpaceHelpers::TransformSurfaceFrameToWorld(
				ToWorld, Point.Position, Point.Normal, Point.TangentX);
			// Keep the existing sample bounds scaling, while deriving orientation from the actual scaled surface.
			FinalTransform.SetScale3D(ToWorld.GetScale3D());

			// Construct a complete point so the vanilla defaults are retained for bounds and metadata entry.
			FPCGPoint OutPoint{};
			OutPoint.Transform = FinalTransform;
			OutPoint.Color = FVector4(Point.Color.R, Point.Color.G, Point.Color.B, Point.Color.A);
			OutPoint.Density = Settings->bUseColorChannelAsDensity ? ExtractDensityFromColor(Settings->ColorChannelAsDensity, Point.Color) : 1.0f;
			OutPoint.Steepness = Settings->PointSteepness;
			OutPoint.Seed = PCGHelpers::ComputeSeedFromPosition(FinalTransform.GetLocation());

			if (UVAttribute && Point.UV.IsSet())
			{
				Metadata->InitializeOnSet(OutPoint.MetadataEntry);
				UVAttribute->SetValue(OutPoint.MetadataEntry, Point.UV.GetValue());
			}
			if (TriangleIdAttribute && Point.SourceTriangleId != INDEX_NONE)
			{
				Metadata->InitializeOnSet(OutPoint.MetadataEntry);
				TriangleIdAttribute->SetValue(OutPoint.MetadataEntry, Point.SourceTriangleId);
			}
			if (MaterialIdAttribute && Point.MaterialId.IsSet())
			{
				Metadata->InitializeOnSet(OutPoint.MetadataEntry);
				MaterialIdAttribute->SetValue(OutPoint.MetadataEntry, Point.MaterialId.GetValue());
				if (MaterialAttribute && SourceMaterials.IsValidIndex(Point.MaterialId.GetValue()) && SourceMaterials[Point.MaterialId.GetValue()])
				{
					MaterialAttribute->SetValue(OutPoint.MetadataEntry, FSoftObjectPath(SourceMaterials[Point.MaterialId.GetValue()]));
				}
			}

			OutRanges.SetFromPoint(Index, OutPoint);
		}

		if (Settings->bCopyDataAttributes)
		{
			// The input's @Data onto the output points: the mesh's first, then a Selection's own on top.
			PCGUtilsDataDomain::InheritDataAttributes(SourceData, OutputData);
			if (Input.Data.Get() != SourceData)
			{
				PCGUtilsDataDomain::InheritDataAttributes(Input.Data.Get(), OutputData);
			}
		}

		FPCGTaggedData& Output = Context->OutputData.TaggedData.Emplace_GetRef(Input);
		Output.Data = OutputData;
	}

	return true;
}

#undef LOCTEXT_NAMESPACE
