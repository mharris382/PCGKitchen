// Copyright Max Harris

#include "Customizations/PCGUtilsInnerRowVisibility.h"

#include "DetailLayoutBuilder.h"
#include "IPropertyUtilities.h"
#include "PropertyHandle.h"
#include "UObject/UnrealType.h"

namespace PCGUtilsInnerRowVisibility
{
	namespace
	{
		TOptional<bool> EvaluateTerm(const UObject& Object, FString Term)
		{
			Term.TrimStartAndEndInline();
			FString Name, Value;
			const bool bNotEqual = Term.Split(TEXT("!="), &Name, &Value);
			if (bNotEqual || Term.Split(TEXT("=="), &Name, &Value))
			{
				Name.TrimStartAndEndInline();
				Value.TrimStartAndEndInline();
				const FProperty* Property = Object.GetClass()->FindPropertyByName(*Name);
				const UEnum* Enum = nullptr;
				int64 Current = 0;
				if (const FEnumProperty* EnumProperty = CastField<FEnumProperty>(Property))
				{
					Enum = EnumProperty->GetEnum();
					Current = EnumProperty->GetUnderlyingProperty()->GetSignedIntPropertyValue(Property->ContainerPtrToValuePtr<void>(&Object));
				}
				else if (const FByteProperty* ByteProperty = CastField<FByteProperty>(Property))
				{
					Enum = ByteProperty->Enum;
					Current = ByteProperty->GetPropertyValue_InContainer(&Object);
				}
				const int64 Wanted = Enum ? Enum->GetValueByNameString(Value) : INDEX_NONE;
				if (Wanted == INDEX_NONE)
				{
					return {};
				}
				return (Current == Wanted) != bNotEqual;
			}

			const bool bNegated = Term.RemoveFromStart(TEXT("!"));
			Term.TrimStartInline();
			const FBoolProperty* Flag = CastField<FBoolProperty>(Object.GetClass()->FindPropertyByName(*Term));
			if (!Flag)
			{
				return {};
			}
			return Flag->GetPropertyValue_InContainer(&Object) != bNegated;
		}

		/** Hides every row the block put into the panel. */
		void HideRows(IDetailLayoutBuilder& DetailBuilder, const TSharedRef<IPropertyHandle>& Block)
		{
			uint32 NumChildren = 0;
			Block->GetNumChildren(NumChildren);
			for (uint32 Index = 0; Index < NumChildren; ++Index)
			{
				const TSharedPtr<IPropertyHandle> Child = Block->GetChildHandle(Index);
				if (!Child.IsValid())
				{
					continue;
				}
				const FProperty* Property = Child->GetProperty();
				// No property: a category inside the block. A block in the block has no row of its own either.
				if (!Property || (Property->IsA<FStructProperty>() && Property->HasMetaData(TEXT("ShowOnlyInnerProperties"))))
				{
					HideRows(DetailBuilder, Child.ToSharedRef());
				}
				else
				{
					DetailBuilder.HideProperty(Child);
				}
			}
		}

		/** Rebuilds the panel when a setting named in Condition changes: hidden rows are left out when it is built. */
		void RefreshOnChange(IDetailLayoutBuilder& DetailBuilder, const UClass& Class, const FString& Condition)
		{
			const TWeakPtr<IPropertyUtilities> WeakUtilities = DetailBuilder.GetPropertyUtilities();
			for (TFieldIterator<FProperty> It(&Class); It; ++It)
			{
				if (!Condition.Contains(It->GetName(), ESearchCase::CaseSensitive))
				{
					continue;
				}
				const TSharedRef<IPropertyHandle> Handle = DetailBuilder.GetProperty(It->GetFName(), It->GetOwnerStruct());
				if (Handle->IsValidHandle())
				{
					Handle->SetOnPropertyValueChanged(FSimpleDelegate::CreateLambda([WeakUtilities]()
					{
						if (const TSharedPtr<IPropertyUtilities> Utilities = WeakUtilities.Pin())
						{
							Utilities->RequestForceRefresh();
						}
					}));
				}
			}
		}
	}

	TOptional<bool> Evaluate(const UObject& Object, const FString& Condition)
	{
		TArray<FString> Alternatives;
		Condition.ParseIntoArray(Alternatives, TEXT("||"));
		if (Alternatives.IsEmpty() || Condition.Contains(TEXT("(")))
		{
			return {};
		}
		bool bAny = false;
		for (const FString& Alternative : Alternatives)
		{
			TArray<FString> Terms;
			Alternative.ParseIntoArray(Terms, TEXT("&&"));
			bool bAll = !Terms.IsEmpty();
			for (const FString& Term : Terms)
			{
				const TOptional<bool> Result = EvaluateTerm(Object, Term);
				if (!Result.IsSet())
				{
					return {};
				}
				bAll &= Result.GetValue();
			}
			bAny |= bAll;
		}
		return bAny;
	}

	void Apply(IDetailLayoutBuilder& DetailBuilder)
	{
		const UClass* Class = DetailBuilder.GetBaseClass();
		TArray<TWeakObjectPtr<UObject>> Objects;
		DetailBuilder.GetObjectsBeingCustomized(Objects);
		if (!Class || Objects.IsEmpty())
		{
			return;
		}
		for (TFieldIterator<FStructProperty> It(Class); It; ++It)
		{
			if (!It->HasMetaData(TEXT("ShowOnlyInnerProperties")) || !It->HasMetaData(TEXT("EditConditionHides")) || !It->HasMetaData(TEXT("EditCondition")))
			{
				continue;
			}
			const TSharedRef<IPropertyHandle> Block = DetailBuilder.GetProperty(It->GetFName(), It->GetOwnerStruct());
			if (!Block->IsValidHandle())
			{
				continue;
			}
			const FString Condition = It->GetMetaData(TEXT("EditCondition"));
			RefreshOnChange(DetailBuilder, *Class, Condition);
			// Shown if it applies to any of the selected nodes.
			const bool bApplies = Objects.ContainsByPredicate([&Condition](const TWeakObjectPtr<UObject>& Object)
			{
				return Object.IsValid() && Evaluate(*Object, Condition).Get(true);
			});
			if (!bApplies)
			{
				HideRows(DetailBuilder, Block);
			}
		}
	}
}
