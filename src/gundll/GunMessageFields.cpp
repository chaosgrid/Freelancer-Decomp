// Field encodings of the message classes: binary values, rows, number lists and host data.
//
// Retail: gundll.dll, rows (0x1001c190..0x1001c39f), host data object (0x1001b790..0x1001b7ff),
// field helpers (0x1002af80..0x1002e29f).

#include "GunMessageFields.h"

#include "GunMemory.h"
#include "GunText.h"
#include "GunXmlParser.h"
#include "GunXmlWriter.h"
#include "GunDll/Protocol.h"

#include <malloc.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

namespace
{
    const wchar_t g_FormatBlob[] = L"<%hs %hs=\"%hs\"/>";     // 0x100514f8
    const wchar_t g_FormatOpen[] = L"<%hs ";                  // 0x10050c18
    const wchar_t g_FormatColumn[] = L"%hs=\"%ls\" ";         // 0x10050d08
    const wchar_t g_FormatEmptyEnd[] = L"/>";                 // 0x100502b0
    const wchar_t g_FormatListOpen[] = L"<%hs >";             // 0x100514a4
    const wchar_t g_FormatListClose[] = L"</%hs> ";           // 0x10050244
    const wchar_t g_FormatItemOpen[] = L"<%hs %hs=\"%d\" ";   // 0x100514b4
    const wchar_t g_FormatNum[] = L"<%hs %hs=\"%d\" />";      // 0x1005135c
    const char g_EmptyCoded[] = "";                           // 0x1005503c

    // The writer state the host data visitors share (0x1002c860 keeps it on its stack).
    struct WriteContext
    {
        int maxChars;       // +0x00 characters left
        int written;        // +0x04 characters written
        wchar_t* buffer;    // +0x08 null after a failure
    };

    // 0x1002d890: Name="value" for one property.
    bool __stdcall WriteHostProperty(GunAttribute* attribute, GunAttributeTable::Node* node, void* contextIn)
    {
        (void)node;
        WriteContext* const context = static_cast<WriteContext*>(contextIn);
        wchar_t* escaped = nullptr;
        if (GunXMLEscape(attribute->m_Value, &escaped) < 0)
        {
            context->buffer = nullptr;
            return false;
        }
        const int written = _snwprintf(context->buffer, context->maxChars, g_FormatColumn, attribute->m_Name, escaped);
        if (attribute->m_Value != escaped)
            GunFree(escaped);
        if (written < 0)
        {
            context->buffer = nullptr;
            return false;
        }
        context->written += written;
        context->maxChars -= written;
        context->buffer += written;
        return true;
    }

    // 0x1002d790: <Item ItemId="id" properties.../>
    bool __stdcall WriteHostItem(GunAttributeTable* item, GunItemList::Node* node, void* contextIn)
    {
        (void)node;
        WriteContext* const context = static_cast<WriteContext*>(contextIn);
        int written = _snwprintf(context->buffer, context->maxChars, g_FormatItemOpen, g_GunAttr_Item, g_GunAttr_ItemID,
                                 item->id);
        if (written < 0)
        {
            context->buffer = nullptr;
            return false;
        }
        context->written += written;
        context->maxChars -= written;
        context->buffer += written;
        item->ForEach(WriteHostProperty, context);
        if (context->buffer == nullptr)
        {
            context->buffer = nullptr;
            return false;
        }
        written = _snwprintf(context->buffer, context->maxChars, g_FormatEmptyEnd);
        if (written < 0)
        {
            context->buffer = nullptr;
            return false;
        }
        context->written += written;
        context->maxChars -= written;
        context->buffer += written;
        return true;
    }

    // 0x1002cfb0: an attribute table for a copied item (the constructor 0x100069f0 inlined).
    GunAttributeTable* NewHostItem()
    {
        return new (std::nothrow) GunAttributeTable(GunHashName, GunCompareName, nullptr, 8);
    }

    // 0x1002e240: links Value at the front of Key's bucket; nothing happens when the pool has no
    // node (Value is then neither linked nor freed).
    void __stdcall InsertItem(GunItemList* list, unsigned long key, GunAttributeTable* value)
    {
        const unsigned long index = list->m_Hash(key) & list->m_Mask;
        GunItemList::Node* const head = &list->m_Buckets[index];
        GunItemList::Node* const node = static_cast<GunItemList::Node*>(GunHashNodePool::s_Pool->Alloc());
        if (node == nullptr)
            return;
        node->value = value;
        node->bucket = index;
        node->prev = head;
        node->next = head->next;
        head->next = node;
        node->next->prev = node;
        ++list->m_Count;
    }

    // An item list as 0x1002c9bf / 0x1002ce66 build it: item ids as keys, 8 buckets, Id 0.
    GunItemList* NewItemList()
    {
        GunItemList* const list = new (std::nothrow) GunItemList(GunHashItemID, GunCompareItemID, nullptr, 8);
        if (list != nullptr)
        {
            list->id = 0;
            list->Field_0x38 = 0;
        }
        return list;
    }
}

// ---------------------------------------------------------------------------------------------
// Binary values
// ---------------------------------------------------------------------------------------------

// 0x1002e090
HRESULT __stdcall GunWriteBlob(wchar_t* buffer, int maxChars, int* length, const char* childName,
                               const GunBlob* blob)
{
    HRESULT result = S_OK;
    const char* coded = g_EmptyCoded;
    if (blob != nullptr)
    {
        const unsigned long byteCount = blob->length;
        const int size = (int)(byteCount * 2 + 4);
        char* const text = static_cast<char*>(_alloca((size + 3) & ~3));
        result = GunEncodeText(text, size, blob->bytes, byteCount);
        if (result < 0)
            return result;
        coded = text;
    }
    *length = _snwprintf(buffer, maxChars, g_FormatBlob, childName, g_GunAttr_Val, coded);
    return result;
}

// 0x1002e100. The original decodes into a stack buffer of the value's length (_alloca,
// 0x1002e158), so a value of about a million characters from a server overflows the stack; the
// port takes the buffer from the heap.
HRESULT __stdcall GunReadBlob(CXmlDocument* document, FXMLNode* node, const char* childName, GunBlob** blob)
{
    GunBlob* created = nullptr;
    FXMLNode* child = nullptr;
    HRESULT result = document->GetChildByName(node, childName, &child);
    if (result >= 0)
    {
        char* name;
        wchar_t* value;
        result = document->GetAttrAt(child, 0, &name, &value);
        if (result >= 0)
        {
            const int size = (int)wcslen(value);
            unsigned char* const bytes = static_cast<unsigned char*>(GunAlloc(size));
            if (bytes == nullptr)
            {
                result = E_OUTOFMEMORY;
            }
            else
            {
                int written = 0;
                result = GunDecodeText(value, bytes, size, &written);
                if (result >= 0)
                {
                    result = GunCreateBlob(&created, written, bytes);
                    if (result >= 0)
                    {
                        *blob = created;
                        created = nullptr;
                    }
                }
                GunFree(bytes);
            }
        }
    }
    GunFree(created);
    return result;
}

// 0x1002e1c0
HRESULT __stdcall GunCopyBlob(GunBlob** copy, const GunBlob* blob)
{
    GunBlob* created = nullptr;
    HRESULT result = S_OK;
    if (blob != nullptr)
    {
        result = GunCreateBlob(&created, blob->length, blob->bytes);
        if (result < 0)
        {
            GunFree(created);
            return result;
        }
    }
    *copy = created;
    return result;
}

// 0x1002e220
HRESULT __stdcall GunFreeBlob(BOOL fromDocument, GunBlob* blob)
{
    (void)fromDocument;
    GunFree(blob);
    return S_OK;
}

// ---------------------------------------------------------------------------------------------
// Rows
// ---------------------------------------------------------------------------------------------

// 0x1001c190
HRESULT __stdcall GunCreateRow(unsigned long count, wchar_t* const* columns, GunRow** row)
{
    unsigned long characters = 0;
    for (unsigned long index = 0; index < count; ++index)
    {
        if (columns[index] != nullptr)
            characters += (unsigned long)wcslen(columns[index]) + 1;
    }
    const unsigned long size = (characters + count * 2 + 6) * 2;
    unsigned long* const block = static_cast<unsigned long*>(GunAlloc(size));
    if (block == nullptr)
        return E_OUTOFMEMORY;
    block[count + 2] = size;
    block[count + 1] = GUN_ROW_MAGIC;
    wchar_t* text = reinterpret_cast<wchar_t*>(block + count + 3);
    block[0] = count;
    for (unsigned long index = 0; index < count; ++index)
    {
        const wchar_t* const column = columns[index];
        if (column == nullptr)
        {
            block[index + 1] = 0;
            continue;
        }
        const size_t bytes = wcslen(column) * 2 + 2;
        memcpy(text, column, bytes);
        block[index + 1] = reinterpret_cast<unsigned long>(text);
        text += bytes / 2;
    }
    *row = reinterpret_cast<GunRow*>(block);
    return S_OK;
}

// 0x1001c280
bool __stdcall GunIsRow(const GunRow* row)
{
    if (row == nullptr)
        return false;
    return reinterpret_cast<const unsigned long*>(row)[row->columnCount + 1] == GUN_ROW_MAGIC;
}

// 0x1001c2a0
HRESULT __stdcall GunFreeRow(GunRow* row)
{
    if (!GunIsRow(row))
        return E_INVALIDARG;
    GunFree(row);
    return S_OK;
}

// 0x1001c2d0
HRESULT __stdcall GunCopyRow(const GunRow* row, GunRow** copy)
{
    GunRow* created = nullptr;
    if (!GunIsRow(row))
        return E_INVALIDARG;
    if (copy == nullptr)
        return E_INVALIDARG;
    const HRESULT result = GunCreateRow(row->columnCount, row->columns, &created);
    if (result >= 0)
    {
        *copy = created;
        return result;
    }
    if (created != nullptr)
        GunFreeRow(created);
    return result;
}

// 0x1002d980. The result of GetAttrCount is not tested (0x1002d9a7).
HRESULT __stdcall GunReadRow(CXmlDocument* document, FXMLNode* node, GunRow** row)
{
    unsigned long count = 0;
    GunRow* created = nullptr;
    HRESULT result = S_OK;
    document->GetAttrCount(node, &count);
    if (count == 0)
    {
        *row = nullptr;
        return result;
    }
    wchar_t** const values = static_cast<wchar_t**>(GunAlloc(count * 4));
    if (values == nullptr)
        return E_OUTOFMEMORY;
    for (unsigned long index = 0; index < count; ++index)
    {
        char* name;
        result = document->GetAttrAt(node, index, &name, &values[index]);
        if (result < 0)
        {
            GunFree(values);
            return result;
        }
    }
    result = GunCreateRow(count, values, &created);
    if (result < 0)
    {
        GunFree(values);
        if (created != nullptr)
            GunFreeRow(created);
        return result;
    }
    GunFree(values);
    *row = created;
    return result;
}

// 0x1002da70. A child without attributes gives a null row that is counted.
HRESULT __stdcall GunReadRowList(CXmlDocument* document, FXMLNode* parent, const char* childName,
                                 GunRow*** rows, unsigned long* count)
{
    unsigned long children = 0;
    HRESULT result = document->GetChildCount(parent, &children);
    if (result < 0)
        return result;
    if (children == 0)
    {
        *rows = nullptr;
        *count = 0;
        return result;
    }
    GunRow** array = static_cast<GunRow**>(GunAlloc(children * 4));
    if (array == nullptr)
        return E_OUTOFMEMORY;
    memset(array, 0, children * 4);
    unsigned long found = 0;
    GunRow** cursor = array;
    for (unsigned long index = 0; index < children; ++index)
    {
        FXMLNode* child;
        result = document->GetChild(parent, index, &child);
        if (result < 0)
            goto Failed;
        char* name;
        result = document->GetName(child, &name);
        if (result < 0)
            goto Failed;
        if (GunStrICmp(name, childName) == 0)
        {
            result = GunReadRow(document, child, cursor);
            if (result < 0)
                goto Failed;
            ++found;
            ++cursor;
        }
    }
    if (found == 0)
    {
        GunFree(array);
        array = nullptr;
    }
    *rows = array;
    *count = found;
    return result;

Failed:
    for (unsigned long index = 0; index < children; ++index)
    {
        if (array[index] != nullptr)
            GunFreeRow(array[index]);
    }
    GunFree(array);
    return result;
}

// 0x1002dcb0
HRESULT __stdcall GunFreeRowList(BOOL fromDocument, GunRow** rows, unsigned long count)
{
    (void)fromDocument;
    if (rows == nullptr)
        return S_OK;

    for (unsigned long index = 0; index < count; ++index)
    {
        if (rows[index] != nullptr)
            GunFreeRow(rows[index]);
    }
    GunFree(rows);
    return S_OK;
}

// 0x1002dbe0. A null row cannot be copied (E_INVALIDARG from 0x1001c2d0).
HRESULT __stdcall GunCopyRowList(GunRow*** copy, GunRow* const* rows, unsigned long count)
{
    HRESULT result = S_OK;
    if (count == 0)
    {
        *copy = nullptr;
        return result;
    }
    GunRow** const array = static_cast<GunRow**>(GunAlloc(count * 4));
    if (array == nullptr)
        return E_OUTOFMEMORY;
    memset(array, 0, count * 4);
    for (unsigned long index = 0; index < count; ++index)
    {
        GunRow* created = nullptr;
        result = GunCopyRow(rows[index], &created);
        if (result < 0)
        {
            GunFreeRowList(TRUE, array, count);
            return result;
        }
        array[index] = created;
    }
    *copy = array;
    return result;
}

// 0x1002dcf0
HRESULT __stdcall GunWriteRow(wchar_t* buffer, int maxChars, int* length, const char* childName,
                              const GunRow* row)
{
    HRESULT result = S_OK;
    if (row == nullptr)
    {
        *length = 0;
        return result;
    }
    int written = _snwprintf(buffer, maxChars, g_FormatOpen, childName);
    if (written < 0)
        return GUN_E_BUFFERTOOSMALL;
    maxChars -= written;
    int total = written;
    buffer += written;
    for (unsigned long index = 0; index < row->columnCount; ++index)
    {
        wchar_t* escaped = nullptr;
        result = GunXMLEscape(row->columns[index], &escaped);
        if (result < 0)
            return result;
        written = _snwprintf(buffer, maxChars, g_FormatColumn, g_GunAttr_RowColumn, escaped);
        if (row->columns[index] != escaped)
            GunFree(escaped);
        if (written < 0)
            return GUN_E_BUFFERTOOSMALL;
        total += written;
        maxChars -= written;
        buffer += written;
    }
    written = _snwprintf(buffer, maxChars, g_FormatEmptyEnd);
    if (written < 0)
        return GUN_E_BUFFERTOOSMALL;
    *length = total + written;
    return result;
}

// 0x1002d920
HRESULT __stdcall GunWriteRowList(wchar_t* buffer, int maxChars, int* length, const char* childName,
                                  GunRow* const* rows, unsigned long count)
{
    HRESULT result = S_OK;
    int total = 0;
    for (unsigned long index = 0; index < count; ++index)
    {
        int written = 0;
        result = GunWriteRow(buffer, maxChars, &written, childName, rows[index]);
        if (result < 0)
            return result;
        total += written;
        maxChars -= written;
        buffer += written;
    }
    *length = total;
    return result;
}

// ---------------------------------------------------------------------------------------------
// Number lists
// ---------------------------------------------------------------------------------------------

// 0x1002b470
HRESULT __stdcall GunWriteNumList(wchar_t* buffer, int maxChars, int* length, const char* childName,
                                  const int* numbers, unsigned long count)
{
    int total = 0;
    for (unsigned long index = 0; index < count; ++index)
    {
        const int written = _snwprintf(buffer, maxChars, g_FormatNum, childName, g_GunAttr_Num, numbers[index]);
        if (written < 0)
            return GUN_E_BUFFERTOOSMALL;
        total += written;
        maxChars -= written;
        buffer += written;
    }
    *length = total;
    return S_OK;
}

// 0x1002b4f0
HRESULT __stdcall GunReadNumList(CXmlDocument* document, FXMLNode* parent, const char* childName, int** numbers,
                                 unsigned long* count)
{
    unsigned long children = 0;
    HRESULT result = document->GetChildCount(parent, &children);
    if (result < 0)
        return result;
    if (children == 0)
    {
        *numbers = nullptr;
        *count = 0;
        return result;
    }
    int* array = static_cast<int*>(GunAlloc(children * 4));
    if (array == nullptr)
        return E_OUTOFMEMORY;
    memset(array, 0, children * 4);
    unsigned long found = 0;
    for (unsigned long index = 0; index < children; ++index)
    {
        FXMLNode* child;
        result = document->GetChild(parent, index, &child);
        if (result < 0)
            goto Failed;
        char* name;
        result = document->GetName(child, &name);
        if (result < 0)
            goto Failed;
        if (GunStrICmp(name, childName) == 0)
        {
            int number = 0;
            wchar_t* text;
            result = document->GetAttrStr(child, g_GunAttr_Num, &text);
            if (result < 0)
                goto Failed;
            result = GunParseDecimalW(text, &number);
            if (result < 0)
                goto Failed;
            array[found++] = number;
        }
    }
    if (found == 0)
    {
        GunFree(array);
        array = nullptr;
    }
    *numbers = array;
    *count = found;
    return result;

Failed:
    GunFree(array);
    return result;
}

// 0x1002b670
HRESULT __stdcall GunCopyNumList(int** copy, const int* numbers, unsigned long count)
{
    if (count == 0)
    {
        *copy = nullptr;
        return S_OK;
    }
    int* const array = static_cast<int*>(GunAlloc(count * 4));
    if (array != nullptr)
    {
        memcpy(array, numbers, count * 4);
        *copy = array;
    }
    return S_OK;
}

// 0x1002b6d0
HRESULT __stdcall GunFreeNumList(BOOL fromDocument, int* numbers, unsigned long count)
{
    (void)fromDocument;
    (void)count;
    GunFree(numbers);
    return S_OK;
}

// ---------------------------------------------------------------------------------------------
// Host data
// ---------------------------------------------------------------------------------------------

// 0x1001b790
void GunHostData::Clear()
{
    m_New = nullptr;
    m_Mod = nullptr;
    m_Del = nullptr;
    m_DelCount = 0;
}

// 0x1001b7a0
void GunHostData::Init(GunItemList* newIn, GunItemList* modIn, int* delIn, unsigned long delCountIn)
{
    m_New = newIn;
    m_Mod = modIn;
    m_Del = delIn;
    m_DelCount = delCountIn;
}

// 0x1001b7c0
void GunHostData::Free()
{
    if (m_New != nullptr)
    {
        GunDestroyItemList(m_New);
        GunFree(m_New);
    }
    if (m_Mod != nullptr)
    {
        GunDestroyItemList(m_Mod);
        GunFree(m_Mod);
    }
    GunFree(m_Del);
}

// 0x10004ba0
void GunDestroyItemList(GunItemList* list)
{
    list->RemoveAll(GunDeleteItem, nullptr);
    list->~GunItemList();
}

// 0x1002c860. The walk over the items is ForEach inlined (0x1002c8af..0x1002c90d).
HRESULT __stdcall GunWriteHostItemTable(wchar_t* buffer, int maxChars, int* length, const char* childName,
                                        GunItemList* items)
{
    const int written = _snwprintf(buffer, maxChars, g_FormatListOpen, childName);
    if (written < 0)
        return GUN_E_BUFFERTOOSMALL;
    WriteContext context = {maxChars - written, written, buffer + written};
    if (items != nullptr)
    {
        items->ForEach(WriteHostItem, &context);
        if (context.buffer == nullptr)
            return GUN_E_BUFFERTOOSMALL;
    }
    const int closing = _snwprintf(context.buffer, context.maxChars, g_FormatListClose, childName);
    if (closing < 0)
        return GUN_E_BUFFERTOOSMALL;
    *length = context.written + closing;
    return S_OK;
}

// 0x1002d0b0
HRESULT __stdcall GunWriteHostData(wchar_t* buffer, int maxChars, int* length, const char* childName,
                                   const GunHostData* hostData)
{
    int written = _snwprintf(buffer, maxChars, g_FormatListOpen, childName);
    if (written < 0)
        return GUN_E_BUFFERTOOSMALL;
    wchar_t* out = buffer + written;
    maxChars -= written;
    int total = written;
    HRESULT result = GunWriteHostItemTable(out, maxChars, &written, g_GunAttr_New, hostData->m_New);
    if (result < 0)
        return result;
    maxChars -= written;
    out += written;
    total += written;
    result = GunWriteHostItemTable(out, maxChars, &written, g_GunAttr_Mod, hostData->m_Mod);
    if (result < 0)
        return result;
    maxChars -= written;
    out += written;
    total += written;
    written = _snwprintf(out, maxChars, g_FormatListOpen, g_GunAttr_Del);
    if (written < 0)
        return GUN_E_BUFFERTOOSMALL;
    maxChars -= written;
    out += written;
    total += written;
    result = GunWriteNumList(out, maxChars, &written, g_GunAttr_Item, hostData->m_Del, hostData->m_DelCount);
    if (result < 0)
        return result;
    maxChars -= written;
    out += written;
    total += written;
    written = _snwprintf(out, maxChars, g_FormatListClose, g_GunAttr_Del);
    if (written < 0)
        return GUN_E_BUFFERTOOSMALL;
    maxChars -= written;
    out += written;
    total += written;
    written = _snwprintf(out, maxChars, g_FormatListClose, childName);
    if (written < 0)
        return GUN_E_BUFFERTOOSMALL;
    *length = total + written;
    return result;
}

// 0x1002c970. When the list or an item cannot be allocated the original goes on with a null
// pointer and faults (0x1002cb58, 0x1002cb7c); only an allocation failure leads there.
HRESULT __stdcall GunReadHostItemTable(CXmlDocument* document, FXMLNode* node, GunItemList** items)
{
    GunItemList* list = NewItemList();
    GunAttributeTable* item = nullptr;
    unsigned long children = 0;
    HRESULT result = document->GetChildCount(node, &children);
    if (result < 0)
        goto m_FreeList;
    for (unsigned long index = 0; index < children; ++index)
    {
        FXMLNode* child;
        result = document->GetChild(node, index, &child);
        if (result < 0)
            goto m_FreeList;
        char* name;
        result = document->GetName(child, &name);
        if (result < 0)
            goto m_FreeList;
        if (GunStrICmp(g_GunAttr_Item, name) != 0)
            continue;
        int itemID;
        result = document->GetAttrInt(child, g_GunAttr_ItemID, &itemID);
        if (result < 0)
            goto m_FreeList;
        item = new (std::nothrow) GunAttributeTable(GunHashName, GunCompareName, nullptr, 8);
        if (item != nullptr)
        {
            item->id = (unsigned long)itemID;
            item->Field_0x38 = 0;
        }
        unsigned long attrCount = 0;
        result = document->GetAttrCount(child, &attrCount);
        if (result < 0)
            goto FreeItem;
        for (unsigned long attr = 0; attr < attrCount; ++attr)
        {
            char* attrName;
            wchar_t* attrValue;
            result = document->GetAttrAt(child, attr, &attrName, &attrValue);
            if (result < 0)
                goto FreeItem;
            if (GunStrICmp(g_GunAttr_ItemID, attrName) == 0)
                continue;
            result = item->SetAttribute(attrName, attrValue);
            if (result < 0)
                goto FreeItem;
        }
        {
            const unsigned long bucket = list->m_Hash(item->id) & list->m_Mask;
            GunItemList::Node* const head = &list->m_Buckets[bucket];
            GunItemList::Node* const link = static_cast<GunItemList::Node*>(GunHashNodePool::s_Pool->Alloc());
            if (link == nullptr)
            {
                result = E_OUTOFMEMORY;
                goto FreeItem;
            }
            link->bucket = bucket;
            link->value = item;
            link->prev = head;
            link->next = head->next;
            head->next = link;
            link->next->prev = link;
            ++list->m_Count;
            item = nullptr;
        }
    }
    if (list->m_Count == 0)
    {
        GunDestroyItemList(list);
        GunFree(list);
        list = nullptr;
    }
    *items = list;
    return result;

FreeItem:
    if (item != nullptr)
        delete item;
m_FreeList:
    if (list != nullptr)
    {
        GunDestroyItemList(list);
        GunFree(list);
    }
    return result;
}

// 0x1002d200. The HostData child is looked up from Parent, the three lists from it.
HRESULT __stdcall GunReadHostData(CXmlDocument* document, FXMLNode* parent, const char* childName,
                                  GunHostData** hostData)
{
    GunItemList* newObject = nullptr;
    GunItemList* mod = nullptr;
    int* del = nullptr;
    unsigned long delCount = 0;
    FXMLNode* data;
    HRESULT result = document->GetChildByName(parent, childName, &data);
    if (result < 0)
        return result;
    FXMLNode* list;
    result = document->GetChildByName(data, g_GunAttr_New, &list);
    if (result < 0)
        return result;
    result = GunReadHostItemTable(document, list, &newObject);
    if (result < 0)
        goto Failed;
    result = document->GetChildByName(data, g_GunAttr_Mod, &list);
    if (result < 0)
        goto Failed;
    result = GunReadHostItemTable(document, list, &mod);
    if (result < 0)
        goto Failed;
    result = document->GetChildByName(data, g_GunAttr_Del, &list);
    if (result < 0)
        goto Failed;
    result = GunReadNumList(document, list, g_GunAttr_Item, &del, &delCount);
    if (result < 0)
        goto Failed;
    if (delCount == 0)
    {
        GunFree(del);
        del = nullptr;
    }
    {
        GunHostData* const created = static_cast<GunHostData*>(GunAlloc(sizeof(GunHostData)));
        if (created == nullptr)
        {
            result = E_OUTOFMEMORY;
            goto Failed;
        }
        created->Init(newObject, mod, del, delCount);
        *hostData = created;
        return result;
    }

Failed:
    if (newObject != nullptr)
    {
        GunDestroyItemList(newObject);
        GunFree(newObject);
    }
    if (mod != nullptr)
    {
        GunDestroyItemList(mod);
        GunFree(mod);
    }
    GunFree(del);
    return result;
}

// 0x1002ce10. Each item is copied with 0x1002cfb0 and 0x1001bef0 (ForEach with
// GunAttributeTable::CopyAttribute), an item of the same id is replaced. When the copy cannot
// be allocated the original reads its id through a null pointer (0x1002cf4f).
HRESULT __stdcall GunCopyHostItemTable(GunItemList** copy, GunItemList* items)
{
    if (items == nullptr)
    {
        *copy = nullptr;
        return S_OK;
    }
    GunItemList* const list = NewItemList();
    if (list == nullptr)
        return E_OUTOFMEMORY;
    ++items->m_IterationDepth;
    for (unsigned short bucket = 0; bucket < items->m_BucketCount; ++bucket)
    {
        GunItemList::Node* const head = &items->m_Buckets[bucket];
        for (GunItemList::Node* node = head->next; node != head; node = node->next)
        {
            if ((node->bucket & GunItemList::REMOVED_BIT) != 0)
                continue;
            GunAttributeTable* const item = node->value;
            GunAttributeTable* const duplicate = NewHostItem();
            if (duplicate != nullptr)
            {
                item->ForEach(GunAttributeTable::CopyAttribute, duplicate);
                duplicate->id = item->id;
            }
            GunAttributeTable* const old = list->Remove(item->id);
            if (old != nullptr)
                delete old;
            InsertItem(list, duplicate->id, duplicate);
        }
    }
    --items->m_IterationDepth;
    *copy = list;
    return S_OK;
}

// 0x1002d510
HRESULT __stdcall GunCopyHostData(GunHostData** copy, const GunHostData* hostData)
{
    GunItemList* newObject = nullptr;
    GunItemList* mod = nullptr;
    int* del = nullptr;
    HRESULT result = GunCopyHostItemTable(&newObject, hostData->m_New);
    if (result < 0)
        goto Failed;
    result = GunCopyHostItemTable(&mod, hostData->m_Mod);
    if (result < 0)
        goto Failed;
    result = GunCopyNumList(&del, hostData->m_Del, hostData->m_DelCount);
    if (result < 0)
        goto Failed;
    {
        GunHostData* const created = static_cast<GunHostData*>(GunAlloc(sizeof(GunHostData)));
        if (created == nullptr)
        {
            result = E_OUTOFMEMORY;
            goto Failed;
        }
        created->Init(newObject, mod, del, hostData->m_DelCount);
        *copy = created;
        return result;
    }

Failed:
    if (newObject != nullptr)
    {
        GunDestroyItemList(newObject);
        GunFree(newObject);
    }
    if (mod != nullptr)
    {
        GunDestroyItemList(mod);
        GunFree(mod);
    }
    GunFree(del);
    return result;
}

// 0x1002d770
HRESULT __stdcall GunFreeHostData(BOOL fromDocument, GunHostData* hostData)
{
    (void)fromDocument;
    if (hostData != nullptr)
    {
        hostData->Free();
        GunFree(hostData);
    }
    return S_OK;
}
