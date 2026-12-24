// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"
#include "Details/PCGUtilsInputShorthands.h"
#include "Factories/PCGUtilsDynMeshFactoryProvider.h"
#include "Factories/PCGUtilsDynMeshPainterFactory.h"

#include "PCGDynMeshThicknessPainter.generated.h"

/** Configuration of a Thickness Painter. */
UCLASS(BlueprintType, ClassGroup=(Procedural), Category="PCGUtils|DynMesh|Painters")
class PCGKITCHENPAINTER_API UPCGDynMeshThicknessPainterFactoryData : public UPCGUtilsDynMeshPainterFactoryData
{
	GENERATED_BODY()

public:
	UPROPERTY()
	int32 RayCount = 16;

	UPROPERTY()
	double ConeAngle = 60.0;

	UPROPERTY()
	FPCGUtilsInputShorthandDoubleAbs MaxThickness = FPCGUtilsInputShorthandDoubleAbs(50.0, TEXT("MaxThickness"));

	UPROPERTY()
	double Bias = 0.01;

	UPROPERTY()
	int32 Seed = 0;

	UPROPERTY()
	bool bInvert = false;

protected:
	virtual TSharedPtr<FPCGUtilsDynMeshPainterOperation> CreateOperationInternal() const override;
	virtual void AddToCrc(FArchiveCrc32& Ar, bool bFullDataCrc) const override;
};

/**
 * Paints each vertex by how thick the mesh is behind it: rays go inward, in a cone opposite the normal, and the average
 * depth at which they reach the other side is divided by Max Thickness.
 */
UCLASS(BlueprintType, ClassGroup=(Procedural), Category="PCGUtils|DynMesh|Painters",
	meta=(Keywords="DynMesh Painter thickness thin wall depth raycast ray translucency subsurface shape diameter mask"))
class PCGKITCHENPAINTER_API UPCGDynMeshThicknessPainterProviderSettings : public UPCGUtilsDynMeshFactoryProviderSettings
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("DynMeshThicknessPainter"); }
	virtual FText GetDefaultNodeTitle() const override;
	virtual FText GetNodeTooltipText() const override;
	virtual FString GetAdditionalTitleInformation() const override;
#endif
	virtual bool UseSeed() const override { return true; }

	/**
	 * The thickness that paints 1, in world centimetres. Anything thicker is 1 too. Must be greater than Bias.
	 *
	 * @Data mode reads one positive number per target mesh from its @Data domain (attribute default "MaxThickness"):
	 * Integer32, Integer64, Float or Double. The attribute is required on every target.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	FPCGUtilsInputShorthandDoubleAbs MaxThickness = FPCGUtilsInputShorthandDoubleAbs(50.0, TEXT("MaxThickness"));

	/** Off: 1 is thick and 0 thin. On: 1 is thin, ready to use as a translucency mask. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	bool bInvert = false;

	/** Full opening angle of the cone the rays spread over. 0 sends one ray straight in. Wider is smoother on uneven shapes. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable, ClampMin="0", ClampMax="170", Units="Degrees"))
	double ConeAngle = 60.0;

	/** Rays per vertex. More is smoother and proportionally slower. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable, ClampMin="1", UIMax="128"))
	int32 RayCount = 16;

	/**
	 * Starts each ray this far inside the surface, in world centimetres, so it does not hit the surface it leaves. Must
	 * be smaller than the thinnest wall, or rays start outside it. It is added back to the measured depth.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", AdvancedDisplay, meta=(PCG_Overridable, ClampMin="0", Units="cm"))
	double Bias = 0.01;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", AdvancedDisplay, meta=(PCG_Overridable))
	int32 Priority = 0;

	virtual FName GetMainOutputPin() const override;
	virtual UPCGUtilsDynMeshFactoryData* CreateFactory(
		FPCGContext* InContext, UPCGUtilsDynMeshFactoryData* InFactory = nullptr) const override;

protected:
	virtual const FPCGDataTypeBaseId& GetFactoryTypeId() const override;
};
