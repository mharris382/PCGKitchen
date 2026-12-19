// Copyright Max Harris

#include "Vectorization/PCGUtilsImagePaths.h"

#include "Engine/Texture.h"
#include "Engine/TextureRenderTarget.h"
#include "Helpers/PCGDynamicTrackingHelpers.h"
#include "Image/PCGUtilsGreyscaleImage.h"
#include "Misc/Crc.h"
#include "PCGContext.h"
#include "Vectorization/PCGUtilsVectorizationLibrary.h"

namespace PCGUtilsImagePaths
{
	namespace
	{
		struct FCachedTrace
		{
			FString Image;
			uint32 Key = 0;
			TSharedPtr<const FPCGUtilsImageTrace> Trace;
		};

		constexpr int32 MaxCachedTraces = 32;
		/** Most recently used last. Game thread only. */
		TArray<FCachedTrace> CachedTraces;
		int32 TraceCount = 0;
	}

	uint32 ComputeTraceKey(const UTexture* Texture, const FPCGUtilsImageSampleOptions& Sampling, const FPCGUtilsVectorizeOptions& Vectorization)
	{
		uint32 Key = Vectorization.GetActiveHash();

		FString SamplingText;
		FPCGUtilsImageSampleOptions::StaticStruct()->ExportText(SamplingText, &Sampling, nullptr, nullptr, PPF_None, nullptr);
		Key = FCrc::StrCrc32(*SamplingText, Key);

		if (Texture)
		{
			Key = FCrc::StrCrc32(*Texture->GetPathName(), Key);
			// The texture's content: its source id changes on every import or edit in the editor.
#if WITH_EDITORONLY_DATA
			const FGuid ContentId = Texture->Source.IsValid() ? Texture->Source.GetId() : Texture->GetLightingGuid();
#else
			const FGuid ContentId = Texture->GetLightingGuid();
#endif
			Key = FCrc::MemCrc32(&ContentId, sizeof(ContentId), Key);
		}
		return Key;
	}

	TSharedPtr<const FPCGUtilsImageTrace> FindOrTrace(UTexture* Texture, const FPCGUtilsImageSampleOptions& Sampling,
		const FPCGUtilsVectorizeOptions& Vectorization, FText& OutError)
	{
		check(IsInGameThread());
		const bool bCacheable = Texture && !Texture->IsA<UTextureRenderTarget>();
		const FString Image = Texture ? Texture->GetPathName() : FString();
		const uint32 Key = ComputeTraceKey(Texture, Sampling, Vectorization);
		if (bCacheable)
		{
			const int32 Found = CachedTraces.IndexOfByPredicate([&](const FCachedTrace& Entry) { return Entry.Key == Key && Entry.Image == Image; });
			if (Found != INDEX_NONE)
			{
				FCachedTrace Entry = CachedTraces[Found];
				CachedTraces.RemoveAt(Found);
				CachedTraces.Add(Entry);
				return Entry.Trace;
			}
		}

		FPCGUtilsGreyscaleImage Greyscale;
		if (!PCGUtilsImageSampling::SampleTexture(Texture, Sampling, Greyscale, OutError))
		{
			return nullptr;
		}
		++TraceCount;
		TSharedPtr<FPCGUtilsImageTrace> Trace = MakeShared<FPCGUtilsImageTrace>();
		Trace->Size = FIntPoint(Greyscale.Width, Greyscale.Height);
		Vectorization.Vectorize(Greyscale, Trace->Paths);
		if (bCacheable)
		{
			if (CachedTraces.Num() >= MaxCachedTraces)
			{
				CachedTraces.RemoveAt(0);
			}
			CachedTraces.Add({Image, Key, Trace});
		}
		return Trace;
	}

	int32 GetTraceCount()
	{
		return TraceCount;
	}

	FVector PixelVectorToLocal(const FVector2D& PixelVector, FIntPoint ImageSize, double ImageWidth)
	{
		if (ImageSize.X <= 0)
		{
			return FVector::ZeroVector;
		}
		const double Scale = ImageWidth / ImageSize.X;
		return FVector(-PixelVector.Y * Scale, PixelVector.X * Scale, 0.0);
	}

	FVector PixelToLocal(const FVector2D& Pixel, FIntPoint ImageSize, double ImageWidth, const FVector2D& Pivot)
	{
		return PixelVectorToLocal(Pixel - Pivot * FVector2D(ImageSize), ImageSize, ImageWidth);
	}

	TArray<FVector2D> Flatten(const FPCGUtilsVectorPath& Path, int32 CurveSteps)
	{
		const int32 Num = Path.Points.Num();
		if (!Path.HasTangents() || CurveSteps <= 1 || Num < 2)
		{
			return Path.Points;
		}
		TArray<FVector2D> Result;
		Result.Reserve(Num * CurveSteps);
		const int32 NumSegments = Path.bClosed ? Num : Num - 1;
		for (int32 Index = 0; Index < NumSegments; ++Index)
		{
			const int32 Next = (Index + 1) % Num;
			for (int32 Step = 0; Step < CurveSteps; ++Step)
			{
				Result.Add(FMath::CubicInterp(Path.Points[Index], Path.LeaveTangents[Index], Path.Points[Next], Path.ArriveTangents[Next],
					static_cast<double>(Step) / CurveSteps));
			}
		}
		if (!Path.bClosed)
		{
			Result.Add(Path.Points.Last());
		}
		return Result;
	}

	void TrackImage(FPCGContext* Context, const FSoftObjectPath& Image)
	{
#if WITH_EDITOR
		if (Context && !Image.IsNull())
		{
			FPCGDynamicTrackingHelper::AddSingleDynamicTrackingKey(Context, FPCGSelectionKey::CreateFromPath(Image), /*bIsCulled=*/false);
		}
#endif
	}
}
