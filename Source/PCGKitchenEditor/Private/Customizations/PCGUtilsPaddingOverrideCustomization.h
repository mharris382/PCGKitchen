// Copyright Max Harris

#pragma once

#include "IPropertyTypeCustomization.h"

/**
 * FPCGUtilsPaddingOverride on one row: the tick, the operation (= + - *), the X Y Z value and the axes. The value,
 * operation and axes are disabled while the tick is off. Nothing to expand.
 */
class FPCGUtilsPaddingOverrideCustomization : public IPropertyTypeCustomization
{
public:
	static TSharedRef<IPropertyTypeCustomization> MakeInstance();

	/** Registers the layout; returns the struct name for unregistering. */
	static FName Register(class FPropertyEditorModule& PropertyEditor);

	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> PropertyHandle, class FDetailWidgetRow& HeaderRow,
		IPropertyTypeCustomizationUtils& CustomizationUtils) override;
	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> PropertyHandle, class IDetailChildrenBuilder& ChildBuilder,
		IPropertyTypeCustomizationUtils& CustomizationUtils) override {}
};
