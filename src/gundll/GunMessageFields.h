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
struct FXmlNode;
struct FGunBlob;

// ---------------------------------------------------------------------------------------------
// Binary values: <Name Val="..."/>
// ---------------------------------------------------------------------------------------------

// 0x1002e090: writes <ChildName Val="..."/> with Blob in the 64-character coding (Val="" for a
// null blob). A text that does not fit sets Length to -1 and still returns S_OK (the
// _snwprintf result is stored unchecked, 0x1002e0f0).
HRESULT __stdcall GunWriteBlob(wchar_t* Buffer, int MaxChars, int* Length, const char* ChildName,
                               const FGunBlob* Blob);
// 0x1002e100: the first attribute of the child ChildName, whatever its name, decoded into a new
// blob. 0xC1121C04 without the child, 0xC1121C03 when it has no attribute.
HRESULT __stdcall GunReadBlob(CXmlDocument* Document, FXmlNode* Node, const char* ChildName, FGunBlob** Blob);
// 0x1002e1c0: a copy of Blob (null for null).
HRESULT __stdcall GunCopyBlob(FGunBlob** Copy, const FGunBlob* Blob);
// 0x1002e220: frees Blob. bFromDocument is not read.
HRESULT __stdcall GunFreeBlob(BOOL bFromDocument, FGunBlob* Blob);

// ---------------------------------------------------------------------------------------------
// Rows: one block {count, column pointers, 'ZONE', block size, texts}
// ---------------------------------------------------------------------------------------------

// A row of text columns (the block 0x1001c190 builds). Columns may be null.
struct FGunRow
{
    unsigned long ColumnCount;   // +0x00
    wchar_t* Columns[1];         // +0x04 ColumnCount entries, then 'ZONE', the block size, texts
};

constexpr unsigned long GunRowMagic = 0x454e4f5a;   // 'ZONE'

// 0x1001c190: a row with copies of Count texts (null entries stay null).
HRESULT __stdcall GunCreateRow(unsigned long Count, wchar_t* const* Columns, FGunRow** Row);
// 0x1001c280: Row is not null and carries the 'ZONE' word behind its columns.
bool __stdcall GunIsRow(const FGunRow* Row);
// 0x1001c2a0: frees a valid row; E_INVALIDARG otherwise.
HRESULT __stdcall GunFreeRow(FGunRow* Row);
// 0x1001c2d0: a copy of a valid row; E_INVALIDARG for an invalid row or a null Copy.
HRESULT __stdcall GunCopyRow(const FGunRow* Row, FGunRow** Copy);

// 0x1002d980: a row from the attributes of Node in document order; their names are not read.
// No attribute: *Row is null and S_OK.
HRESULT __stdcall GunReadRow(CXmlDocument* Document, FXmlNode* Node, FGunRow** Row);
// 0x1002da70: one row per child of Parent named ChildName (case-insensitive). No such child:
// *Rows null and *Count 0.
HRESULT __stdcall GunReadRowList(CXmlDocument* Document, FXmlNode* Parent, const char* ChildName,
                                 FGunRow*** Rows, unsigned long* Count);
// 0x1002dcb0: frees the rows and the array. bFromDocument is not read.
HRESULT __stdcall GunFreeRowList(BOOL bFromDocument, FGunRow** Rows, unsigned long Count);
// 0x1002dbe0: copies of Count rows in a new array (null for Count 0).
HRESULT __stdcall GunCopyRowList(FGunRow*** Copy, FGunRow* const* Rows, unsigned long Count);
// 0x1002dcf0: <ChildName A="..." A="..." .../>, every column escaped; nothing for a null row.
HRESULT __stdcall GunWriteRow(wchar_t* Buffer, int MaxChars, int* Length, const char* ChildName,
                              const FGunRow* Row);
// 0x1002d920: GunWriteRow for every row.
HRESULT __stdcall GunWriteRowList(wchar_t* Buffer, int MaxChars, int* Length, const char* ChildName,
                                  FGunRow* const* Rows, unsigned long Count);

// ---------------------------------------------------------------------------------------------
// Number lists: <Name Num="%d" />
// ---------------------------------------------------------------------------------------------

// 0x1002b470
HRESULT __stdcall GunWriteNumList(wchar_t* Buffer, int MaxChars, int* Length, const char* ChildName,
                                  const int* Numbers, unsigned long Count);
// 0x1002b4f0: the Num attribute (decimal, required) of every child of Parent named ChildName.
// None: *Numbers null and *Count 0.
HRESULT __stdcall GunReadNumList(CXmlDocument* Document, FXmlNode* Parent, const char* ChildName, int** Numbers,
                                 unsigned long* Count);
// 0x1002b670: a copy of Count numbers (null for 0). S_OK also when the copy cannot be allocated;
// *Copy is then not written.
HRESULT __stdcall GunCopyNumList(int** Copy, const int* Numbers, unsigned long Count);
// 0x1002b6d0: frees Numbers. The first and third arguments are not read.
HRESULT __stdcall GunFreeNumList(BOOL bFromDocument, int* Numbers, unsigned long Count);

// ---------------------------------------------------------------------------------------------
// Host data
// ---------------------------------------------------------------------------------------------

// The difference a host reports, 0x10 bytes: items new since the last report, items changed,
// and the ids of items removed.
struct FGunHostData
{
    // 0x1001b790
    void Clear();
    // 0x1001b7a0
    void Init(CGunItemList* NewIn, CGunItemList* ModIn, int* DelIn, unsigned long DelCountIn);
    // 0x1001b7c0: destroys both lists and frees the ids; the object itself is not freed.
    void Free();

    CGunItemList* New;        // +0x00 null when empty
    CGunItemList* Mod;        // +0x04 null when empty
    int* Del;                 // +0x08
    unsigned long DelCount;   // +0x0c
};

// 0x10004ba0 (an item list's destructor, inlined at every place that destroys a list here):
// every item deleted, the nodes returned, the buckets freed. The list itself is not freed.
void GunDestroyItemList(CGunItemList* List);

// 0x1002d0b0: <ChildName ><New >items</New> <Mod >items</Mod> <Del >ids</Del> </ChildName> .
// HostData must not be null.
HRESULT __stdcall GunWriteHostData(wchar_t* Buffer, int MaxChars, int* Length, const char* ChildName,
                                   const FGunHostData* HostData);
// 0x1002c860: <ChildName >ITEM...</ChildName>  (a null list writes no item).
HRESULT __stdcall GunWriteHostItemTable(wchar_t* Buffer, int MaxChars, int* Length, const char* ChildName,
                                        CGunItemList* Items);
// 0x1002d200: the HostData child of Parent with its New, Mod and Del children (each required).
HRESULT __stdcall GunReadHostData(CXmlDocument* Document, FXmlNode* Parent, const char* ChildName,
                                  FGunHostData** HostData);
// 0x1002c970: the "Item" children of Node as an item list; ItemId (decimal) is required and every
// other attribute becomes a property. No item: *Items null.
HRESULT __stdcall GunReadHostItemTable(CXmlDocument* Document, FXmlNode* Node, CGunItemList** Items);
// 0x1002d510: a deep copy of HostData.
HRESULT __stdcall GunCopyHostData(FGunHostData** Copy, const FGunHostData* HostData);
// 0x1002ce10: a deep copy of an item list (null for null).
HRESULT __stdcall GunCopyHostItemTable(CGunItemList** Copy, CGunItemList* Items);
// 0x1002d770: frees HostData (null allowed). bFromDocument is not read.
HRESULT __stdcall GunFreeHostData(BOOL bFromDocument, FGunHostData* HostData);
