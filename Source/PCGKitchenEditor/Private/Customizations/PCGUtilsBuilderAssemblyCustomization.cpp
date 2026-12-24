// Copyright Max Harris

#include "Customizations/PCGUtilsBuilderAssemblyCustomization.h"

#include "BuilderAssembly/PCGUtilsBuilderAssembly.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "IDetailChildrenBuilder.h"
#include "IDetailPropertyRow.h"
#include "PCGGraph.h"
#include "PropertyCustomizationHelpers.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "Styling/AppStyle.h"
#include "Styling/SlateColor.h"
#include "Thumbnails/PCGUtilsBuilderThumbnails.h"
#include "Widgets/Colors/SColorBlock.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "PCGUtilsBuilderAssemblyCustomization"

FText FPCGUtilsBuilderEntryDisplay::MakeTooltip() const
{
	TArray<FText> Lines;
	Lines.Add(Title);
	if (!Description.IsEmptyOrWhitespace())
	{
		Lines.Add(Description);
	}
	if (!AssetPath.IsEmpty())
	{
		Lines.Add(FText::FromString(AssetPath));
	}
	return FText::Join(FText::FromString(TEXT("\n")), Lines);
}

namespace PCGUtilsBuilderAssemblyDetails
{
	namespace
	{
		const FName EnabledName = TEXT("bEnabled");
		const FName GraphName = TEXT("Graph");
		const FName OperationName = TEXT("Operation");
		const FName FitTargetName = TEXT("FitTarget");

		/** The handle's bool; Fallback when it has several values (multi-edit) or cannot be read. */
		bool ReadBuilderAssemblyBool(const TSharedPtr<IPropertyHandle>& Handle, bool bFallback)
		{
			bool bValue = bFallback;
			if (Handle.IsValid() && Handle->IsValidHandle() && Handle->GetValue(bValue) == FPropertyAccess::Success)
			{
				return bValue;
			}
			return bFallback;
		}

		/** The enable flag of the assembly Handle sits in, however deep. Null when it is not inside one. */
		TSharedPtr<IPropertyHandle> FindOwningAssemblyEnabled(const TSharedRef<IPropertyHandle>& Handle)
		{
			TSharedPtr<IPropertyHandle> Current = Handle->GetParentHandle();
			for (int32 Depth = 0; Current.IsValid() && Current->IsValidHandle() && Depth < 16; ++Depth)
			{
				const FStructProperty* StructProperty = CastField<FStructProperty>(Current->GetProperty());
				if (StructProperty && StructProperty->Struct == FPCGUtilsBuilderAssembly::StaticStruct())
				{
					return Current->GetChildHandle(EnabledName);
				}
				Current = Current->GetParentHandle();
			}
			return nullptr;
		}

		FSlateColor BuilderAssemblyTextColor(bool bActive)
		{
			return bActive ? FSlateColor::UseForeground() : FSlateColor::UseSubduedForeground();
		}

		TSharedRef<SWidget> MakeEnableTick(const TSharedPtr<IPropertyHandle>& EnabledHandle, TAttribute<bool> bInteractive)
		{
			return SNew(SBox)
				.IsEnabled(bInteractive)
				.VAlign(VAlign_Center)
				[
					EnabledHandle.IsValid() ? EnabledHandle->CreatePropertyValueWidget() : SNullWidget::NullWidget
				];
		}

		FText OperationDisplayName(EPCGUtilsBuilderLayerOperation Operation)
		{
			return StaticEnum<EPCGUtilsBuilderLayerOperation>()->GetDisplayNameTextByValue(static_cast<int64>(Operation));
		}

		FText OperationTooltip(EPCGUtilsBuilderLayerOperation Operation)
		{
			const UEnum* Enum = StaticEnum<EPCGUtilsBuilderLayerOperation>();
			return Enum->GetToolTipTextByIndex(Enum->GetIndexByValue(static_cast<int64>(Operation)));
		}

		/** The operation the handle holds; unset when the selected objects disagree. */
		TOptional<EPCGUtilsBuilderLayerOperation> ReadOperation(const TSharedPtr<IPropertyHandle>& Handle)
		{
			uint8 Value = 0;
			if (Handle.IsValid() && Handle->IsValidHandle() && Handle->GetValue(Value) == FPropertyAccess::Success)
			{
				return static_cast<EPCGUtilsBuilderLayerOperation>(Value);
			}
			return {};
		}

		TSharedRef<SWidget> MakeOperationMenu(TSharedPtr<IPropertyHandle> Handle)
		{
			FMenuBuilder Menu(/*bInShouldCloseWindowAfterMenuSelection=*/true, nullptr);
			const UEnum* Enum = StaticEnum<EPCGUtilsBuilderLayerOperation>();
			for (int32 Index = 0; Index < Enum->NumEnums() - 1; ++Index)
			{
				const EPCGUtilsBuilderLayerOperation Operation = static_cast<EPCGUtilsBuilderLayerOperation>(Enum->GetValueByIndex(Index));
				Menu.AddMenuEntry(
					FText::Format(LOCTEXT("OperationEntry", "{0}   {1}"), GetOperationGlyph(Operation), OperationDisplayName(Operation)),
					OperationTooltip(Operation),
					FSlateIcon(),
					FUIAction(
						FExecuteAction::CreateLambda([Handle, Operation]()
						{
							if (Handle.IsValid() && Handle->IsValidHandle())
							{
								// One transaction, through the handle, so undo and multi-edit behave as for any property.
								Handle->SetValue(static_cast<uint8>(Operation));
							}
						}),
						FCanExecuteAction(),
						FIsActionChecked::CreateLambda([Handle, Operation]()
						{
							const TOptional<EPCGUtilsBuilderLayerOperation> Current = ReadOperation(Handle);
							return Current.IsSet() && Current.GetValue() == Operation;
						})),
					NAME_None,
					EUserInterfaceActionType::RadioButton);
			}
			return Menu.MakeWidget();
		}

		TSharedRef<SWidget> MakeOperationDropdown(const TSharedPtr<IPropertyHandle>& Handle)
		{
			const auto Describe = [Handle]()
			{
				const TOptional<EPCGUtilsBuilderLayerOperation> Current = ReadOperation(Handle);
				return Current.IsSet()
					? FText::Format(LOCTEXT("OperationDescribe", "Operation: {0}. {1}"), OperationDisplayName(Current.GetValue()), OperationTooltip(Current.GetValue()))
					: LOCTEXT("OperationMultiple", "Operation: multiple values.");
			};
			return SNew(SComboButton)
				.HasDownArrow(true)
				.ContentPadding(FMargin(4.f, 0.f))
				.ToolTipText_Lambda(Describe)
				.AccessibleText_Lambda(Describe)
				.OnGetMenuContent(FOnGetContent::CreateStatic(&MakeOperationMenu, Handle))
				.ButtonContent()
				[
					SNew(STextBlock)
					.Font(IDetailLayoutBuilder::GetDetailFontBold())
					.Text_Lambda([Handle]()
					{
						const TOptional<EPCGUtilsBuilderLayerOperation> Current = ReadOperation(Handle);
						return Current.IsSet() ? GetOperationGlyph(Current.GetValue()) : LOCTEXT("OperationMixedGlyph", "?");
					})
				];
		}

		/** What the header shows for the graph the handle holds, or "Multiple Values" when the selection disagrees. */
		FPCGUtilsBuilderEntryDisplay ReadEntryDisplay(const TSharedPtr<IPropertyHandle>& GraphHandle)
		{
			UObject* Object = nullptr;
			const FPropertyAccess::Result Result = GraphHandle.IsValid() && GraphHandle->IsValidHandle()
				? GraphHandle->GetValue(Object) : FPropertyAccess::Fail;
			if (Result == FPropertyAccess::MultipleValues)
			{
				FPCGUtilsBuilderEntryDisplay Mixed;
				Mixed.Title = LOCTEXT("MultipleValues", "Multiple Values");
				return Mixed;
			}
			return GetEntryDisplay(Cast<UPCGGraphInterface>(Object));
		}
	}

	FPCGUtilsBuilderEntryDisplay GetEntryDisplay(const UPCGGraphInterface* Graph)
	{
		FPCGUtilsBuilderEntryDisplay Display;
		if (!Graph)
		{
			Display.Title = LOCTEXT("Unassigned", "Unassigned Builder");
			return Display;
		}
		Display.bAssigned = true;
		Display.AssetPath = Graph->GetPathName();
		Display.Title = Graph->GetDisplayName();
		if (Display.Title.IsEmptyOrWhitespace())
		{
			// A title override that was ticked and left empty.
			Display.Title = FText::FromString(FName::NameToDisplayString(Graph->GetName(), /*bIsBool=*/false));
		}
		Display.Color = Graph->GetColorOverride();

		// The description is not behind a virtual: an instance that does not override it takes its parent's.
		const UPCGGraphInterface* Current = Graph;
		for (int32 Depth = 0; Current && Depth < 64; ++Depth)
		{
			if (const UPCGGraphInstance* Instance = Cast<UPCGGraphInstance>(Current))
			{
				if (Instance->bOverrideDescription)
				{
					Display.Description = Instance->Description;
					break;
				}
				Current = Instance->Graph;
			}
			else
			{
				if (const UPCGGraph* Base = Cast<UPCGGraph>(Current))
				{
					Display.Description = Base->Description;
				}
				break;
			}
		}
		return Display;
	}

	void CollectGraphs(const FPCGUtilsBuilderAssembly& Assembly, TArray<UPCGGraphInterface*>& InOutGraphs)
	{
		const auto Add = [&InOutGraphs](const FPCGUtilsBuilderEntry& Entry)
		{
			if (UPCGGraphInterface* Graph = UPCGUtilsBuilderAssemblyLibrary::GetEffectiveGraph(Entry))
			{
				InOutGraphs.AddUnique(Graph);
			}
		};
		Add(Assembly.Main);
		for (const FPCGUtilsBuilderLayer& Layer : Assembly.Layers)
		{
			Add(Layer);
		}
	}

	FText GetOperationGlyph(EPCGUtilsBuilderLayerOperation Operation)
	{
		switch (Operation)
		{
		case EPCGUtilsBuilderLayerOperation::Union: return FText::FromString(TEXT("\u222A"));
		case EPCGUtilsBuilderLayerOperation::Subtract: return FText::FromString(TEXT("\u2212"));
		case EPCGUtilsBuilderLayerOperation::Intersect: return FText::FromString(TEXT("\u2229"));
		default: return FText::FromString(TEXT("\u25C7"));
		}
	}

	TArray<FName> RegisterAll(FPropertyEditorModule& PropertyEditor)
	{
		TArray<FName> Names;
		const auto Register = [&PropertyEditor, &Names](const UScriptStruct* Struct, FOnGetPropertyTypeCustomizationInstance Factory)
		{
			PropertyEditor.RegisterCustomPropertyTypeLayout(Struct->GetFName(), Factory);
			Names.Add(Struct->GetFName());
		};
		Register(FPCGUtilsBuilderAssembly::StaticStruct(),
			FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FPCGUtilsBuilderAssemblyCustomization::MakeInstance));
		Register(FPCGUtilsBuilderEntry::StaticStruct(),
			FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FPCGUtilsBuilderEntryCustomization::MakeInstance));
		Register(FPCGUtilsBuilderLayer::StaticStruct(),
			FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FPCGUtilsBuilderEntryCustomization::MakeInstance));
		for (const UScriptStruct* Group : { FPCGUtilsBuilderFittingOverride::StaticStruct(), FPCGUtilsBuilderTransformOverride::StaticStruct(),
			FPCGUtilsBuilderMaterialOverride::StaticStruct(), FPCGUtilsBuilderPaintOverride::StaticStruct() })
		{
			Register(Group, FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FPCGUtilsBuilderOverrideGroupCustomization::MakeInstance));
		}
		return Names;
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Entry and Layer

TSharedRef<IPropertyTypeCustomization> FPCGUtilsBuilderEntryCustomization::MakeInstance()
{
	return MakeShared<FPCGUtilsBuilderEntryCustomization>();
}

void FPCGUtilsBuilderEntryCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> PropertyHandle, FDetailWidgetRow& HeaderRow,
	IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	using namespace PCGUtilsBuilderAssemblyDetails;
	const TSharedPtr<IPropertyHandle> EnabledHandle = PropertyHandle->GetChildHandle(EnabledName);
	const TSharedPtr<IPropertyHandle> GraphHandle = PropertyHandle->GetChildHandle(GraphName);
	const TSharedPtr<IPropertyHandle> OperationHandle = PropertyHandle->GetChildHandle(OperationName);
	if (!EnabledHandle.IsValid() || !GraphHandle.IsValid())
	{
		HeaderRow.NameContent()[PropertyHandle->CreatePropertyNameWidget()].ValueContent()[PropertyHandle->CreatePropertyValueWidget()];
		return;
	}
	const TSharedPtr<IPropertyHandle> AssemblyEnabled = FindOwningAssemblyEnabled(PropertyHandle);

	// Multi-edit with mixed ticks reads as on, so nothing is greyed out that some of the selection uses.
	const auto IsParentOn = [AssemblyEnabled]() { return ReadBuilderAssemblyBool(AssemblyEnabled, true); };
	const auto IsOn = [EnabledHandle, IsParentOn]() { return IsParentOn() && ReadBuilderAssemblyBool(EnabledHandle, true); };
	const bool bIsMain = !OperationHandle.IsValid();

	TSharedRef<SHorizontalBox> Value = SNew(SHorizontalBox).IsEnabled_Lambda(IsOn);
	if (OperationHandle.IsValid())
	{
		Value->AddSlot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 4.f, 0.f)
			[
				MakeOperationDropdown(OperationHandle)
			];
	}
	Value->AddSlot()
		.FillWidth(1.f)
		.VAlign(VAlign_Center)
		[
			SNew(SObjectPropertyEntryBox)
			.PropertyHandle(GraphHandle)
			.AllowedClass(UPCGGraphInterface::StaticClass())
			.ThumbnailPool(CustomizationUtils.GetThumbnailPool())
			// The graph's asset thumbnail, small: after Update Thumbnails it is a picture of the Builder the graph gives.
			.DisplayThumbnail(true)
			.ThumbnailSizeOverride(FIntPoint(32, 32))
			.AllowClear(true)
			.DisplayUseSelected(true)
			.DisplayBrowse(true)
		];

	HeaderRow
		.NameContent()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 4.f, 0.f)
			[
				MakeEnableTick(EnabledHandle, TAttribute<bool>::CreateLambda(IsParentOn))
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(0.f, 2.f, 4.f, 2.f)
			[
				// The accent strip: only when the graph, or a graph it is an instance of, sets a color.
				SNew(SBox)
				.WidthOverride(3.f)
				.Visibility_Lambda([GraphHandle]()
				{
					return ReadEntryDisplay(GraphHandle).Color.IsSet() ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
				})
				[
					SNew(SColorBlock)
					.Color_Lambda([GraphHandle, IsOn]()
					{
						FLinearColor Color = ReadEntryDisplay(GraphHandle).Color.Get(FLinearColor::Transparent);
						Color.A = IsOn() ? 1.f : 0.35f;
						return Color;
					})
					.AlphaDisplayMode(EColorBlockAlphaDisplayMode::Combined)
					.ShowBackgroundForAlpha(false)
				]
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Font(IDetailLayoutBuilder::GetDetailFont())
				.Text_Lambda([GraphHandle]() { return ReadEntryDisplay(GraphHandle).Title; })
				.ToolTipText_Lambda([GraphHandle, bIsMain]()
				{
					const FText Tooltip = ReadEntryDisplay(GraphHandle).MakeTooltip();
					return bIsMain ? FText::Format(LOCTEXT("MainTooltip", "Main: {0}"), Tooltip) : Tooltip;
				})
				.ColorAndOpacity_Lambda([GraphHandle, IsOn]()
				{
					return BuilderAssemblyTextColor(IsOn() && ReadEntryDisplay(GraphHandle).bAssigned);
				})
			]
		]
		.ValueContent()
		.MinDesiredWidth(220.f)
		.MaxDesiredWidth(4000.f)
		[
			Value
		];
}

void FPCGUtilsBuilderEntryCustomization::CustomizeChildren(TSharedRef<IPropertyHandle> PropertyHandle, IDetailChildrenBuilder& ChildBuilder,
	IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	using namespace PCGUtilsBuilderAssemblyDetails;
	const TSharedPtr<IPropertyHandle> EnabledHandle = PropertyHandle->GetChildHandle(EnabledName);
	const TSharedPtr<IPropertyHandle> AssemblyEnabled = FindOwningAssemblyEnabled(PropertyHandle);
	const TAttribute<bool> IsOn = TAttribute<bool>::CreateLambda([EnabledHandle, AssemblyEnabled]()
	{
		return ReadBuilderAssemblyBool(AssemblyEnabled, true) && ReadBuilderAssemblyBool(EnabledHandle, true);
	});

	// Only what the header does not show. Fit Target first, then every other member in declaration order, so a group
	// added later (V2's Graph Parameters) appears without a change here.
	if (const TSharedPtr<IPropertyHandle> FitTarget = PropertyHandle->GetChildHandle(FitTargetName))
	{
		ChildBuilder.AddProperty(FitTarget.ToSharedRef()).IsEnabled(IsOn);
	}
	uint32 NumChildren = 0;
	PropertyHandle->GetNumChildren(NumChildren);
	for (uint32 Index = 0; Index < NumChildren; ++Index)
	{
		const TSharedPtr<IPropertyHandle> Child = PropertyHandle->GetChildHandle(Index);
		if (!Child.IsValid() || !Child->GetProperty())
		{
			continue;
		}
		const FName Name = Child->GetProperty()->GetFName();
		if (Name == EnabledName || Name == GraphName || Name == OperationName || Name == FitTargetName)
		{
			continue;
		}
		ChildBuilder.AddProperty(Child.ToSharedRef()).IsEnabled(IsOn);
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Assembly

TSharedRef<IPropertyTypeCustomization> FPCGUtilsBuilderAssemblyCustomization::MakeInstance()
{
	return MakeShared<FPCGUtilsBuilderAssemblyCustomization>();
}

void FPCGUtilsBuilderAssemblyCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> PropertyHandle, FDetailWidgetRow& HeaderRow,
	IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	using namespace PCGUtilsBuilderAssemblyDetails;
	const TSharedPtr<IPropertyHandle> EnabledHandle = PropertyHandle->GetChildHandle(EnabledName);
	const TSharedPtr<IPropertyHandle> LayersHandle = PropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FPCGUtilsBuilderAssembly, Layers));
	if (!EnabledHandle.IsValid())
	{
		HeaderRow.NameContent()[PropertyHandle->CreatePropertyNameWidget()].ValueContent()[PropertyHandle->CreatePropertyValueWidget()];
		return;
	}
	const auto IsOn = [EnabledHandle]() { return ReadBuilderAssemblyBool(EnabledHandle, true); };

	HeaderRow
		.NameContent()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 4.f, 0.f)
			[
				MakeEnableTick(EnabledHandle, true)
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Font(IDetailLayoutBuilder::GetDetailFont())
				.Text(PropertyHandle->GetPropertyDisplayName())
				.ToolTipText(PropertyHandle->GetToolTipText())
				.ColorAndOpacity_Lambda([IsOn]() { return BuilderAssemblyTextColor(IsOn()); })
			]
		]
		.ValueContent()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Font(IDetailLayoutBuilder::GetDetailFont())
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.Text_Lambda([LayersHandle]()
				{
					uint32 NumLayers = 0;
					if (!LayersHandle.IsValid() || LayersHandle->GetNumChildren(NumLayers) != FPropertyAccess::Success)
					{
						return FText::GetEmpty();
					}
					return FText::Format(LOCTEXT("LayerCount", "{0} {0}|plural(one=layer,other=layers)"), FText::AsNumber(NumLayers));
				})
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(SButton)
				.ButtonStyle(FAppStyle::Get(), "SimpleButton")
				.ContentPadding(FMargin(2.f))
				.ToolTipText(LOCTEXT("UpdateThumbnailsTooltip",
					"Update Thumbnails\n\nRuns every graph this part uses (Main and each layer, on or off) once, and stores a picture of the Builder "
					"each one gives as that graph asset's thumbnail. The graphs are marked dirty; save them to keep the pictures.\n"
					"A graph that fails keeps the thumbnail it had, and the reason is shown."))
				.IsEnabled_Lambda([PropertyHandle]()
				{
					TArray<void*> RawData;
					PropertyHandle->AccessRawData(RawData);
					TArray<UPCGGraphInterface*> Graphs;
					for (void* Raw : RawData)
					{
						if (Raw) { CollectGraphs(*static_cast<const FPCGUtilsBuilderAssembly*>(Raw), Graphs); }
					}
					return !Graphs.IsEmpty();
				})
				.OnClicked_Lambda([PropertyHandle]()
				{
					TArray<void*> RawData;
					PropertyHandle->AccessRawData(RawData);
					TArray<UPCGGraphInterface*> Graphs;
					for (void* Raw : RawData)
					{
						if (Raw) { CollectGraphs(*static_cast<const FPCGUtilsBuilderAssembly*>(Raw), Graphs); }
					}
					PCGUtilsBuilderThumbnails::UpdateThumbnails(Graphs);
					return FReply::Handled();
				})
				[
					SNew(SImage)
					.Image(FAppStyle::GetBrush("Icons.Refresh"))
					.ColorAndOpacity(FSlateColor::UseForeground())
				]
			]
		];
}

void FPCGUtilsBuilderAssemblyCustomization::CustomizeChildren(TSharedRef<IPropertyHandle> PropertyHandle, IDetailChildrenBuilder& ChildBuilder,
	IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	using namespace PCGUtilsBuilderAssemblyDetails;
	const TSharedPtr<IPropertyHandle> EnabledHandle = PropertyHandle->GetChildHandle(EnabledName);
	const TAttribute<bool> IsOn = TAttribute<bool>::CreateLambda([EnabledHandle]() { return ReadBuilderAssemblyBool(EnabledHandle, true); });

	uint32 NumChildren = 0;
	PropertyHandle->GetNumChildren(NumChildren);
	for (uint32 Index = 0; Index < NumChildren; ++Index)
	{
		const TSharedPtr<IPropertyHandle> Child = PropertyHandle->GetChildHandle(Index);
		if (!Child.IsValid() || !Child->GetProperty() || Child->GetProperty()->GetFName() == EnabledName)
		{
			continue;
		}
		// Main draws its own header (the entry layout); Layers keeps the native array row and its element rows.
		ChildBuilder.AddProperty(Child.ToSharedRef()).IsEnabled(IsOn);
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Override groups

TSharedRef<IPropertyTypeCustomization> FPCGUtilsBuilderOverrideGroupCustomization::MakeInstance()
{
	return MakeShared<FPCGUtilsBuilderOverrideGroupCustomization>();
}

void FPCGUtilsBuilderOverrideGroupCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> PropertyHandle, FDetailWidgetRow& HeaderRow,
	IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	using namespace PCGUtilsBuilderAssemblyDetails;
	const TSharedPtr<IPropertyHandle> EnabledHandle = PropertyHandle->GetChildHandle(EnabledName);
	if (!EnabledHandle.IsValid())
	{
		HeaderRow.NameContent()[PropertyHandle->CreatePropertyNameWidget()].ValueContent()[PropertyHandle->CreatePropertyValueWidget()];
		return;
	}
	HeaderRow
		.NameContent()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 4.f, 0.f)
			[
				MakeEnableTick(EnabledHandle, true)
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Font(IDetailLayoutBuilder::GetDetailFont())
				.Text(PropertyHandle->GetPropertyDisplayName())
				.ToolTipText(PropertyHandle->GetToolTipText())
				.ColorAndOpacity_Lambda([EnabledHandle]() { return BuilderAssemblyTextColor(ReadBuilderAssemblyBool(EnabledHandle, true)); })
			]
		];
}

void FPCGUtilsBuilderOverrideGroupCustomization::CustomizeChildren(TSharedRef<IPropertyHandle> PropertyHandle, IDetailChildrenBuilder& ChildBuilder,
	IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	using namespace PCGUtilsBuilderAssemblyDetails;
	const TSharedPtr<IPropertyHandle> EnabledHandle = PropertyHandle->GetChildHandle(EnabledName);
	const TAttribute<bool> IsOn = TAttribute<bool>::CreateLambda([EnabledHandle]() { return ReadBuilderAssemblyBool(EnabledHandle, true); });

	uint32 NumChildren = 0;
	PropertyHandle->GetNumChildren(NumChildren);
	for (uint32 Index = 0; Index < NumChildren; ++Index)
	{
		const TSharedPtr<IPropertyHandle> Child = PropertyHandle->GetChildHandle(Index);
		if (!Child.IsValid() || !Child->GetProperty() || Child->GetProperty()->GetFName() == EnabledName)
		{
			continue;
		}
		// The values stay as authored while the group is off; they are only not editable. Mode-specific rows hide
		// through their own EditConditionHides.
		ChildBuilder.AddProperty(Child.ToSharedRef()).IsEnabled(IsOn);
	}
}

#undef LOCTEXT_NAMESPACE
