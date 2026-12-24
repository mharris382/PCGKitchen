// Copyright Max Harris

#pragma once

#include "Factories/PCGUtilsDynMeshBuilderFactory.h"
#include "Elements/PCGUtilsDynMeshProcessOperation.h"

#include "PCGUtilsDynMeshOperandProcessBuilderFactory.generated.h"

/**
 * Binary Builder expression. The primary (InA) is the frame: the operand (InB) is placed in the primary's bounding box by
 * the parts of the operand's own fitting that OperandFitting applies (none, on a node made since 2026-12-23), and then the
 * two are combined (2026-12-18). The result is one finished mesh that
 * carries the primary's fitting. A legacy rerun of the chain (Rerun Builder Chain) fits the primary to the seed first,
 * and then the operand to the primary.
 */
UCLASS(ClassGroup=(Procedural), Category="PCGUtils|DynMesh|Builders")
class PCGKITCHENDYNMESH_API UPCGUtilsDynMeshOperandProcessBuilderFactoryData : public UPCGUtilsDynMeshBuilderFactoryData
{
	GENERATED_BODY()

public:
	UPROPERTY()
	TObjectPtr<const UPCGUtilsDynMeshBuilderFactoryData> PrimaryBuilder;

	UPROPERTY()
	TObjectPtr<const UPCGUtilsDynMeshBuilderFactoryData> OperandBuilder;

	/** Immutable settings snapshot; contains no hard UObject references or authoring context. */
	TSharedPtr<const FPCGUtilsDynMeshProcessOperation> Operation;

	UPROPERTY()
	uint32 OperationConfigCrc = 0;

	/** A sequential fold's second or later operand: handed to the operation as Invocation.bContinuesFold. */
	UPROPERTY()
	bool bContinuesFold = false;

	/**
	 * Which parts of the operand's own fitting apply when it is fitted to the primary's box (the node's Fitting settings).
	 * Off: the operand keeps its own size with its pivot on the primary's frame. Defaults to everything on here, which is
	 * what this data did before the setting existed: the node writes its own value in, so this default only matters to
	 * data built directly in C++ (tests).
	 */
	UPROPERTY()
	FPCGUtilsOptionalFittingSettings OperandFitting = FPCGUtilsOptionalFittingSettings::MakeAll();

	virtual bool GetCarriedFitting(FPCGUtilsFittingDetails& OutFitting) const override
	{
		return PrimaryBuilder && OperandBuilder && PrimaryBuilder->GetCarriedFitting(OutFitting);
	}

	/** InA, as for DynMesh inputs. */
	virtual const UPCGUtilsDynMeshBuilderFactoryData* GetDataDomainSource() const override { return PrimaryBuilder; }

protected:
	virtual void CopyNativeMembersTo(UPCGUtilsDynMeshBuilderFactoryData& Copy) const override;
	virtual TSharedPtr<FPCGUtilsDynMeshBuilderOperation> CreateOperationInternal() const override;
	virtual void AddToCrc(FArchiveCrc32& Ar, bool bFullDataCrc) const override;
};
