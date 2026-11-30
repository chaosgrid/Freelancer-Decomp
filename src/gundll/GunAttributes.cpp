// Attribute records, attribute tables and item lists.
//
// Retail: gundll.dll, attribute records (0x1001b150..0x1001b7a0), attribute tables
// (0x10006020..0x10006bbf, 0x1001bef0), name hash 0x1001b030, compare functions
// 0x10004af0..0x10004b3f.

#include "GunAttributes.h"

#include "gun_protocol.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>

// 0x1001b150
FGunAttribute::FGunAttribute()
{
    Name[0] = '\0';
    Value[0] = L'\0';
}

// 0x1001b160
FGunAttribute::FGunAttribute(const FGunAttribute& Other)
{
    Set(Other.Name, Other.Value);
}

// 0x1001b180
HRESULT FGunAttribute::Set(const char* NameIn, const wchar_t* ValueIn)
{
    if (NameIn == nullptr || ValueIn == nullptr)
        return E_POINTER;
    const unsigned long NameSize = lstrlenA(NameIn) + 1;
    const unsigned long ValueSize = static_cast<unsigned long>(wcslen(ValueIn)) + 1;
    if (NameSize > 0x80 || ValueSize > 0x80)
        return GUN_E_STRINGTOOLONG;
    strncpy(Name, NameIn, NameSize);
    wcsncpy(Value, ValueIn, ValueSize);
    ValueLength = ValueSize;
    return S_OK;
}

// 0x1001b200
HRESULT FGunAttribute::SetValue(const wchar_t* ValueIn)
{
    const unsigned long ValueSize = static_cast<unsigned long>(wcslen(ValueIn)) + 1;
    if (ValueSize > 0x80)
        return GUN_E_STRINGTOOLONG;
    wcsncpy(Value, ValueIn, ValueSize);
    ValueLength = ValueSize;
    return S_OK;
}

// 0x1001b250
HRESULT FGunAttribute::GetValue(wchar_t* Buffer, unsigned long Size) const
{
    if (Size < ValueLength)
        return GUN_E_BUFFERTOOSMALL;
    wcsncpy(Buffer, Value, ValueLength);
    return S_OK;
}

// 0x1001b030. The original folds with the C runtime's tolower in the "C" locale (0x10037cc8),
// which changes A-Z only; characters above 0x7f enter as negative numbers.
unsigned long __stdcall GunHashName(const char* Name)
{
    unsigned long Hash = 0;
    if (Name == nullptr)
        return 0;
    for (int Index = 0; Name[Index] != '\0' && Index < 0x10; ++Index)
    {
        int Character = static_cast<signed char>(Name[Index]);
        if (Character >= 'A' && Character <= 'Z')
            Character += 'a' - 'A';
        Hash = Hash * 0x11 + static_cast<unsigned long>(Character);
    }
    return Hash;
}

// 0x10004af0
bool __stdcall GunCompareName(FGunAttribute* Attribute, const char* Name)
{
    return lstrcmpiA(Attribute->Name, Name) == 0;
}

// 0x10006140
void __stdcall GunDeleteAttribute(FGunAttribute* Attribute, void* Context)
{
    (void)Context;
    delete Attribute;
}

// 0x100069f0
CGunAttributeTable::CGunAttributeTable(FHash HashIn, FCompare CompareIn, FTouch TouchIn, unsigned short Size)
    : TGunTable<FGunAttribute, const char*>(HashIn, CompareIn, TouchIn, Size)
{
}

// 0x10006020
CGunAttributeTable::~CGunAttributeTable()
{
    RemoveAll(GunDeleteAttribute, nullptr);
}

FGunAttribute* CGunAttributeTable::Find(const char* Name)
{
    FNode* const Head = &Buckets[Hash(Name) & Mask];
    for (FNode* Node = Head->Next; Node != Head; Node = Node->Next)
    {
        if ((Node->Bucket & RemovedBit) != 0)
            continue;
        FGunAttribute* const Attribute = Node->Value;
        if (Compare(Attribute, Name))
        {
            if (Touch != nullptr)
                Touch(Attribute);
            return Attribute;
        }
    }
    return nullptr;
}

// 0x1001b280
HRESULT CGunAttributeTable::SetAttribute(const char* Name, const wchar_t* Value)
{
    FGunAttribute* Attribute = Find(Name);
    HRESULT Result;
    if (Attribute != nullptr)
    {
        // When the new value is too long, the original frees the attribute and leaves it in the
        // table (0x1001b2fd); a received HostData item that repeats a property with a long value
        // (GunReadHostItemTable) then frees it a second time. The port keeps the attribute with
        // its old value.
        return Attribute->SetValue(Value);
    }
    else
    {
        Attribute = new (std::nothrow) FGunAttribute;
        if (Attribute == nullptr)
            return E_OUTOFMEMORY;
        Result = Attribute->Set(Name, Value);
        if (Result >= 0)
        {
            if (LinkFront(Attribute, Hash(Attribute->Name) & Mask))
                return Result;
            Result = GUN_E_INTERNAL;
        }
    }
    delete Attribute;
    return Result;
}

// 0x1001b3d0
HRESULT CGunAttributeTable::GetAttributePointer(const char* Name, const wchar_t** Value)
{
    if (Name == nullptr || Value == nullptr)
        return E_POINTER;
    FGunAttribute* const Attribute = Find(Name);
    if (Attribute == nullptr)
        return GUN_E_ATTRIBUTENOTFOUND;
    *Value = Attribute->Value;
    return S_OK;
}

// 0x1001b480
HRESULT CGunAttributeTable::GetAttribute(const char* Name, wchar_t* Buffer, unsigned long Size)
{
    if (Name == nullptr || Buffer == nullptr)
        return E_POINTER;
    FGunAttribute* const Attribute = Find(Name);
    if (Attribute == nullptr)
        return GUN_E_ATTRIBUTENOTFOUND;
    return Attribute->GetValue(Buffer, Size);
}

// 0x1001b540
HRESULT CGunAttributeTable::HasAttribute(const char* Name)
{
    if (Name == nullptr)
        return E_POINTER;
    if (Find(Name) == nullptr)
        return GUN_E_ATTRIBUTENOTFOUND;
    return S_OK;
}

// 0x1001b5e0. Removed nodes met on the way are unlinked; during a ForEach the attribute's node
// is only marked.
HRESULT CGunAttributeTable::RemoveAttribute(const char* Name)
{
    if (Name == nullptr)
        return E_POINTER;
    FNode* const Head = &Buckets[Hash(Name) & Mask];
    FNode* Node = Head->Next;
    while (Node != Head)
    {
        FNode* const Next = Node->Next;
        if ((Node->Bucket & RemovedBit) != 0)
        {
            UnlinkAndFree(Node);
        }
        else
        {
            FGunAttribute* const Attribute = Node->Value;
            if (Compare(Attribute, Name))
            {
                if (IterationDepth == 0)
                {
                    UnlinkAndFree(Node);
                    --Count;
                }
                else if ((Node->Bucket & RemovedBit) == 0)
                {
                    Node->Bucket |= RemovedBit;
                    Node->Value = nullptr;
                    --Count;
                }
                if (Attribute == nullptr)
                    return GUN_E_ATTRIBUTENOTFOUND;
                delete Attribute;
                return S_OK;
            }
        }
        Node = Next;
    }
    return GUN_E_ATTRIBUTENOTFOUND;
}

// 0x1001b700
HRESULT CGunAttributeTable::SetAttributeInt(const char* Name, int Value)
{
    wchar_t Text[0x20];
    swprintf(Text, 0x20, L"%d", Value);
    return SetAttribute(Name, Text);
}

// 0x10006570. The copy is made first; when it cannot be allocated a null value is inserted.
bool __stdcall CGunAttributeTable::CopyAttribute(FGunAttribute* Attribute, FNode* Node, void* DestinationIn)
{
    (void)Node;
    CGunAttributeTable* const Destination = static_cast<CGunAttributeTable*>(DestinationIn);
    FGunAttribute* const Copy = new (std::nothrow) FGunAttribute(*Attribute);

    FNode* const Head = &Destination->Buckets[Destination->Hash(Attribute->Name) & Destination->Mask];
    FNode* Current = Head->Next;
    while (Current != Head)
    {
        FNode* const Next = Current->Next;
        if ((Current->Bucket & RemovedBit) != 0)
        {
            UnlinkAndFree(Current);
        }
        else
        {
            FGunAttribute* const Old = Current->Value;
            if (Destination->Compare(Old, Attribute->Name))
            {
                if (Destination->IterationDepth == 0)
                {
                    UnlinkAndFree(Current);
                    --Destination->Count;
                }
                else
                {
                    Destination->MarkRemoved(Current, nullptr, nullptr);
                }
                if (Old != nullptr)
                    delete Old;
                break;
            }
        }
        Current = Next;
    }

    Destination->LinkFront(Copy, Destination->Hash(Copy != nullptr ? Copy->Name : nullptr) & Destination->Mask);
    return true;
}

// 0x1001bef0
HRESULT CGunAttributeTable::CopyFrom(CGunAttributeTable* Source)
{
    if (!Source->ForEach(CGunAttributeTable::CopyAttribute, this))
        return E_FAIL;
    return S_OK;
}

// 0x10004b10
unsigned long __stdcall GunHashItemId(unsigned long Id)
{
    return Id;
}

// 0x10004b20
bool __stdcall GunCompareItemId(CGunAttributeTable* Item, unsigned long Id)
{
    return Id == Item->Id;
}

// 0x10006150
void __stdcall GunDeleteItem(CGunAttributeTable* Item, void* Context)
{
    (void)Context;
    if (Item != nullptr)
        delete Item;
}

// Inlined after 0x100063b0 at 0x1000481f.
CGunItemList::CGunItemList(FHash HashIn, FCompare CompareIn, FTouch TouchIn, unsigned short Size)
    : TGunTable<CGunAttributeTable, unsigned long>(HashIn, CompareIn, TouchIn, Size)
{
}

CGunAttributeTable* CGunItemList::Find(unsigned long ItemId)
{
    FNode* const Head = &Buckets[Hash(ItemId) & Mask];
    for (FNode* Node = Head->Next; Node != Head; Node = Node->Next)
    {
        if ((Node->Bucket & RemovedBit) != 0)
            continue;
        CGunAttributeTable* const Item = Node->Value;
        if (Compare(Item, ItemId))
        {
            if (Touch != nullptr)
                Touch(Item);
            return Item;
        }
    }
    return nullptr;
}

bool CGunItemList::Insert(CGunAttributeTable* Item)
{
    return LinkFront(Item, Hash(Item->Id) & Mask);
}

// 0x10006730
bool __stdcall CGunItemList::CopyItem(CGunAttributeTable* Item, FNode* Node, void* DestinationIn)
{
    (void)Node;
    CGunItemList* const Destination = static_cast<CGunItemList*>(DestinationIn);
    CGunAttributeTable* const Copy =
        new (std::nothrow) CGunAttributeTable(GunHashName, GunCompareName, nullptr, 8);
    if (Copy != nullptr)
    {
        Item->ForEach(CGunAttributeTable::CopyAttribute, Copy);
        Copy->Id = Item->Id;
    }
    CGunAttributeTable* const Old = Destination->Remove(Item->Id);
    if (Old != nullptr)
        delete Old;
    Destination->LinkFront(Copy, Destination->Hash(Copy->Id) & Destination->Mask);
    return true;
}
