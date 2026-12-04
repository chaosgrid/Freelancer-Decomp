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
struct GunAttribute
{
    // 0x1001b150: empty name and value; m_ValueLength is not set.
    GunAttribute();
    // 0x1001b160: Set(Other.Name, Other.Value).
    GunAttribute(const GunAttribute& other);

    // 0x1001b180: E_POINTER for a null name or value; 0xC1120005 when either needs more than
    // 0x80 characters with its NUL.
    HRESULT Set(const char* nameIn, const wchar_t* valueIn);
    // 0x1001b200: 0xC1120005 when the value needs more than 0x80 characters with its NUL.
    HRESULT SetValue(const wchar_t* valueIn);
    // 0x1001b250: the value with its NUL into Buffer (Size characters); 0xC1120002 when Size is
    // below m_ValueLength.
    HRESULT GetValue(wchar_t* buffer, unsigned long size) const;

    char m_Name[0x80];            // +0x00 the key, compared case-insensitively
    unsigned long m_ValueLength;  // +0x80 characters of Value, the NUL included
    wchar_t m_Value[0x80];        // +0x84
};

static_assert(sizeof(GunAttribute) == 0x184, "FGunAttribute footprint");
static_assert(offsetof(GunAttribute, m_Value) == 0x84, "FGunAttribute value");

// 0x1001b030: hash of the first 16 characters of Name, folded to lower case; 0 for null.
unsigned long __stdcall GunHashName(const char* name);
// 0x10004af0: lstrcmpiA(Attribute->Name, Name) == 0.
bool __stdcall GunCompareName(GunAttribute* attribute, const char* name);
// 0x10006140: the dispose function of attribute tables; deletes the attribute.
void __stdcall GunDeleteAttribute(GunAttribute* attribute, void* context);

// An attribute table, 0x3c bytes. An item of an item list is an attribute table whose Id is the
// item id.
class GunAttributeTable : public GunTable<GunAttribute, const char*>
{
public:
    // 0x100069f0 with the library's arguments where it creates a table (e.g. 0x10006769,
    // 0x1000486b): GunHashName, GunCompareName, no touch function, 8 buckets.
    GunAttributeTable(HashFn hashIn, CompareFn compareIn, TouchFn touchIn, unsigned short size);
    // 0x10006020 (copies of the same function at 0x100068d0 and 0x10004d90): deletes every
    // attribute, then the table.
    ~GunAttributeTable();

    // A new table for item ItemID as the original builds it inline (e.g. 0x1000484f..0x10004892):
    // GunHashName, GunCompareName, no touch function, 8 buckets, +0x38 cleared. Null when it
    // cannot be allocated.
    static GunAttributeTable* Create(unsigned long itemID);

    // 0x1001b280: replaces the value of Name or adds the attribute. When the new value is too
    // long for an existing attribute, the attribute keeps its old value (the original frees it
    // and leaves the freed pointer in the table, 0x1001b2fd). 0xC1120003 when no node can be
    // taken from the pool.
    HRESULT SetAttribute(const char* name, const wchar_t* value);
    // 0x1001b3d0: *Value points at the stored value. E_POINTER for null arguments, 0xC1120007
    // when Name is not there.
    HRESULT GetAttributePointer(const char* name, const wchar_t** value);
    // 0x1001b480: the value into Buffer (Size characters). E_POINTER for a null Name or Buffer,
    // 0xC1120007 when Name is not there.
    HRESULT GetAttribute(const char* name, wchar_t* buffer, unsigned long size);
    // 0x1001b540: S_OK when Name is there, else 0xC1120007; E_POINTER for null.
    HRESULT HasAttribute(const char* name);
    // 0x1001b5e0: deletes Name's attribute. E_POINTER for null, 0xC1120007 when not there.
    HRESULT RemoveAttribute(const char* name);
    // 0x1001b700: SetAttribute with the decimal text of Value.
    HRESULT SetAttributeInt(const char* name, int value);

    // 0x10006570: a ForEach visitor that copies Attribute into the table Destination, replacing
    // an attribute of the same name. Always true.
    static bool __stdcall CopyAttribute(GunAttribute* attribute, Node* node, void* destination);
    // 0x1001bef0 (__thiscall): copies every attribute of Source into this table (CopyAttribute
    // over Source, the walk inlined). E_FAIL when a copy stops the walk, which CopyAttribute
    // never does.
    HRESULT CopyFrom(GunAttributeTable* source);

    // The lookup the attribute functions inline (e.g. 0x1001b3eb..0x1001b443): the first value
    // not removed whose name matches, after the touch function; null when there is none.
    GunAttribute* Find(const char* name);
};

static_assert(sizeof(GunAttributeTable) == 0x3c, "CGunAttributeTable footprint");
static_assert(offsetof(GunAttributeTable, m_Count) == 0x24, "table count");
static_assert(offsetof(GunAttributeTable, id) == 0x34, "table item id");

// 0x10004b10: an item id is its own hash.
unsigned long __stdcall GunHashItemID(unsigned long id);
// 0x10004b20: Item->Id == Id.
bool __stdcall GunCompareItemID(GunAttributeTable* item, unsigned long id);
// 0x10006150: the dispose function of item lists; deletes the item.
void __stdcall GunDeleteItem(GunAttributeTable* item, void* context);

// A list of items by id, 0x3c bytes (constructed at 0x1000480d: GunHashItemID, GunCompareItemID,
// no touch function, 8 buckets).
class GunItemList : public GunTable<GunAttributeTable, unsigned long>
{
public:
    GunItemList(HashFn hashIn, CompareFn compareIn, TouchFn touchIn, unsigned short size);
    // 0x10004ba0: deletes every item, then the table (the nodes returned, the buckets freed).
    ~GunItemList();

    // A new item list as the original builds it inline (e.g. 0x100047f1..0x10004833, 0x1002c9bf,
    // 0x1002ce66): item ids as their own hash, 8 buckets, id 0, +0x38 cleared. Null when it
    // cannot be allocated.
    static GunItemList* Create();

    // The lookup of an item the original inlines (e.g. 0x1000541c..0x10005480): the first item
    // not removed whose id matches, after the touch function; null when there is none.
    GunAttributeTable* Find(unsigned long itemID);
    // The insertion the original inlines (e.g. 0x1000495e..0x100049a1): Item at the front of the
    // bucket of its id. False when the pool has no node.
    bool Insert(GunAttributeTable* item);

    // 0x10006730: a ForEach visitor of an item list that copies Item, all its attributes
    // included, into the list Destination, replacing the item of the same id. Always true.
    // When the copy cannot be allocated, the original reads the id through a null pointer
    // (0x10006873).
    static bool __stdcall CopyItem(GunAttributeTable* item, Node* node, void* destination);
};

static_assert(sizeof(GunItemList) == 0x3c, "CGunItemList footprint");
