// The field encodings shared by the message classes of gundll.dll: binary values as child
// elements in the 64-character coding, rows of text columns, lists of numbers, and the host
// data object of HostData messages.
//
// Readers take the document of a received message and a node (null = the root element); the
// texts they return point into the document unless a copy is named. Writers append to a UTF-16
// buffer of MaxChars characters and report what they wrote in Length.
//
// Retail: gundll.dll, rows (0x1001c190..0x1001c39f), host data object (0x1001b790..0x1001b7ff),
// field helpers (0x1002af80..0x1002e29f).

#pragma once

#include "GunAttributes.h"

#include <windows.h>

class CXmlDocument;
struct FXMLNode;
struct GunBlob;

// ---------------------------------------------------------------------------------------------
// Binary values: <Name Val="..."/>
// ---------------------------------------------------------------------------------------------

// 0x1002e090: writes <ChildName Val="..."/> with Blob in the 64-character coding (Val="" for a
// null blob). A text that does not fit sets Length to -1 and still returns S_OK (the
// _snwprintf result is stored unchecked, 0x1002e0f0).
HRESULT __stdcall GunWriteBlob(wchar_t* buffer, int maxChars, int* length, const char* childName,
                               const GunBlob* blob);
// 0x1002e100: the first attribute of the child ChildName, whatever its name, decoded into a new
// blob. 0xC1121C04 without the child, 0xC1121C03 when it has no attribute.
HRESULT __stdcall GunReadBlob(CXmlDocument* document, FXMLNode* node, const char* childName, GunBlob** blob);
// 0x1002e1c0: a copy of Blob (null for null).
HRESULT __stdcall GunCopyBlob(GunBlob** copy, const GunBlob* blob);
// 0x1002e220: frees Blob. bFromDocument is not read.
HRESULT __stdcall GunFreeBlob(BOOL fromDocument, GunBlob* blob);

// ---------------------------------------------------------------------------------------------
// Rows: one block {count, column pointers, 'ZONE', block size, texts}
// ---------------------------------------------------------------------------------------------

// A row of text columns (the block 0x1001c190 builds). Columns may be null.
struct GunRow
{
    unsigned long columnCount;   // +0x00
    wchar_t* columns[1];         // +0x04 columnCount entries, then 'ZONE', the block size, texts
};

constexpr unsigned long GUN_ROW_MAGIC = 0x454e4f5a;   // 'ZONE'

// 0x1001c190: a row with copies of Count texts (null entries stay null).
HRESULT __stdcall GunCreateRow(unsigned long count, wchar_t* const* columns, GunRow** row);
// 0x1001c280: Row is not null and carries the 'ZONE' word behind its columns.
bool __stdcall GunIsRow(const GunRow* row);
// 0x1001c2a0: frees a valid row; E_INVALIDARG otherwise.
HRESULT __stdcall GunFreeRow(GunRow* row);
// 0x1001c2d0: a copy of a valid row; E_INVALIDARG for an invalid row or a null Copy.
HRESULT __stdcall GunCopyRow(const GunRow* row, GunRow** copy);

// 0x1002d980: a row from the attributes of Node in document order; their names are not read.
// No attribute: *Row is null and S_OK.
HRESULT __stdcall GunReadRow(CXmlDocument* document, FXMLNode* node, GunRow** row);
// 0x1002da70: one row per child of Parent named ChildName (case-insensitive). No such child:
// *Rows null and *Count 0.
HRESULT __stdcall GunReadRowList(CXmlDocument* document, FXMLNode* parent, const char* childName,
                                 GunRow*** rows, unsigned long* count);
// 0x1002dcb0: frees the rows and the array. bFromDocument is not read.
HRESULT __stdcall GunFreeRowList(BOOL fromDocument, GunRow** rows, unsigned long count);
// 0x1002dbe0: copies of Count rows in a new array (null for Count 0).
HRESULT __stdcall GunCopyRowList(GunRow*** copy, GunRow* const* rows, unsigned long count);
// 0x1002dcf0: <ChildName A="..." A="..." .../>, every column escaped; nothing for a null row.
HRESULT __stdcall GunWriteRow(wchar_t* buffer, int maxChars, int* length, const char* childName,
                              const GunRow* row);
// 0x1002d920: GunWriteRow for every row.
HRESULT __stdcall GunWriteRowList(wchar_t* buffer, int maxChars, int* length, const char* childName,
                                  GunRow* const* rows, unsigned long count);

// ---------------------------------------------------------------------------------------------
// Number lists: <Name Num="%d" />
// ---------------------------------------------------------------------------------------------

// 0x1002b470
HRESULT __stdcall GunWriteNumList(wchar_t* buffer, int maxChars, int* length, const char* childName,
                                  const int* numbers, unsigned long count);
// 0x1002b4f0: the Num attribute (decimal, required) of every child of Parent named ChildName.
// None: *Numbers null and *Count 0.
HRESULT __stdcall GunReadNumList(CXmlDocument* document, FXMLNode* parent, const char* childName, int** numbers,
                                 unsigned long* count);
// 0x1002b670: a copy of Count numbers (null for 0). S_OK also when the copy cannot be allocated;
// *Copy is then not written.
HRESULT __stdcall GunCopyNumList(int** copy, const int* numbers, unsigned long count);
// 0x1002b6d0: frees Numbers. The first and third arguments are not read.
HRESULT __stdcall GunFreeNumList(BOOL fromDocument, int* numbers, unsigned long count);

// ---------------------------------------------------------------------------------------------
// Host data
// ---------------------------------------------------------------------------------------------

// The difference a host reports, 0x10 bytes: items new since the last report, items changed,
// and the ids of items removed.
struct GunHostData
{
    // 0x1001b790
    void Clear();
    // 0x1001b7a0
    void Init(GunItemList* newIn, GunItemList* modIn, int* delIn, unsigned long delCountIn);
    // 0x1001b7c0: destroys both lists and frees the ids; the object itself is not freed.
    void Free();
    // 0x1001b800 (__stdcall, the record as first argument): empty New and Mod lists and room
    // for DelCapacity + 1 ids (m_DelCount is not set). E_OUTOFMEMORY, with nothing kept, when one
    // of them cannot be allocated.
    HRESULT Allocate(unsigned long delCapacity);
    // 0x1001ba60 (__stdcall, the record as first argument): the difference between the item
    // lists Old (last sent; null: none) and NewObject (now; null: none), into this record, which
    // must be clear. New: items of NewObject not in Old, with every property; Mod: per item in
    // both, a table of the properties added or changed (with the new value) and removed (with an
    // empty value), only when not empty; Del: the ids of items of Old not in NewObject. Empty
    // lists and an empty Del are null. S_OK, or the allocation's E_OUTOFMEMORY.
    HRESULT Compute(GunItemList* old, GunItemList* newObject);

    GunItemList* m_New;        // +0x00 null when empty
    GunItemList* m_Mod;        // +0x04 null when empty
    int* m_Del;                 // +0x08
    unsigned long m_DelCount;   // +0x0c
};

// 0x1002d0b0: <ChildName ><New >items</New> <Mod >items</Mod> <Del >ids</Del> </ChildName> .
// HostData must not be null.
HRESULT __stdcall GunWriteHostData(wchar_t* buffer, int maxChars, int* length, const char* childName,
                                   const GunHostData* hostData);
// 0x1002c860: <ChildName >ITEM...</ChildName>  (a null list writes no item).
HRESULT __stdcall GunWriteHostItemTable(wchar_t* buffer, int maxChars, int* length, const char* childName,
                                        GunItemList* items);
// 0x1002d200: the HostData child of Parent with its New, Mod and Del children (each required).
HRESULT __stdcall GunReadHostData(CXmlDocument* document, FXMLNode* parent, const char* childName,
                                  GunHostData** hostData);
// 0x1002c970: the "Item" children of Node as an item list; itemID (decimal) is required and every
// other attribute becomes a property. No item: *Items null.
HRESULT __stdcall GunReadHostItemTable(CXmlDocument* document, FXMLNode* node, GunItemList** items);
// 0x1002d510: a deep copy of HostData.
HRESULT __stdcall GunCopyHostData(GunHostData** copy, const GunHostData* hostData);
// 0x1002ce10: a deep copy of an item list (null for null).
HRESULT __stdcall GunCopyHostItemTable(GunItemList** copy, GunItemList* items);
// 0x1002d770: frees HostData (null allowed). bFromDocument is not read.
HRESULT __stdcall GunFreeHostData(BOOL fromDocument, GunHostData* hostData);
