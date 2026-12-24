// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"
#include "Details/PCGUtilsInputShorthands.h"
#include "Factories/PCGUtilsDynMeshFactoryProvider.h"
#include "Factories/PCGUtilsDynMeshPainterFactory.h"

#include "PCGDynMeshAmbientOcclusionPainter.generated.h"

class UPCGDynamicMeshData;

namespace PCGUtilsPainterAmbientOcclusionConstants
{
	inline const FName OccludersPin = TEXT("Occluders");
}

/** Configuration of an Ambient Occlusion Painter. */
UCLASS(BlueprintType, ClassGroup=(Procedural), Category="PCGUtils|DynMesh|Painters")
class PCGKITCHENPAINTER_API UPCGDynMeshAmbientOcclusionPainterFactoryData : public UPCGUtilsDynMeshPainterFactoryData
{
	GENERATED_BODY()

public:
	UPROPERTY()
	TArray<TObjectPtr<const UPCGDynamicMeshData>> OccluderMeshes;

	UPROPERTY()
	int32 RayCount = 64;

	UPROPERTY()
	FPCGUtilsInputShorthandDoubleAbs MaxDistance = FPCGUtilsInputShorthandDoubleAbs(100.0, TEXT("OcclusionDistance"));

	UPROPERTY()
	double Bias = 0.1;

	UPROPERTY()
	int32 Seed = 0;

	UPROPERTY()
	bool bIncludeSelf = true;

	UPROPERTY()
	bool bInvert = false;

	/** Whether each occluder is placed by its own target actor. */
	UPROPERTY()
	bool bOccludersAreActorLocal = true;

protected:
	virtual TSharedPtr<FPCGUtilsDynMeshPainterOperation> CreateOperationInternal() const override;
	virtual void AddToCrc(FArchiveCrc32& Ar, bool bFullDataCrc) const override;
};

/**
 * Paints each vertex by how open its surroundings are: the share of rays, over the half sphere its normal points into,
 * that travel Max Distance without hitting the mesh or an occluder.
 */
UCLASS(BlueprintType, ClassGroup=(Procedural), Category="PCGUtils|DynMesh|Painters",
	meta=(Keywords="DynMesh Painter ambient occlusion AO raycast ray crevice cavity dirt shadow exposed sheltered occluder mask"))
class PCGKITCHENPAINTER_API UPCGDynMeshAmbientOcclusionPainterProviderSettings : public UPCGUtilsDynMeshFactoryProviderSettings
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("DynMeshAmbientOcclusionPainter"); }
	virtual FText GetDefaultNodeTitle() const override;
	virtual FText GetNodeTooltipText() const override;
	virtual FString GetAdditionalTitleInformation() const override;
	/** Each occluder is in its own target actor's space and is placed by it before tracing. */
	virtual bool UsesLocalSpaceConversion() const override { return true; }
#endif
	virtual bool UseSeed() const override { return true; }

	/** Rays per vertex. More is smoother and proportionally slower. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable, ClampMin="1", UIMax="256"))
	int32 RayCount = 64;

	/**
	 * How far a ray looks for something in the way, in world centimetres. Short distances find crevices, long ones whole
	 * rooms. 0 is unlimited, which paints the inside of any closed space fully occluded.
	 *
	 * @Data mode reads one non-negative number per target mesh from its @Data domain (attribute default
	 * "OcclusionDistance"): Integer32, Integer64, Float or Double. The attribute is required on every target.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	FPCGUtilsInputShorthandDoubleAbs MaxDistance = FPCGUtilsInputShorthandDoubleAbs(100.0, TEXT("OcclusionDistance"));

	/** Off: 1 is open and 0 fully occluded. On: 1 is fully occluded, ready to use as a dirt mask. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	bool bInvert = false;

	/** Let the painted mesh block its own rays. Off, only the meshes on the Occluders pin do. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	bool bIncludeSelf = true;

	/**
	 * Lifts each ray's start off the surface along the normal, in world centimetres, so a ray does not hit the surface it
	 * leaves. Raise it if flat areas come out speckled; anything closer than this is missed.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", AdvancedDisplay, meta=(PCG_Overridable, ClampMin="0", Units="cm"))
	double Bias = 0.1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", AdvancedDisplay, meta=(PCG_Overridable))
	int32 Priority = 0;

	virtual FName GetMainOutputPin() const override;
	virtual UPCGUtilsDynMeshFactoryData* CreateFactory(
		FPCGContext* InContext, UPCGUtilsDynMeshFactoryData* InFactory = nullptr) const override;

protected:
	virtual const FPCGDataTypeBaseId& GetFactoryTypeId() const override;
	virtual TArray<FPCGPinProperties> InputPinProperties() const override;
};
