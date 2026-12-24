#include "Elements/Attributes/PCGMaterial.h"

#include "Data/PCGDynamicMeshData.h"
#include "Data/PCGDynamicMeshSelectionData.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "GeometryScript/GeometryScriptSelectionTypes.h"
#include "PCGContext.h"
#include "PCGNode.h"
#include "PCGPin.h"
#include "UDynamicMesh.h"
#include "Factories/PCGUtilsDynMeshBuilderFactory.h"
#include "PCGParamData.h"
#include "Metadata/PCGMetadataAttributeTpl.h"
#include "Utils/PCGLogErrors.h"

#define LOCTEXT_NAMESPACE "PCGMaterial"

UPCGMaterialSettings::UPCGMaterialSettings()
{
	Material.Attribute.Update(TEXT("@Data.Material"));
	DefaultMaterial.Attribute.Update(TEXT("@Data.DefaultMaterial"));
}

FString UPCGMaterialSettings::GetAdditionalTitleInformation() const
{
	return Mode == EPCGUtilsDynMeshMaterialAssignMode::Assign
		? FString()
		: StaticEnum<EPCGUtilsDynMeshMaterialAssignMode>()->GetDisplayNameTextByValue(static_cast<int64>(Mode)).ToString();
}

#if WITH_EDITOR
FText UPCGMaterialSettings::GetDefaultNodeTitle() const
{
	return LOCTEXT("Title", "DynMesh | Set Material");
}

FText UPCGMaterialSettings::GetNodeTooltipText() const
{
	return LOCTEXT("Tooltip", "Assigns one material to a Dynamic Mesh, or only to a selection of it. With a selection, the selected triangles move to the slot that already holds the material, or to a new slot if none does; everything else is left as it was. Assign If Unassigned and Fill Empty Slots instead give Default Material to meshes or slots that have no material, and leave the rest alone.");
}

void UPCGMaterialSettings::ApplyDeprecationBeforeUpdatePins(
	UPCGNode* InOutNode, TArray<TObjectPtr<UPCGPin>>& InputPins, TArray<TObjectPtr<UPCGPin>>& OutputPins)
{
	Super::ApplyDeprecationBeforeUpdatePins(InOutNode, InputPins, OutputPins);
	if (InOutNode)
	{
		InOutNode->RenameOutputPin(PCGPinConstants::DefaultInputLabel, GetMainOutputPinLabel());
	}
}
#endif


FPCGElementPtr UPCGMaterialSettings::CreateElement() const
{
	return MakeShared<FPCGMaterialElement>();
}

TSharedPtr<const FPCGUtilsDynMeshProcessOperation> UPCGMaterialSettings::CreateProcessOperation(
	FPCGContext* InContext) const
{
	// Soft references are resolved here, while this node executes. A deferred operation runs from a
	// materializer's context and must not perform a synchronous load at that point.
	TSharedPtr<FPCGUtilsDynMeshMaterialOperation> Operation = MakeShared<FPCGUtilsDynMeshMaterialOperation>();
	const bool bAssign = Mode == EPCGUtilsDynMeshMaterialAssignMode::Assign;
	Operation->Mode = Mode;
	Operation->MaterialInput = Material;
	Operation->DefaultMaterialInput = DefaultMaterial;
	// The constants live in the two pointers; the copies keep only where the value comes from.
	Operation->MaterialInput.Constant.Reset();
	Operation->DefaultMaterialInput.Constant.Reset();
	if (bAssign && Material.IsConstant())
	{
		Operation->AssignedMaterial = Material.Constant.LoadSynchronous();
	}
	if (DefaultMaterial.IsConstant())
	{
		Operation->DefaultMaterial = DefaultMaterial.Constant.LoadSynchronous();
	}
	// Before 2026-12-22 both were plain soft references, and an attribute named Material or DefaultMaterial on the
	// global Overrides pin set them. As shorthands the engine now looks there for "Material/Constant", so graphs wired
	// the old way are read here: one attribute set on Overrides, the old attribute name, a Soft Object Path or String.
	// A connection to the setting's own pin wins, and a setting in @Data mode is left alone.
	if (InContext)
	{
		const TArray<FPCGTaggedData> GlobalOverrides = InContext->InputData.GetParamsByPin(PCGPinConstants::DefaultParamsLabel);
		const UPCGParamData* OverrideSet = GlobalOverrides.Num() == 1 ? Cast<UPCGParamData>(GlobalOverrides[0].Data) : nullptr;
		const UPCGMetadata* OverrideMetadata = OverrideSet ? OverrideSet->ConstMetadata() : nullptr;
		const auto ReadLegacyOverride = [InContext, OverrideMetadata](FName Name, bool bConstant, TObjectPtr<UMaterialInterface>& OutMaterial)
		{
			if (!OverrideMetadata || !bConstant || !InContext->InputData.GetParamsByPin(Name).IsEmpty())
			{
				return;
			}
			const FPCGMetadataAttributeBase* Attribute = OverrideMetadata->GetConstAttribute(Name);
			if (!Attribute)
			{
				return;
			}
			FSoftObjectPath Path;
			if (Attribute->GetTypeId() == PCG::Private::MetadataTypes<FSoftObjectPath>::Id)
			{
				Path = static_cast<const FPCGMetadataAttribute<FSoftObjectPath>*>(Attribute)->GetValueFromItemKey(PCGFirstEntryKey);
			}
			else if (Attribute->GetTypeId() == PCG::Private::MetadataTypes<FString>::Id)
			{
				Path = FSoftObjectPath(static_cast<const FPCGMetadataAttribute<FString>*>(Attribute)->GetValueFromItemKey(PCGFirstEntryKey));
			}
			else
			{
				return;
			}
			if (IsInGameThread() || Path.ResolveObject())
			{
				OutMaterial = Cast<UMaterialInterface>(IsInGameThread() ? Path.TryLoad() : Path.ResolveObject());
			}
		};
		if (bAssign)
		{
			ReadLegacyOverride(GET_MEMBER_NAME_CHECKED(UPCGMaterialSettings, Material), Material.IsConstant(), Operation->AssignedMaterial);
		}
		ReadLegacyOverride(GET_MEMBER_NAME_CHECKED(UPCGMaterialSettings, DefaultMaterial), DefaultMaterial.IsConstant(), Operation->DefaultMaterial);
	}
	Operation->MaterialSlot = FMath::Max(0, MaterialSlot);
	Operation->bAssignToAllTriangles = bAssignToAllTriangles;

	// @Data values of the inputs this node can see are loaded now, on the game thread. A value that only exists when
	// a Builder is realised (its seed supplies it) is resolved by the operation at that point.
	if (InContext && IsInGameThread() && ((bAssign && Material.IsAttribute()) || DefaultMaterial.IsAttribute()))
	{
		const auto Prepare = [&Operation](const FPCGUtilsInputShorthandMaterial& Input, const UPCGData* Data)
		{
			FSoftObjectPath Path;
			FText Unused;
			if (!Data || !Input.IsAttribute() || !Input.TryReadDataValue(Data, Path, Unused) || Path.IsNull()
				|| Operation->PreparedMaterials.Contains(Path))
			{
				return;
			}
			if (UMaterialInterface* Loaded = Cast<UMaterialInterface>(Path.TryLoad()))
			{
				Operation->PreparedMaterials.Add(Path, Loaded);
			}
		};
		for (const FPCGTaggedData& Input : InContext->InputData.GetInputsByPin(GetMainInputPinLabel()))
		{
			const UPCGData* Data = Input.Data;
			if (const UPCGDynamicMeshSelectionData* Selection = Cast<UPCGDynamicMeshSelectionData>(Data))
			{
				// A Selection reads its mesh's attributes at evaluation; prepare from both.
				Prepare(Material, bAssign ? Selection->GetSourceMeshData() : nullptr);
				Prepare(DefaultMaterial, Selection->GetSourceMeshData());
			}
			if (bAssign) { Prepare(Material, Data); }
			Prepare(DefaultMaterial, Data);
		}
	}
	return Operation;
}

bool FPCGUtilsDynMeshMaterialOperation::SupportsParallelExecute() const
{
	const bool bReadsMaterial = Mode == EPCGUtilsDynMeshMaterialAssignMode::Assign && MaterialInput.IsAttribute();
	return !bReadsMaterial && !DefaultMaterialInput.IsAttribute();
}

void FPCGUtilsDynMeshMaterialOperation::GatherReferencedObjects(TArray<const UObject*>& OutObjects) const
{
	OutObjects.Add(AssignedMaterial.Get());
	OutObjects.Add(DefaultMaterial.Get());
	for (const TPair<FSoftObjectPath, TObjectPtr<UMaterialInterface>>& Prepared : PreparedMaterials)
	{
		OutObjects.Add(Prepared.Value.Get());
	}
}

FPCGUtilsDynMeshMaterialOperation::EResolve FPCGUtilsDynMeshMaterialOperation::ResolveMaterial(
	const FPCGUtilsDynMeshProcessInvocation& Invocation, bool bDefaultInput, bool bRequired,
	UMaterialInterface*& OutMaterial) const
{
	OutMaterial = nullptr;
	const FPCGUtilsInputShorthandMaterial& Input = bDefaultInput ? DefaultMaterialInput : MaterialInput;
	const FText Label = bDefaultInput ? LOCTEXT("DefaultMaterialLabel", "Default Material") : LOCTEXT("MaterialLabel", "Material");

	if (Input.IsConstant())
	{
		OutMaterial = bDefaultInput ? DefaultMaterial.Get() : AssignedMaterial.Get();
		if (!OutMaterial && bRequired)
		{
			if (bDefaultInput)
			{
				PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("DefaultUnset",
					"DynMesh | Set Material (input {0}): Default Material is not set, and this mesh needs it. Pick a material, or read it from @Data."),
					FText::AsNumber(Invocation.InputIndex)), Invocation.Context);
			}
			else
			{
				// The wording and severity this node has always used.
				PCGLog::LogWarningOnGraph(
					LOCTEXT("MissingMaterial", "Material has no valid material to assign."), Invocation.Context);
			}
			return EResolve::Failed;
		}
		return EResolve::Ok;
	}

	const UPCGDynamicMeshData* Source = Invocation.SourceMeshData ? Invocation.SourceMeshData : Invocation.MeshData;
	FSoftObjectPath Path;
	FText ReadError;
	if (!Input.TryReadDataValue(Source, Path, ReadError, Label, Invocation.InputIndex))
	{
		PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("ReadFailed", "DynMesh | Set Material: {0}"), ReadError), Invocation.Context);
		return EResolve::Failed;
	}
	const FText AttributeText = FText::FromString(Input.Attribute.ToString());
	if (Path.IsNull())
	{
		if (!bRequired)
		{
			return EResolve::Ok;
		}
		PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("EmptyPath",
			"DynMesh | Set Material: {0} (input {1}): attribute '{2}' holds an empty path, and this mesh needs a material."),
			Label, FText::AsNumber(Invocation.InputIndex), AttributeText), Invocation.Context);
		return EResolve::Failed;
	}

	const UObject* Object = nullptr;
	if (const TObjectPtr<UMaterialInterface>* Prepared = PreparedMaterials.Find(Path))
	{
		Object = Prepared->Get();
	}
	if (!Object)
	{
		Object = Path.ResolveObject();
	}
	if (!Object)
	{
		if (!IsInGameThread())
		{
			PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("NotLoadedOffThread",
				"DynMesh | Set Material: {0} (input {1}): '{2}' from attribute '{3}' is not loaded, and it cannot be loaded from a worker thread. Load it before this mesh is built."),
				Label, FText::AsNumber(Invocation.InputIndex), FText::FromString(Path.ToString()), AttributeText), Invocation.Context);
			return EResolve::Failed;
		}
		Object = Path.TryLoad();
	}
	if (!Object)
	{
		PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("LoadFailed",
			"DynMesh | Set Material: {0} (input {1}): '{2}' from attribute '{3}' could not be loaded. It must be the path of a material."),
			Label, FText::AsNumber(Invocation.InputIndex), FText::FromString(Path.ToString()), AttributeText), Invocation.Context);
		return EResolve::Failed;
	}
	OutMaterial = const_cast<UMaterialInterface*>(Cast<UMaterialInterface>(Object));
	if (!OutMaterial)
	{
		PCGLog::LogErrorOnGraph(FText::Format(LOCTEXT("NotAMaterial",
			"DynMesh | Set Material: {0} (input {1}): '{2}' from attribute '{3}' is a {4}, not a material."),
			Label, FText::AsNumber(Invocation.InputIndex), FText::FromString(Path.ToString()), AttributeText,
			FText::FromString(Object->GetClass()->GetName())), Invocation.Context);
		return EResolve::Failed;
	}
	return EResolve::Ok;
}

bool FPCGUtilsDynMeshMaterialOperation::Execute(
	const FPCGUtilsDynMeshProcessInvocation& Invocation,
	FPCGUtilsDynMeshProcessOutcome& OutOutcome) const
{
	if (!Invocation.MeshData)
	{
		return false;
	}
	return Mode == EPCGUtilsDynMeshMaterialAssignMode::Assign
		? ExecuteAssign(Invocation, OutOutcome)
		: ExecuteFallback(Invocation, OutOutcome);
}

bool FPCGUtilsDynMeshMaterialOperation::ExecuteAssign(
	const FPCGUtilsDynMeshProcessInvocation& Invocation,
	FPCGUtilsDynMeshProcessOutcome& OutOutcome) const
{
	UPCGDynamicMeshData* MeshData = Invocation.MeshData;
	UMaterialInterface* Assigned = nullptr;
	if (ResolveMaterial(Invocation, /*bDefaultInput=*/false, /*bRequired=*/true, Assigned) != EResolve::Ok)
	{
		return false;
	}

	UDynamicMesh* DynamicMesh = MeshData->GetMutableDynamicMesh();
	UE::Geometry::FDynamicMesh3* Mesh = DynamicMesh ? DynamicMesh->GetMeshPtr() : nullptr;
	if (!Mesh)
	{
		return false;
	}

	// Only material IDs and the material array change; vertices and triangles are untouched.
	OutOutcome.SelectionOutcome = EPCGUtilsDynMeshProcessSelectionOutcome::Preserve;

	if (!Mesh->HasAttributes())
	{
		Mesh->EnableAttributes();
	}
	if (!Mesh->Attributes()->HasMaterialID())
	{
		Mesh->Attributes()->EnableMaterialID();
	}
	UE::Geometry::FDynamicMeshMaterialAttribute* MaterialIDs = Mesh->Attributes()->GetMaterialID();

	if (!Invocation.SelectionData)
	{
		if (bAssignToAllTriangles)
		{
			for (const int32 TriangleID : Mesh->TriangleIndicesItr())
			{
				MaterialIDs->SetValue(TriangleID, MaterialSlot);
			}
			if (MaterialSlot == 0)
			{
				MeshData->SetMaterials({Assigned});
				return true;
			}
		}

		// A slot other than 0, or triangles left where they are: the other slots keep what they hold.
		TArray<UMaterialInterface*> SlotMaterials;
		for (UMaterialInterface* ExistingMaterial : MeshData->GetMaterials())
		{
			SlotMaterials.Add(ExistingMaterial);
		}
		if (SlotMaterials.Num() <= MaterialSlot)
		{
			SlotMaterials.SetNumZeroed(MaterialSlot + 1);
		}
		SlotMaterials[MaterialSlot] = Assigned;
		MeshData->SetMaterials(SlotMaterials);
		return true;
	}

	TArray<UMaterialInterface*> Materials;
	for (UMaterialInterface* ExistingMaterial : MeshData->GetMaterials())
	{
		Materials.Add(ExistingMaterial);
	}

	// The list must cover every slot a triangle already uses. A mesh that arrives with no list, or with a list
	// shorter than its triangles' slots, is given slots for them rather than refused: the default material where
	// there was no list at all, empty slots where an existing list fell short. An ID no list should be grown to
	// reach (see MaxMaterialSlots) is left as it is.
	int32 HighestSlotInUse = 0;
	for (const int32 TriangleID : Mesh->TriangleIndicesItr())
	{
		const int32 Slot = MaterialIDs->GetValue(TriangleID);
		if (Slot < MaxMaterialSlots)
		{
			HighestSlotInUse = FMath::Max(HighestSlotInUse, Slot);
		}
	}
	const bool bHadNoMaterials = Materials.IsEmpty();
	UMaterialInterface* OutsideMaterial = nullptr;
	if (bHadNoMaterials && ResolveMaterial(Invocation, /*bDefaultInput=*/true, /*bRequired=*/false, OutsideMaterial) != EResolve::Ok)
	{
		return false;
	}
	while (Materials.Num() <= HighestSlotInUse)
	{
		Materials.Add(bHadNoMaterials ? OutsideMaterial : nullptr);
	}

	// Reuse the slot that already holds this material; add one only if none does.
	int32 SelectionMaterialID = bHadNoMaterials ? INDEX_NONE : Materials.IndexOfByKey(Assigned);
	if (SelectionMaterialID == INDEX_NONE)
	{
		SelectionMaterialID = Materials.Add(Assigned);
	}

	FGeometryScriptMeshSelection Selection;
	Selection.SetSelection(Invocation.SelectionData->GetSelection());
	TArray<int32> TriangleIDs;
	Selection.ConvertToMeshIndexArray(*Mesh, TriangleIDs, EGeometryScriptIndexType::Triangle);
	int32 InvalidTriangleCount = 0;
	for (const int32 TriangleID : TriangleIDs)
	{
		if (Mesh->IsTriangle(TriangleID))
		{
			MaterialIDs->SetValue(TriangleID, SelectionMaterialID);
		}
		else
		{
			++InvalidTriangleCount;
		}
	}
	if (InvalidTriangleCount > 0)
	{
		PCGLog::LogWarningOnGraph(FText::Format(
			LOCTEXT("InvalidTriangles", "Material ignored {0} invalid or stale selected triangles."),
			FText::AsNumber(InvalidTriangleCount)), Invocation.Context);
	}
	MeshData->SetMaterials(Materials);
	return true;
}

bool FPCGUtilsDynMeshMaterialOperation::ExecuteFallback(
	const FPCGUtilsDynMeshProcessInvocation& Invocation,
	FPCGUtilsDynMeshProcessOutcome& OutOutcome) const
{
	UPCGDynamicMeshData* MeshData = Invocation.MeshData;
	// Topology never changes, whatever is written.
	OutOutcome.SelectionOutcome = EPCGUtilsDynMeshProcessSelectionOutcome::Preserve;

	// Everything is decided on a read-only view first: a mesh that needs nothing is not touched at all.
	const UDynamicMesh* ReadObject = MeshData->GetDynamicMesh();
	const UE::Geometry::FDynamicMesh3* ReadMesh = ReadObject ? ReadObject->GetMeshPtr() : nullptr;
	if (!ReadMesh)
	{
		return false;
	}

	TArray<UMaterialInterface*> Materials;
	bool bAnyMaterial = false;
	for (UMaterialInterface* ExistingMaterial : MeshData->GetMaterials())
	{
		Materials.Add(ExistingMaterial);
		bAnyMaterial |= ExistingMaterial != nullptr;
	}
	if (Mode == EPCGUtilsDynMeshMaterialAssignMode::AssignIfUnassigned && bAnyMaterial)
	{
		return true;
	}

	const UE::Geometry::FDynamicMeshMaterialAttribute* ReadIDs =
		ReadMesh->HasAttributes() && ReadMesh->Attributes()->HasMaterialID() ? ReadMesh->Attributes()->GetMaterialID() : nullptr;
	const auto SlotOf = [ReadIDs](int32 TriangleID) { return ReadIDs ? ReadIDs->GetValue(TriangleID) : 0; };
	const auto IsUsableSlot = [](int32 Slot) { return Slot >= 0 && Slot < MaxMaterialSlots; };
	const auto HasMaterial = [&Materials](int32 Slot) { return Materials.IsValidIndex(Slot) && Materials[Slot] != nullptr; };

	const bool bHasSelection = Invocation.SelectionData != nullptr;
	TArray<int32> Scope;
	int32 InvalidTriangleCount = 0;
	if (bHasSelection)
	{
		FGeometryScriptMeshSelection Selection;
		Selection.SetSelection(Invocation.SelectionData->GetSelection());
		TArray<int32> Selected;
		Selection.ConvertToMeshIndexArray(*ReadMesh, Selected, EGeometryScriptIndexType::Triangle);
		Scope.Reserve(Selected.Num());
		for (const int32 TriangleID : Selected)
		{
			if (ReadMesh->IsTriangle(TriangleID)) { Scope.Add(TriangleID); }
			else { ++InvalidTriangleCount; }
		}
	}
	else
	{
		Scope.Reserve(ReadMesh->TriangleCount());
		for (const int32 TriangleID : ReadMesh->TriangleIndicesItr())
		{
			Scope.Add(TriangleID);
		}
	}

	// Triangles of the scope that have no material, by slot, and how many triangles each of those slots has in all.
	TMap<int32, int32> ScopeCount;
	TArray<int32> Unusable;
	for (const int32 TriangleID : Scope)
	{
		const int32 Slot = SlotOf(TriangleID);
		if (!IsUsableSlot(Slot)) { Unusable.Add(TriangleID); }
		else if (!HasMaterial(Slot)) { ScopeCount.FindOrAdd(Slot)++; }
	}
	TMap<int32, int32> TotalCount;
	if (bHasSelection && !ScopeCount.IsEmpty())
	{
		for (const int32 TriangleID : ReadMesh->TriangleIndicesItr())
		{
			const int32 Slot = SlotOf(TriangleID);
			if (ScopeCount.Contains(Slot)) { TotalCount.FindOrAdd(Slot)++; }
		}
	}

	// Without a selection the whole list is in scope too: its empty slots, and slot 0 of a mesh that has no list.
	const int32 OriginalNum = Materials.Num();
	const bool bFillsList = !bHasSelection && (Materials.Contains(nullptr) || OriginalNum == 0);
	if (ScopeCount.IsEmpty() && Unusable.IsEmpty() && !bFillsList)
	{
		return true;
	}

	UMaterialInterface* Fallback = nullptr;
	if (ResolveMaterial(Invocation, /*bDefaultInput=*/true, /*bRequired=*/true, Fallback) != EResolve::Ok)
	{
		return false;
	}

	if (bFillsList)
	{
		for (int32 Slot = 0; Slot < OriginalNum; ++Slot)
		{
			if (!Materials[Slot]) { Materials[Slot] = Fallback; }
		}
		if (OriginalNum == 0) { Materials.Add(Fallback); }
	}

	// A slot whose triangles are all in scope is filled where it is, so its triangles keep their IDs. A slot shared
	// with triangles outside the selection cannot be: its selected triangles move instead.
	TSet<int32> SharedSlots;
	for (const TPair<int32, int32>& Entry : ScopeCount)
	{
		const int32 Slot = Entry.Key;
		if (bHasSelection && TotalCount.FindRef(Slot) != Entry.Value)
		{
			SharedSlots.Add(Slot);
			continue;
		}
		if (Materials.Num() <= Slot) { Materials.SetNumZeroed(Slot + 1); }
		Materials[Slot] = Fallback;
	}

	if (!SharedSlots.IsEmpty() || !Unusable.IsEmpty())
	{
		int32 FallbackSlot = Materials.IndexOfByKey(Fallback);
		if (FallbackSlot == INDEX_NONE)
		{
			FallbackSlot = Materials.Add(Fallback);
		}
		UDynamicMesh* DynamicMesh = MeshData->GetMutableDynamicMesh();
		UE::Geometry::FDynamicMesh3* Mesh = DynamicMesh ? DynamicMesh->GetMeshPtr() : nullptr;
		if (!Mesh)
		{
			return false;
		}
		if (!Mesh->HasAttributes()) { Mesh->EnableAttributes(); }
		if (!Mesh->Attributes()->HasMaterialID()) { Mesh->Attributes()->EnableMaterialID(); }
		UE::Geometry::FDynamicMeshMaterialAttribute* MaterialIDs = Mesh->Attributes()->GetMaterialID();
		for (const int32 TriangleID : Unusable)
		{
			MaterialIDs->SetValue(TriangleID, FallbackSlot);
		}
		if (!SharedSlots.IsEmpty())
		{
			for (const int32 TriangleID : Scope)
			{
				if (SharedSlots.Contains(MaterialIDs->GetValue(TriangleID)))
				{
					MaterialIDs->SetValue(TriangleID, FallbackSlot);
				}
			}
		}
	}

	if (InvalidTriangleCount > 0)
	{
		PCGLog::LogWarningOnGraph(FText::Format(
			LOCTEXT("InvalidTriangles", "Material ignored {0} invalid or stale selected triangles."),
			FText::AsNumber(InvalidTriangleCount)), Invocation.Context);
	}
	MeshData->SetMaterials(Materials);
	return true;
}

#undef LOCTEXT_NAMESPACE
