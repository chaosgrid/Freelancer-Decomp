// Attribute records and tables of gundll.dll: a name of up to 127 characters with a value of up
// to 127 wide characters, kept in hash tables by name; item lists hold attribute tables by id.
//
// The host keeps the connection's attributes and one table per item (item 0 the session, items
// 1..n the players) in an item list; HostData messages carry copies of these tables.
//
// Retail: gundll.dll, attribute records (0x1001b150..0x1001b7a0), attribute tables
// (0x10006020..0x10006bbf), name hash 0x1001b030, compare functions 0x10004af0..0x10004b3f.

#pragma once

#include "GunHashTable.h"

#include <windows.h>

#include <cstddef>

// One attribute, 0x184 bytes (0x1001b150).
struct FGunAttribute
{
    // 0x1001b150: empty name and value; ValueLength is not set.
    FGunAttribute();
    // 0x1001b160: Set(Other.Name, Other.Value).
    FGunAttribute(const FGunAttribute& Other);

    // 0x1001b180: E_POINTER for a null name or value; 0xC1120005 when either needs more than
    // 0x80 characters with its NUL.
    HRESULT Set(const char* NameIn, const wchar_t* ValueIn);
    // 0x1001b200: 0xC1120005 when the value needs more than 0x80 characters with its NUL.
    HRESULT SetValue(const wchar_t* ValueIn);
    // 0x1001b250: the value with its NUL into Buffer (Size characters); 0xC1120002 when Size is
    // below ValueLength.
    HRESULT GetValue(wchar_t* Buffer, unsigned long Size) const;

    char Name[0x80];            // +0x00 the key, compared case-insensitively
    unsigned long ValueLength;  // +0x80 characters of Value, the NUL included
    wchar_t Value[0x80];        // +0x84
};

static_assert(sizeof(FGunAttribute) == 0x184, "FGunAttribute footprint");
static_assert(offsetof(FGunAttribute, Value) == 0x84, "FGunAttribute value");

// 0x1001b030: hash of the first 16 characters of Name, folded to lower case; 0 for null.
unsigned long __stdcall GunHashName(const char* Name);
// 0x10004af0: lstrcmpiA(Attribute->Name, Name) == 0.
bool __stdcall GunCompareName(FGunAttribute* Attribute, const char* Name);
// 0x10006140: the dispose function of attribute tables; deletes the attribute.
void __stdcall GunDeleteAttribute(FGunAttribute* Attribute, void* Context);

// An attribute table, 0x3c bytes. An item of an item list is an attribute table whose Id is the
// item id.
class CGunAttributeTable : public TGunTable<FGunAttribute, const char*>
{
public:
    // 0x100069f0 with the library's arguments where it creates a table (e.g. 0x10006769,
    // 0x1000486b): GunHashName, GunCompareName, no touch function, 8 buckets.
    CGunAttributeTable(FHash HashIn, FCompare CompareIn, FTouch TouchIn, unsigned short Size);
    // 0x10006020 (copies of the same function at 0x100068d0 and 0x10004d90): deletes every
    // attribute, then the table.
    ~CGunAttributeTable();

    // 0x1001b280: replaces the value of Name or adds the attribute. When the new value is too
    // long for an existing attribute, the attribute keeps its old value (the original frees it
    // and leaves the freed pointer in the table, 0x1001b2fd). 0xC1120003 when no node can be
    // taken from the pool.
    HRESULT SetAttribute(const char* Name, const wchar_t* Value);
    // 0x1001b3d0: *Value points at the stored value. E_POINTER for null arguments, 0xC1120007
    // when Name is not there.
    HRESULT GetAttributePointer(const char* Name, const wchar_t** Value);
    // 0x1001b480: the value into Buffer (Size characters). E_POINTER for a null Name or Buffer,
    // 0xC1120007 when Name is not there.
    HRESULT GetAttribute(const char* Name, wchar_t* Buffer, unsigned long Size);
    // 0x1001b540: S_OK when Name is there, else 0xC1120007; E_POINTER for null.
    HRESULT HasAttribute(const char* Name);
    // 0x1001b5e0: deletes Name's attribute. E_POINTER for null, 0xC1120007 when not there.
    HRESULT RemoveAttribute(const char* Name);
    // 0x1001b700: SetAttribute with the decimal text of Value.
    HRESULT SetAttributeInt(const char* Name, int Value);

    // 0x10006570: a ForEach visitor that copies Attribute into the table Destination, replacing
    // an attribute of the same name. Always true.
    static bool __stdcall CopyAttribute(FGunAttribute* Attribute, FNode* Node, void* Destination);
    // 0x1001bef0 (__thiscall): copies every attribute of Source into this table (CopyAttribute
    // over Source, the walk inlined). E_FAIL when a copy stops the walk, which CopyAttribute
    // never does.
    HRESULT CopyFrom(CGunAttributeTable* Source);

    // The lookup the attribute functions inline (e.g. 0x1001b3eb..0x1001b443): the first value
    // not removed whose name matches, after the touch function; null when there is none.
    FGunAttribute* Find(const char* Name);
};

static_assert(sizeof(CGunAttributeTable) == 0x3c, "CGunAttributeTable footprint");
static_assert(offsetof(CGunAttributeTable, Count) == 0x24, "table count");
static_assert(offsetof(CGunAttributeTable, Id) == 0x34, "table item id");

// 0x10004b10: an item id is its own hash.
unsigned long __stdcall GunHashItemId(unsigned long Id);
// 0x10004b20: Item->Id == Id.
bool __stdcall GunCompareItemId(CGunAttributeTable* Item, unsigned long Id);
// 0x10006150: the dispose function of item lists; deletes the item.
void __stdcall GunDeleteItem(CGunAttributeTable* Item, void* Context);

// A list of items by id, 0x3c bytes (constructed at 0x1000480d: GunHashItemId, GunCompareItemId,
// no touch function, 8 buckets).
class CGunItemList : public TGunTable<CGunAttributeTable, unsigned long>
{
public:
    CGunItemList(FHash HashIn, FCompare CompareIn, FTouch TouchIn, unsigned short Size);

    // The lookup of an item the original inlines (e.g. 0x1000541c..0x10005480): the first item
    // not removed whose id matches, after the touch function; null when there is none.
    CGunAttributeTable* Find(unsigned long ItemId);
    // The insertion the original inlines (e.g. 0x1000495e..0x100049a1): Item at the front of the
    // bucket of its id. False when the pool has no node.
    bool Insert(CGunAttributeTable* Item);

    // 0x10006730: a ForEach visitor of an item list that copies Item, all its attributes
    // included, into the list Destination, replacing the item of the same id. Always true.
    // When the copy cannot be allocated, the original reads the id through a null pointer
    // (0x10006873).
    static bool __stdcall CopyItem(CGunAttributeTable* Item, FNode* Node, void* Destination);
};

static_assert(sizeof(CGunItemList) == 0x3c, "CGunItemList footprint");
