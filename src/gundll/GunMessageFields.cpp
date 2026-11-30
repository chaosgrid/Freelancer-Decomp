// Field encodings of the message classes: binary values, rows, number lists and host data.
//
// Retail: gundll.dll, rows (0x1001c190..0x1001c39f), host data object (0x1001b790..0x1001b7ff),
// field helpers (0x1002af80..0x1002e29f).

#include "GunMessageFields.h"

#include "GunMemory.h"
#include "GunText.h"
#include "GunXmlParser.h"
#include "GunXmlWriter.h"
#include "gun_protocol.h"

#include <malloc.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

namespace
{
    const wchar_t GFormatBlob[] = L"<%hs %hs=\"%hs\"/>";     // 0x100514f8
    const wchar_t GFormatOpen[] = L"<%hs ";                  // 0x10050c18
    const wchar_t GFormatColumn[] = L"%hs=\"%ls\" ";         // 0x10050d08
    const wchar_t GFormatEmptyEnd[] = L"/>";                 // 0x100502b0
    const wchar_t GFormatListOpen[] = L"<%hs >";             // 0x100514a4
    const wchar_t GFormatListClose[] = L"</%hs> ";           // 0x10050244
    const wchar_t GFormatItemOpen[] = L"<%hs %hs=\"%d\" ";   // 0x100514b4
    const wchar_t GFormatNum[] = L"<%hs %hs=\"%d\" />";      // 0x1005135c
    const char GEmptyCoded[] = "";                           // 0x1005503c

    // The writer state the host data visitors share (0x1002c860 keeps it on its stack).
    struct FWriteContext
    {
        int MaxChars;       // +0x00 characters left
        int Written;        // +0x04 characters written
        wchar_t* Buffer;    // +0x08 null after a failure
    };

    // 0x1002d890: Name="value" for one property.
    bool __stdcall WriteHostProperty(FGunAttribute* Attribute, CGunAttributeTable::FNode* Node, void* ContextIn)
    {
        (void)Node;
        FWriteContext* const Context = static_cast<FWriteContext*>(ContextIn);
        wchar_t* Escaped = nullptr;
        if (GunXmlEscape(Attribute->Value, &Escaped) < 0)
        {
            Context->Buffer = nullptr;
            return false;
        }
        const int Written = _snwprintf(Context->Buffer, Context->MaxChars, GFormatColumn, Attribute->Name, Escaped);
        if (Attribute->Value != Escaped)
            GunFree(Escaped);
        if (Written < 0)
        {
            Context->Buffer = nullptr;
            return false;
        }
        Context->Written += Written;
        Context->MaxChars -= Written;
        Context->Buffer += Written;
        return true;
    }

    // 0x1002d790: <Item ItemId="id" properties.../>
    bool __stdcall WriteHostItem(CGunAttributeTable* Item, CGunItemList::FNode* Node, void* ContextIn)
    {
        (void)Node;
        FWriteContext* const Context = static_cast<FWriteContext*>(ContextIn);
        int Written = _snwprintf(Context->Buffer, Context->MaxChars, GFormatItemOpen, GunAttr_Item, GunAttr_ItemId,
                                 Item->Id);
        if (Written < 0)
        {
            Context->Buffer = nullptr;
            return false;
        }
        Context->Written += Written;
        Context->MaxChars -= Written;
        Context->Buffer += Written;
        Item->ForEach(WriteHostProperty, Context);
        if (Context->Buffer == nullptr)
        {
            Context->Buffer = nullptr;
            return false;
        }
        Written = _snwprintf(Context->Buffer, Context->MaxChars, GFormatEmptyEnd);
        if (Written < 0)
        {
            Context->Buffer = nullptr;
            return false;
        }
        Context->Written += Written;
        Context->MaxChars -= Written;
        Context->Buffer += Written;
        return true;
    }

    // 0x1002cfb0: an attribute table for a copied item (the constructor 0x100069f0 inlined).
    CGunAttributeTable* NewHostItem()
    {
        return new (std::nothrow) CGunAttributeTable(GunHashName, GunCompareName, nullptr, 8);
    }

    // 0x1002e240: links Value at the front of Key's bucket; nothing happens when the pool has no
    // node (Value is then neither linked nor freed).
    void __stdcall InsertItem(CGunItemList* List, unsigned long Key, CGunAttributeTable* Value)
    {
        const unsigned long Index = List->Hash(Key) & List->Mask;
        CGunItemList::FNode* const Head = &List->Buckets[Index];
        CGunItemList::FNode* const Node = static_cast<CGunItemList::FNode*>(TGunHashNodePool::Pool->Alloc());
        if (Node == nullptr)
            return;
        Node->Value = Value;
        Node->Bucket = Index;
        Node->Prev = Head;
        Node->Next = Head->Next;
        Head->Next = Node;
        Node->Next->Prev = Node;
        ++List->Count;
    }

    // An item list as 0x1002c9bf / 0x1002ce66 build it: item ids as keys, 8 buckets, Id 0.
    CGunItemList* NewItemList()
    {
        CGunItemList* const List = new (std::nothrow) CGunItemList(GunHashItemId, GunCompareItemId, nullptr, 8);
        if (List != nullptr)
        {
            List->Id = 0;
            List->Field_0x38 = 0;
        }
        return List;
    }
}

// ---------------------------------------------------------------------------------------------
// Binary values
// ---------------------------------------------------------------------------------------------

// 0x1002e090
HRESULT __stdcall GunWriteBlob(wchar_t* Buffer, int MaxChars, int* Length, const char* ChildName,
                               const FGunBlob* Blob)
{
    HRESULT Result = S_OK;
    const char* Coded = GEmptyCoded;
    if (Blob != nullptr)
    {
        const unsigned long ByteCount = Blob->Length;
        const int Size = static_cast<int>(ByteCount * 2 + 4);
        char* const Text = static_cast<char*>(_alloca((Size + 3) & ~3));
        Result = GunEncodeText(Text, Size, Blob->Bytes, ByteCount);
        if (Result < 0)
            return Result;
        Coded = Text;
    }
    *Length = _snwprintf(Buffer, MaxChars, GFormatBlob, ChildName, GunAttr_Val, Coded);
    return Result;
}

// 0x1002e100. The original decodes into a stack buffer of the value's length (_alloca,
// 0x1002e158), so a value of about a million characters from a server overflows the stack; the
// port takes the buffer from the heap.
HRESULT __stdcall GunReadBlob(CXmlDocument* Document, FXmlNode* Node, const char* ChildName, FGunBlob** Blob)
{
    FGunBlob* Created = nullptr;
    FXmlNode* Child = nullptr;
    HRESULT Result = Document->GetChildByName(Node, ChildName, &Child);
    if (Result >= 0)
    {
        char* Name;
        wchar_t* Value;
        Result = Document->GetAttrAt(Child, 0, &Name, &Value);
        if (Result >= 0)
        {
            const int Size = static_cast<int>(wcslen(Value));
            unsigned char* const Bytes = static_cast<unsigned char*>(GunAlloc(Size));
            if (Bytes == nullptr)
            {
                Result = E_OUTOFMEMORY;
            }
            else
            {
                int Written = 0;
                Result = GunDecodeText(Value, Bytes, Size, &Written);
                if (Result >= 0)
                {
                    Result = GunCreateBlob(&Created, Written, Bytes);
                    if (Result >= 0)
                    {
                        *Blob = Created;
                        Created = nullptr;
                    }
                }
                GunFree(Bytes);
            }
        }
    }
    GunFree(Created);
    return Result;
}

// 0x1002e1c0
HRESULT __stdcall GunCopyBlob(FGunBlob** Copy, const FGunBlob* Blob)
{
    FGunBlob* Created = nullptr;
    HRESULT Result = S_OK;
    if (Blob != nullptr)
    {
        Result = GunCreateBlob(&Created, Blob->Length, Blob->Bytes);
        if (Result < 0)
        {
            GunFree(Created);
            return Result;
        }
    }
    *Copy = Created;
    return Result;
}

// 0x1002e220
HRESULT __stdcall GunFreeBlob(BOOL bFromDocument, FGunBlob* Blob)
{
    (void)bFromDocument;
    GunFree(Blob);
    return S_OK;
}

// ---------------------------------------------------------------------------------------------
// Rows
// ---------------------------------------------------------------------------------------------

// 0x1001c190
HRESULT __stdcall GunCreateRow(unsigned long Count, wchar_t* const* Columns, FGunRow** Row)
{
    unsigned long Characters = 0;
    for (unsigned long Index = 0; Index < Count; ++Index)
    {
        if (Columns[Index] != nullptr)
            Characters += static_cast<unsigned long>(wcslen(Columns[Index])) + 1;
    }
    const unsigned long Size = (Characters + Count * 2 + 6) * 2;
    unsigned long* const Block = static_cast<unsigned long*>(GunAlloc(Size));
    if (Block == nullptr)
        return E_OUTOFMEMORY;
    Block[Count + 2] = Size;
    Block[Count + 1] = GunRowMagic;
    wchar_t* Text = reinterpret_cast<wchar_t*>(Block + Count + 3);
    Block[0] = Count;
    for (unsigned long Index = 0; Index < Count; ++Index)
    {
        const wchar_t* const Column = Columns[Index];
        if (Column == nullptr)
        {
            Block[Index + 1] = 0;
            continue;
        }
        const size_t Bytes = wcslen(Column) * 2 + 2;
        memcpy(Text, Column, Bytes);
        Block[Index + 1] = reinterpret_cast<unsigned long>(Text);
        Text += Bytes / 2;
    }
    *Row = reinterpret_cast<FGunRow*>(Block);
    return S_OK;
}

// 0x1001c280
bool __stdcall GunIsRow(const FGunRow* Row)
{
    if (Row == nullptr)
        return false;
    return reinterpret_cast<const unsigned long*>(Row)[Row->ColumnCount + 1] == GunRowMagic;
}

// 0x1001c2a0
HRESULT __stdcall GunFreeRow(FGunRow* Row)
{
    if (!GunIsRow(Row))
        return E_INVALIDARG;
    GunFree(Row);
    return S_OK;
}

// 0x1001c2d0
HRESULT __stdcall GunCopyRow(const FGunRow* Row, FGunRow** Copy)
{
    FGunRow* Created = nullptr;
    if (!GunIsRow(Row))
        return E_INVALIDARG;
    if (Copy == nullptr)
        return E_INVALIDARG;
    const HRESULT Result = GunCreateRow(Row->ColumnCount, Row->Columns, &Created);
    if (Result >= 0)
    {
        *Copy = Created;
        return Result;
    }
    if (Created != nullptr)
        GunFreeRow(Created);
    return Result;
}

// 0x1002d980. The result of GetAttrCount is not tested (0x1002d9a7).
HRESULT __stdcall GunReadRow(CXmlDocument* Document, FXmlNode* Node, FGunRow** Row)
{
    unsigned long Count = 0;
    FGunRow* Created = nullptr;
    HRESULT Result = S_OK;
    Document->GetAttrCount(Node, &Count);
    if (Count == 0)
    {
        *Row = nullptr;
        return Result;
    }
    wchar_t** const Values = static_cast<wchar_t**>(GunAlloc(Count * 4));
    if (Values == nullptr)
        return E_OUTOFMEMORY;
    for (unsigned long Index = 0; Index < Count; ++Index)
    {
        char* Name;
        Result = Document->GetAttrAt(Node, Index, &Name, &Values[Index]);
        if (Result < 0)
        {
            GunFree(Values);
            return Result;
        }
    }
    Result = GunCreateRow(Count, Values, &Created);
    if (Result < 0)
    {
        GunFree(Values);
        if (Created != nullptr)
            GunFreeRow(Created);
        return Result;
    }
    GunFree(Values);
    *Row = Created;
    return Result;
}

// 0x1002da70. A child without attributes gives a null row that is counted.
HRESULT __stdcall GunReadRowList(CXmlDocument* Document, FXmlNode* Parent, const char* ChildName,
                                 FGunRow*** Rows, unsigned long* Count)
{
    unsigned long Children = 0;
    HRESULT Result = Document->GetChildCount(Parent, &Children);
    if (Result < 0)
        return Result;
    if (Children == 0)
    {
        *Rows = nullptr;
        *Count = 0;
        return Result;
    }
    FGunRow** Array = static_cast<FGunRow**>(GunAlloc(Children * 4));
    if (Array == nullptr)
        return E_OUTOFMEMORY;
    memset(Array, 0, Children * 4);
    unsigned long Found = 0;
    FGunRow** Cursor = Array;
    for (unsigned long Index = 0; Index < Children; ++Index)
    {
        FXmlNode* Child;
        Result = Document->GetChild(Parent, Index, &Child);
        if (Result < 0)
            goto Failed;
        char* Name;
        Result = Document->GetName(Child, &Name);
        if (Result < 0)
            goto Failed;
        if (GunStrICmp(Name, ChildName) == 0)
        {
            Result = GunReadRow(Document, Child, Cursor);
            if (Result < 0)
                goto Failed;
            ++Found;
            ++Cursor;
        }
    }
    if (Found == 0)
    {
        GunFree(Array);
        Array = nullptr;
    }
    *Rows = Array;
    *Count = Found;
    return Result;

Failed:
    for (unsigned long Index = 0; Index < Children; ++Index)
    {
        if (Array[Index] != nullptr)
            GunFreeRow(Array[Index]);
    }
    GunFree(Array);
    return Result;
}

// 0x1002dcb0
HRESULT __stdcall GunFreeRowList(BOOL bFromDocument, FGunRow** Rows, unsigned long Count)
{
    (void)bFromDocument;
    if (Rows != nullptr)
    {
        for (unsigned long Index = 0; Index < Count; ++Index)
        {
            if (Rows[Index] != nullptr)
                GunFreeRow(Rows[Index]);
        }
        GunFree(Rows);
    }
    return S_OK;
}

// 0x1002dbe0. A null row cannot be copied (E_INVALIDARG from 0x1001c2d0).
HRESULT __stdcall GunCopyRowList(FGunRow*** Copy, FGunRow* const* Rows, unsigned long Count)
{
    HRESULT Result = S_OK;
    if (Count == 0)
    {
        *Copy = nullptr;
        return Result;
    }
    FGunRow** const Array = static_cast<FGunRow**>(GunAlloc(Count * 4));
    if (Array == nullptr)
        return E_OUTOFMEMORY;
    memset(Array, 0, Count * 4);
    for (unsigned long Index = 0; Index < Count; ++Index)
    {
        FGunRow* Created = nullptr;
        Result = GunCopyRow(Rows[Index], &Created);
        if (Result < 0)
        {
            GunFreeRowList(TRUE, Array, Count);
            return Result;
        }
        Array[Index] = Created;
    }
    *Copy = Array;
    return Result;
}

// 0x1002dcf0
HRESULT __stdcall GunWriteRow(wchar_t* Buffer, int MaxChars, int* Length, const char* ChildName,
                              const FGunRow* Row)
{
    HRESULT Result = S_OK;
    if (Row == nullptr)
    {
        *Length = 0;
        return Result;
    }
    int Written = _snwprintf(Buffer, MaxChars, GFormatOpen, ChildName);
    if (Written < 0)
        return GUN_E_BUFFERTOOSMALL;
    MaxChars -= Written;
    int Total = Written;
    Buffer += Written;
    for (unsigned long Index = 0; Index < Row->ColumnCount; ++Index)
    {
        wchar_t* Escaped = nullptr;
        Result = GunXmlEscape(Row->Columns[Index], &Escaped);
        if (Result < 0)
            return Result;
        Written = _snwprintf(Buffer, MaxChars, GFormatColumn, GunAttr_RowColumn, Escaped);
        if (Row->Columns[Index] != Escaped)
            GunFree(Escaped);
        if (Written < 0)
            return GUN_E_BUFFERTOOSMALL;
        Total += Written;
        MaxChars -= Written;
        Buffer += Written;
    }
    Written = _snwprintf(Buffer, MaxChars, GFormatEmptyEnd);
    if (Written < 0)
        return GUN_E_BUFFERTOOSMALL;
    *Length = Total + Written;
    return Result;
}

// 0x1002d920
HRESULT __stdcall GunWriteRowList(wchar_t* Buffer, int MaxChars, int* Length, const char* ChildName,
                                  FGunRow* const* Rows, unsigned long Count)
{
    HRESULT Result = S_OK;
    int Total = 0;
    for (unsigned long Index = 0; Index < Count; ++Index)
    {
        int Written = 0;
        Result = GunWriteRow(Buffer, MaxChars, &Written, ChildName, Rows[Index]);
        if (Result < 0)
            return Result;
        Total += Written;
        MaxChars -= Written;
        Buffer += Written;
    }
    *Length = Total;
    return Result;
}

// ---------------------------------------------------------------------------------------------
// Number lists
// ---------------------------------------------------------------------------------------------

// 0x1002b470
HRESULT __stdcall GunWriteNumList(wchar_t* Buffer, int MaxChars, int* Length, const char* ChildName,
                                  const int* Numbers, unsigned long Count)
{
    int Total = 0;
    for (unsigned long Index = 0; Index < Count; ++Index)
    {
        const int Written = _snwprintf(Buffer, MaxChars, GFormatNum, ChildName, GunAttr_Num, Numbers[Index]);
        if (Written < 0)
            return GUN_E_BUFFERTOOSMALL;
        Total += Written;
        MaxChars -= Written;
        Buffer += Written;
    }
    *Length = Total;
    return S_OK;
}

// 0x1002b4f0
HRESULT __stdcall GunReadNumList(CXmlDocument* Document, FXmlNode* Parent, const char* ChildName, int** Numbers,
                                 unsigned long* Count)
{
    unsigned long Children = 0;
    HRESULT Result = Document->GetChildCount(Parent, &Children);
    if (Result < 0)
        return Result;
    if (Children == 0)
    {
        *Numbers = nullptr;
        *Count = 0;
        return Result;
    }
    int* Array = static_cast<int*>(GunAlloc(Children * 4));
    if (Array == nullptr)
        return E_OUTOFMEMORY;
    memset(Array, 0, Children * 4);
    unsigned long Found = 0;
    for (unsigned long Index = 0; Index < Children; ++Index)
    {
        FXmlNode* Child;
        Result = Document->GetChild(Parent, Index, &Child);
        if (Result < 0)
            goto Failed;
        char* Name;
        Result = Document->GetName(Child, &Name);
        if (Result < 0)
            goto Failed;
        if (GunStrICmp(Name, ChildName) == 0)
        {
            int Number = 0;
            wchar_t* Text;
            Result = Document->GetAttrStr(Child, GunAttr_Num, &Text);
            if (Result < 0)
                goto Failed;
            Result = GunParseDecimalW(Text, &Number);
            if (Result < 0)
                goto Failed;
            Array[Found++] = Number;
        }
    }
    if (Found == 0)
    {
        GunFree(Array);
        Array = nullptr;
    }
    *Numbers = Array;
    *Count = Found;
    return Result;

Failed:
    GunFree(Array);
    return Result;
}

// 0x1002b670
HRESULT __stdcall GunCopyNumList(int** Copy, const int* Numbers, unsigned long Count)
{
    if (Count == 0)
    {
        *Copy = nullptr;
        return S_OK;
    }
    int* const Array = static_cast<int*>(GunAlloc(Count * 4));
    if (Array != nullptr)
    {
        memcpy(Array, Numbers, Count * 4);
        *Copy = Array;
    }
    return S_OK;
}

// 0x1002b6d0
HRESULT __stdcall GunFreeNumList(BOOL bFromDocument, int* Numbers, unsigned long Count)
{
    (void)bFromDocument;
    (void)Count;
    GunFree(Numbers);
    return S_OK;
}

// ---------------------------------------------------------------------------------------------
// Host data
// ---------------------------------------------------------------------------------------------

// 0x1001b790
void FGunHostData::Clear()
{
    New = nullptr;
    Mod = nullptr;
    Del = nullptr;
    DelCount = 0;
}

// 0x1001b7a0
void FGunHostData::Init(CGunItemList* NewIn, CGunItemList* ModIn, int* DelIn, unsigned long DelCountIn)
{
    New = NewIn;
    Mod = ModIn;
    Del = DelIn;
    DelCount = DelCountIn;
}

// 0x1001b7c0
void FGunHostData::Free()
{
    if (New != nullptr)
    {
        GunDestroyItemList(New);
        GunFree(New);
    }
    if (Mod != nullptr)
    {
        GunDestroyItemList(Mod);
        GunFree(Mod);
    }
    GunFree(Del);
}

// 0x10004ba0
void GunDestroyItemList(CGunItemList* List)
{
    List->RemoveAll(GunDeleteItem, nullptr);
    List->~CGunItemList();
}

// 0x1002c860. The walk over the items is ForEach inlined (0x1002c8af..0x1002c90d).
HRESULT __stdcall GunWriteHostItemTable(wchar_t* Buffer, int MaxChars, int* Length, const char* ChildName,
                                        CGunItemList* Items)
{
    const int Written = _snwprintf(Buffer, MaxChars, GFormatListOpen, ChildName);
    if (Written < 0)
        return GUN_E_BUFFERTOOSMALL;
    FWriteContext Context = {MaxChars - Written, Written, Buffer + Written};
    if (Items != nullptr)
    {
        Items->ForEach(WriteHostItem, &Context);
        if (Context.Buffer == nullptr)
            return GUN_E_BUFFERTOOSMALL;
    }
    const int Closing = _snwprintf(Context.Buffer, Context.MaxChars, GFormatListClose, ChildName);
    if (Closing < 0)
        return GUN_E_BUFFERTOOSMALL;
    *Length = Context.Written + Closing;
    return S_OK;
}

// 0x1002d0b0
HRESULT __stdcall GunWriteHostData(wchar_t* Buffer, int MaxChars, int* Length, const char* ChildName,
                                   const FGunHostData* HostData)
{
    int Written = _snwprintf(Buffer, MaxChars, GFormatListOpen, ChildName);
    if (Written < 0)
        return GUN_E_BUFFERTOOSMALL;
    wchar_t* Out = Buffer + Written;
    MaxChars -= Written;
    int Total = Written;
    HRESULT Result = GunWriteHostItemTable(Out, MaxChars, &Written, GunAttr_New, HostData->New);
    if (Result < 0)
        return Result;
    MaxChars -= Written;
    Out += Written;
    Total += Written;
    Result = GunWriteHostItemTable(Out, MaxChars, &Written, GunAttr_Mod, HostData->Mod);
    if (Result < 0)
        return Result;
    MaxChars -= Written;
    Out += Written;
    Total += Written;
    Written = _snwprintf(Out, MaxChars, GFormatListOpen, GunAttr_Del);
    if (Written < 0)
        return GUN_E_BUFFERTOOSMALL;
    MaxChars -= Written;
    Out += Written;
    Total += Written;
    Result = GunWriteNumList(Out, MaxChars, &Written, GunAttr_Item, HostData->Del, HostData->DelCount);
    if (Result < 0)
        return Result;
    MaxChars -= Written;
    Out += Written;
    Total += Written;
    Written = _snwprintf(Out, MaxChars, GFormatListClose, GunAttr_Del);
    if (Written < 0)
        return GUN_E_BUFFERTOOSMALL;
    MaxChars -= Written;
    Out += Written;
    Total += Written;
    Written = _snwprintf(Out, MaxChars, GFormatListClose, ChildName);
    if (Written < 0)
        return GUN_E_BUFFERTOOSMALL;
    *Length = Total + Written;
    return Result;
}

// 0x1002c970. When the list or an item cannot be allocated the original goes on with a null
// pointer and faults (0x1002cb58, 0x1002cb7c); only an allocation failure leads there.
HRESULT __stdcall GunReadHostItemTable(CXmlDocument* Document, FXmlNode* Node, CGunItemList** Items)
{
    CGunItemList* List = NewItemList();
    CGunAttributeTable* Item = nullptr;
    unsigned long Children = 0;
    HRESULT Result = Document->GetChildCount(Node, &Children);
    if (Result < 0)
        goto FreeList;
    for (unsigned long Index = 0; Index < Children; ++Index)
    {
        FXmlNode* Child;
        Result = Document->GetChild(Node, Index, &Child);
        if (Result < 0)
            goto FreeList;
        char* Name;
        Result = Document->GetName(Child, &Name);
        if (Result < 0)
            goto FreeList;
        if (GunStrICmp(GunAttr_Item, Name) != 0)
            continue;
        int ItemId;
        Result = Document->GetAttrInt(Child, GunAttr_ItemId, &ItemId);
        if (Result < 0)
            goto FreeList;
        Item = new (std::nothrow) CGunAttributeTable(GunHashName, GunCompareName, nullptr, 8);
        if (Item != nullptr)
        {
            Item->Id = static_cast<unsigned long>(ItemId);
            Item->Field_0x38 = 0;
        }
        unsigned long AttrCount = 0;
        Result = Document->GetAttrCount(Child, &AttrCount);
        if (Result < 0)
            goto FreeItem;
        for (unsigned long Attr = 0; Attr < AttrCount; ++Attr)
        {
            char* AttrName;
            wchar_t* AttrValue;
            Result = Document->GetAttrAt(Child, Attr, &AttrName, &AttrValue);
            if (Result < 0)
                goto FreeItem;
            if (GunStrICmp(GunAttr_ItemId, AttrName) == 0)
                continue;
            Result = Item->SetAttribute(AttrName, AttrValue);
            if (Result < 0)
                goto FreeItem;
        }
        {
            const unsigned long Bucket = List->Hash(Item->Id) & List->Mask;
            CGunItemList::FNode* const Head = &List->Buckets[Bucket];
            CGunItemList::FNode* const Link = static_cast<CGunItemList::FNode*>(TGunHashNodePool::Pool->Alloc());
            if (Link == nullptr)
            {
                Result = E_OUTOFMEMORY;
                goto FreeItem;
            }
            Link->Bucket = Bucket;
            Link->Value = Item;
            Link->Prev = Head;
            Link->Next = Head->Next;
            Head->Next = Link;
            Link->Next->Prev = Link;
            ++List->Count;
            Item = nullptr;
        }
    }
    if (List->Count == 0)
    {
        GunDestroyItemList(List);
        GunFree(List);
        List = nullptr;
    }
    *Items = List;
    return Result;

FreeItem:
    if (Item != nullptr)
        delete Item;
FreeList:
    if (List != nullptr)
    {
        GunDestroyItemList(List);
        GunFree(List);
    }
    return Result;
}

// 0x1002d200. The HostData child is looked up from Parent, the three lists from it.
HRESULT __stdcall GunReadHostData(CXmlDocument* Document, FXmlNode* Parent, const char* ChildName,
                                  FGunHostData** HostData)
{
    CGunItemList* New = nullptr;
    CGunItemList* Mod = nullptr;
    int* Del = nullptr;
    unsigned long DelCount = 0;
    FXmlNode* Data;
    HRESULT Result = Document->GetChildByName(Parent, ChildName, &Data);
    if (Result < 0)
        return Result;
    FXmlNode* List;
    Result = Document->GetChildByName(Data, GunAttr_New, &List);
    if (Result < 0)
        return Result;
    Result = GunReadHostItemTable(Document, List, &New);
    if (Result < 0)
        goto Failed;
    Result = Document->GetChildByName(Data, GunAttr_Mod, &List);
    if (Result < 0)
        goto Failed;
    Result = GunReadHostItemTable(Document, List, &Mod);
    if (Result < 0)
        goto Failed;
    Result = Document->GetChildByName(Data, GunAttr_Del, &List);
    if (Result < 0)
        goto Failed;
    Result = GunReadNumList(Document, List, GunAttr_Item, &Del, &DelCount);
    if (Result < 0)
        goto Failed;
    if (DelCount == 0)
    {
        GunFree(Del);
        Del = nullptr;
    }
    {
        FGunHostData* const Created = static_cast<FGunHostData*>(GunAlloc(sizeof(FGunHostData)));
        if (Created == nullptr)
        {
            Result = E_OUTOFMEMORY;
            goto Failed;
        }
        Created->Init(New, Mod, Del, DelCount);
        *HostData = Created;
        return Result;
    }

Failed:
    if (New != nullptr)
    {
        GunDestroyItemList(New);
        GunFree(New);
    }
    if (Mod != nullptr)
    {
        GunDestroyItemList(Mod);
        GunFree(Mod);
    }
    GunFree(Del);
    return Result;
}

// 0x1002ce10. Each item is copied with 0x1002cfb0 and 0x1001bef0 (ForEach with
// CGunAttributeTable::CopyAttribute), an item of the same id is replaced. When the copy cannot
// be allocated the original reads its id through a null pointer (0x1002cf4f).
HRESULT __stdcall GunCopyHostItemTable(CGunItemList** Copy, CGunItemList* Items)
{
    if (Items == nullptr)
    {
        *Copy = nullptr;
        return S_OK;
    }
    CGunItemList* const List = NewItemList();
    if (List == nullptr)
        return E_OUTOFMEMORY;
    ++Items->IterationDepth;
    for (unsigned short Bucket = 0; Bucket < Items->BucketCount; ++Bucket)
    {
        CGunItemList::FNode* const Head = &Items->Buckets[Bucket];
        for (CGunItemList::FNode* Node = Head->Next; Node != Head; Node = Node->Next)
        {
            if ((Node->Bucket & CGunItemList::RemovedBit) != 0)
                continue;
            CGunAttributeTable* const Item = Node->Value;
            CGunAttributeTable* const Duplicate = NewHostItem();
            if (Duplicate != nullptr)
            {
                Item->ForEach(CGunAttributeTable::CopyAttribute, Duplicate);
                Duplicate->Id = Item->Id;
            }
            CGunAttributeTable* const Old = List->Remove(Item->Id);
            if (Old != nullptr)
                delete Old;
            InsertItem(List, Duplicate->Id, Duplicate);
        }
    }
    --Items->IterationDepth;
    *Copy = List;
    return S_OK;
}

// 0x1002d510
HRESULT __stdcall GunCopyHostData(FGunHostData** Copy, const FGunHostData* HostData)
{
    CGunItemList* New = nullptr;
    CGunItemList* Mod = nullptr;
    int* Del = nullptr;
    HRESULT Result = GunCopyHostItemTable(&New, HostData->New);
    if (Result < 0)
        goto Failed;
    Result = GunCopyHostItemTable(&Mod, HostData->Mod);
    if (Result < 0)
        goto Failed;
    Result = GunCopyNumList(&Del, HostData->Del, HostData->DelCount);
    if (Result < 0)
        goto Failed;
    {
        FGunHostData* const Created = static_cast<FGunHostData*>(GunAlloc(sizeof(FGunHostData)));
        if (Created == nullptr)
        {
            Result = E_OUTOFMEMORY;
            goto Failed;
        }
        Created->Init(New, Mod, Del, HostData->DelCount);
        *Copy = Created;
        return Result;
    }

Failed:
    if (New != nullptr)
    {
        GunDestroyItemList(New);
        GunFree(New);
    }
    if (Mod != nullptr)
    {
        GunDestroyItemList(Mod);
        GunFree(Mod);
    }
    GunFree(Del);
    return Result;
}

// 0x1002d770
HRESULT __stdcall GunFreeHostData(BOOL bFromDocument, FGunHostData* HostData)
{
    (void)bFromDocument;
    if (HostData != nullptr)
    {
        HostData->Free();
        GunFree(HostData);
    }
    return S_OK;
}
