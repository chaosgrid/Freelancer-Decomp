// The host side of the connection object: the IGunHost methods, the host tables, the HostData
// difference and its sending, and the scheduling of the flush.
//
// Item 0 of the session is the session itself, items 1..n are players. A change posts one flush
// item; the next DispatchQueue sends one HostData with the difference between a fresh copy of
// the tables and the copy last sent: New (items not sent before, with every property), Mod (per
// changed item the properties added or changed, with their values, and those removed, with an
// empty value) and Del (the ids of items gone). Items and properties come in hash-table order.
// The methods the game never calls check the original's preconditions, then return E_NOTIMPL.
//
// Retail: gundll.dll, CGunConnection host methods (0x10004790..0x1000601f), HostData difference
// (0x1001b800..0x1001c17f).

#include "GunHost.h"

#include "GunConnection.h"
#include "GunMemory.h"
#include "GunMessageFields.h"
#include "GunMessages.h"
#include "GunNetQueue.h"
#include "GunXmlParser.h"
#include "gun_protocol.h"

#include <new>

namespace
{
    // The argument of the two matching visitors 0x1001c000 / 0x1001c0c0: the table to look in,
    // the pass, and the callback with its context.
    template <class TValue>
    struct FGunDiffPass
    {
        typedef bool(__stdcall* FCallback)(TValue* Old, TValue* New, void* Context);

        void* Other;           // +0x00 the other table; null: nothing matches
        bool bSecond;          // +0x04 false: only values without a match are reported, as
                               // (null, value); true: every value, as (value, match or null)
        FCallback Callback;    // +0x08
        void* Context;         // +0x0c
    };

    // Port-only: a new item list as the original builds it inline (e.g. 0x100047f1..0x10004833):
    // ids as their own hash, 8 buckets, id 0.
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

    // Port-only: a new attribute table with the given id as the original builds it inline (e.g.
    // 0x1000484f..0x10004892).
    CGunAttributeTable* NewAttributeTable(unsigned long Id)
    {
        CGunAttributeTable* const Table = new (std::nothrow) CGunAttributeTable(GunHashName, GunCompareName, nullptr, 8);
        if (Table != nullptr)
        {
            Table->Id = Id;
            Table->Field_0x38 = 0;
        }
        return Table;
    }

    // Port-only: an item list destroyed and freed, as the original does inline (e.g.
    // 0x10005b18..0x10005bb7): every item deleted, the nodes and buckets freed.
    void DeleteItemList(CGunItemList* List)
    {
        GunDestroyItemList(List);
        GunFree(List);
    }

    // 0x10037b0e (_wcsicmp) in the "C" locale, which the library never changes: A-Z are folded
    // to a-z, nothing else.
    int GunWideICmp(const wchar_t* Left, const wchar_t* Right)
    {
        unsigned int LeftChar;
        unsigned int RightChar;
        do
        {
            LeftChar = static_cast<unsigned short>(*Left++);
            RightChar = static_cast<unsigned short>(*Right++);
            if (LeftChar >= L'A' && LeftChar <= L'Z')
                LeftChar += L'a' - L'A';
            if (RightChar >= L'A' && RightChar <= L'Z')
                RightChar += L'a' - L'A';
        } while (LeftChar != 0 && LeftChar == RightChar);
        return static_cast<int>(LeftChar) - static_cast<int>(RightChar);
    }

    // 0x1001bc00: a visitor of the old items when there is no new list: the item's id to Del.
    bool __stdcall GunCollectDeletedId(CGunAttributeTable* Item, CGunItemList::FNode* Node, void* DataIn)
    {
        (void)Node;
        FGunHostData* const Data = static_cast<FGunHostData*>(DataIn);
        Data->Del[Data->DelCount] = static_cast<int>(Item->Id);
        ++Data->DelCount;
        return true;
    }

    // 0x1001be80: one property of a changed item. Added (no old): set with its value; removed
    // (no new): set with an empty value (L"" at 0x10055024); both: set with the new value unless
    // the two values are equal apart from the case of A-Z. False when the set fails.
    bool __stdcall GunDiffAttribute(FGunAttribute* Old, FGunAttribute* New, void* ModIn)
    {
        CGunAttributeTable* const Mod = static_cast<CGunAttributeTable*>(ModIn);
        HRESULT Result;
        if (Old == nullptr)
            Result = Mod->SetAttribute(New->Name, New->Value);
        else if (New == nullptr)
            Result = Mod->SetAttribute(Old->Name, L"");
        else if (GunWideICmp(Old->Value, New->Value) == 0)
            return true;
        else
            Result = Mod->SetAttribute(New->Name, New->Value);
        return Result >= 0;
    }

    // 0x1001c000: the matching visitor of attribute tables: Attribute is looked up by name in
    // the pass's other table and reported to the callback. Always true.
    bool __stdcall GunMatchAttribute(FGunAttribute* Attribute, CGunAttributeTable::FNode* Node, void* PassIn)
    {
        (void)Node;
        FGunDiffPass<FGunAttribute>* const Pass = static_cast<FGunDiffPass<FGunAttribute>*>(PassIn);
        CGunAttributeTable* const Other = static_cast<CGunAttributeTable*>(Pass->Other);
        FGunAttribute* const Match = Other != nullptr ? Other->Find(Attribute->Name) : nullptr;
        if (Pass->bSecond)
            Pass->Callback(Attribute, Match, Pass->Context);
        else if (Match == nullptr)
            Pass->Callback(nullptr, Attribute, Pass->Context);
        return true;
    }

    // 0x1001bc20: one item. New (no old): a copy of all its properties into Data->New. Gone (no
    // new): its id to Data->Del. Both: a table of the properties added, changed or removed
    // (GunDiffAttribute over the new, then over the old properties) into Data->Mod when it is not
    // empty. False when a table cannot be allocated or linked.
    bool __stdcall GunDiffItem(CGunAttributeTable* Old, CGunAttributeTable* New, void* DataIn)
    {
        FGunHostData* const Data = static_cast<FGunHostData*>(DataIn);
        if (Old == nullptr)
        {
            // The table's +0x38 is not set here (0x1001bc69..0x1001bc8d).
            CGunAttributeTable* const Copy = new (std::nothrow) CGunAttributeTable(GunHashName, GunCompareName, nullptr, 8);
            if (Copy == nullptr)
                return false;
            Copy->CopyFrom(New);
            Copy->Id = New->Id;
            if (Data->New->Insert(Copy))
                return true;
            delete Copy;
            return false;
        }
        if (New == nullptr)
        {
            Data->Del[Data->DelCount] = static_cast<int>(Old->Id);
            ++Data->DelCount;
            return true;
        }
        CGunAttributeTable* const Mod = NewAttributeTable(New->Id);
        if (Mod == nullptr)
            return false;
        FGunDiffPass<FGunAttribute> Pass;
        Pass.Callback = &GunDiffAttribute;
        Pass.Context = Mod;
        Pass.Other = Old;
        Pass.bSecond = false;
        New->ForEach(GunMatchAttribute, &Pass);
        Pass.Other = New;
        Pass.bSecond = true;
        Old->ForEach(GunMatchAttribute, &Pass);
        if (Mod->Count == 0)
        {
            delete Mod;
            return true;
        }
        if (Data->Mod->Insert(Mod))
            return true;
        delete Mod;
        return false;
    }

    // 0x1001c0c0: the matching visitor of item lists: Item is looked up by id in the pass's
    // other list and reported to the callback. Always true.
    bool __stdcall GunMatchItem(CGunAttributeTable* Item, CGunItemList::FNode* Node, void* PassIn)
    {
        (void)Node;
        FGunDiffPass<CGunAttributeTable>* const Pass = static_cast<FGunDiffPass<CGunAttributeTable>*>(PassIn);
        CGunItemList* const Other = static_cast<CGunItemList*>(Pass->Other);
        CGunAttributeTable* const Match = Other != nullptr ? Other->Find(Item->Id) : nullptr;
        if (Pass->bSecond)
            Pass->Callback(Item, Match, Pass->Context);
        else if (Match == nullptr)
            Pass->Callback(nullptr, Item, Pass->Context);
        return true;
    }
}

// 0x1001b800
HRESULT __stdcall GunHostDataAllocate(FGunHostData* Data, unsigned long DelCapacity)
{
    CGunItemList* const NewList = NewItemList();
    if (NewList == nullptr)
        return E_OUTOFMEMORY;
    CGunItemList* const ModList = NewItemList();
    if (ModList != nullptr)
    {
        int* const Del = static_cast<int*>(GunAlloc(DelCapacity * 4 + 4));
        if (Del != nullptr)
        {
            Data->Del = Del;
            Data->New = NewList;
            Data->Mod = ModList;
            return S_OK;
        }
    }
    DeleteItemList(NewList);
    if (ModList != nullptr)
        DeleteItemList(ModList);
    return E_OUTOFMEMORY;
}

// 0x1001ba60. Without an old list every new item is copied into New (CopyItem 0x10006730);
// without a new list every old id goes to Del; with both, GunMatchItem runs over the new items
// (new ones) and then over the old ones (changed and gone). Lists left empty are freed and
// cleared, and so is Del without ids.
HRESULT __stdcall GunHostDataCompute(FGunHostData* Data, CGunItemList* Old, CGunItemList* New)
{
    HRESULT Result = GunHostDataAllocate(Data, Old != nullptr ? static_cast<unsigned long>(Old->Count) : 0);
    if (Result < 0)
        return Result;
    if (Old == nullptr)
    {
        if (New != nullptr)
        {
            if (!New->ForEach(CGunItemList::CopyItem, Data->New))
                return E_FAIL;
            Result = S_OK;
        }
    }
    else if (New == nullptr)
    {
        Old->ForEach(GunCollectDeletedId, Data);
    }
    else
    {
        FGunDiffPass<CGunAttributeTable> Pass;
        Pass.Callback = &GunDiffItem;
        Pass.Context = Data;
        Pass.Other = Old;
        Pass.bSecond = false;
        New->ForEach(GunMatchItem, &Pass);
        Pass.Other = New;
        Pass.bSecond = true;
        Old->ForEach(GunMatchItem, &Pass);
        Result = S_OK;
    }
    if (Data->New->Count == 0)
    {
        DeleteItemList(Data->New);
        Data->New = nullptr;
    }
    if (Data->Mod->Count == 0)
    {
        DeleteItemList(Data->Mod);
        Data->Mod = nullptr;
    }
    if (Data->DelCount == 0)
    {
        GunFree(Data->Del);
        Data->Del = nullptr;
    }
    return Result;
}

// 0x10004790. The order of the checks is the original's. The connection's table (GameV,
// Locale) is not freed when a later step fails (0x100049c6 frees only the list and item 0): the
// original leaks it.
long __stdcall CGunConnection::CreateSession(const wchar_t* SessionName)
{
    if (!bInitialized)
        return GUN_E_NOTINITIALIZED;
    if (SessionName == nullptr || SessionName[0] == L'\0')
        return E_INVALIDARG;
    if (SessionItems != nullptr)
        return GUN_E_ALREADYINITIALIZED;
    CGunItemList* const Items = NewItemList();
    if (Items == nullptr)
        return E_OUTOFMEMORY;
    HRESULT Result = E_OUTOFMEMORY;
    CGunAttributeTable* const Session = NewAttributeTable(0);
    if (Session != nullptr)
    {
        CGunAttributeTable* const Connection = NewAttributeTable(0);
        if (Connection != nullptr)
        {
            Result = Connection->SetAttribute(GunProp_GameV, GameVersion);
            if (Result >= 0)
                Result = Connection->SetAttributeInt(GunProp_Locale, static_cast<int>(Locale));
            if (Result >= 0)
                Result = Session->SetAttribute(GunProp_GName, SessionName);
            if (Result >= 0)
            {
                if (Items->Insert(Session))
                {
                    SessionItems = Items;
                    ConnectionAttributes = Connection;
                    ScheduleHostDataFlush();
                    return Result;
                }
                Result = E_OUTOFMEMORY;
            }
        }
    }
    DeleteItemList(Items);
    if (Session != nullptr)
        delete Session;
    return Result;
}

// 0x10004b40 (never called by the game). The original frees both tables and posts a flush (the
// next HostData lists the session's items under Del).
long __stdcall CGunConnection::DestroySession()
{
    if (SessionItems == nullptr)
        return GUN_E_INVALIDOPERATION;
    return E_NOTIMPL;
}

// 0x10004eb0 (never called by the game). The original adds item PlayerId with the property User
// (0xC1120C02 when it exists) and posts a flush.
long __stdcall CGunConnection::AddPlayer(unsigned long PlayerId, const wchar_t* UserName)
{
    if (!bInitialized || SessionItems == nullptr)
        return GUN_E_NOTINITIALIZED;
    if (UserName == nullptr || PlayerId == 0 || UserName[0] == L'\0')
        return E_INVALIDARG;
    return E_NOTIMPL;
}

// 0x10005160 (never called by the game). The original removes item PlayerId (0xC1120C01 when
// absent) and posts a flush.
long __stdcall CGunConnection::RemovePlayer(unsigned long PlayerId)
{
    if (!bInitialized || SessionItems == nullptr)
        return GUN_E_NOTINITIALIZED;
    if (PlayerId == 0)
        return E_INVALIDARG;
    if (SessionItems->Find(PlayerId) == nullptr)
        return GUN_E_NOPLAYER;
    return E_NOTIMPL;
}

// 0x100052b0 (never called by the game). The original writes the number of items minus one.
long __stdcall CGunConnection::GetPlayerCount(unsigned long* Count)
{
    if (!bInitialized || SessionItems == nullptr)
        return GUN_E_NOTINITIALIZED;
    if (Count == nullptr)
        return E_POINTER;
    return E_NOTIMPL;
}

// 0x100052f0 (never called by the game). The original calls Enum->Player for every player.
long __stdcall CGunConnection::EnumPlayers(IGunHostEnum* Enum)
{
    if (!bInitialized || SessionItems == nullptr)
        return GUN_E_NOTINITIALIZED;
    if (Enum == nullptr)
        return E_INVALIDARG;
    return E_NOTIMPL;
}

// 0x100053a0. Item 0's keys GameV and Locale belong to the connection's table and are read-only.
// A value equal to the stored one apart from the case of A-Z (0x10037b0e) changes nothing and
// posts no flush.
long __stdcall CGunConnection::SetProperty(unsigned long ItemId, const char* Key, const wchar_t* Value)
{
    if (!bInitialized || SessionItems == nullptr)
        return GUN_E_NOTINITIALIZED;
    if (Key == nullptr || Value == nullptr || Key[0] == '\0')
        return E_INVALIDARG;
    if (ItemId == 0 && ConnectionAttributes->HasAttribute(Key) >= 0)
        return GUN_E_READONLYATTRIBUTE;
    CGunAttributeTable* const Item = SessionItems->Find(ItemId);
    if (Item == nullptr)
        return GUN_E_NOPLAYER;
    const wchar_t* Current = nullptr;
    Item->GetAttributePointer(Key, &Current);
    if (Current != nullptr && GunWideICmp(Current, Value) == 0)
        return S_OK;
    const HRESULT Result = Item->SetAttribute(Key, Value);
    if (Result < 0)
        return Result;
    ScheduleHostDataFlush();
    return Result;
}

// 0x10005500 (never called by the game). The original copies the value (item 0 also looks in
// the connection's table).
long __stdcall CGunConnection::GetProperty(unsigned long ItemId, const char* Key, wchar_t* Buffer, unsigned long Size)
{
    (void)Size;
    if (!bInitialized || SessionItems == nullptr)
        return GUN_E_NOTINITIALIZED;
    if (Key == nullptr)
        return E_INVALIDARG;
    if (Buffer == nullptr)
        return E_POINTER;
    if (SessionItems->Find(ItemId) == nullptr)
        return GUN_E_NOPLAYER;
    return E_NOTIMPL;
}

// 0x10005610 (never called by the game). The original refuses the connection's keys of item 0
// (0xC1120C03), GName of item 0 and User of a player (0xC1120C0C), then removes the property.
long __stdcall CGunConnection::DeleteProperty(unsigned long ItemId, const char* Key)
{
    if (!bInitialized || SessionItems == nullptr)
        return GUN_E_NOTINITIALIZED;
    if (Key == nullptr)
        return E_INVALIDARG;
    if (ItemId == 0 && ConnectionAttributes->HasAttribute(Key) >= 0)
        return GUN_E_READONLYATTRIBUTE;
    if (ItemId == 0 && GunStrICmp(Key, GunProp_GName) == 0)
        return GUN_E_CANNOTDELETE;
    if (ItemId != 0 && GunStrICmp(Key, GunProp_User) == 0)
        return GUN_E_CANNOTDELETE;
    if (SessionItems->Find(ItemId) == nullptr)
        return GUN_E_NOPLAYER;
    return E_NOTIMPL;
}

// 0x10005750 (never called by the game). The original counts the item's properties (item 0
// also the connection's).
long __stdcall CGunConnection::GetPropertyCount(unsigned long ItemId, unsigned long* Count)
{
    if (!bInitialized || SessionItems == nullptr)
        return GUN_E_NOTINITIALIZED;
    if (Count == nullptr)
        return E_POINTER;
    if (SessionItems->Find(ItemId) == nullptr)
        return GUN_E_NOPLAYER;
    return E_NOTIMPL;
}

// 0x10005830 (never called by the game). The original calls Enum->Property for every property
// of the item.
long __stdcall CGunConnection::EnumProperties(unsigned long ItemId, IGunHostEnum* Enum)
{
    if (!bInitialized || SessionItems == nullptr)
        return GUN_E_NOTINITIALIZED;
    if (Enum == nullptr)
        return E_INVALIDARG;
    if (SessionItems->Find(ItemId) == nullptr)
        return GUN_E_NOPLAYER;
    return E_NOTIMPL;
}

// 0x10005a90
void CGunConnection::FreeLastSentHostData()
{
    if (LastSentItems != nullptr)
    {
        DeleteItemList(LastSentItems);
        LastSentItems = nullptr;
    }
}

// 0x10005ac0. The HostData message has Cx 0. A failure leaves the changed flag set; the flush is
// not posted again until the next change.
HRESULT __stdcall CGunConnection::SendHostData()
{
    CGunHostDataMsg Message;
    FGunHostData* Data = nullptr;
    CGunItemList* Snapshot = nullptr;
    HRESULT Result = S_OK;
    if (Status == IGunConnection::StatusConnected)
    {
        Result = CopyHostTables(&Snapshot);
        if (Result >= 0)
        {
            if (LastSentItems == nullptr && Snapshot == nullptr)
                return Result;
            Data = static_cast<FGunHostData*>(GunAlloc(sizeof(FGunHostData)));
            if (Data == nullptr)
            {
                Result = E_OUTOFMEMORY;
            }
            else
            {
                Data->Clear();
                GunHostDataCompute(Data, LastSentItems, Snapshot);
                Result = Message.Init(0, Data);
                if (Result >= 0)
                    Result = SendGunMessage(&Message);
                if (Result >= 0)
                {
                    if (LastSentItems != nullptr)
                        DeleteItemList(LastSentItems);
                    LastSentItems = Snapshot;
                    Snapshot = nullptr;
                    bHostDataDirty = 0;
                }
            }
        }
    }
    else
    {
        FreeLastSentHostData();
    }
    if (Snapshot != nullptr)
        DeleteItemList(Snapshot);
    if (Data != nullptr)
    {
        Data->Free();
        GunFree(Data);
    }
    return Result;
}

// 0x10005d90. Item 0 of the copy gets the connection's properties (CopyAttribute over the
// connection's table) and NumP = items - 1. 0xC1120003 when the copy has no item 0.
HRESULT __stdcall CGunConnection::CopyHostTables(CGunItemList** Copy)
{
    if (SessionItems == nullptr)
        return S_OK;
    CGunItemList* const Items = NewItemList();
    if (Items == nullptr)
        return E_OUTOFMEMORY;
    HRESULT Result;
    if (!SessionItems->ForEach(CGunItemList::CopyItem, Items))
    {
        Result = E_FAIL;
    }
    else
    {
        CGunAttributeTable* const Session = Items->Find(0);
        if (Session == nullptr)
        {
            Result = GUN_E_INTERNAL;
        }
        else
        {
            Result = ConnectionAttributes->ForEach(CGunAttributeTable::CopyAttribute, Session) ? S_OK : E_FAIL;
            if (Result >= 0)
                Result = Session->SetAttributeInt(GunProp_NumP, Items->Count - 1);
            if (Result >= 0)
            {
                *Copy = Items;
                return Result;
            }
        }
    }
    DeleteItemList(Items);
    return Result;
}

// 0x10005a40. The original leaves the item's third word uninitialised (0x10005a53..0x10005a75
// write the other four); the port writes 0.
HRESULT __stdcall CGunConnection::ScheduleHostDataFlush()
{
    if (!bFlushPosted)
    {
        Gun2::GUNQueueMessage Item;
        Item.Field_0x00 = 0;
        Item.Size = 0;
        Item.Body = nullptr;
        bHostDataDirty = 1;
        bFlushPosted = 1;
        Item.Kind = 2;
        Item.Field_0x08 = 0;
        EventQueue->Post(&Item);
    }
    return S_OK;
}
