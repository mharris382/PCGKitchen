#pragma once

#include "CoreMinimal.h"
#include "Components/PCGSplineComponent.h"
#include "PCGChildSplineComponent.generated.h"

class AActor;

UENUM(BlueprintType)
enum class EPCGChildSplineEndpointTangentMode : uint8
{
	Automatic UMETA(DisplayName = "Automatic"),
	Linear UMETA(DisplayName = "Linear"),
	Free UMETA(DisplayName = "Free")
};

/** Which tangents a child spline copies from the tracked spline, and which part of each: direction, length (magnitude), or both. */
UENUM(BlueprintType)
enum class EPCGChildSplineTangentCopy : uint8
{
	/** No tangents: the child's tangents are automatic, from its own points. */
	None UMETA(DisplayName = "None"),
	/** Arrive and leave tangents, exactly. */
	Both UMETA(DisplayName = "Both"),
	/** The arrive tangent; the leave tangent is automatic. */
	Arrive UMETA(DisplayName = "Arrive"),
	/** The leave tangent; the arrive tangent is automatic. */
	Leave UMETA(DisplayName = "Leave"),
	/** Both tangents' directions, with the lengths of the automatic tangents. */
	BothDirection UMETA(DisplayName = "Both Direction Only"),
	/** Both tangents' lengths, along the automatic tangents' directions. */
	BothMagnitude UMETA(DisplayName = "Both Magnitude Only"),
	/** The arrive tangent's direction; everything else automatic. */
	ArriveDirection UMETA(DisplayName = "Arrive Direction Only"),
	/** The arrive tangent's length; everything else automatic. */
	ArriveMagnitude UMETA(DisplayName = "Arrive Magnitude Only"),
	/** The leave tangent's direction; everything else automatic. */
	LeaveDirection UMETA(DisplayName = "Leave Direction Only"),
	/** The leave tangent's length; everything else automatic. */
	LeaveMagnitude UMETA(DisplayName = "Leave Magnitude Only")
};

/**
 * A spline made from a normalized portion of a tracked spline: the one it is attached to, or a tagged one on another
 * actor. The tracked points are rebuilt from that spline; the extra points at either end belong to the user and are kept.
 *
 * The component's own transform, relative to what it is attached to, offsets the path from the tracked spline: at zero
 * the path lies on the tracked spline, and moving, rotating or scaling the component moves the path with it.
 *
 * In the viewport, Alt-drag from the first, last or any extra point adds an extra point, and Delete removes extra points.
 * Both keep the two point counts up to date.
 */
UCLASS(ClassGroup = "PCG", meta = (BlueprintSpawnableComponent), BlueprintType, Blueprintable)
class PCGKITCHENCOMPONENTS_API UPCGChildSplineComponent : public UPCGSplineComponent
{
	GENERATED_BODY()

public:
	UPCGChildSplineComponent(const FObjectInitializer& ObjectInitializer);

	/** Copy from a tagged spline on another actor instead of the attached parent spline. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PCG|Child Spline|Source")
	bool bCopyExternalSpline = false;

	/** Actor searched for the external source spline. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PCG|Child Spline|Source", meta = (EditCondition = "bCopyExternalSpline"))
	TObjectPtr<AActor> ExternalSplineActor = nullptr;

	/** The first spline component with this component tag is used. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PCG|Child Spline|Source", meta = (EditCondition = "bCopyExternalSpline"))
	FName ExternalSplineComponentTag = NAME_None;

	/** Normalized source time. Open sources clamp to [0,1]; closed sources wrap. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PCG|Child Spline")
	float CopySplineStartTime = 0.0f;

	/** Normalized source time. On a closed source, an end before the start crosses the loop seam. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PCG|Child Spline")
	float CopySplineEndTime = 0.5f;

	/** Extra points before the tracked part. Raising it adds points outward from the start; lowering it removes the outermost. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PCG|Child Spline", meta = (ClampMin = 0))
	int32 FreeStartPointCount = 0;

	/** Extra points after the tracked part. Raising it adds points outward from the end; lowering it removes the outermost. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PCG|Child Spline", meta = (ClampMin = 0))
	int32 FreeEndingPointCount = 0;

	/** How far past the end of the path, along its direction, an extra point is placed when a point count is raised. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PCG|Child Spline", AdvancedDisplay, meta = (ClampMin = 0.1, Units = "cm"))
	float NewPointDistance = 25.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PCG|Child Spline")
	EPCGChildSplineEndpointTangentMode StartTangentMode = EPCGChildSplineEndpointTangentMode::Automatic;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PCG|Child Spline")
	EPCGChildSplineEndpointTangentMode EndTangentMode = EPCGChildSplineEndpointTangentMode::Automatic;

	/** Added to every tracked point, in the tracked spline's local space. Extra points are not moved by it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PCG|Child Spline")
	FVector Offset = FVector::ZeroVector;

	/**
	 * The position axes copied from the tracked spline (all by default). On an axis that is off, tracked points sit at
	 * Offset's value on that axis, in this spline's local space: turn Z off to flatten the copy.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PCG|Child Spline", AdvancedDisplay,
		meta = (Bitmask, BitmaskEnum = "/Script/PCGKitchenDynMesh.EPCGUtilsElementAxisFlags"))
	int32 CopyPositionAxes = 7;

	/** The rotation copied from the tracked spline: X is Roll, Y is Pitch, Z is Yaw (all by default). An axis that is off is 0. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PCG|Child Spline", AdvancedDisplay,
		meta = (Bitmask, BitmaskEnum = "/Script/PCGKitchenDynMesh.EPCGUtilsElementAxisFlags"))
	int32 CopyRotationAxes = 7;

	/** The scale axes copied from the tracked spline (none by default). An axis that is off is 1. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PCG|Child Spline", AdvancedDisplay,
		meta = (Bitmask, BitmaskEnum = "/Script/PCGKitchenDynMesh.EPCGUtilsElementAxisFlags"))
	int32 CopyScaleAxes = 0;

	/**
	 * The tangents copied from the tracked spline (Both by default), so the copy follows the tracked curve exactly. The
	 * first and last tracked points follow Start / End Tangent Mode instead, unless that is Free.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PCG|Child Spline", AdvancedDisplay)
	EPCGChildSplineTangentCopy CopyTangents = EPCGChildSplineTangentCopy::Both;

#if WITH_EDITORONLY_DATA
	/**
	 * Viewport only: where this spline lies on the tracked spline, draw it this many pixels to the side, so the tracked
	 * spline can still be clicked. The points themselves do not move. 0 draws the spline exactly where it is.
	 */
	UPROPERTY(EditAnywhere, Category = "Editor", AdvancedDisplay, meta = (ClampMin = 0, UIMax = 40))
	float OverlapDisplayOffset = 16.0f;
#endif

	/** Rebuild from the attached parent spline. Safe to use after editing the parent. */
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "PCG|Child Spline")
	void RefreshSpline();

	/** Get the external tagged spline, or the attached parent spline when external copying is disabled. */
	UFUNCTION(BlueprintPure, Category = "Child Spline|Source")
	USplineComponent* GetSourceSpline() const;

	/** Index of the first point copied from the tracked spline; every point before it is an extra start point. */
	int32 GetFirstTrackedPointIndex() const;

	/** Index of the last point copied from the tracked spline; every point after it is an extra end point. */
	int32 GetLastTrackedPointIndex() const;

	bool IsFreePoint(int32 PointIndex) const;

	/**
	 * Where a point dragged out of PointIndex goes: the index to give InsertFreePoint. Only the first point, the last
	 * point and extra points can be dragged out of; INDEX_NONE for the others.
	 */
	int32 FindInsertIndexForDrag(int32 PointIndex, const FVector& WorldDrag) const;

	/** Adds an extra point and raises the count on its side. False, changing nothing, if it would split the tracked part. */
	bool InsertFreePoint(int32 InsertIndex, const FVector& WorldLocation);

	/** Removes the extra points among PointIndices and lowers the counts. Tracked points are ignored. Returns how many went. */
	int32 RemoveFreePoints(const TSet<int32>& PointIndices);

	virtual void OnRegister() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	/** Without a tracked spline the child settings have nothing to act on: they show but are disabled (Source stays editable). */
	virtual bool CanEditChange(const FProperty* InProperty) const override;
	virtual void PostEditComponentMove(bool bFinished) override;
#endif

protected:
	virtual ESplineLoopMode GetSplineLoopMode() override { return ESplineLoopMode::OpenLoopOnly; }

private:
	uint32 CalculateSourceHash() const;

	/** Tracked spline's local space to this component's. Identity when attached to it: the relative transform is the offset. */
	FTransform GetSourceToLocal(const USplineComponent& Source) const;

	/** Where the next extra point goes: NewPointDistance past Points' first or last point, along the path. Local space. */
	FSplinePoint MakeNextFreePoint(const TArray<FSplinePoint>& Points, bool bAtStart) const;

	// How many extra points the spline's current points hold, which lags the two counts above until the next refresh.
	// Saved with the points, or the extra points could not be told apart after a load. Never shown, but declared visible
	// because a construction script rerun only carries over visible properties. INDEX_NONE: not known yet.
	UPROPERTY(VisibleAnywhere, Category = "PCG|Child Spline", AdvancedDisplay, meta = (EditCondition = "false", EditConditionHides))
	int32 PreservedFreeStartPointCount = INDEX_NONE;

	UPROPERTY(VisibleAnywhere, Category = "PCG|Child Spline", AdvancedDisplay, meta = (EditCondition = "false", EditConditionHides))
	int32 PreservedFreeEndPointCount = INDEX_NONE;

	uint32 LastSourceHash = 0;
	bool bRefreshingSpline = false;
};
