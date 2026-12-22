// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"
#include "Elements/PCGUtilsFractureElementBase.h"

#include "PCGGeometryCollectionWriteAttribute.generated.h"

namespace PCGGeometryCollectionWriteAttributeConstants
{
	inline const FName CollectionInputPin = TEXT("GC");
	inline const FName CollectionOutputPin = TEXT("GC");
	inline const FName DefaultAttributeName = TEXT("GC_Selected");
}

/** The type of the Bones attribute GC | Write Attribute writes. */
UENUM()
enum class EPCGGeometryCollectionWriteAttributeType : uint8
{
	/** true for a selected bone, false otherwise. */
	Boolean UMETA(DisplayName="Boolean"),

	/** Selected Value for a selected bone, Unselected Value otherwise. */
	Integer UMETA(DisplayName="Integer32")
};

/**
 * Writes the result of a GC Selection onto the Bones domain: one value per bone, saying whether the selector picked it.
 *
 * A selection is evaluated against one exact collection state, and the next prune or fracture invalidates it. An
 * attribute travels: the revision publisher carries Bones values across every later edit (by bone id), so writing a
 * selection down is how a later node can still ask "which pieces were exterior before the prune" - read it back with
 * GC | Select | Attribute Compare. The collection itself is not changed (same state), so selections authored against
 * the input still resolve against the output.
 */
UCLASS(BlueprintType, ClassGroup=(Procedural), Category="PCGUtils|Fracture",
	meta=(Keywords="Geometry Collection GC GeometryCollection Write Attribute Store Save Remember Selection Selector Result Bones Metadata Tag Flag Mark"))
class PCGKITCHENGEOMETRYCOLLECTION_API UPCGGeometryCollectionWriteAttributeSettings : public UPCGUtilsFractureElementBaseSettings
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return TEXT("GCWriteAttribute"); }
	virtual FText GetDefaultNodeTitle() const override;
	virtual FText GetNodeTooltipText() const override;
	virtual FString GetAdditionalTitleInformation() const override;
#endif

	/**
	 * Required. The Bones-domain attribute written, one value per bone (clusters and root included). Created when the
	 * GC does not have it; when it does, it must already have the type set below. Must not be None, nor the GC's bone
	 * guard attribute (GC_BoneId by default).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	FName AttributeName = PCGGeometryCollectionWriteAttributeConstants::DefaultAttributeName;

	/** Boolean (true when selected) or Integer32 (the two values below). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	EPCGGeometryCollectionWriteAttributeType ValueType = EPCGGeometryCollectionWriteAttributeType::Boolean;

	/** Integer32 value written on the bones the selector selected. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable,
		EditCondition="ValueType == EPCGGeometryCollectionWriteAttributeType::Integer", EditConditionHides))
	int32 SelectedValue = 1;

	/** Integer32 value written on the bones the selector did not select. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable,
		EditCondition="ValueType == EPCGGeometryCollectionWriteAttributeType::Integer", EditConditionHides))
	int32 UnselectedValue = 0;

	/**
	 * When the attribute already exists, leave the values of unselected bones as they are and write only the selected
	 * ones, so several Write Attribute nodes can build one attribute up. A new attribute still gives unselected bones
	 * false or Unselected Value.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(PCG_Overridable))
	bool bKeepUnselectedValues = false;

protected:
	virtual TArray<FPCGPinProperties> InputPinProperties() const override;
	virtual TArray<FPCGPinProperties> OutputPinProperties() const override;
	virtual FPCGElementPtr CreateElement() const override;
};

class PCGKITCHENGEOMETRYCOLLECTION_API FPCGGeometryCollectionWriteAttributeElement : public IPCGElement
{
protected:
	virtual bool ExecuteInternal(FPCGContext* Context) const override;
};
