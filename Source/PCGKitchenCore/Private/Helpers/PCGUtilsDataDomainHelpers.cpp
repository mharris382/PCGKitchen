// Copyright Max Harris

#include "Helpers/PCGUtilsDataDomainHelpers.h"

#include "Metadata/Accessors/IPCGAttributeAccessor.h"
#include "Metadata/Accessors/PCGAttributeAccessorHelpers.h"
#include "Metadata/Accessors/PCGAttributeAccessorKeys.h"
#include "Metadata/PCGAttributePropertySelector.h"
#include "Metadata/PCGMetadata.h"
#include "PCGData.h"

namespace PCGUtilsDataDomain
{
	FPCGMetadataDomain* GetMutableDataDomain(UPCGData* Data)
	{
		UPCGMetadata* Metadata = Data ? Data->MutableMetadata() : nullptr;
		return Metadata ? Metadata->GetMetadataDomain(PCGMetadataDomainID::Data) : nullptr;
	}

	void CopyDataAttributes(const UPCGData* Source, FPCGMetadataDomain& OutDomain, TConstArrayView<FName> Excluded)
	{
		const UPCGMetadata* SourceMetadata = Source ? Source->ConstMetadata() : nullptr;
		const FPCGMetadataDomain* SourceDomain = SourceMetadata ? SourceMetadata->GetConstMetadataDomain(PCGMetadataDomainID::Data) : nullptr;
		if (!SourceDomain || SourceDomain == &OutDomain)
		{
			return;
		}
		TArray<FName> Names;
		TArray<EPCGMetadataTypes> Types;
		SourceDomain->GetAttributes(Names, Types);
		const PCGMetadataEntryKey SourceKey = SourceDomain->GetItemCountForChild() > 0 ? PCGFirstEntryKey : PCGInvalidEntryKey;
		for (const FName& Name : Names)
		{
			if (Excluded.Contains(Name))
			{
				continue;
			}
			const FPCGMetadataAttributeBase* SourceAttribute = SourceDomain->GetConstAttribute(Name);
			if (!SourceAttribute)
			{
				continue;
			}
			PCGMetadataAttribute::CallbackWithRightType(SourceAttribute->GetTypeId(), [&](auto Dummy)
			{
				using T = decltype(Dummy);
				const FPCGMetadataAttribute<T>* Typed = static_cast<const FPCGMetadataAttribute<T>*>(SourceAttribute);
				WriteValue<T>(OutDomain, Name, Typed->GetValueFromItemKey(SourceKey));
			});
		}
	}

	void InheritDataAttributes(const UPCGData* Source, UPCGData* Output, TConstArrayView<FName> Excluded)
	{
		if (!Source || Source == Output)
		{
			return;
		}
		if (FPCGMetadataDomain* OutputDomain = GetMutableDataDomain(Output))
		{
			CopyDataAttributes(Source, *OutputDomain, Excluded);
		}
	}

	void ApplyDataAttributeChanges(const UPCGData* Base, const UPCGData* Changed, UPCGData* Output)
	{
		auto GetDomain = [](const UPCGData* Data) -> const FPCGMetadataDomain*
		{
			const UPCGMetadata* Metadata = Data ? Data->ConstMetadata() : nullptr;
			return Metadata ? Metadata->GetConstMetadataDomain(PCGMetadataDomainID::Data) : nullptr;
		};
		const FPCGMetadataDomain* BaseDomain = GetDomain(Base);
		const FPCGMetadataDomain* ChangedDomain = GetDomain(Changed);
		const bool bBaseHasAny = BaseDomain && BaseDomain->GetAttributeCount() > 0;
		const bool bChangedHasAny = ChangedDomain && ChangedDomain->GetAttributeCount() > 0;
		if (!bBaseHasAny && !bChangedHasAny)
		{
			return;
		}
		FPCGMetadataDomain* OutputDomain = GetMutableDataDomain(Output);
		if (!OutputDomain)
		{
			return;
		}

		TArray<FName> Names;
		TArray<EPCGMetadataTypes> Types;
		if (bBaseHasAny)
		{
			BaseDomain->GetAttributes(Names, Types);
			for (const FName& Name : Names)
			{
				if (!(bChangedHasAny && ChangedDomain->HasAttribute(Name)) && OutputDomain->HasAttribute(Name))
				{
					OutputDomain->DeleteAttribute(Name);
				}
			}
		}
		if (!bChangedHasAny)
		{
			return;
		}

		auto GetKey = [](const FPCGMetadataDomain& Domain)
		{
			return Domain.GetItemCountForChild() > 0 ? PCGFirstEntryKey : PCGInvalidEntryKey;
		};
		TArray<FName> Unchanged;
		ChangedDomain->GetAttributes(Names, Types);
		for (const FName& Name : Names)
		{
			const FPCGMetadataAttributeBase* ChangedAttribute = ChangedDomain->GetConstAttribute(Name);
			const FPCGMetadataAttributeBase* BaseAttribute = bBaseHasAny ? BaseDomain->GetConstAttribute(Name) : nullptr;
			if (!ChangedAttribute || !BaseAttribute || ChangedAttribute->GetTypeId() != BaseAttribute->GetTypeId() || !OutputDomain->HasAttribute(Name))
			{
				continue;
			}
			PCGMetadataAttribute::CallbackWithRightType(ChangedAttribute->GetTypeId(), [&](auto Dummy)
			{
				using T = decltype(Dummy);
				const T ChangedValue = static_cast<const FPCGMetadataAttribute<T>*>(ChangedAttribute)->GetValueFromItemKey(GetKey(*ChangedDomain));
				const T BaseValue = static_cast<const FPCGMetadataAttribute<T>*>(BaseAttribute)->GetValueFromItemKey(GetKey(*BaseDomain));
				if (PCG::Private::MetadataTraits<T>::Equal(ChangedValue, BaseValue))
				{
					Unchanged.Add(Name);
				}
			});
		}
		CopyDataAttributes(Changed, *OutputDomain, Unchanged);
	}

	int32 CopyElementAttributes(const UPCGData* Source, FName DomainName, int32 ElementIndex, FPCGMetadataDomain& OutDomain)
	{
		const UPCGMetadata* SourceMetadata = Source ? Source->ConstMetadata() : nullptr;
		if (!SourceMetadata)
		{
			return 0;
		}
		FPCGAttributePropertyInputSelector DomainSelector;
		DomainSelector.SetDomainName(DomainName);
		const FPCGMetadataDomain* SourceDomain = SourceMetadata->GetConstMetadataDomain(Source->GetMetadataDomainIDFromSelector(DomainSelector));
		if (!SourceDomain || SourceDomain == &OutDomain)
		{
			return 0;
		}

		TArray<FName> Names;
		TArray<EPCGMetadataTypes> Types;
		SourceDomain->GetAttributes(Names, Types);
		int32 NumCopied = 0;
		for (const FName& Name : Names)
		{
			// Through accessors, so the element index means the same for points (their metadata entries) and for
			// attribute set entries.
			const FPCGAttributePropertyInputSelector Selector =
				FPCGAttributePropertySelector::CreateAttributeSelector<FPCGAttributePropertyInputSelector>(Name, DomainName);
			const TUniquePtr<const IPCGAttributeAccessor> Accessor = PCGAttributeAccessorHelpers::CreateConstAccessor(Source, Selector, /*bQuiet=*/true);
			const TUniquePtr<const IPCGAttributeAccessorKeys> Keys = PCGAttributeAccessorHelpers::CreateConstKeys(Source, Selector);
			if (!Accessor || !Keys || ElementIndex < 0 || ElementIndex >= Keys->GetNum())
			{
				continue;
			}
			PCGMetadataAttribute::CallbackWithRightType(Accessor->GetUnderlyingType(), [&](auto Dummy)
			{
				using T = decltype(Dummy);
				T Value{};
				if (Accessor->Get<T>(Value, ElementIndex, *Keys))
				{
					WriteValue<T>(OutDomain, Name, Value);
					++NumCopied;
				}
			});
		}
		return NumCopied;
	}
}
