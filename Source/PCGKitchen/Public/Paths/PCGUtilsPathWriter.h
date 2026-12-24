// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"
#include "Data/PCGPathPoint.h"
#include "Data/PCGUtilsComponentData.h"
#include "Paths/PCGUtilsPathBatch.h"

#include "PCGUtilsPathWriter.generated.h"

class UPCGData;
class UPCGMetadata;
struct FPCGContext;

/** What a node that makes paths puts out. */
UENUM(BlueprintType)
enum class EPCGUtilsPathOutputMode : uint8
{
	/** One point data per path, points in path order. What the path nodes of this plugin and of PCGEx read. */
	Points,
	/** One spline data per path. */
	Spline
};

/** Which path sizes a node writes. */
UENUM(BlueprintType)
enum class EPCGUtilsPathSizeOutput : uint8
{
	/**
	 * Path Width and Path Height are written when the shape has them enabled, and not otherwise, so a sweep after this
	 * node can read them at once.
	 */
	EnabledOnly UMETA(DisplayName = "Enabled On The Shape"),
	/** As Get PCG Path Data does: Extract Width and Extract Height below decide, whether the shape enabled the size or not. */
	PathSettings UMETA(DisplayName = "As Extract Settings")
};

/**
 * The attributes a node writes on each path it makes. The same names and types Get PCG Path Data writes for a path
 * component, so a made path and an authored one go through the same graph.
 */
USTRUCT(BlueprintType)
struct PCGKITCHEN_API FPCGUtilsPathOutputSettings
{
	GENERATED_BODY()

	/**
	 * @Data Boolean written on every point path: true when the last point joins back to the first. Always written
	 * unless the name is None. The path nodes read it under this name by default. (A spline also carries it natively.)
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Output", meta = (PCG_Overridable))
	FName ClosedAttributeName = TEXT("IsClosed");

	/** Write each path's index within its shape. Only shapes that are several paths by nature (a braid, an image) get it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Output", meta = (PCG_Overridable, InlineEditConditionToggle))
	bool bOutputPathIndex = false;

	/** Optional @Data Integer32: the path's index within its shape, from 0. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Output", meta = (PCG_Overridable, EditCondition = "bOutputPathIndex"))
	FName PathIndexAttributeName = TEXT("PathIndex");

	/** Write whether each path is the boundary of a hole. Only shapes that are several paths by nature get it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Output", meta = (PCG_Overridable, InlineEditConditionToggle))
	bool bOutputIsHole = false;

	/** Optional @Data Boolean: true for a path that is the boundary of a hole in another path of the same shape. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Output", meta = (PCG_Overridable, EditCondition = "bOutputIsHole"))
	FName IsHoleAttributeName = TEXT("IsHole");

	/** Point Vector attribute holding each point's arriving tangent. Written only on curved point paths (a curve-fitted image). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Output", AdvancedDisplay, meta = (PCG_Overridable))
	FName ArriveTangentAttributeName = TEXT("ArriveTangent");

	/** Point Vector attribute holding each point's leaving tangent. Written only on curved point paths. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Output", AdvancedDisplay, meta = (PCG_Overridable))
	FName LeaveTangentAttributeName = TEXT("LeaveTangent");

	/** Which of Path Width and Path Height are written. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Output", meta = (PCG_Overridable))
	EPCGUtilsPathSizeOutput SizeOutput = EPCGUtilsPathSizeOutput::EnabledOnly;

	/** Which of the shape's path values are written to @Data, and under which names. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings|Output", meta = (PCG_Overridable))
	FGetPathElementSettingsConfiguration PathSettings;

	/** Every @Data name these settings can write for PathData, for collision checks. */
	void GetWrittenDataNames(const FPathComponentData& PathData, bool bMultiPath, TArray<FName>& OutNames) const;
};

/**
 * Turns a path held as plain values into PCG data. The one place that does: Get PCG Path Data uses it for path
 * components, Path | Create and Path | Create Along Path for Path Shapes. Makes UObjects, so call it from one thread at a
 * time.
 */
namespace PCGUtilsPathWriter
{
	/**
	 * Point data (always UPCGPointArrayData) or spline data for one path. LocalToWorld: the points are in a local space;
	 * point data is moved to world, a spline keeps its points and takes the transform. Curved point paths get the two
	 * tangent attributes. Null when Points is empty.
	 */
	PCGKITCHEN_API UPCGData* CreatePathData(FPCGContext* Context, TArray<FPCGPathPoint>& Points, bool bSpline, bool bLinear, bool bClosed,
		const FTransform* LocalToWorld, FName ArriveTangentName, FName LeaveTangentName);

	/** @Data closed flag, and for PathIndex != INDEX_NONE the optional path index and hole flag. A None name writes nothing. */
	PCGKITCHEN_API void WriteTopology(UPCGMetadata* Metadata, bool bClosed, FName ClosedName, int32 PathIndex, FName PathIndexName, bool bIsHole, FName IsHoleName);

	/** A whole path as PCG data: CreatePathData, WriteTopology, then PathData through Settings. World-space points. */
	PCGKITCHEN_API UPCGData* WritePath(FPCGContext* Context, PCGUtilsPaths::FEvaluatedPath& Path, bool bSpline, bool bMultiPath,
		const FPCGUtilsPathOutputSettings& Settings, const FPathComponentData& PathData);
}
