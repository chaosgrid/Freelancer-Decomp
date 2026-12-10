// The field encodings shared by the message classes of gundll.dll: binary values as child
// elements in the 64-character coding, rows of text columns, lists of numbers, and the host
// data object of HostData messages.
//
// Readers take the document of a received message and a node (null = the root element); the
// texts they return point into the document unless a copy is named. Writers append to a UTF-16
// buffer of maxChars characters and report what they wrote in *length.
//
// Retail: gundll.dll, rows, the host data object and the field helpers.

#pragma once

#include "GunAttributes.h"

#include <windows.h>

class CXmlDocument;
struct FXMLNode;
struct GunBlob;

// ---------------------------------------------------------------------------------------------
// Binary values: <Name Val="..."/>
// ---------------------------------------------------------------------------------------------

// Writes <childName Val="..."/> with blob in the 64-character coding (Val="" for a null blob).
// A text that does not fit sets *length to -1 and still returns S_OK (the _snwprintf result is
// stored unchecked).
HRESULT __stdcall GunWriteBlob(wchar_t* buffer, int maxChars, int* length, const char* childName,
                               const GunBlob* blob);
// The first attribute of the child childName, whatever its name, decoded into a new blob.
// GUN_E_XML_NOTFOUND without the child, GUN_E_XML_BADINDEX when it has no attribute.
HRESULT __stdcall GunReadBlob(CXmlDocument* document, FXMLNode* node, const char* childName, GunBlob** blob);
// A copy of blob (null for null).
HRESULT __stdcall GunCopyBlob(GunBlob** copy, const GunBlob* blob);
// Frees blob. fromDocument is not read.
HRESULT __stdcall GunFreeBlob(BOOL fromDocument, GunBlob* blob);

// ---------------------------------------------------------------------------------------------
// Rows: one block {count, column pointers, 'ZONE', block size, texts}
// ---------------------------------------------------------------------------------------------

// A row of text columns (the block GunCreateRow builds). Columns may be null.
struct GunRow
{
    unsigned long ColumnCount;
    wchar_t* Columns[1];         // ColumnCount entries, then 'ZONE', the block size, texts
};

constexpr unsigned long GUN_ROW_MAGIC = 0x454e4f5a;   // 'ZONE'

// A row with copies of count texts (null entries stay null).
HRESULT __stdcall GunCreateRow(unsigned long count, wchar_t* const* columns, GunRow** row);
// row is not null and carries the 'ZONE' word behind its columns.
bool __stdcall GunIsRow(const GunRow* row);
// Frees a valid row; E_INVALIDARG otherwise.
HRESULT __stdcall GunFreeRow(GunRow* row);
// A copy of a valid row; E_INVALIDARG for an invalid row or a null copy.
HRESULT __stdcall GunCopyRow(const GunRow* row, GunRow** copy);

// A row from the attributes of node in document order; their names are not read.
// No attribute: *row is null and S_OK.
HRESULT __stdcall GunReadRow(CXmlDocument* document, FXMLNode* node, GunRow** row);
// One row per child of parent named childName (case-insensitive). No such child:
// *rows null and *count 0.
HRESULT __stdcall GunReadRowList(CXmlDocument* document, FXMLNode* parent, const char* childName,
                                 GunRow*** rows, unsigned long* count);
// Frees the rows and the array. fromDocument is not read.
HRESULT __stdcall GunFreeRowList(BOOL fromDocument, GunRow** rows, unsigned long count);
// Copies of count rows in a new array (null for count 0).
HRESULT __stdcall GunCopyRowList(GunRow*** copy, GunRow* const* rows, unsigned long count);
// <childName A="..." A="..." .../>, every column escaped; nothing for a null row.
HRESULT __stdcall GunWriteRow(wchar_t* buffer, int maxChars, int* length, const char* childName,
                              const GunRow* row);
// GunWriteRow for every row.
HRESULT __stdcall GunWriteRowList(wchar_t* buffer, int maxChars, int* length, const char* childName,
                                  GunRow* const* rows, unsigned long count);

// ---------------------------------------------------------------------------------------------
// Number lists: <Name Num="%d" />
// ---------------------------------------------------------------------------------------------

HRESULT __stdcall GunWriteNumList(wchar_t* buffer, int maxChars, int* length, const char* childName,
                                  const int* numbers, unsigned long count);
// The Num attribute (decimal, required) of every child of parent named childName.
// None: *numbers null and *count 0.
HRESULT __stdcall GunReadNumList(CXmlDocument* document, FXMLNode* parent, const char* childName, int** numbers,
                                 unsigned long* count);
// A copy of count numbers (null for 0). S_OK also when the copy cannot be allocated;
// *copy is then not written.
HRESULT __stdcall GunCopyNumList(int** copy, const int* numbers, unsigned long count);
// Frees numbers. The first and third arguments are not read.
HRESULT __stdcall GunFreeNumList(BOOL fromDocument, int* numbers, unsigned long count);

// ---------------------------------------------------------------------------------------------
// Host data
// ---------------------------------------------------------------------------------------------

// The difference a host reports: items new since the last report, items changed, and the ids
// of items removed.
struct GunHostData
{
    void Clear();
    void Init(GunItemList* newIn, GunItemList* modIn, int* delIn, unsigned long delCountIn);
    // Destroys both lists and frees the ids; the object itself is not freed.
    void Free();
    // Empty NewItems and Mod lists and room for delCapacity + 1 ids (DelCount is not set).
    // E_OUTOFMEMORY, with nothing kept, when one of them cannot be allocated.
    HRESULT Allocate(unsigned long delCapacity);
    // The difference between the item lists old (last sent; null: none) and newObject (now;
    // null: none), into this record, which must be clear. New: items of newObject not in old,
    // with every property; Mod: per item in both, a table of the properties added or changed
    // (with the new value) and removed (with an empty value), only when not empty; Del: the ids
    // of items of old not in newObject. Empty lists and an empty Del are null. S_OK, or the
    // allocation's E_OUTOFMEMORY.
    HRESULT Compute(GunItemList* old, GunItemList* newObject);

    GunItemList* NewItems;        // null when empty
    GunItemList* Mod;        // null when empty
    int* Del;
    unsigned long DelCount;
};

// <childName ><New >items</New> <Mod >items</Mod> <Del >ids</Del> </childName> .
// hostData must not be null.
HRESULT __stdcall GunWriteHostData(wchar_t* buffer, int maxChars, int* length, const char* childName,
                                   const GunHostData* hostData);
// <childName >ITEM...</childName>  (a null list writes no item).
HRESULT __stdcall GunWriteHostItemTable(wchar_t* buffer, int maxChars, int* length, const char* childName,
                                        GunItemList* items);
// The childName child of parent with its New, Mod and Del children (each required).
HRESULT __stdcall GunReadHostData(CXmlDocument* document, FXMLNode* parent, const char* childName,
                                  GunHostData** hostData);
// The "Item" children of node as an item list; itemID (decimal) is required and every other
// attribute becomes a property. No item: *items null.
HRESULT __stdcall GunReadHostItemTable(CXmlDocument* document, FXMLNode* node, GunItemList** items);
// A deep copy of hostData.
HRESULT __stdcall GunCopyHostData(GunHostData** copy, const GunHostData* hostData);
// A deep copy of an item list (null for null).
HRESULT __stdcall GunCopyHostItemTable(GunItemList** copy, GunItemList* items);
// Frees hostData (null allowed). fromDocument is not read.
HRESULT __stdcall GunFreeHostData(BOOL fromDocument, GunHostData* hostData);
