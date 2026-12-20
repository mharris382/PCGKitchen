// Copyright Max Harris
// Adapted from PCGExtendedToolkit (FPCGExInputShorthandCustomization),
// Copyright 2026 Timothe Lapetite and contributors (MIT).

#pragma once

#include "IPropertyTypeCustomization.h"

/**
 * One details row for every FPCGUtilsInputShorthand* struct: the constant's value widget or the @Data attribute
 * field, whichever the mode selects, and a trailing button that toggles Constant / @Data.
 */
class FPCGUtilsInputShorthandCustomization : public IPropertyTypeCustomization
{
public:
	static TSharedRef<IPropertyTypeCustomization> MakeInstance();

	/** Registers this layout for every struct deriving from FPCGUtilsInputShorthandBase; returns their names. */
	static TArray<FName> RegisterAll(class FPropertyEditorModule& PropertyEditor);

	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> PropertyHandle, class FDetailWidgetRow& HeaderRow,
		IPropertyTypeCustomizationUtils& CustomizationUtils) override;
	/** Nothing, except for a Transform: its constant does not fit in one row, so it is edited below the header. */
	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> PropertyHandle, class IDetailChildrenBuilder& ChildBuilder,
		IPropertyTypeCustomizationUtils& CustomizationUtils) override;

	/**
	 * The components of a vector-like constant in the order the row shows them. As declared, except a Rotator: it declares
	 * Pitch, Yaw, Roll, and is shown X (Roll), Y (Pitch), Z (Yaw) like every other rotation in the editor.
	 */
	PCGKITCHENEDITOR_API static TArray<TSharedRef<IPropertyHandle>> GetOrderedComponents(const TSharedRef<IPropertyHandle>& ConstantHandle);
};
