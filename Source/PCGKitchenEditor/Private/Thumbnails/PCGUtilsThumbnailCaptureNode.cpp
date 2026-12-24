// Copyright Max Harris

#include "Thumbnails/PCGUtilsThumbnailCaptureNode.h"

#include "PCGContext.h"
#include "PCGPin.h"

namespace PCGUtilsThumbnailCaptureRegistry
{
	TMap<int32, TSharedPtr<FPCGUtilsThumbnailCapture>>& Captures()
	{
		static TMap<int32, TSharedPtr<FPCGUtilsThumbnailCapture>> Map;
		return Map;
	}
}

TSharedRef<FPCGUtilsThumbnailCapture> FPCGUtilsThumbnailCapture::Open(int32& OutId)
{
	static int32 NextId = 0;
	OutId = ++NextId;
	TSharedRef<FPCGUtilsThumbnailCapture> Capture = MakeShared<FPCGUtilsThumbnailCapture>();
	PCGUtilsThumbnailCaptureRegistry::Captures().Add(OutId, Capture);
	return Capture;
}

TSharedPtr<FPCGUtilsThumbnailCapture> FPCGUtilsThumbnailCapture::Find(int32 Id)
{
	return PCGUtilsThumbnailCaptureRegistry::Captures().FindRef(Id);
}

void FPCGUtilsThumbnailCapture::Close(int32 Id)
{
	PCGUtilsThumbnailCaptureRegistry::Captures().Remove(Id);
}

UPCGUtilsThumbnailCaptureSettings::UPCGUtilsThumbnailCaptureSettings()
{
#if WITH_EDITORONLY_DATA
	bExposeToLibrary = false;
#endif
}

TArray<FPCGPinProperties> UPCGUtilsThumbnailCaptureSettings::InputPinProperties() const
{
	return { FPCGPinProperties(PCGPinConstants::DefaultInputLabel, EPCGDataType::Any) };
}

FPCGElementPtr UPCGUtilsThumbnailCaptureSettings::CreateElement() const
{
	return MakeShared<FPCGUtilsThumbnailCaptureElement>();
}

bool FPCGUtilsThumbnailCaptureElement::ExecuteInternal(FPCGContext* Context) const
{
	const UPCGUtilsThumbnailCaptureSettings* Settings = Context->GetInputSettings<UPCGUtilsThumbnailCaptureSettings>();
	const TSharedPtr<FPCGUtilsThumbnailCapture> Capture = Settings ? FPCGUtilsThumbnailCapture::Find(Settings->CaptureId) : nullptr;
	if (!Capture)
	{
		return true;
	}
	Capture->bRan = true;
	for (const FPCGTaggedData& Input : Context->InputData.GetInputsByPin(PCGPinConstants::DefaultInputLabel))
	{
		if (Input.Data)
		{
			Capture->Data.TaggedData.Add(Input);
			Capture->Keep.Emplace(Input.Data);
		}
	}
	return true;
}
