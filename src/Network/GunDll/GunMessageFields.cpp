// Field encodings of the message classes: binary values, rows, number lists and host data.
//
// Retail: gundll.dll, rows (0x1001c190..0x1001c39f), host data object (0x1001b790..0x1001b7ff),
// field helpers (0x1002af80..0x1002e29f).

#include "GunMessageFields.h"

#include "GunMemory.h"
#include "Text.h"
#include "XMLDocument.h"
#include "XMLWriter.h"
#include "GunDll/Protocol.h"

#include <malloc.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

// Types and helpers local to this file.
namespace
{
    const wchar_t g_FormatBlob[] = L"<%hs %hs=\"%hs\"/>";
    const wchar_t g_FormatListOpen[] = L"<%hs >";
    const wchar_t g_FormatItemOpen[] = L"<%hs %hs=\"%d\" ";
    const wchar_t g_FormatNum[] = L"<%hs %hs=\"%d\" />";
    const char g_EmptyCoded[] = "";

    // The writer state the host data visitors share (0x1002c860 keeps it on its stack).
    struct WriteContext
    {
        int MaxChars;       // +0x00 characters left
        int Written;        // +0x04 characters written
        wchar_t* Buffer;    // +0x08 null after a failure
    };

    // Name="value" for one property.
    // Retail: 0x1002d890
    bool __stdcall WriteHostProperty(GunAttribute* attribute, GunAttributeTable::Node* node, void* contextIn)
    {
        (void)node;
        WriteContext* const context = static_cast<WriteContext*>(contextIn);
        wchar_t* escaped = nullptr;
        if (GunXMLEscape(attribute->Value, &escaped) < 0)
        {
            context->Buffer = nullptr;
            return false;
        }
        const int written = _snwprintf(context->Buffer, context->MaxChars, g_XMLFormatStringAttr, attribute->Name, escaped);
        if (attribute->Value != escaped)
            GunFree(escaped);
        if (written < 0)
        {
            context->Buffer = nullptr;
            return false;
        }
        context->Written += written;
        context->MaxChars -= written;
        context->Buffer += written;
        return true;
    }

    // <Item ItemId="id" properties.../>
    // Retail: 0x1002d790
    bool __stdcall WriteHostItem(GunAttributeTable* item, GunItemList::Node* node, void* contextIn)
    {
        (void)node;
        WriteContext* const context = static_cast<WriteContext*>(contextIn);
        int written = _snwprintf(context->Buffer, context->MaxChars, g_FormatItemOpen, g_GunAttr_Item, g_GunAttr_ItemID,
                                 item->ID);
        if (written < 0)
        {
            context->Buffer = nullptr;
            return false;
        }
        context->Written += written;
        context->MaxChars -= written;
        context->Buffer += written;
        item->ForEach(WriteHostProperty, context);
        if (context->Buffer == nullptr)
        {
            context->Buffer = nullptr;
            return false;
        }
        written = _snwprintf(context->Buffer, context->MaxChars, g_XMLFormatEmptyEnd);
        if (written < 0)
        {
            context->Buffer = nullptr;
            return false;
        }
        context->Written += written;
        context->MaxChars -= written;
        context->Buffer += written;
        return true;
    }
} // namespace

// ---------------------------------------------------------------------------------------------
// Binary values
// ---------------------------------------------------------------------------------------------

// Retail: 0x1002e090
HRESULT __stdcall GunWriteBlob(wchar_t* buffer, int maxChars, int* length, const char* childName,
                               const GunBlob* blob)
{
    HRESULT result = S_OK;
    const char* coded = g_EmptyCoded;
    if (blob != nullptr)
    {
        const unsigned long byteCount = blob->Length;
        const int size = (int)(byteCount * 2 + 4);
        char* const text = static_cast<char*>(_alloca((size + 3) & ~3));
        result = GunEncodeText(text, size, blob->Bytes, byteCount);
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

// Retail: 0x1002e1c0
HRESULT __stdcall GunCopyBlob(GunBlob** copy, const GunBlob* blob)
{
    GunBlob* created = nullptr;
    HRESULT result = S_OK;
    if (blob != nullptr)
    {
        result = GunCreateBlob(&created, blob->Length, blob->Bytes);
        if (result < 0)
        {
            GunFree(created);
            return result;
        }
    }
    *copy = created;
    return result;
}

// Retail: 0x1002e220
HRESULT __stdcall GunFreeBlob(BOOL fromDocument, GunBlob* blob)
{
    (void)fromDocument;
    GunFree(blob);
    return S_OK;
}

// ---------------------------------------------------------------------------------------------
// Rows
// ---------------------------------------------------------------------------------------------

// Retail: 0x1001c190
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

// Retail: 0x1001c280
bool __stdcall GunIsRow(const GunRow* row)
{
    if (row == nullptr)
        return false;
    return reinterpret_cast<const unsigned long*>(row)[row->ColumnCount + 1] == GUN_ROW_MAGIC;
}

// Retail: 0x1001c2a0
HRESULT __stdcall GunFreeRow(GunRow* row)
{
    if (!GunIsRow(row))
        return E_INVALIDARG;
    GunFree(row);
    return S_OK;
}

// Retail: 0x1001c2d0
HRESULT __stdcall GunCopyRow(const GunRow* row, GunRow** copy)
{
    GunRow* created = nullptr;
    if (!GunIsRow(row))
        return E_INVALIDARG;
    if (copy == nullptr)
        return E_INVALIDARG;
    const HRESULT result = GunCreateRow(row->ColumnCount, row->Columns, &created);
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

// A child without attributes gives a null row that is counted.
// Retail: 0x1002da70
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

// Retail: 0x1002dcb0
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

// Retail: 0x1002dcf0
HRESULT __stdcall GunWriteRow(wchar_t* buffer, int maxChars, int* length, const char* childName,
                              const GunRow* row)
{
    HRESULT result = S_OK;
    if (row == nullptr)
    {
        *length = 0;
        return result;
    }
    int written = _snwprintf(buffer, maxChars, g_XMLFormatOpen, childName);
    if (written < 0)
        return GUN_E_BUFFERTOOSMALL;
    maxChars -= written;
    int total = written;
    buffer += written;
    for (unsigned long index = 0; index < row->ColumnCount; ++index)
    {
        wchar_t* escaped = nullptr;
        result = GunXMLEscape(row->Columns[index], &escaped);
        if (result < 0)
            return result;
        written = _snwprintf(buffer, maxChars, g_XMLFormatStringAttr, g_GunAttr_RowColumn, escaped);
        if (row->Columns[index] != escaped)
            GunFree(escaped);
        if (written < 0)
            return GUN_E_BUFFERTOOSMALL;
        total += written;
        maxChars -= written;
        buffer += written;
    }
    written = _snwprintf(buffer, maxChars, g_XMLFormatEmptyEnd);
    if (written < 0)
        return GUN_E_BUFFERTOOSMALL;
    *length = total + written;
    return result;
}

// Retail: 0x1002d920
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

// Retail: 0x1002b470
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

// Retail: 0x1002b4f0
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

// Retail: 0x1002b670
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

// Retail: 0x1002b6d0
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

// Retail: 0x1001b790
void GunHostData::Clear()
{
    NewItems = nullptr;
    Mod = nullptr;
    Del = nullptr;
    DelCount = 0;
}

// Retail: 0x1001b7a0
void GunHostData::Init(GunItemList* newIn, GunItemList* modIn, int* delIn, unsigned long delCountIn)
{
    NewItems = newIn;
    Mod = modIn;
    Del = delIn;
    DelCount = delCountIn;
}

// Retail: 0x1001b7c0
void GunHostData::Free()
{
    if (NewItems != nullptr)
        delete NewItems;
    if (Mod != nullptr)
        delete Mod;
    GunFree(Del);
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
        if (context.Buffer == nullptr)
            return GUN_E_BUFFERTOOSMALL;
    }
    const int closing = _snwprintf(context.Buffer, context.MaxChars, g_XMLFormatClose, childName);
    if (closing < 0)
        return GUN_E_BUFFERTOOSMALL;
    *length = context.Written + closing;
    return S_OK;
}

// Retail: 0x1002d0b0
HRESULT __stdcall GunWriteHostData(wchar_t* buffer, int maxChars, int* length, const char* childName,
                                   const GunHostData* hostData)
{
    int written = _snwprintf(buffer, maxChars, g_FormatListOpen, childName);
    if (written < 0)
        return GUN_E_BUFFERTOOSMALL;
    wchar_t* out = buffer + written;
    maxChars -= written;
    int total = written;
    HRESULT result = GunWriteHostItemTable(out, maxChars, &written, g_GunAttr_New, hostData->NewItems);
    if (result < 0)
        return result;
    maxChars -= written;
    out += written;
    total += written;
    result = GunWriteHostItemTable(out, maxChars, &written, g_GunAttr_Mod, hostData->Mod);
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
    result = GunWriteNumList(out, maxChars, &written, g_GunAttr_Item, hostData->Del, hostData->DelCount);
    if (result < 0)
        return result;
    maxChars -= written;
    out += written;
    total += written;
    written = _snwprintf(out, maxChars, g_XMLFormatClose, g_GunAttr_Del);
    if (written < 0)
        return GUN_E_BUFFERTOOSMALL;
    maxChars -= written;
    out += written;
    total += written;
    written = _snwprintf(out, maxChars, g_XMLFormatClose, childName);
    if (written < 0)
        return GUN_E_BUFFERTOOSMALL;
    *length = total + written;
    return result;
}

// 0x1002c970. When the list or an item cannot be allocated the original goes on with a null
// pointer and faults (0x1002cb58, 0x1002cb7c); only an allocation failure leads there.
HRESULT __stdcall GunReadHostItemTable(CXmlDocument* document, FXMLNode* node, GunItemList** items)
{
    GunItemList* list = GunItemList::Create();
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
        item = GunAttributeTable::Create((unsigned long)itemID);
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
        if (!list->Insert(item))
        {
            result = E_OUTOFMEMORY;
            goto FreeItem;
        }
        item = nullptr;
    }
    if (list->GetCount() == 0)
    {
        delete list;
        list = nullptr;
    }
    *items = list;
    return result;

FreeItem:
    if (item != nullptr)
        delete item;
m_FreeList:
    if (list != nullptr)
        delete list;
    return result;
}

// The HostData child is looked up from Parent, the three lists from it.
// Retail: 0x1002d200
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
        delete newObject;
    if (mod != nullptr)
        delete mod;
    GunFree(del);
    return result;
}

// 0x1002ce10. The walk over the items is ForEach with GunItemList::CopyItem inlined: each item
// is copied with 0x1002cfb0 (the table) and 0x1001bef0 (ForEach with
// GunAttributeTable::CopyAttribute), an item of the same id is replaced. When the copy cannot
// be allocated the original reads its id through a null pointer (0x1002cf4f).
HRESULT __stdcall GunCopyHostItemTable(GunItemList** copy, GunItemList* items)
{
    if (items == nullptr)
    {
        *copy = nullptr;
        return S_OK;
    }
    GunItemList* const list = GunItemList::Create();
    if (list == nullptr)
        return E_OUTOFMEMORY;
    items->ForEach(GunItemList::CopyItem, list);
    *copy = list;
    return S_OK;
}

// Retail: 0x1002d510
HRESULT __stdcall GunCopyHostData(GunHostData** copy, const GunHostData* hostData)
{
    GunItemList* newObject = nullptr;
    GunItemList* mod = nullptr;
    int* del = nullptr;
    HRESULT result = GunCopyHostItemTable(&newObject, hostData->NewItems);
    if (result < 0)
        goto Failed;
    result = GunCopyHostItemTable(&mod, hostData->Mod);
    if (result < 0)
        goto Failed;
    result = GunCopyNumList(&del, hostData->Del, hostData->DelCount);
    if (result < 0)
        goto Failed;
    {
        GunHostData* const created = static_cast<GunHostData*>(GunAlloc(sizeof(GunHostData)));
        if (created == nullptr)
        {
            result = E_OUTOFMEMORY;
            goto Failed;
        }
        created->Init(newObject, mod, del, hostData->DelCount);
        *copy = created;
        return result;
    }

Failed:
    if (newObject != nullptr)
        delete newObject;
    if (mod != nullptr)
        delete mod;
    GunFree(del);
    return result;
}

// Retail: 0x1002d770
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
