// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"
#include "PCGData.h"
#include "PCGUtilsSettingsBase.h"
#include "UObject/StrongObjectPtr.h"

#include "PCGUtilsThumbnailCaptureNode.generated.h"

/**
 * What one capture node received. A PCG component cannot keep Builder data as its generated output (Builders are not
 * serialized, and the engine drops them), so the thumbnail run takes the data from inside the graph instead.
 */
struct FPCGUtilsThumbnailCapture
{
	FPCGDataCollection Data;
	/** Keeps the captured data alive until the picture is made. */
	TArray<TStrongObjectPtr<const UPCGData>> Keep;
	bool bRan = false;

	/** A new capture, and the id a capture node finds it by. */
	static TSharedRef<FPCGUtilsThumbnailCapture> Open(int32& OutId);
	static TSharedPtr<FPCGUtilsThumbnailCapture> Find(int32 Id);
	static void Close(int32 Id);
};

/**
 * Internal to Update Builder Thumbnail, and not in the node palette: hands everything on its input to the capture
 * with its id. It has no output and changes nothing.
 */
UCLASS(MinimalAPI, ClassGroup=(Procedural), meta=(Hidden))
class UPCGUtilsThumbnailCaptureSettings : public UPCGUtilsSettingsBase
{
	GENERATED_BODY()

public:
	UPCGUtilsThumbnailCaptureSettings();

#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return FName(TEXT("ThumbnailCapture")); }
	virtual FText GetDefaultNodeTitle() const override { return NSLOCTEXT("PCGUtilsThumbnailCapture", "Title", "Thumbnail Capture"); }
	virtual EPCGSettingsType GetType() const override { return EPCGSettingsType::Debug; }
#endif
	virtual TArray<FPCGPinProperties> InputPinProperties() const override;
	virtual TArray<FPCGPinProperties> OutputPinProperties() const override { return {}; }

	/** The capture this node writes to. Set by the thumbnail run; 0 writes nowhere. */
	UPROPERTY()
	int32 CaptureId = 0;

protected:
	virtual FPCGElementPtr CreateElement() const override;
};

class FPCGUtilsThumbnailCaptureElement : public IPCGElement
{
public:
	virtual bool CanExecuteOnlyOnMainThread(FPCGContext* Context) const override { return true; }
	/** It exists for its side effect, so a cached result would capture nothing. */
	virtual bool IsCacheable(const UPCGSettings* InSettings) const override { return false; }

protected:
	virtual bool ExecuteInternal(FPCGContext* Context) const override;
};
