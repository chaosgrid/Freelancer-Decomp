// The equipment base classes: CEquip, CInternalEquip, CExternalEquip, EquipTraverser and
// EquipManager.
//
// EquipManager owns the equipment list of an object and creates, finds and removes its members;
// EquipTraverser walks it. The shared helpers of the Equipment files (namespace CmnCequip) are
// defined here; the derived classes CE<Kind> are in the sibling E<Kind>.cpp files.
//
// Retail: Common.dll, Common\CExternalEquip.cpp (and the CEquip classes).

#include "Common/Equip.h"
#include "Common/GoodList.h"
#include "X86Math/X86Math.h"

#include "Common/AnimDB.h"

#include "Common/Object.h"
#include "Common/Csys.h"
#include "Common/Fuse.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/PhySys.h"
#include "Common/Spatial.h"
#include "Common/Timing.h"
#include "Common/Universe.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "ivp_physics/ivp_real_object.h"
#include "ivp_physics/ivp_controller.h"

#include <cstdarg>
#include <cstdint>
#include <math.h>
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "EquipInternal.h"

using namespace CmnCequip;

// Helpers local to this file.
namespace
{
    const char g_CExternalEquipSource[] = "E:\\FL\\Scratch\\Source\\Common\\CExternalEquip.cpp";
    // The equipment type bits each list of EquipManager holds (EQUIP_TYPE_LIGHT .. EQUIP_TYPE_ARMOR),
    // and the families CExternalEquip::cast / CInternalEquip::cast accept.
    const unsigned INTERNAL_LIST_MASK = EQUIP_TYPE_LIGHT | EQUIP_TYPE_ATTACHED_FX | EQUIP_TYPE_CARGO |
                                       EQUIP_TYPE_INTERNAL_FX | EQUIP_TYPE_TRADE_LANE;
    const unsigned EXTERNAL_LIST_MASK = ~INTERNAL_LIST_MASK;
    const unsigned EXTERNAL_EQUIP_MASK = EQUIP_TYPE_LIGHT | EQUIP_TYPE_ATTACHED_FX | EQUIP_TYPE_MINE_DROPPER |
                                        EQUIP_TYPE_CM_DROPPER | EQUIP_TYPE_GUN | EQUIP_TYPE_SHIELD |
                                        EQUIP_TYPE_SHIELD_GEN | EQUIP_TYPE_THRUSTER | EQUIP_TYPE_CARGO_POD |
                                        EQUIP_TYPE_CLOAK;
    const unsigned INTERNAL_EQUIP_MASK = EQUIP_TYPE_CARGO | EQUIP_TYPE_ENGINE | EQUIP_TYPE_POWER |
                                        EQUIP_TYPE_SCANNER | EQUIP_TYPE_TRACTOR | EQUIP_TYPE_REPAIR_DROID |
                                        EQUIP_TYPE_INTERNAL_FX | EQUIP_TYPE_TRADE_LANE | EQUIP_TYPE_ARMOR;
    static_assert(INTERNAL_LIST_MASK == 0xc10003 && EXTERNAL_LIST_MASK == 0xff3efffc &&
                      EXTERNAL_EQUIP_MASK == 0x1fe3 && INTERNAL_EQUIP_MASK == 0x1ff0000,
                  "the retail traverser masks");

    // CEquip::IdentifyEquipment's 64-byte result buffer.
    char g_IdentifyEquipmentBuf[0x40];

    // The original keeps the list node in the traverser and steps to the next node; here the
    // traverser keeps the CEquip* and this rescans from begin() past it, which finds the same
    // element while the list is unchanged between calls. If `after` was erased, the original
    // steps through the freed node; here that list ends instead. The filters are the original's.
    CEquip* NextMatching(std::list<CEquip*>* list, CEquip* after, unsigned typeMask,
                         bool includeDestroyed)
    {
        bool skip = after != nullptr;
        std::list<CEquip*>::iterator it = list->begin();
        for (; it != list->end(); ++it)
        {
            CEquip* equip = *it;
            if (skip)
            {
                if (equip == after)
                    skip = false;
                continue;
            }
            if (equip == nullptr)
                continue;
            if ((typeMask & equip->GetType()) == 0)
                continue;
            if (!includeDestroyed && equip->IsDestroyed())
                continue;
            return equip;
        }
        return nullptr;
    }

    // NextMatching back to front, for EquipManager::ReverseTraverse.
    CEquip* PrevMatching(std::list<CEquip*>* list, CEquip* before, unsigned typeMask,
                        bool includeDestroyed)
    {
        bool skip = before != nullptr;
        std::list<CEquip*>::reverse_iterator it = list->rbegin();
        for (; it != list->rend(); ++it)
        {
            CEquip* equip = *it;
            if (skip)
            {
                if (equip == before)
                    skip = false;
                continue;
            }
            if (equip == nullptr)
                continue;
            if ((typeMask & equip->GetType()) == 0)
                continue;
            if (!includeDestroyed && equip->IsDestroyed())
                continue;
            return equip;
        }
        return nullptr;
    }
} // namespace

CEquip::CEquip(unsigned typeBits, CEqObj* ownerObj, unsigned short equipID,
               Archetype::CEquipmentArchetype const* archObj, bool missionFlag)
{
    m_Owner = ownerObj;
    m_ID = equipID;
    // The original takes the archetype as const in every CE* constructor and later calls
    // non-const members on it (Load, Release, CreateInstance) through the same field.
    m_Arch = const_cast<Archetype::CEquipmentArchetype*>(archObj);
    m_Active = 0;
    m_Destroyed = 0;
    m_Mission = missionFlag ? 1 : 0;
    m_Type = typeBits;
    m_ServerNotify = nullptr;
    m_ClientNotify = nullptr;
}

// Retail: 0x06286d60
CEquip::CEquip()
{
    // m_Destroyed is left untouched.
    m_Owner = nullptr;
    m_ID = SUBOBJ_ID_NONE;
    m_Arch = nullptr;
    m_Active = 0;
    m_Mission = 0;
    m_Type = 0;
    m_ServerNotify = nullptr;
    m_ClientNotify = nullptr;
}

// Retail: 0x0629adb0
CEquip::~CEquip()
{
}

// Retail: 0x062fd560
void* CEquip::operator new(size_t size) noexcept
{
    return malloc(size);
}

// Retail: 0x062fd570
void CEquip::operator delete(void* block)
{
    free(block);
}

void CEquip::ConnectServerEquip(INotify* notifyParam)
{
    m_ServerNotify = notifyParam;
}

void CEquip::ConnectClientEquip(INotify* notifyParam)
{
    m_ClientNotify = notifyParam;
}

// Retail: 0x0629afe0
void CEquip::NotifyDisconnecting(INotify* notifyParam)
{
    // Clears the first matching sink only.
    if (m_ServerNotify == notifyParam) {
        m_ServerNotify = nullptr;
        return;
    }
    if (m_ClientNotify == notifyParam) {
        m_ClientNotify = nullptr;
    }
}

// Retail: 0x0629b010
void CEquip::Notify(INotify::Event code, void* param)
{
    if (m_ServerNotify != nullptr)
        m_ServerNotify->Notify(code, param);
    if (m_ClientNotify != nullptr)
        m_ClientNotify->Notify(code, param);
}

bool CEquip::IsActive() const
{
    return m_Active != 0;
}

// Retail: 0x06286d10
bool CEquip::IsDestroyed() const
{
    return m_Destroyed != 0;
}

// Retail: 0x06286d20
bool CEquip::IsFunctioning() const
{
    // Calls IsDisabled, not IsControllerEnabled: their base bodies are the same, but
    // CEThruster overrides only IsControllerEnabled, so the wrong one makes every registered
    // thruster "not functioning".
    if (IsActive()) {
        if (!IsDisabled() && !IsDestroyed())
            return true;
    }
    return false;
}

// Retail: 0x0629aed0
bool CEquip::Activate(bool on)
{
    // Notifies only on a real transition, before flipping m_Active.
    if (on) {
        if (m_Active == 0) {
            Notify(INotify::EQUIP_ACTIVATING, nullptr);
        }
        m_Active = 1;
    } else {
        if (m_Active != 0) {
            Notify(INotify::EQUIP_DEACTIVATING, nullptr);
        }
        m_Active = 0;
    }
    return IsActive();
}

// Retail: 0x0629af40
void CEquip::Destroy()
{
    m_Destroyed = 1;
    Notify(INotify::EQUIP_DESTROYING, (void*)(uintptr_t)m_ID);
}

// Retail: 0x0629af70
float CEquip::GetMaxHitPoints() const
{
    // No m_Arch null test.
    return m_Arch->HitPts;
}

// Retail: 0x062ed730
void CEquip::SetHitPoints(float hit)
{
    (void)hit;
}

bool CEquip::IsDisabled() const
{
    return false;
}

bool CEquip::EnableController()
{
    return false;
}

bool CEquip::DisableController()
{
    return false;
}

bool CEquip::IsControllerEnabled() const
{
    return false;
}

// Retail: 0x0629ae00
bool CEquip::Update(float dt, unsigned flags)
{
    (void)dt;
    (void)flags;
    return !IsDestroyed();
}

// Retail: 0x0629af80
float CEquip::GetHitPoints() const
{
    // The virtual GetMaxHitPoints; no destroyed check.
    return GetMaxHitPoints();
}

// Retail: 0x0629af90
double CEquip::GetRelativeHealth() const
{
    // The quotient is returned unrounded; a NaN max divides.
    float const maxHit = GetMaxHitPoints();
    if (maxHit == 0.0f)
        return 0.0f;
    return (double)GetHitPoints() / (double)maxHit;
}

// Retail: 0x06286d50
bool CEquip::IsTemporary() const
{
    return m_Mission != 0;
}

// Retail: 0x0629adc0
bool CEquip::CanDelete() const
{
    // Equipment on a solar can never be deleted.
    if (m_Owner != nullptr && IsObjectClass(m_Owner, CObject::CLASS_SOLAR))
        return false;
    return IsDestroyed();
}

// Retail: 0x0629ade0
bool CEquip::IsLootable() const
{
    // The archetype allows it (no m_Arch test) and it maps to a good.
    if (m_Arch->Lootable)
        return Arch2Good(m_Arch->GetID()) != 0;
    return false;
}

// Retail: 0x0629ae80
void CEquip::GetStatus(EquipStatus& outStatus) const
{
    // In the original's order.
    if (IsDestroyed())
        outStatus.Flags |= EQUIP_STATUS_FLAG_DESTROYED;
    else
        outStatus.Flags &= ~EQUIP_STATUS_FLAG_DESTROYED;

    if (IsActive())
        outStatus.Flags |= EQUIP_STATUS_FLAG_ACTIVE;
    else
        outStatus.Flags &= ~EQUIP_STATUS_FLAG_ACTIVE;

    if (IsDisabled())
        outStatus.Flags |= EQUIP_STATUS_FLAG_DISABLED;
    else
        outStatus.Flags &= ~EQUIP_STATUS_FLAG_DISABLED;
}

// Retail: 0x0632c0c0
bool CEquip::GetConnectionPosition(Vector* outPos, Matrix* outMatrix) const
{
    (void)outPos;
    (void)outMatrix;
    return false;
}

// Retail: 0x062ed730
void CEquip::NotifyArchGroupDestroyed(unsigned short subObjID)
{
    (void)subObjID;
}

// Retail: 0x0629ae10
bool CEquip::GetEquipDesc(EquipDesc& desc) const
{
    // In the original's call order; no m_Arch null test.
    if (IsDestroyed())
        return false;
    desc.SetID(m_ID);
    desc.SetStatus(GetRelativeHealth());
    desc.SetArchID(m_Arch->GetID());
    desc.Count = 1;
    desc.SetEquipped(true);
    desc.Mission = m_Mission;
    return true;
}

unsigned CEquip::GetType() const
{
    return m_Type;
}

// Retail: 0x06286d00
unsigned short CEquip::GetID() const
{
    return m_ID;
}

// Retail: 0x0629fb90
Archetype::CEquipmentArchetype const* CEquip::EquipArch() const
{
    return m_Arch;
}

// Retail: 0x062d1ad0
CEqObj* CEquip::GetOwner() const
{
    return m_Owner;
}

// Retail: 0x0629b040
char const* CEquip::IdentifyEquipment() const
{
    // No null guards. The original's sprintf can overrun the 64-byte buffer for a long
    // nickname; here the text is truncated.
    g_IdentifyEquipmentBuf[0] = '\0';
    _snprintf(g_IdentifyEquipmentBuf, sizeof(g_IdentifyEquipmentBuf), "ID(0x%X) EQ_ID(0x%X) EQ_ARCH(%s)",
              m_Owner->GetID(), (unsigned)(m_ID), m_Arch->Nickname.GetString());
    g_IdentifyEquipmentBuf[sizeof(g_IdentifyEquipmentBuf) - 1] = '\0';
    return g_IdentifyEquipmentBuf;
}

CInternalEquip::CInternalEquip(unsigned typeBits, CEqObj* ownerObj, unsigned short equipID,
                               Archetype::CEquipmentArchetype const* archObj, bool missionFlag)
    : CEquip(typeBits, ownerObj, equipID, archObj, missionFlag)
{
}

// Retail: 0x062949e0
CInternalEquip::CInternalEquip(CInternalEquip const& other)
    : CEquip(other)
{
}

// Retail: 0x0629f2f0
CInternalEquip::~CInternalEquip()
{
}

// Retail: 0x0629f300
bool CInternalEquip::GetEquipDesc(EquipDesc& desc) const
{
    bool result = CEquip::GetEquipDesc(desc);
    desc.MakeInternal();
    return result;
}

// Retail: 0x0629f320
CInternalEquip* __cdecl CInternalEquip::Cast(CEquip* equip)
{
    if (equip == nullptr || (equip->GetType() & INTERNAL_EQUIP_MASK) == 0)
        return nullptr;
    return static_cast<CInternalEquip*>(equip);
}

// Retail: 0x0629f320
CInternalEquip const* __cdecl CInternalEquip::Cast(CEquip const* equip)
{
    return Cast(const_cast<CEquip*>(equip));
}

CExternalEquip::CExternalEquip(unsigned typeBits, CEqObj* ownerObj, unsigned short equipID,
                               Archetype::CEquipmentArchetype const* archObj, bool missionFlag)
    : CEquip(typeBits, ownerObj, equipID, archObj, missionFlag)
{
    m_HardpointName.Clear();
    m_ConnectionIndex = -1;
}

// Retail: 0x06292800
CExternalEquip::CExternalEquip(CExternalEquip const& other)
    : CEquip(other)
    , m_HardpointName(other.m_HardpointName)
    , m_ConnectionIndex(other.m_ConnectionIndex)
{
}

// Retail: 0x0629ed10
CExternalEquip::~CExternalEquip()
{
}

// Retail: 0x0629ed30
bool CExternalEquip::GetEquipDesc(EquipDesc& desc) const
{
    bool result = CEquip::GetEquipDesc(desc);
    desc.SetHardpoint(m_HardpointName);
    return result;
}

// Retail: 0x0629ed60
bool CExternalEquip::IsDestroyed() const
{
    // An unconnected equip counts as destroyed.
    if (!IsConnected())
        return true;
    return m_Destroyed != 0;
}

// Retail: 0x0629ed80
bool CExternalEquip::IsConnected() const
{
    return GetParentConnector(false) != INVALID_ENGINE_INSTANCE;
}

// Retail: 0x0629eed0
long CExternalEquip::GetParentConnector(bool search) const
{
    // A search miss warns and returns the hit as FindHardpoint left it.
    if (!search)
        return m_ConnectionIndex;
    long hitInst = -1;
    if (FindHardpoint(m_Owner->GetIndex(), m_HardpointName.Value, hitInst))
        return hitInst;

    g_Fdump(FDUMP_WARNING,
          "%s(%d) : *** WARNING: CExternalEquip: Object (%s) missing hardpoint (%s) for item (%s)\n",
          g_CExternalEquipSource, 0x8e, m_Owner->GetArchetype()->Nickname.GetString(),
          m_HardpointName.Value, m_Arch->Nickname.GetString());
    return hitInst;
}

// Retail: 0x0629ef60
bool CExternalEquip::GetHardPointInfo(HardpointInfo& info) const
{
    // A flat lookup on the connector's archetype (no child recursion, unlike
    // FindHardpointOS). GetParentConnector is called twice; no null or handle tests.
    if (GetParentConnector(false) == INVALID_ENGINE_INSTANCE)
        return false;

    ArchetypeIndex handle = DALib::g_Engine->GetInstanceArchetype(GetParentConnector(false));

    NameKey key;
    key.Name = m_HardpointName.Value;
    key.CRC = DACOM_CRC::GetCRC32(m_HardpointName.Value);
    unsigned long hit = DALib::g_Hardpoint->GetHardpoint(handle, &key, &info);

    DALib::g_Engine->ReleaseHandle(handle);

    return hit != 0;
}

// Retail: 0x0629ee00
bool CExternalEquip::GetConnectionPosition(Vector* outPos, Matrix* outMatrix) const
{
    // The hardpoint through the connector's world transform; the matrix operand is the
    // transform's leading 3x3. The outputs are optional; no null tests on the engine, the
    // transform or the math engine.
    if (!IsConnected())
        return false;

    HardpointInfo buf;
    if (!GetHardPointInfo(buf))
        return false;

    Transform const* xformPtr = DALib::g_Engine->GetInstanceTransform(m_ConnectionIndex);

    if (outPos != nullptr)
    {
        Vector pos;
        Acquire3DMathEngine()->TransformXform(pos, *xformPtr, buf.Position);
        *outPos = pos;
    }

    if (outMatrix != nullptr)
    {
        Matrix rot;
        Acquire3DMathEngine()->MulMatrix(rot, xformPtr->rotation, buf.Orient);
        *outMatrix = rot;
    }

    return true;
}

// Retail: 0x0629efe0
bool CExternalEquip::GetVelocity(Vector& out) const
{
    // Always returns false, as in the original. No m_Owner null test.
    out.x = 0.0f;
    out.y = 0.0f;
    out.z = 0.0f;
    if (IsConnected())
        out = m_Owner->GetVelocity();
    return false;
}

// Retail: 0x0629f030
bool CExternalEquip::GetCenterOfMass(Vector& out) const
{
    // The connector's world position. Always returns false, as in the original.
    out.x = 0.0f;
    out.y = 0.0f;
    out.z = 0.0f;
    if (!IsConnected())
        return false;

    long const connIdx = GetParentConnector(false);
    const Vector* pos = DALib::g_Engine->GetInstancePosition(connIdx);
    out.x = pos->x;
    out.y = pos->y;
    out.z = pos->z;
    return false;
}

// Retail: 0x0629eda0
bool CExternalEquip::Connect(char const* hpName)
{
    m_HardpointName.Value = StringAlloc(hpName, false);
    m_ConnectionIndex = (int)(GetParentConnector(true));
    if (m_ConnectionIndex == INVALID_ENGINE_INSTANCE)
    {
        Disconnect();
        return false;
    }
    return true;
}

// Retail: 0x0629ede0
void CExternalEquip::Disconnect()
{
    m_ConnectionIndex = (int)(INVALID_ENGINE_INSTANCE);
}

// Retail: 0x0629edf0
void CExternalEquip::Destroy()
{
    CEquip::Destroy();
    Disconnect();
}

// Retail: 0x062927f0
CacheString CExternalEquip::GetParentHPName() const
{
    return m_HardpointName;
}

// Retail: 0x0629ed20
bool CExternalEquip::Update(float dt, unsigned flags)
{
    return CEquip::Update(dt, flags);
}

CExternalEquip* __cdecl CExternalEquip::Cast(CEquip* equip)
{
    if (equip == nullptr || (equip->GetType() & EXTERNAL_EQUIP_MASK) == 0)
        return nullptr;
    return static_cast<CExternalEquip*>(equip);
}

CExternalEquip const* __cdecl CExternalEquip::Cast(CEquip const* equip)
{
    return Cast(const_cast<CEquip*>(equip));
}

// The three ctors set TypeMask, IncludeDestroyed and State. The original leaves Current
// unset; here it starts at null (it is only read in states 1 and 3, after Traverse has set it).
// Retail: 0x0629b970
EquipTraverser::EquipTraverser()
{
    TypeMask = 0xFFFFFFFF;
    IncludeDestroyed = 0;
    State = STATE_START;
    Current = nullptr;
}

// Retail: 0x0629b990
EquipTraverser::EquipTraverser(int typeMaskValue)
{
    TypeMask = (unsigned)typeMaskValue;
    IncludeDestroyed = 0;
    State = STATE_START;
    Current = nullptr;
}

// Retail: 0x0629b9b0
EquipTraverser::EquipTraverser(int typeMaskValue, bool includeDestroyedValue)
{
    TypeMask = (unsigned)typeMaskValue;
    IncludeDestroyed = includeDestroyedValue ? 1 : 0;
    State = STATE_START;
    Current = nullptr;
}

// Retail: 0x06287200
void EquipTraverser::Restart()
{
    State = STATE_START;
}


EquipManager::EquipManager()
    : m_Owner(nullptr)
    , m_ExternalAllocator(0)
    , m_External(nullptr)
    , m_ExternalCount(0)
    , m_InternalAllocator(0)
    , m_Internal(nullptr)
    , m_InternalCount(0)
    , m_DecayingCargoCount(0)
{
    m_External = new std::list<CEquip*>();
    m_Internal = new std::list<CEquip*>();
}

// Retail: 0x06286fb0
EquipManager::EquipManager(EquipManager const& other)
    : m_Owner(other.m_Owner)
    , m_ExternalAllocator(other.m_ExternalAllocator)
    , m_External(new std::list<CEquip*>(*other.m_External))
    , m_ExternalCount(other.m_ExternalCount)
    , m_InternalAllocator(other.m_InternalAllocator)
    , m_Internal(new std::list<CEquip*>(*other.m_Internal))
    , m_InternalCount(other.m_InternalCount)
    , m_DecayingCargoCount(other.m_DecayingCargoCount)
{
}

// Retail: 0x062870d0
EquipManager& EquipManager::operator=(EquipManager const& other)
{
    // List assignment; the allocator bytes are not copied, and a self-assignment is a no-op.
    if (this == &other)
        return *this;

    m_Owner = other.m_Owner;
    *m_External = *other.m_External;
    m_ExternalCount = other.m_ExternalCount;
    *m_Internal = *other.m_Internal;
    m_InternalCount = other.m_InternalCount;
    m_DecayingCargoCount = other.m_DecayingCargoCount;
    return *this;
}

EquipManager::~EquipManager()
{
    Clear();
    delete m_External;
    m_External = nullptr;
    m_ExternalCount = 0;
    delete m_Internal;
    m_Internal = nullptr;
    m_InternalCount = 0;
}

bool EquipManager::Init(CEqObj* ownerObj)
{
    if (m_Owner == nullptr)
        m_Owner = ownerObj;
    return m_Owner != nullptr;
}

// Retail: 0x0629b210
bool EquipManager::AddNewEquipment(CEquip* equip)
{
    // No equip null test; a decaying cargo stack (NaN counts) bumps the decay count. Always
    // true.
    if ((equip->GetType() & INTERNAL_LIST_MASK) == 0)
    {
        m_External->push_back(equip);
        m_ExternalCount += 1;
    }
    else
    {
        m_Internal->push_back(equip);
        m_InternalCount += 1;
    }

    if (equip->GetType() == EQUIP_TYPE_CARGO &&
        static_cast<CECargo*>(equip)->GetDecayDamagePerSecond() != 0.0f)
        m_DecayingCargoCount += 1;
    return true;
}

// Retail: 0x0629b2b0
void EquipManager::Clear()
{
    // The static Clear(list&), internal list first.
    Clear(*m_Internal);
    m_InternalCount = 0;
    Clear(*m_External);
    m_ExternalCount = 0;
    m_DecayingCargoCount = 0;
}

// Retail: 0x0629b860
void __cdecl EquipManager::Clear(std::list<CEquip*>& list)
{
    // Null each slot and delete its equipment, then unlink every node.
    std::list<CEquip*>::iterator it = list.begin();
    for (; it != list.end(); ++it)
    {
        CEquip* equip = *it;
        *it = nullptr;
        delete equip;
    }
    list.clear();
}

// Retail: 0x0629b380
int EquipManager::CleanUp()
{
    // In the original the counts are the lists' own size fields; here they are kept separately
    // and adjusted after the removal.
    int internalRemoved = CleanUp(*m_Internal);
    int externalRemoved = CleanUp(*m_External);
    m_InternalCount -= (unsigned)(internalRemoved);
    m_ExternalCount -= (unsigned)(externalRemoved);
    return internalRemoved + externalRemoved;
}

// Retail: 0x0629b8c0
int EquipManager::CleanUp(std::list<CEquip*>& list)
{
    // Unlink, then delete, every deletable item.
    int removed = 0;
    std::list<CEquip*>::iterator it = list.begin();
    while (it != list.end())
    {
        CEquip* equip = *it;
        if (!equip->CanDelete())
        {
            ++it;
            continue;
        }
        if (equip->GetType() == EQUIP_TYPE_CARGO &&
            static_cast<CECargo*>(equip)->GetDecayDamagePerSecond() != 0.0f)
            m_DecayingCargoCount -= 1;
        it = list.erase(it);
        delete equip;
        ++removed;
    }
    return removed;
}

// Retail: 0x06286f90
int EquipManager::Size() const
{
    return (int)(m_InternalCount + m_ExternalCount);
}

// Retail: 0x06286fa0
bool EquipManager::HasDecayingCargo() const
{
    return m_DecayingCargoCount > 0;
}

// Retail: 0x0629b720
CEquip* EquipManager::FindFirst(unsigned typeMask)
{
    EquipTraverser walk((int)(typeMask));
    return Traverse(walk);
}

// Retail: 0x0629b430
CEquip const* EquipManager::Traverse(EquipTraverser& walk) const
{
    return const_cast<EquipManager*>(this)->Traverse(walk);
}

// Retail: 0x0629b530
CEquip const* EquipManager::ReverseTraverse(EquipTraverser& walk) const
{
    return const_cast<EquipManager*>(this)->ReverseTraverse(walk);
}

// Retail: 0x0629b720
CEquip const* EquipManager::FindFirst(unsigned typeMask) const
{
    // The original declares this const although Traverse is not.
    EquipTraverser walk((int)(typeMask));
    return const_cast<EquipManager*>(this)->Traverse(walk);
}

CEquip* EquipManager::Traverse(EquipTraverser& walk)
{
    if (m_ExternalCount == 0 && m_InternalCount == 0)
        return nullptr;

    for (;;)
    {
        switch (walk.State)
        {
        case EquipTraverser::STATE_START:
            if (m_ExternalCount == 0 || (walk.TypeMask & EXTERNAL_LIST_MASK) == 0)
            {
                walk.State = EquipTraverser::STATE_SECOND_LIST;
                walk.Current = nullptr;
                continue;
            }
            walk.State = EquipTraverser::STATE_EXTERNAL;
            walk.Current = nullptr;
            break;
        case EquipTraverser::STATE_EXTERNAL:
            break;
        case EquipTraverser::STATE_SECOND_LIST:
            if (m_InternalCount == 0 || (walk.TypeMask & INTERNAL_LIST_MASK) == 0)
            {
                walk.State = EquipTraverser::STATE_START;
                walk.Current = nullptr;
                return nullptr;
            }
            walk.State = EquipTraverser::STATE_INTERNAL;
            walk.Current = nullptr;
            break;
        case EquipTraverser::STATE_INTERNAL:
            break;
        default:
            // Returns without resetting the state, as in the original.
            return nullptr;
        }

        std::list<CEquip*>* list = (walk.State == EquipTraverser::STATE_EXTERNAL) ? m_External : m_Internal;
        CEquip* found = NextMatching(list, walk.Current, walk.TypeMask,
                                     walk.IncludeDestroyed != 0);
        if (found != nullptr)
        {
            walk.Current = found;
            return found;
        }

        if (walk.State == EquipTraverser::STATE_EXTERNAL)
        {
            walk.State = EquipTraverser::STATE_SECOND_LIST;
            walk.Current = nullptr;
            continue;
        }
        walk.State = EquipTraverser::STATE_START;
        walk.Current = nullptr;
        return nullptr;
    }
}

// Retail: 0x0629b540
CEquip* EquipManager::ReverseTraverse(EquipTraverser& walk)
{
    // The original returns null when either list is empty (OR, not Traverse's AND), so a
    // manager with one list never reverse-traverses. Here the test is Traverse's.
    if (m_ExternalCount == 0 && m_InternalCount == 0)
        return nullptr;

    for (;;)
    {
        switch (walk.State)
        {
        case EquipTraverser::STATE_START:
            if (m_InternalCount == 0 || (walk.TypeMask & INTERNAL_LIST_MASK) == 0)
            {
                walk.State = EquipTraverser::STATE_SECOND_LIST;
                walk.Current = nullptr;
                continue;
            }
            walk.State = EquipTraverser::STATE_INTERNAL;
            walk.Current = nullptr;
            break;
        case EquipTraverser::STATE_INTERNAL:
            break;
        case EquipTraverser::STATE_SECOND_LIST:
            if (m_ExternalCount == 0 || (walk.TypeMask & EXTERNAL_LIST_MASK) == 0)
            {
                walk.State = EquipTraverser::STATE_START;
                walk.Current = nullptr;
                return nullptr;
            }
            walk.State = EquipTraverser::STATE_EXTERNAL;
            walk.Current = nullptr;
            break;
        case EquipTraverser::STATE_EXTERNAL:
            break;
        default:
            // Returns without resetting the state, as in the original.
            return nullptr;
        }

        std::list<CEquip*>* list = (walk.State == EquipTraverser::STATE_INTERNAL) ? m_Internal : m_External;
        CEquip* found = PrevMatching(list, walk.Current, walk.TypeMask,
                                     walk.IncludeDestroyed != 0);
        if (found != nullptr)
        {
            walk.Current = found;
            return found;
        }

        if (walk.State == EquipTraverser::STATE_INTERNAL)
        {
            walk.State = EquipTraverser::STATE_SECOND_LIST;
            walk.Current = nullptr;
            continue;
        }
        walk.State = EquipTraverser::STATE_START;
        walk.Current = nullptr;
        return nullptr;
    }
}

// Retail: 0x0629b640
CExternalEquip* EquipManager::FindByHardpoint(CacheString const& hardpoint)
{
    // Neither casts nor null-checks the names.
    EquipTraverser walk((int)(EXTERNAL_EQUIP_MASK));
    for (;;)
    {
        CEquip* equip = Traverse(walk);
        if (equip == nullptr)
            return nullptr;
        CExternalEquip* ext = static_cast<CExternalEquip*>(equip);
        if (CallDacomStricmp(ext->GetParentHPName().Value, hardpoint.Value) == 0)
            return ext;
    }
}

// Retail: 0x0629b640
CExternalEquip const* EquipManager::FindByHardpoint(CacheString const& hardpoint) const
{
    return const_cast<EquipManager*>(this)->FindByHardpoint(hardpoint);
}

// Retail: 0x0629b6d0
CEquip* EquipManager::FindByID(unsigned short equipID)
{
    // External list first; no null test of the entries.
    std::list<CEquip*>::iterator it = m_External->begin();
    for (; it != m_External->end(); ++it)
    {
        if ((*it)->GetID() == equipID)
            return *it;
    }
    for (it = m_Internal->begin(); it != m_Internal->end(); ++it)
    {
        if ((*it)->GetID() == equipID)
            return *it;
    }
    return nullptr;
}

CEquip const* EquipManager::FindByID(unsigned short equipID) const
{
    return const_cast<EquipManager*>(this)->FindByID(equipID);
}

// Retail: 0x0629b3a0
unsigned short EquipManager::InstToSubObjID(long instance) const
{
    // The first attached equip whose instance tree holds instance.
    if (instance == -1)
        return SUBOBJ_ID_NONE;

    EquipTraverser walk((int)(ATTACHED_EQUIP_MASK));
    CEquip* equip = const_cast<EquipManager*>(this)->Traverse(walk);
    while (equip != nullptr)
    {
        if (static_cast<CAttachedEquip*>(equip)->IsInstOnEquip(instance))
            return equip->GetID();
        equip = const_cast<EquipManager*>(this)->Traverse(walk);
    }
    return SUBOBJ_ID_NONE;
}

// Retail: 0x0629b750
bool EquipManager::VerifyListSync(EquipDescList const& other) const
{
    // Phase 1: every desc in other must have a live matching equip.
    for (EquipDesc const& desc : other.GetItems())
    {
        CEquip const* equip = FindByID(desc.ID);
        if (equip == nullptr)
            return false;
        // No m_Arch null test.
        if (desc.ArchID != equip->EquipArch()->Nickname.ID)
            return false;
        // Unrounded against 0.001; NaN fails.
        double const healthDiff =
            fabs((double)desc.Health - equip->GetRelativeHealth());
        if (!(healthDiff < 0.001))
            return false;
        // Computes this stricmp but never checks its result, as in the original.
        CExternalEquip const* ext = CExternalEquip::Cast(const_cast<CEquip*>(equip));
        if (ext != nullptr)
            CallDacomStricmp(desc.Hardpoint.Value, ext->GetParentHPName().Value);
    }

    // Phase 2: every live equip that reports a GetEquipDesc() must appear somewhere in other.
    EquipTraverser walk((int)(0xFFFFFFFF));
    for (;;)
    {
        CEquip const* equip = const_cast<EquipManager*>(this)->Traverse(walk);
        if (equip == nullptr)
            return true;
        EquipDesc tempDesc;
        bool hasDesc = equip->GetEquipDesc(tempDesc);
        if (hasDesc && other.FindEquipmentItem(equip->GetID()) == nullptr)
            return false;
    }
}
