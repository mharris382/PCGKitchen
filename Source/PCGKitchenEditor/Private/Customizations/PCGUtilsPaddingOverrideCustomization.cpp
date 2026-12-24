// Copyright Max Harris

#include "Customizations/PCGUtilsPaddingOverrideCustomization.h"

#include "DetailWidgetRow.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "Types/PCGUtilsBuilderFittingSettings.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Layout/SBox.h"

TSharedRef<IPropertyTypeCustomization> FPCGUtilsPaddingOverrideCustomization::MakeInstance()
{
	return MakeShared<FPCGUtilsPaddingOverrideCustomization>();
}

FName FPCGUtilsPaddingOverrideCustomization::Register(FPropertyEditorModule& PropertyEditor)
{
	const FName Name = FPCGUtilsPaddingOverride::StaticStruct()->GetFName();
	PropertyEditor.RegisterCustomPropertyTypeLayout(Name,
		FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FPCGUtilsPaddingOverrideCustomization::MakeInstance));
	return Name;
}

void FPCGUtilsPaddingOverrideCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> PropertyHandle, FDetailWidgetRow& HeaderRow,
	IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	const TSharedPtr<IPropertyHandle> Enabled = PropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FPCGUtilsPaddingOverride, bEnabled));
	const TSharedPtr<IPropertyHandle> Operation = PropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FPCGUtilsPaddingOverride, Operation));
	const TSharedPtr<IPropertyHandle> Padding = PropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FPCGUtilsPaddingOverride, Padding));
	const TSharedPtr<IPropertyHandle> Axes = PropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FPCGUtilsPaddingOverride, Axes));
	if (!Enabled || !Operation || !Padding || !Axes)
	{
		HeaderRow.NameContent()[PropertyHandle->CreatePropertyNameWidget()]
			.ValueContent()[PropertyHandle->CreatePropertyValueWidget()];
		return;
	}

	// Off, several different values, or unreadable: the value widgets are disabled. The tick itself always edits.
	const TWeakPtr<IPropertyHandle> WeakEnabled = Enabled;
	const TAttribute<bool> IsOn = TAttribute<bool>::CreateLambda([WeakEnabled]()
	{
		bool bValue = false;
		const TSharedPtr<IPropertyHandle> Handle = WeakEnabled.Pin();
		return Handle.IsValid() && Handle->GetValue(bValue) == FPropertyAccess::Success && bValue;
	});

	HeaderRow
		.NameContent()
		[
			PropertyHandle->CreatePropertyNameWidget()
		]
		.ValueContent()
		.MinDesiredWidth(360.0f)
		.MaxDesiredWidth(640.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 4.0f, 0.0f)
			[
				Enabled->CreatePropertyValueWidget()
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 4.0f, 0.0f)
			[
				SNew(SBox).MinDesiredWidth(48.0f).IsEnabled(IsOn)
				[
					Operation->CreatePropertyValueWidget()
				]
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center).Padding(0.0f, 0.0f, 4.0f, 0.0f)
			[
				SNew(SBox).IsEnabled(IsOn)
				[
					Padding->CreatePropertyValueWidget()
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SBox).MinDesiredWidth(72.0f).IsEnabled(IsOn)
				[
					Axes->CreatePropertyValueWidget()
				]
			]
		];
}
