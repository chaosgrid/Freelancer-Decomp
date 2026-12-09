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

#include "GunConnection.h"
#include "GunMemory.h"
#include "GunMessageFields.h"
#include "GunMessages.h"
#include "GunEventQueue.h"
#include "Text.h"
#include "GunDll/Protocol.h"

#include <new>

// Types and helpers local to this file.
namespace
{
    // The argument of the two matching visitors 0x1001c000 / 0x1001c0c0: the table to look in,
    // the pass, and the callback with its context.
    template <class ValueType>
    struct GunDiffPass
    {
        typedef bool(__stdcall* Callback)(ValueType* old, ValueType* newObject, void* context);

        void* Other;           // +0x00 the other table; null: nothing matches
        bool Second;          // +0x04 false: only values without a match are reported, as
                               // (null, value); true: every value, as (value, match or null)
        Callback DiffCallback;
        void* Context;
    };

    // 0x10037b0e (_wcsicmp) in the "C" locale, which the library never changes: A-Z are folded
    // to a-z, nothing else.
    int GunWideICmp(const wchar_t* left, const wchar_t* right)
    {
        unsigned int leftChar;
        unsigned int rightChar;
        do
        {
            leftChar = (unsigned short)(*left++);
            rightChar = (unsigned short)(*right++);
            if (leftChar >= L'A' && leftChar <= L'Z')
                leftChar += L'a' - L'A';
            if (rightChar >= L'A' && rightChar <= L'Z')
                rightChar += L'a' - L'A';
        } while (leftChar != 0 && leftChar == rightChar);
        return (int)leftChar - (int)rightChar;
    }

    // A visitor of the old items when there is no new list: the item's id to Del.
    // Retail: 0x1001bc00
    bool __stdcall GunCollectDeletedID(GunAttributeTable* item, GunItemList::Node* node, void* dataIn)
    {
        (void)node;
        GunHostData* const data = static_cast<GunHostData*>(dataIn);
        data->Del[data->DelCount] = (int)item->ID;
        ++data->DelCount;
        return true;
    }

    // 0x1001be80: one property of a changed item. Added (no old): set with its value; removed
    // (no new): set with an empty value (L"" at 0x10055024); both: set with the new value unless
    // the two values are equal apart from the case of A-Z. False when the set fails.
    bool __stdcall GunDiffAttribute(GunAttribute* old, GunAttribute* newObject, void* modIn)
    {
        GunAttributeTable* const mod = static_cast<GunAttributeTable*>(modIn);
        HRESULT result;
        if (old == nullptr)
            result = mod->SetAttribute(newObject->Name, newObject->Value);
        else if (newObject == nullptr)
            result = mod->SetAttribute(old->Name, L"");
        else if (GunWideICmp(old->Value, newObject->Value) == 0)
            return true;
        else
            result = mod->SetAttribute(newObject->Name, newObject->Value);
        return result >= 0;
    }

    // The matching visitor of attribute tables: Attribute is looked up by name in
    // the pass's other table and reported to the callback. Always true.
    // Retail: 0x1001c000
    bool __stdcall GunMatchAttribute(GunAttribute* attribute, GunAttributeTable::Node* node, void* passIn)
    {
        (void)node;
        GunDiffPass<GunAttribute>* const pass = static_cast<GunDiffPass<GunAttribute>*>(passIn);
        GunAttributeTable* const other = static_cast<GunAttributeTable*>(pass->Other);
        GunAttribute* const match = other != nullptr ? other->Find(attribute->Name) : nullptr;
        if (pass->Second)
            pass->DiffCallback(attribute, match, pass->Context);
        else if (match == nullptr)
            pass->DiffCallback(nullptr, attribute, pass->Context);
        return true;
    }

    // One item. New (no old): a copy of all its properties into Data->New. Gone (no
    // new): its id to Data->Del. Both: a table of the properties added, changed or removed
    // (GunDiffAttribute over the new, then over the old properties) into Data->Mod when it is not
    // empty. False when a table cannot be allocated or linked.
    // Retail: 0x1001bc20
    bool __stdcall GunDiffItem(GunAttributeTable* old, GunAttributeTable* newObject, void* dataIn)
    {
        GunHostData* const data = static_cast<GunHostData*>(dataIn);
        if (old == nullptr)
        {
            // The table's +0x38 is not set here (0x1001bc69..0x1001bc8d).
            GunAttributeTable* const copy = new (std::nothrow) GunAttributeTable(GunHashName, GunCompareName, nullptr, 8);
            if (copy == nullptr)
                return false;
            copy->CopyFrom(newObject);
            copy->ID = newObject->ID;
            if (data->NewItems->Insert(copy))
                return true;
            delete copy;
            return false;
        }
        if (newObject == nullptr)
        {
            data->Del[data->DelCount] = (int)old->ID;
            ++data->DelCount;
            return true;
        }
        GunAttributeTable* const mod = GunAttributeTable::Create(newObject->ID);
        if (mod == nullptr)
            return false;
        GunDiffPass<GunAttribute> pass;
        pass.DiffCallback = &GunDiffAttribute;
        pass.Context = mod;
        pass.Other = old;
        pass.Second = false;
        newObject->ForEach(GunMatchAttribute, &pass);
        pass.Other = newObject;
        pass.Second = true;
        old->ForEach(GunMatchAttribute, &pass);
        if (mod->GetCount() == 0)
        {
            delete mod;
            return true;
        }
        if (data->Mod->Insert(mod))
            return true;
        delete mod;
        return false;
    }

    // The matching visitor of item lists: Item is looked up by id in the pass's
    // other list and reported to the callback. Always true.
    // Retail: 0x1001c0c0
    bool __stdcall GunMatchItem(GunAttributeTable* item, GunItemList::Node* node, void* passIn)
    {
        (void)node;
        GunDiffPass<GunAttributeTable>* const pass = static_cast<GunDiffPass<GunAttributeTable>*>(passIn);
        GunItemList* const other = static_cast<GunItemList*>(pass->Other);
        GunAttributeTable* const match = other != nullptr ? other->Find(item->ID) : nullptr;
        if (pass->Second)
            pass->DiffCallback(item, match, pass->Context);
        else if (match == nullptr)
            pass->DiffCallback(nullptr, item, pass->Context);
        return true;
    }
} // namespace

// Retail: 0x1001b800
HRESULT GunHostData::Allocate(unsigned long delCapacity)
{
    GunItemList* const newList = GunItemList::Create();
    if (newList == nullptr)
        return E_OUTOFMEMORY;
    GunItemList* const modList = GunItemList::Create();
    if (modList != nullptr)
    {
        int* const delList = static_cast<int*>(GunAlloc(delCapacity * 4 + 4));
        if (delList != nullptr)
        {
            Del = delList;
            NewItems = newList;
            Mod = modList;
            return S_OK;
        }
    }
    delete newList;
    if (modList != nullptr)
        delete modList;
    return E_OUTOFMEMORY;
}

// 0x1001ba60. Without an old list every new item is copied into New (CopyItem 0x10006730);
// without a new list every old id goes to Del; with both, GunMatchItem runs over the new items
// (new ones) and then over the old ones (changed and gone). Lists left empty are freed and
// cleared, and so is Del without ids.
HRESULT GunHostData::Compute(GunItemList* old, GunItemList* newObject)
{
    HRESULT result = Allocate(old != nullptr ? (unsigned long)old->GetCount() : 0);
    if (result < 0)
        return result;
    if (old == nullptr)
    {
        if (newObject != nullptr)
        {
            if (!newObject->ForEach(GunItemList::CopyItem, NewItems))
                return E_FAIL;
            result = S_OK;
        }
    }
    else if (newObject == nullptr)
    {
        old->ForEach(GunCollectDeletedID, this);
    }
    else
    {
        GunDiffPass<GunAttributeTable> pass;
        pass.DiffCallback = &GunDiffItem;
        pass.Context = this;
        pass.Other = old;
        pass.Second = false;
        newObject->ForEach(GunMatchItem, &pass);
        pass.Other = newObject;
        pass.Second = true;
        old->ForEach(GunMatchItem, &pass);
        result = S_OK;
    }
    if (NewItems->GetCount() == 0)
    {
        delete NewItems;
        NewItems = nullptr;
    }
    if (Mod->GetCount() == 0)
    {
        delete Mod;
        Mod = nullptr;
    }
    if (DelCount == 0)
    {
        GunFree(Del);
        Del = nullptr;
    }
    return result;
}

// 0x10004790. The order of the checks is the original's. The connection's table (GameV,
// Locale) is not freed when a later step fails (0x100049c6 frees only the list and item 0): the
// original leaks it.
long __stdcall CGunConnection::CreateSession(const wchar_t* sessionName)
{
    if (!m_Initialized)
        return GUN_E_NOTINITIALIZED;
    if (sessionName == nullptr || sessionName[0] == L'\0')
        return E_INVALIDARG;
    if (m_SessionItems != nullptr)
        return GUN_E_ALREADYINITIALIZED;
    GunItemList* const items = GunItemList::Create();
    if (items == nullptr)
        return E_OUTOFMEMORY;
    HRESULT result = E_OUTOFMEMORY;
    GunAttributeTable* const session = GunAttributeTable::Create(0);
    if (session != nullptr)
    {
        GunAttributeTable* const connection = GunAttributeTable::Create(0);
        if (connection != nullptr)
        {
            result = connection->SetAttribute(g_GunProp_GameV, m_GameVersion);
            if (result >= 0)
                result = connection->SetAttributeInt(g_GunProp_Locale, (int)m_Locale);
            if (result >= 0)
                result = session->SetAttribute(g_GunProp_GName, sessionName);
            if (result >= 0)
            {
                if (items->Insert(session))
                {
                    m_SessionItems = items;
                    m_ConnectionAttributes = connection;
                    ScheduleHostDataFlush();
                    return result;
                }
                result = E_OUTOFMEMORY;
            }
        }
    }
    delete items;
    if (session != nullptr)
        delete session;
    return result;
}

// 0x10004b40 (never called by the game). The original frees both tables and posts a flush (the
// next HostData lists the session's items under Del).
long __stdcall CGunConnection::DestroySession()
{
    if (m_SessionItems == nullptr)
        return GUN_E_INVALIDOPERATION;
    return E_NOTIMPL;
}

// 0x10004eb0 (never called by the game). The original adds item PlayerId with the property User
// (0xC1120C02 when it exists) and posts a flush.
long __stdcall CGunConnection::AddPlayer(unsigned long playerID, const wchar_t* userName)
{
    if (!m_Initialized || m_SessionItems == nullptr)
        return GUN_E_NOTINITIALIZED;
    if (userName == nullptr || playerID == 0 || userName[0] == L'\0')
        return E_INVALIDARG;
    return E_NOTIMPL;
}

// 0x10005160 (never called by the game). The original removes item PlayerId (0xC1120C01 when
// absent) and posts a flush.
long __stdcall CGunConnection::RemovePlayer(unsigned long playerID)
{
    if (!m_Initialized || m_SessionItems == nullptr)
        return GUN_E_NOTINITIALIZED;
    if (playerID == 0)
        return E_INVALIDARG;
    if (m_SessionItems->Find(playerID) == nullptr)
        return GUN_E_NOPLAYER;
    return E_NOTIMPL;
}

// 0x100052b0 (never called by the game). The original writes the number of items minus one.
long __stdcall CGunConnection::GetPlayerCount(unsigned long* count)
{
    if (!m_Initialized || m_SessionItems == nullptr)
        return GUN_E_NOTINITIALIZED;
    if (count == nullptr)
        return E_POINTER;
    return E_NOTIMPL;
}

// 0x100052f0 (never called by the game). The original calls Enum->Player for every player.
long __stdcall CGunConnection::EnumPlayers(IGunHostEnum* gunHostEnum)
{
    if (!m_Initialized || m_SessionItems == nullptr)
        return GUN_E_NOTINITIALIZED;
    if (gunHostEnum == nullptr)
        return E_INVALIDARG;
    return E_NOTIMPL;
}

// 0x100053a0. Item 0's keys GameV and Locale belong to the connection's table and are read-only.
// A value equal to the stored one apart from the case of A-Z (0x10037b0e) changes nothing and
// posts no flush.
long __stdcall CGunConnection::SetProperty(unsigned long itemID, const char* key, const wchar_t* value)
{
    if (!m_Initialized || m_SessionItems == nullptr)
        return GUN_E_NOTINITIALIZED;
    if (key == nullptr || value == nullptr || key[0] == '\0')
        return E_INVALIDARG;
    if (itemID == 0 && m_ConnectionAttributes->HasAttribute(key) >= 0)
        return GUN_E_READONLYATTRIBUTE;
    GunAttributeTable* const item = m_SessionItems->Find(itemID);
    if (item == nullptr)
        return GUN_E_NOPLAYER;
    const wchar_t* current = nullptr;
    item->GetAttributePointer(key, &current);
    if (current != nullptr && GunWideICmp(current, value) == 0)
        return S_OK;
    const HRESULT result = item->SetAttribute(key, value);
    if (result < 0)
        return result;
    ScheduleHostDataFlush();
    return result;
}

// 0x10005500 (never called by the game). The original copies the value (item 0 also looks in
// the connection's table).
long __stdcall CGunConnection::GetProperty(unsigned long itemID, const char* key, wchar_t* buffer, unsigned long size)
{
    (void)size;
    if (!m_Initialized || m_SessionItems == nullptr)
        return GUN_E_NOTINITIALIZED;
    if (key == nullptr)
        return E_INVALIDARG;
    if (buffer == nullptr)
        return E_POINTER;
    if (m_SessionItems->Find(itemID) == nullptr)
        return GUN_E_NOPLAYER;
    return E_NOTIMPL;
}

// 0x10005610 (never called by the game). The original refuses the connection's keys of item 0
// (0xC1120C03), GName of item 0 and User of a player (0xC1120C0C), then removes the property.
long __stdcall CGunConnection::DeleteProperty(unsigned long itemID, const char* key)
{
    if (!m_Initialized || m_SessionItems == nullptr)
        return GUN_E_NOTINITIALIZED;
    if (key == nullptr)
        return E_INVALIDARG;
    if (itemID == 0 && m_ConnectionAttributes->HasAttribute(key) >= 0)
        return GUN_E_READONLYATTRIBUTE;
    if (itemID == 0 && GunStrICmp(key, g_GunProp_GName) == 0)
        return GUN_E_CANNOTDELETE;
    if (itemID != 0 && GunStrICmp(key, g_GunProp_User) == 0)
        return GUN_E_CANNOTDELETE;
    if (m_SessionItems->Find(itemID) == nullptr)
        return GUN_E_NOPLAYER;
    return E_NOTIMPL;
}

// 0x10005750 (never called by the game). The original counts the item's properties (item 0
// also the connection's).
long __stdcall CGunConnection::GetPropertyCount(unsigned long itemID, unsigned long* count)
{
    if (!m_Initialized || m_SessionItems == nullptr)
        return GUN_E_NOTINITIALIZED;
    if (count == nullptr)
        return E_POINTER;
    if (m_SessionItems->Find(itemID) == nullptr)
        return GUN_E_NOPLAYER;
    return E_NOTIMPL;
}

// 0x10005830 (never called by the game). The original calls Enum->Property for every property
// of the item.
long __stdcall CGunConnection::EnumProperties(unsigned long itemID, IGunHostEnum* gunHostEnum)
{
    if (!m_Initialized || m_SessionItems == nullptr)
        return GUN_E_NOTINITIALIZED;
    if (gunHostEnum == nullptr)
        return E_INVALIDARG;
    if (m_SessionItems->Find(itemID) == nullptr)
        return GUN_E_NOPLAYER;
    return E_NOTIMPL;
}

// Retail: 0x10005a90
void CGunConnection::FreeLastSentHostData()
{
    if (m_LastSentItems != nullptr)
    {
        delete m_LastSentItems;
        m_LastSentItems = nullptr;
    }
}

// The HostData message has Cx 0. A failure leaves the changed flag set; the flush is
// not posted again until the next change.
// Retail: 0x10005ac0
HRESULT __stdcall CGunConnection::SendHostData()
{
    CGunHostDataMsg message;
    GunHostData* data = nullptr;
    GunItemList* snapshot = nullptr;
    HRESULT result = S_OK;
    if (m_Status == IGunConnection::STATUS_CONNECTED)
    {
        result = CopyHostTables(&snapshot);
        if (result >= 0)
        {
            if (m_LastSentItems == nullptr && snapshot == nullptr)
                return result;
            data = static_cast<GunHostData*>(GunAlloc(sizeof(GunHostData)));
            if (data == nullptr)
            {
                result = E_OUTOFMEMORY;
            }
            else
            {
                data->Clear();
                data->Compute(m_LastSentItems, snapshot);
                result = message.Init(0, data);
                if (result >= 0)
                    result = SendGunMessage(&message);
                if (result >= 0)
                {
                    if (m_LastSentItems != nullptr)
                        delete m_LastSentItems;
                    m_LastSentItems = snapshot;
                    snapshot = nullptr;
                    m_HostDataDirty = 0;
                }
            }
        }
    }
    else
    {
        FreeLastSentHostData();
    }
    if (snapshot != nullptr)
        delete snapshot;
    if (data != nullptr)
    {
        data->Free();
        GunFree(data);
    }
    return result;
}

// Item 0 of the copy gets the connection's properties (CopyAttribute over the
// connection's table) and NumP = items - 1. 0xC1120003 when the copy has no item 0.
// Retail: 0x10005d90
HRESULT __stdcall CGunConnection::CopyHostTables(GunItemList** copy)
{
    if (m_SessionItems == nullptr)
        return S_OK;
    GunItemList* const items = GunItemList::Create();
    if (items == nullptr)
        return E_OUTOFMEMORY;
    HRESULT result;
    if (!m_SessionItems->ForEach(GunItemList::CopyItem, items))
    {
        result = E_FAIL;
    }
    else
    {
        GunAttributeTable* const session = items->Find(0);
        if (session == nullptr)
        {
            result = GUN_E_INTERNAL;
        }
        else
        {
            result = m_ConnectionAttributes->ForEach(GunAttributeTable::CopyAttribute, session) ? S_OK : E_FAIL;
            if (result >= 0)
                result = session->SetAttributeInt(g_GunProp_NumP, items->GetCount() - 1);
            if (result >= 0)
            {
                *copy = items;
                return result;
            }
        }
    }
    delete items;
    return result;
}

// 0x10005a40. The original leaves the item's third word uninitialised (0x10005a53..0x10005a75
// write the other four); the port writes 0.
HRESULT __stdcall CGunConnection::ScheduleHostDataFlush()
{
    if (m_FlushPosted)
        return S_OK;

    const Gun2::GUNQueueMessage item = GunQueueItem(0, GUN_QUEUE_ITEM_HOST_DATA_FLUSH, 0, 0, nullptr);
    m_HostDataDirty = 1;
    m_FlushPosted = 1;
    m_EventQueue->Post(&item);
    return S_OK;
}
