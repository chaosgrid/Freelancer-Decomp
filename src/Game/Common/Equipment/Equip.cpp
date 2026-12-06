// The equipment base classes: CEquip, CInternalEquip, CExternalEquip, CEquipTraverser and
// CEquipManager.
//
// CEquipManager owns the equipment list of an object and creates, finds and removes its members;
// CEquipTraverser walks it. The shared helpers of the Equipment files (namespace CmnCequip) are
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
#include "Common/IObjInspectImpl.h"    // EquipStatus, EquipStatusFlag* (CEquip::GetStatus)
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
    // The equipment type bits each list of CEquipManager holds (EQUIP_TYPE_LIGHT .. EQUIP_TYPE_ARMOR),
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

    // DAT_063fc198: CEquip::IdentifyEquipment's 0x40-byte result buffer.
    char g_IdentifyEquipmentBuf[0x40];

    // Deviation: retail keeps the list node in CEquipTraverser+0xc and steps node->next; the
    // port keeps the CEquip* and rescans from begin() past it -- the same element while the
    // list is unchanged between calls. If `After` was erased, retail steps through the freed
    // node; the port ends that list instead. The filters are retail's.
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

    // NextMatching back to front, for CEquipManager::ReverseTraverse (RVA 0x3b530 / 0x3b540).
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
    // Retail takes the archetype as const (PBU in every CE* constructor's mangling) and later
    // calls non-const members on it (load/Release/create_instance) through the same field.
    m_Arch = const_cast<Archetype::CEquipmentArchetype*>(archObj);
    m_Active = 0;
    m_Destroyed = 0;
    m_Mission = missionFlag ? 1 : 0;
    m_Type = typeBits;
    m_NotifyA = nullptr;
    m_NotifyB = nullptr;
}

CEquip::CEquip()
{
    // RVA 0x26d60. m_Destroyed (+0x11) is left untouched.
    m_Owner = nullptr;
    m_ID = SUBOBJ_ID_NONE;
    m_Arch = nullptr;
    m_Active = 0;
    m_Mission = 0;
    m_Type = 0;
    m_NotifyA = nullptr;
    m_NotifyB = nullptr;
}

CEquip::~CEquip()
{
}

void* CEquip::operator new(size_t size) noexcept
{
    // RVA 0x9d560: msvcrt malloc.
    return malloc(size);
}

void CEquip::operator delete(void* block)
{
    // RVA 0x9d570: msvcrt free.
    free(block);
}

// RVA 0x3afd0 (ICF-shared).
void CEquip::ConnectServerEquip(INotify* notifyParam)
{
    m_NotifyA = notifyParam;
}

// RVA 0xbd950 (ICF-shared).
void CEquip::ConnectClientEquip(INotify* notifyParam)
{
    m_NotifyB = notifyParam;
}

void CEquip::NotifyDisconnecting(INotify* notifyParam)
{
    // RVA 0x3afe0: clears the first matching sink only.
    if (m_NotifyA == notifyParam) {
        m_NotifyA = nullptr;
        return;
    }
    if (m_NotifyB == notifyParam) {
        m_NotifyB = nullptr;
    }
}

// RVA 0x3b010
void CEquip::Notify(INotify::Event code, void* param)
{
    if (m_NotifyA != nullptr)
        m_NotifyA->Notify(code, param);
    if (m_NotifyB != nullptr)
        m_NotifyB->Notify(code, param);
}

bool CEquip::IsActive() const
{
    return m_Active != 0;
}

bool CEquip::IsDestroyed() const
{
    return m_Destroyed != 0;
}

bool CEquip::IsFunctioning() const
{
    // FUN_06286d20. Vtable slot 4 is IsDisabled, not IsControllerEnabled: their base bodies
    // are ICF-folded (0629ba00), but CEThruster overrides only IsControllerEnabled, so the
    // wrong one makes every registered thruster "not functioning".
    if (IsActive()) {
        if (!IsDisabled() && !IsDestroyed())
            return true;
    }
    return false;
}

bool CEquip::Activate(bool on)
{
    // RVA 0x3aed0: notifies only on a real transition, before flipping bActive.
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

void CEquip::Destroy()
{
    // RVA 0x3af40
    m_Destroyed = 1;
    Notify(INotify::EQUIP_DESTROYING, (void*)(uintptr_t)m_ID);
}

float CEquip::GetMaxHitPoints() const
{
    // FUN_0629af70; no Arch null test.
    return m_Arch->m_HitPts;
}

void CEquip::SetHitPoints(float hit)
{
    // RVA 0x8d730 (an ICF-shared empty body).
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
    // RVA 0x3ba00
    return false;
}

bool CEquip::IsControllerEnabled() const
{
    return false;
}

bool CEquip::Update(float dt, unsigned flags)
{
    (void)dt;
    (void)flags;
    return !IsDestroyed();
}

float CEquip::GetHitPoints() const
{
    // RVA 0x3af80: a tail jump to the virtual GetMaxHitPoints; no destroyed check.
    return GetMaxHitPoints();
}

double CEquip::GetRelativeHealth() const
{
    // FUN_0629af90: the quotient is left unrounded in ST0; a NaN max divides.
    float const maxHit = GetMaxHitPoints();
    if (maxHit == 0.0f)
        return 0.0f;
    return (double)GetHitPoints() / (double)maxHit;
}

bool CEquip::IsTemporary() const
{
    return m_Mission != 0;
}

bool CEquip::CanDelete() const
{
    // RVA 0x3adc0: equipment on a solar can never be deleted.
    if (m_Owner != nullptr && IsObjectClass(m_Owner, CObject::CLASS_SOLAR))
        return false;
    return IsDestroyed();
}

bool CEquip::IsLootable() const
{
    // FUN_0629ade0: the archetype allows it (no Arch test) and it maps to a Good.
    if (m_Arch->m_Lootable)
        return Arch2Good(m_Arch->GetID()) != 0;
    return false;
}

void CEquip::GetStatus(EquipStatus& outStatus) const
{
    // FUN_0629ae80, in retail order.
    if (IsDestroyed())
        outStatus.flags |= EQUIP_STATUS_FLAG_DESTROYED;
    else
        outStatus.flags &= ~EQUIP_STATUS_FLAG_DESTROYED;

    if (IsActive())
        outStatus.flags |= EQUIP_STATUS_FLAG_ACTIVE;
    else
        outStatus.flags &= ~EQUIP_STATUS_FLAG_ACTIVE;

    if (IsDisabled())
        outStatus.flags |= EQUIP_STATUS_FLAG_DISABLED;
    else
        outStatus.flags &= ~EQUIP_STATUS_FLAG_DISABLED;
}

bool CEquip::GetConnectionPosition(Vector* outPos, Matrix* outMatrix) const
{
    // RVA 0xcc0c0
    (void)outPos;
    (void)outMatrix;
    return false;
}

void CEquip::NotifyArchGroupDestroyed(unsigned short subObjID)
{
    // RVA 0x8d730 (an ICF-shared empty body).
    (void)subObjID;
}

bool CEquip::GetEquipDesc(EquipDesc& desc) const
{
    // RVA 0x3ae10, in retail call order; no Arch null test. The setters share ICF-folded
    // bodies with unrelated classes (DamageList, CPlayerTradeOffer...); they are EquipDesc's own.
    if (IsDestroyed())
        return false;
    desc.SetID(m_ID);
    desc.SetStatus(GetRelativeHealth());
    desc.SetArchID(m_Arch->GetID());
    desc.m_Count = 1;
    desc.SetEquipped(true);
    desc.m_Mission = m_Mission;
    return true;
}

unsigned CEquip::GetType() const
{
    return m_Type;
}

unsigned short CEquip::GetID() const
{
    return m_ID;
}

Archetype::CEquipmentArchetype const* CEquip::EquipArch() const
{
    // RVA 0x3fb90
    return m_Arch;
}

CEqObj* CEquip::GetOwner() const
{
    // RVA 0x71ad0
    return m_Owner;
}

char const* CEquip::IdentifyEquipment() const
{
    // FUN_0629b040; no null guards. Deviation: retail's sprintf can overrun the 0x40-byte
    // buffer for a long nickname; the port truncates.
    g_IdentifyEquipmentBuf[0] = '\0';
    _snprintf(g_IdentifyEquipmentBuf, sizeof(g_IdentifyEquipmentBuf), "ID(0x%X) EQ_ID(0x%X) EQ_ARCH(%s)",
              m_Owner->GetID(), (unsigned)(m_ID), m_Arch->m_Nickname.GetString());
    g_IdentifyEquipmentBuf[sizeof(g_IdentifyEquipmentBuf) - 1] = '\0';
    return g_IdentifyEquipmentBuf;
}

CInternalEquip::CInternalEquip(unsigned typeBits, CEqObj* ownerObj, unsigned short equipID,
                               Archetype::CEquipmentArchetype const* archObj, bool missionFlag)
    : CEquip(typeBits, ownerObj, equipID, archObj, missionFlag)
{
}

CInternalEquip::CInternalEquip(CInternalEquip const& other)
    : CEquip(other)
{
}

CInternalEquip::~CInternalEquip()
{
}

bool CInternalEquip::GetEquipDesc(EquipDesc& desc) const
{
    // RVA 0x3f300
    bool result = CEquip::GetEquipDesc(desc);
    desc.MakeInternal();
    return result;
}

CInternalEquip* __cdecl CInternalEquip::Cast(CEquip* equip)
{
    // RVA 0x3f320
    if (equip == nullptr || (equip->GetType() & INTERNAL_EQUIP_MASK) == 0)
        return nullptr;
    return static_cast<CInternalEquip*>(equip);
}

CInternalEquip const* __cdecl CInternalEquip::Cast(CEquip const* equip)
{
    // Retail folds the const overload onto the same body as the non-const one.
    return Cast(const_cast<CEquip*>(equip));
}

CExternalEquip::CExternalEquip(unsigned typeBits, CEqObj* ownerObj, unsigned short equipID,
                               Archetype::CEquipmentArchetype const* archObj, bool missionFlag)
    : CEquip(typeBits, ownerObj, equipID, archObj, missionFlag)
{
    m_HardpointName.Clear();
    m_ConnectionIndex = -1;
}

CExternalEquip::CExternalEquip(CExternalEquip const& other)
    : CEquip(other)
    , m_HardpointName(other.m_HardpointName)
    , m_ConnectionIndex(other.m_ConnectionIndex)
{
    // RVA 0x32800
}

CExternalEquip::~CExternalEquip()
{
}

bool CExternalEquip::GetEquipDesc(EquipDesc& desc) const
{
    // RVA 0x3ed30
    bool result = CEquip::GetEquipDesc(desc);
    desc.SetHardpoint(m_HardpointName);
    return result;
}

bool CExternalEquip::IsDestroyed() const
{
    // RVA 0x3ed60: an unconnected equip counts as destroyed.
    if (!IsConnected())
        return true;
    return m_Destroyed != 0;
}

bool CExternalEquip::IsConnected() const
{
    // RVA 0x3ed80
    return GetParentConnector(false) != INVALID_ENGINE_INSTANCE;
}

long CExternalEquip::GetParentConnector(bool search) const
{
    // FUN_0629eed0: a search miss warns and returns the hit as FindHardpoint left it.
    if (!search)
        return m_ConnectionIndex;
    long hitInst = -1;
    if (FindHardpoint(m_Owner->GetIndex(), m_HardpointName.m_Value, hitInst))
        return hitInst;

    g_Fdump(FDUMP_WARNING,
          "%s(%d) : *** WARNING: CExternalEquip: Object (%s) missing hardpoint (%s) for item (%s)\n",
          g_CExternalEquipSource, 0x8e, m_Owner->GetArchetype()->m_Nickname.GetString(),
          m_HardpointName.m_Value, m_Arch->m_Nickname.GetString());
    return hitInst;
}

bool CExternalEquip::GetHardPointInfo(HardpointInfo& info) const
{
    // FUN_0629ef60: a flat lookup on the connector's archetype (no child recursion, unlike
    // FindHardpoint_OS). GetParentConnector is called twice; no null or handle tests.
    if (GetParentConnector(false) == INVALID_ENGINE_INSTANCE)
        return false;

    ArchetypeIndex handle = DALib::g_Engine->GetInstanceArchetype(GetParentConnector(false));

    NameKey key;
    key.name = m_HardpointName.m_Value;
    key.crc = DACOM_CRC::GetCRC32(m_HardpointName.m_Value);
    unsigned long hit = DALib::g_Hardpoint->GetHardpoint(handle, &key, &info);

    DALib::g_Engine->ReleaseHandle(handle);

    return hit != 0;
}

bool CExternalEquip::GetConnectionPosition(Vector* outPos, Matrix* outMatrix) const
{
    // FUN_0629ee00. The
    // hardpoint through the connector's world transform; the matrix operand is the transform's
    // leading 3x3. The outputs are optional; no null tests on the engine, the transform or the
    // math engine (DAT_063fc23c).
    if (!IsConnected())
        return false;

    HardpointInfo buf;
    if (!GetHardPointInfo(buf))
        return false;

    Transform const* xformPtr = DALib::g_Engine->GetInstanceTransform(m_ConnectionIndex);

    if (outPos != nullptr)
    {
        Vector pos;
        Acquire3DMathEngine()->TransformXform(pos, *xformPtr, buf.position);
        *outPos = pos;
    }

    if (outMatrix != nullptr)
    {
        Matrix rot;
        Acquire3DMathEngine()->MulMatrix(rot, xformPtr->rotation, buf.orient);
        *outMatrix = rot;
    }

    return true;
}

bool CExternalEquip::GetVelocity(Vector& out) const
{
    // FUN_0629efe0. Retail quirk: always returns false. No Owner null test.
    out.x = 0.0f;
    out.y = 0.0f;
    out.z = 0.0f;
    if (IsConnected())
        out = m_Owner->GetVelocity();
    return false;
}

bool CExternalEquip::GetCenterOfMass(Vector& out) const
{
    // FUN_0629f030: the connector's world position. Retail quirk: always returns false.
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

bool CExternalEquip::Connect(char const* hpName)
{
    // RVA 0x3eda0
    m_HardpointName.m_Value = StringAlloc(hpName, false);
    m_ConnectionIndex = (int)(GetParentConnector(true));
    if (m_ConnectionIndex == INVALID_ENGINE_INSTANCE)
    {
        Disconnect();
        return false;
    }
    return true;
}

void CExternalEquip::Disconnect()
{
    m_ConnectionIndex = (int)(INVALID_ENGINE_INSTANCE);
}

void CExternalEquip::Destroy()
{
    CEquip::Destroy();
    Disconnect();
}

CacheString CExternalEquip::GetParentHPName() const
{
    // RVA 0x327f0
    return m_HardpointName;
}

bool CExternalEquip::Update(float dt, unsigned flags)
{
    // RVA 0x3ed20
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
    // Retail folds the const overload onto the same body as the non-const one.
    return Cast(const_cast<CEquip*>(equip));
}

// The three ctors (0629b970 / 0629b990 / 0629b9b0) write +0, byte +4 and +8 only. Retail
// leaves +0xc unwritten; the port zeroes Current (it is only read in states 1 and 3, after
// Traverse has set it).
EquipTraverser::EquipTraverser()
{
    m_TypeMask = 0xFFFFFFFF;
    m_IncludeDestroyed = 0;
    m_State = STATE_START;
    m_Current = nullptr;
}

EquipTraverser::EquipTraverser(int typeMaskValue)
{
    m_TypeMask = (unsigned)typeMaskValue;
    m_IncludeDestroyed = 0;
    m_State = STATE_START;
    m_Current = nullptr;
}

EquipTraverser::EquipTraverser(int typeMaskValue, bool includeDestroyedValue)
{
    m_TypeMask = (unsigned)typeMaskValue;
    m_IncludeDestroyed = includeDestroyedValue ? 1 : 0;
    m_State = STATE_START;
    m_Current = nullptr;
}

void EquipTraverser::Restart()
{
    m_State = STATE_START;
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

EquipManager& EquipManager::operator=(EquipManager const& other)
{
    // RVA 0x270d0: VC6 list assignment (std::list::operator= here); the allocator bytes are not
    // copied, and a self-assignment is a no-op.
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

bool EquipManager::AddNewEquipment(CEquip* equip)
{
    // FUN_0629b210: no Equip null test; a decaying cargo stack (NaN counts) bumps the decay
    // count. Always true.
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

void EquipManager::Clear()
{
    // RVA 0x3b2b0: the static Clear(list&) inlined, internal list first.
    Clear(*m_Internal);
    m_InternalCount = 0;
    Clear(*m_External);
    m_ExternalCount = 0;
    m_DecayingCargoCount = 0;
}

void __cdecl EquipManager::Clear(std::list<CEquip*>& list)
{
    // RVA 0x3b860: null each slot and delete its equipment, then unlink every node.
    std::list<CEquip*>::iterator it = list.begin();
    for (; it != list.end(); ++it)
    {
        CEquip* equip = *it;
        *it = nullptr;
        delete equip;
    }
    list.clear();
}

int EquipManager::CleanUp()
{
    // RVA 0x3b380. In retail the counts are the lists' own size fields; the port keeps them
    // separate and adjusts them here.
    int internalRemoved = CleanUp(*m_Internal);
    int externalRemoved = CleanUp(*m_External);
    m_InternalCount -= (unsigned)(internalRemoved);
    m_ExternalCount -= (unsigned)(externalRemoved);
    return internalRemoved + externalRemoved;
}

int EquipManager::CleanUp(std::list<CEquip*>& list)
{
    // RVA 0x3b8c0: unlink, then delete, every deletable item.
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

int EquipManager::Size() const
{
    return (int)(m_InternalCount + m_ExternalCount);
}

bool EquipManager::HasDecayingCargo() const
{
    // RVA 0x26fa0
    return m_DecayingCargoCount > 0;
}

CEquip* EquipManager::FindFirst(unsigned typeMask)
{
    // RVA 0x3b720 (both overloads).
    EquipTraverser walk((int)(typeMask));
    return Traverse(walk);
}

CEquip const* EquipManager::Traverse(EquipTraverser& walk) const
{
    // RVA 0x3b430
    return const_cast<EquipManager*>(this)->Traverse(walk);
}

CEquip const* EquipManager::ReverseTraverse(EquipTraverser& walk) const
{
    // RVA 0x3b530
    return const_cast<EquipManager*>(this)->ReverseTraverse(walk);
}

CEquip const* EquipManager::FindFirst(unsigned typeMask) const
{
    // Retail declares this const although Traverse is not.
    EquipTraverser walk((int)(typeMask));
    return const_cast<EquipManager*>(this)->Traverse(walk);
}

CEquip* EquipManager::Traverse(EquipTraverser& walk)
{
    if (m_ExternalCount == 0 && m_InternalCount == 0)
        return nullptr;

    for (;;)
    {
        switch (walk.m_State)
        {
        case EquipTraverser::STATE_START:
            if (m_ExternalCount == 0 || (walk.m_TypeMask & EXTERNAL_LIST_MASK) == 0)
            {
                walk.m_State = EquipTraverser::STATE_SECOND_LIST;
                walk.m_Current = nullptr;
                continue;
            }
            walk.m_State = EquipTraverser::STATE_EXTERNAL;
            walk.m_Current = nullptr;
            break;
        case EquipTraverser::STATE_EXTERNAL:
            break;
        case EquipTraverser::STATE_SECOND_LIST:
            if (m_InternalCount == 0 || (walk.m_TypeMask & INTERNAL_LIST_MASK) == 0)
            {
                walk.m_State = EquipTraverser::STATE_START;
                walk.m_Current = nullptr;
                return nullptr;
            }
            walk.m_State = EquipTraverser::STATE_INTERNAL;
            walk.m_Current = nullptr;
            break;
        case EquipTraverser::STATE_INTERNAL:
            break;
        default:
            // Retail returns without resetting the state.
            return nullptr;
        }

        std::list<CEquip*>* list = (walk.m_State == EquipTraverser::STATE_EXTERNAL) ? m_External : m_Internal;
        CEquip* found = NextMatching(list, walk.m_Current, walk.m_TypeMask,
                                     walk.m_IncludeDestroyed != 0);
        if (found != nullptr)
        {
            walk.m_Current = found;
            return found;
        }

        if (walk.m_State == EquipTraverser::STATE_EXTERNAL)
        {
            walk.m_State = EquipTraverser::STATE_SECOND_LIST;
            walk.m_Current = nullptr;
            continue;
        }
        walk.m_State = EquipTraverser::STATE_START;
        walk.m_Current = nullptr;
        return nullptr;
    }
}

CEquip* EquipManager::ReverseTraverse(EquipTraverser& walk)
{
    // Retail (RVA 0x3b540) returns null when either list is empty (OR, not Traverse's AND), so a
    // manager with one list never reverse-traverses. The port uses Traverse's test.
    if (m_ExternalCount == 0 && m_InternalCount == 0)
        return nullptr;

    for (;;)
    {
        switch (walk.m_State)
        {
        case EquipTraverser::STATE_START:
            if (m_InternalCount == 0 || (walk.m_TypeMask & INTERNAL_LIST_MASK) == 0)
            {
                walk.m_State = EquipTraverser::STATE_SECOND_LIST;
                walk.m_Current = nullptr;
                continue;
            }
            walk.m_State = EquipTraverser::STATE_INTERNAL;
            walk.m_Current = nullptr;
            break;
        case EquipTraverser::STATE_INTERNAL:
            break;
        case EquipTraverser::STATE_SECOND_LIST:
            if (m_ExternalCount == 0 || (walk.m_TypeMask & EXTERNAL_LIST_MASK) == 0)
            {
                walk.m_State = EquipTraverser::STATE_START;
                walk.m_Current = nullptr;
                return nullptr;
            }
            walk.m_State = EquipTraverser::STATE_EXTERNAL;
            walk.m_Current = nullptr;
            break;
        case EquipTraverser::STATE_EXTERNAL:
            break;
        default:
            // Retail returns without resetting the state.
            return nullptr;
        }

        std::list<CEquip*>* list = (walk.m_State == EquipTraverser::STATE_INTERNAL) ? m_Internal : m_External;
        CEquip* found = PrevMatching(list, walk.m_Current, walk.m_TypeMask,
                                     walk.m_IncludeDestroyed != 0);
        if (found != nullptr)
        {
            walk.m_Current = found;
            return found;
        }

        if (walk.m_State == EquipTraverser::STATE_INTERNAL)
        {
            walk.m_State = EquipTraverser::STATE_SECOND_LIST;
            walk.m_Current = nullptr;
            continue;
        }
        walk.m_State = EquipTraverser::STATE_START;
        walk.m_Current = nullptr;
        return nullptr;
    }
}

CExternalEquip* EquipManager::FindByHardpoint(CacheString const& hardpoint)
{
    // RVA 0x3b640. Retail neither casts nor null-checks the names.
    EquipTraverser walk((int)(EXTERNAL_EQUIP_MASK));
    for (;;)
    {
        CEquip* equip = Traverse(walk);
        if (equip == nullptr)
            return nullptr;
        CExternalEquip* ext = static_cast<CExternalEquip*>(equip);
        if (CallDacomStricmp(ext->GetParentHPName().m_Value, hardpoint.m_Value) == 0)
            return ext;
    }
}

CExternalEquip const* EquipManager::FindByHardpoint(CacheString const& hardpoint) const
{
    // RVA 0x3b640 (shared).
    return const_cast<EquipManager*>(this)->FindByHardpoint(hardpoint);
}

CEquip* EquipManager::FindByID(unsigned short equipID)
{
    // FUN_0629b6d0: external list first; no null test of the payloads.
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
    // RVA 0x3b6c0
    return const_cast<EquipManager*>(this)->FindByID(equipID);
}

unsigned short EquipManager::InstToSubObjID(long instance) const
{
    // FUN_0629b3a0: the first attached equip whose instance tree holds Instance.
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

bool EquipManager::VerifyListSync(EquipDescList const& other) const
{
    // RVA 0x3b750, phase 1: every desc in Other must have a live matching equip.
    for (EquipDesc const& desc : other.GetItems())
    {
        CEquip const* equip = FindByID(desc.m_ID);
        if (equip == nullptr)
            return false;
        // No Arch null test.
        if (desc.m_ArchID != equip->EquipArch()->m_Nickname.m_ID)
            return false;
        // Unrounded against 0.001 (DAT_0639c9f0); NaN fails.
        double const healthDiff =
            fabs((double)desc.m_Health - equip->GetRelativeHealth());
        if (!(healthDiff < 0.001))
            return false;
        // Retail computes this stricmp but never checks its result -- reproduced verbatim.
        CExternalEquip const* ext = CExternalEquip::Cast(const_cast<CEquip*>(equip));
        if (ext != nullptr)
            CallDacomStricmp(desc.m_Hardpoint, ext->GetParentHPName().m_Value);
    }

    // Phase 2: every live equip that reports a GetEquipDesc() must appear somewhere in Other.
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
