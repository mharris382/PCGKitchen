// Copyright Max Harris

#pragma once

#include "CoreMinimal.h"
#include "IPropertyTypeCustomization.h"

class FPropertyEditorModule;
class IPropertyHandle;
class UPCGGraphInterface;
struct FPCGUtilsBuilderAssembly;
enum class EPCGUtilsBuilderLayerOperation : uint8;

/** What an entry's header row shows about its graph. Read from the loaded graph; no asset is loaded to fill it. */
struct PCGKITCHENEDITOR_API FPCGUtilsBuilderEntryDisplay
{
	/** Never empty: the graph's effective title, a readable asset name, or "Unassigned Builder". */
	FText Title;
	/** The graph's effective description; empty when it has none. */
	FText Description;
	/** The asset's path; empty when no graph is assigned. */
	FString AssetPath;
	/** The graph's effective color override; unset when it has none, and then no accent is drawn. */
	TOptional<FLinearColor> Color;
	bool bAssigned = false;

	/** Title, then the description and the asset path when there are any, one per line. */
	FText MakeTooltip() const;
};

namespace PCGUtilsBuilderAssemblyDetails
{
	/**
	 * The effective title, description and color of Graph. Title and color come from the engine's own override
	 * lookups, so an instance's explicit title or color wins, then its parent's, and so on up. A title override left
	 * empty falls back to the readable asset name. The description walks up the instance chain the same way and stops
	 * at a missing parent or a cycle. Null gives "Unassigned Builder".
	 */
	PCGKITCHENEDITOR_API FPCGUtilsBuilderEntryDisplay GetEntryDisplay(const UPCGGraphInterface* Graph);

	/**
	 * Adds every Builder graph Assembly uses to InOutGraphs, each once: Main's, then each layer's in order. Entries
	 * that are switched off are included (their thumbnails are still worth having); entries with no graph and Painter
	 * graphs are not. This is the set the header's Update Thumbnails button updates.
	 */
	PCGKITCHENEDITOR_API void CollectGraphs(const FPCGUtilsBuilderAssembly& Assembly, TArray<UPCGGraphInterface*>& InOutGraphs);

	/** The glyph the operation dropdown shows for Operation: the set symbols for the Booleans, a diamond for Separate. */
	PCGKITCHENEDITOR_API FText GetOperationGlyph(EPCGUtilsBuilderLayerOperation Operation);

	/** Registers the layouts for the assembly, entry, layer and the four override group structs; returns their names. */
	TArray<FName> RegisterAll(FPropertyEditorModule& PropertyEditor);
}

/**
 * FPCGUtilsBuilderEntry and FPCGUtilsBuilderLayer: one header row with the enable tick, an optional color strip and
 * the graph's title in the name column, and the graph picker in the value column, with the operation dropdown in
 * front of it for a layer. The children are everything the header does not show.
 */
class FPCGUtilsBuilderEntryCustomization : public IPropertyTypeCustomization
{
public:
	static TSharedRef<IPropertyTypeCustomization> MakeInstance();

	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> PropertyHandle, class FDetailWidgetRow& HeaderRow,
		IPropertyTypeCustomizationUtils& CustomizationUtils) override;
	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> PropertyHandle, class IDetailChildrenBuilder& ChildBuilder,
		IPropertyTypeCustomizationUtils& CustomizationUtils) override;
};

/** FPCGUtilsBuilderAssembly: the enable tick beside the property's own name, then Main and Layers. */
class FPCGUtilsBuilderAssemblyCustomization : public IPropertyTypeCustomization
{
public:
	static TSharedRef<IPropertyTypeCustomization> MakeInstance();

	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> PropertyHandle, class FDetailWidgetRow& HeaderRow,
		IPropertyTypeCustomizationUtils& CustomizationUtils) override;
	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> PropertyHandle, class IDetailChildrenBuilder& ChildBuilder,
		IPropertyTypeCustomizationUtils& CustomizationUtils) override;
};

/** The four override groups: the group's enable tick beside its name, and its other members below, muted while it is off. */
class FPCGUtilsBuilderOverrideGroupCustomization : public IPropertyTypeCustomization
{
public:
	static TSharedRef<IPropertyTypeCustomization> MakeInstance();

	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> PropertyHandle, class FDetailWidgetRow& HeaderRow,
		IPropertyTypeCustomizationUtils& CustomizationUtils) override;
	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> PropertyHandle, class IDetailChildrenBuilder& ChildBuilder,
		IPropertyTypeCustomizationUtils& CustomizationUtils) override;
};
