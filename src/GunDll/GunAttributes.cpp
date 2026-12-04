// Attribute records, attribute tables and item lists.
//
// Retail: gundll.dll, attribute records (0x1001b150..0x1001b7a0), attribute tables
// (0x10006020..0x10006bbf, 0x1001bef0), name hash 0x1001b030, compare functions
// 0x10004af0..0x10004b3f.

#include "GunAttributes.h"

#include "GunDll/Protocol.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>

// 0x1001b150
GunAttribute::GunAttribute()
{
    m_Name[0] = '\0';
    m_Value[0] = L'\0';
}

// 0x1001b160
GunAttribute::GunAttribute(const GunAttribute& other)
{
    Set(other.m_Name, other.m_Value);
}

// 0x1001b180
HRESULT GunAttribute::Set(const char* nameIn, const wchar_t* valueIn)
{
    if (nameIn == nullptr || valueIn == nullptr)
        return E_POINTER;
    const unsigned long nameSize = lstrlenA(nameIn) + 1;
    const unsigned long valueSize = (unsigned long)wcslen(valueIn) + 1;
    if (nameSize > 0x80 || valueSize > 0x80)
        return GUN_E_STRINGTOOLONG;
    strncpy(m_Name, nameIn, nameSize);
    wcsncpy(m_Value, valueIn, valueSize);
    m_ValueLength = valueSize;
    return S_OK;
}

// 0x1001b200
HRESULT GunAttribute::SetValue(const wchar_t* valueIn)
{
    const unsigned long valueSize = (unsigned long)wcslen(valueIn) + 1;
    if (valueSize > 0x80)
        return GUN_E_STRINGTOOLONG;
    wcsncpy(m_Value, valueIn, valueSize);
    m_ValueLength = valueSize;
    return S_OK;
}

// 0x1001b250
HRESULT GunAttribute::GetValue(wchar_t* buffer, unsigned long size) const
{
    if (size < m_ValueLength)
        return GUN_E_BUFFERTOOSMALL;
    wcsncpy(buffer, m_Value, m_ValueLength);
    return S_OK;
}

// 0x1001b030. The original folds with the C runtime's tolower in the "C" locale (0x10037cc8),
// which changes A-Z only; characters above 0x7f enter as negative numbers.
unsigned long __stdcall GunHashName(const char* name)
{
    unsigned long hash = 0;
    if (name == nullptr)
        return 0;
    for (int index = 0; name[index] != '\0' && index < 0x10; ++index)
    {
        int character = (signed char)name[index];
        if (character >= 'A' && character <= 'Z')
            character += 'a' - 'A';
        hash = hash * 0x11 + (unsigned long)character;
    }
    return hash;
}

// 0x10004af0
bool __stdcall GunCompareName(GunAttribute* attribute, const char* name)
{
    return lstrcmpiA(attribute->m_Name, name) == 0;
}

// 0x10006140
void __stdcall GunDeleteAttribute(GunAttribute* attribute, void* context)
{
    (void)context;
    delete attribute;
}

// 0x100069f0
GunAttributeTable::GunAttributeTable(HashFn hashIn, CompareFn compareIn, TouchFn touchIn, unsigned short size)
    : GunTable<GunAttribute, const char*>(hashIn, compareIn, touchIn, size)
{
}

// 0x10006020
GunAttributeTable::~GunAttributeTable()
{
    RemoveAll(GunDeleteAttribute, nullptr);
}

// Inlined in the original, e.g. 0x1000484f..0x10004892.
GunAttributeTable* GunAttributeTable::Create(unsigned long itemID)
{
    GunAttributeTable* const table = new (std::nothrow) GunAttributeTable(GunHashName, GunCompareName, nullptr, 8);
    if (table != nullptr)
    {
        table->id = itemID;
        table->Field_0x38 = 0;
    }
    return table;
}

GunAttribute* GunAttributeTable::Find(const char* name)
{
    Node* const head = &m_Buckets[m_Hash(name) & m_Mask];
    for (Node* node = head->next; node != head; node = node->next)
    {
        if ((node->bucket & REMOVED_BIT) != 0)
            continue;
        GunAttribute* const attribute = node->value;
        if (m_Compare(attribute, name))
        {
            if (m_Touch != nullptr)
                m_Touch(attribute);
            return attribute;
        }
    }
    return nullptr;
}

// 0x1001b280
HRESULT GunAttributeTable::SetAttribute(const char* name, const wchar_t* value)
{
    GunAttribute* attribute = Find(name);
    HRESULT result;
    if (attribute != nullptr)
    {
        // When the new value is too long, the original frees the attribute and leaves it in the
        // table (0x1001b2fd); a received HostData item that repeats a property with a long value
        // (GunReadHostItemTable) then frees it a second time. The port keeps the attribute with
        // its old value.
        return attribute->SetValue(value);
    }

    attribute = new (std::nothrow) GunAttribute;
    if (attribute == nullptr)
        return E_OUTOFMEMORY;
    result = attribute->Set(name, value);
    if (result >= 0)
    {
        if (LinkFront(attribute, m_Hash(attribute->m_Name) & m_Mask))
            return result;
        result = GUN_E_INTERNAL;
    }
    delete attribute;
    return result;
}

// 0x1001b3d0
HRESULT GunAttributeTable::GetAttributePointer(const char* name, const wchar_t** value)
{
    if (name == nullptr || value == nullptr)
        return E_POINTER;
    GunAttribute* const attribute = Find(name);
    if (attribute == nullptr)
        return GUN_E_ATTRIBUTENOTFOUND;
    *value = attribute->m_Value;
    return S_OK;
}

// 0x1001b480
HRESULT GunAttributeTable::GetAttribute(const char* name, wchar_t* buffer, unsigned long size)
{
    if (name == nullptr || buffer == nullptr)
        return E_POINTER;
    GunAttribute* const attribute = Find(name);
    if (attribute == nullptr)
        return GUN_E_ATTRIBUTENOTFOUND;
    return attribute->GetValue(buffer, size);
}

// 0x1001b540
HRESULT GunAttributeTable::HasAttribute(const char* name)
{
    if (name == nullptr)
        return E_POINTER;
    if (Find(name) == nullptr)
        return GUN_E_ATTRIBUTENOTFOUND;
    return S_OK;
}

// 0x1001b5e0. Removed nodes met on the way are unlinked; during a ForEach the attribute's node
// is only marked.
HRESULT GunAttributeTable::RemoveAttribute(const char* name)
{
    if (name == nullptr)
        return E_POINTER;
    Node* const head = &m_Buckets[m_Hash(name) & m_Mask];
    Node* node = head->next;
    while (node != head)
    {
        Node* const next = node->next;
        if ((node->bucket & REMOVED_BIT) != 0)
        {
            UnlinkAndFree(node);
        }
        else
        {
            GunAttribute* const attribute = node->value;
            if (m_Compare(attribute, name))
            {
                if (m_IterationDepth == 0)
                {
                    UnlinkAndFree(node);
                    --m_Count;
                }
                else if ((node->bucket & REMOVED_BIT) == 0)
                {
                    node->bucket |= REMOVED_BIT;
                    node->value = nullptr;
                    --m_Count;
                }
                if (attribute == nullptr)
                    return GUN_E_ATTRIBUTENOTFOUND;
                delete attribute;
                return S_OK;
            }
        }
        node = next;
    }
    return GUN_E_ATTRIBUTENOTFOUND;
}

// 0x1001b700
HRESULT GunAttributeTable::SetAttributeInt(const char* name, int value)
{
    wchar_t text[0x20];
    swprintf(text, 0x20, L"%d", value);
    return SetAttribute(name, text);
}

// 0x10006570. The copy is made first; when it cannot be allocated a null value is inserted.
bool __stdcall GunAttributeTable::CopyAttribute(GunAttribute* attribute, Node* node, void* destinationIn)
{
    (void)node;
    GunAttributeTable* const destination = static_cast<GunAttributeTable*>(destinationIn);
    GunAttribute* const copy = new (std::nothrow) GunAttribute(*attribute);

    Node* const head = &destination->m_Buckets[destination->m_Hash(attribute->m_Name) & destination->m_Mask];
    Node* current = head->next;
    while (current != head)
    {
        Node* const next = current->next;
        if ((current->bucket & REMOVED_BIT) != 0)
        {
            UnlinkAndFree(current);
        }
        else
        {
            GunAttribute* const old = current->value;
            if (destination->m_Compare(old, attribute->m_Name))
            {
                if (destination->m_IterationDepth == 0)
                {
                    UnlinkAndFree(current);
                    --destination->m_Count;
                }
                else
                {
                    destination->MarkRemoved(current, nullptr, nullptr);
                }
                if (old != nullptr)
                    delete old;
                break;
            }
        }
        current = next;
    }

    destination->LinkFront(copy, destination->m_Hash(copy != nullptr ? copy->m_Name : nullptr) & destination->m_Mask);
    return true;
}

// 0x1001bef0
HRESULT GunAttributeTable::CopyFrom(GunAttributeTable* source)
{
    if (!source->ForEach(GunAttributeTable::CopyAttribute, this))
        return E_FAIL;
    return S_OK;
}

// 0x10004b10
unsigned long __stdcall GunHashItemID(unsigned long id)
{
    return id;
}

// 0x10004b20
bool __stdcall GunCompareItemID(GunAttributeTable* item, unsigned long id)
{
    return id == item->id;
}

// 0x10006150
void __stdcall GunDeleteItem(GunAttributeTable* item, void* context)
{
    (void)context;
    if (item != nullptr)
        delete item;
}

// Inlined after 0x100063b0 at 0x1000481f.
GunItemList::GunItemList(HashFn hashIn, CompareFn compareIn, TouchFn touchIn, unsigned short size)
    : GunTable<GunAttributeTable, unsigned long>(hashIn, compareIn, touchIn, size)
{
}

// 0x10004ba0
GunItemList::~GunItemList()
{
    RemoveAll(GunDeleteItem, nullptr);
}

// Inlined in the original, e.g. 0x100047f1..0x10004833, 0x1002c9bf, 0x1002ce66.
GunItemList* GunItemList::Create()
{
    GunItemList* const list = new (std::nothrow) GunItemList(GunHashItemID, GunCompareItemID, nullptr, 8);
    if (list != nullptr)
    {
        list->id = 0;
        list->Field_0x38 = 0;
    }
    return list;
}

GunAttributeTable* GunItemList::Find(unsigned long itemID)
{
    Node* const head = &m_Buckets[m_Hash(itemID) & m_Mask];
    for (Node* node = head->next; node != head; node = node->next)
    {
        if ((node->bucket & REMOVED_BIT) != 0)
            continue;
        GunAttributeTable* const item = node->value;
        if (m_Compare(item, itemID))
        {
            if (m_Touch != nullptr)
                m_Touch(item);
            return item;
        }
    }
    return nullptr;
}

bool GunItemList::Insert(GunAttributeTable* item)
{
    return LinkFront(item, m_Hash(item->id) & m_Mask);
}

// 0x10006730
bool __stdcall GunItemList::CopyItem(GunAttributeTable* item, Node* node, void* destinationIn)
{
    (void)node;
    GunItemList* const destination = static_cast<GunItemList*>(destinationIn);
    GunAttributeTable* const copy =
        new (std::nothrow) GunAttributeTable(GunHashName, GunCompareName, nullptr, 8);
    if (copy != nullptr)
    {
        item->ForEach(GunAttributeTable::CopyAttribute, copy);
        copy->id = item->id;
    }
    GunAttributeTable* const old = destination->Remove(item->id);
    if (old != nullptr)
        delete old;
    destination->LinkFront(copy, destination->m_Hash(copy->id) & destination->m_Mask);
    return true;
}
