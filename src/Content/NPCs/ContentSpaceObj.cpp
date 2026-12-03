// Implementation of the space object base class declared in ContentSpaceObj.h.
//
// Retail: Content.dll, TU20 (06eb6c00-06eb7360).

#include "ContentSpaceObj.h"
#include "Core/ContentPlayerState.h"
#include "Universe/SystemInfo.h"
#include "Core/StaticIDs.h"   // TU20's 16 static-init thunks 06eb6c00-06eb6de0
#include "Server/Pub.h"
#include "Server/SpaceObjInfo.h"     // pub::SpaceObj::Destroy, DestroyType

// FUN_06eb7260. Nickname chars past [0] are left as they are.
CContentSpaceObjParams::CContentSpaceObjParams()
{
    m_Nickname.length = 0;
    m_Nickname.data[0] = '\0';
}

// FUN_06f28e10 (ICF-shared releasing-handle dtor) on +0.
CContentSpaceObjParams::~CContentSpaceObjParams()
{
    if (m_ReputationHandle != nullptr)
    {
        m_ReputationHandle->Release();
        m_ReputationHandle = nullptr;
    }
}

// Inlined in FUN_06f73680.
CContentSpaceObjParams::CContentSpaceObjParams(CContentSpaceObjParams const& other)
    : m_ReputationHandle(other.m_ReputationHandle)
    , m_Base(other.m_Base)
    , m_Nickname(other.m_Nickname)
    , m_System(other.m_System)
    , m_HitPoints(other.m_HitPoints)
{
    if (m_ReputationHandle != nullptr)
        m_ReputationHandle->AddRef();
}

// FUN_06eb7190. The attacker loop leaves each slot's padding unwritten.
CContentSpaceObj::CContentSpaceObj(CContentSpaceObjParams const* params)
    : m_SpaceObjID(0)
    , m_ReputationHandle(params->m_ReputationHandle)
    , m_Base(params->m_Base)
    , m_System(params->m_System)
    , m_Nickname(params->m_Nickname)
{
    for (int index = 0; index < 8; ++index)
    {
        SpaceObjAttacker& slot = m_Attackers[index];
        slot.victimID = 0;
        slot.hostility = 0.0f;
        slot.firstTime = 0.0f;
        slot.lastTime = 0.0f;
        slot.hostilityTime = 0.0f;
        slot.warned = 0;
        slot.provoked = 0;
    }
}

// FUN_06eb7230. m_ReputationHandle is not released here.
CContentSpaceObj::~CContentSpaceObj() = default;

// FUN_06eb6e00. Only the first match is sent and erased.
void CContentSpaceObj::SendPendingComm(unsigned int unused1, unsigned int key, unsigned int unused3)
{
    (void)unused1;
    (void)unused3;
    for (std::vector<SpaceObjPendingComm>::iterator it = m_PendingComms.begin();
         it != m_PendingComms.end(); ++it)
    {
        if (it->key != key)
            continue;

        // SendComm = FUN_06f72930.
        m_System->SendComm(m_SpaceObjID, it->targetID, it->textID, 0, 0, nullptr, 0.5f);
        m_PendingComms.erase(it);
        return;
    }
}

// FUN_06eb7070.
unsigned int CContentSpaceObj::GetAffiliation() const
{
    if (m_ReputationHandle != nullptr)
        return m_ReputationHandle->GetAffiliation();
    return 0xffffffff;
}

// FUN_06eb7080.
int CContentSpaceObj::GetReputation() const
{
    if (m_ReputationHandle != nullptr)
        return m_ReputationHandle->GetReputation();
    return -1;
}

// FUN_06eb7090.
void CContentSpaceObj::SetSystem(CSystemInfo* inSystem)
{
    m_System = inSystem;
}

// FUN_06eb70a0. GetLocation's status is ignored here and in the two getters below.
void CContentSpaceObj::GetPlacement(SpaceObjPlacement* out) const
{
    Vector position;
    Matrix orientation;
    pub::SpaceObj::GetLocation(m_SpaceObjID, position, orientation);
    out->m_Orientation = orientation;
    out->m_Position = position;
}

// FUN_06eb70f0.
void CContentSpaceObj::GetPosition(Vector* out) const
{
    Vector position;
    Matrix orientation;
    pub::SpaceObj::GetLocation(m_SpaceObjID, position, orientation);
    *out = position;
}

// FUN_06eb7130.
void CContentSpaceObj::GetOrientation(Matrix* out) const
{
    Vector position;
    Matrix orientation;
    pub::SpaceObj::GetLocation(m_SpaceObjID, position, orientation);
    *out = orientation;
}

// FUN_06eb7170 (status dropped).
void CContentSpaceObj::GetMotion(Vector& outLinear, Vector& outAngular) const
{
    pub::SpaceObj::GetMotion(m_SpaceObjID, outLinear, outAngular);
}

// FUN_06eb7280 (FLT_MAX = DAT_06fb4650). The last free slot wins over the oldest; x87:
// unordered times are skipped.
bool CContentSpaceObj::FindOrAllocAttacker(unsigned int victimID, SpaceObjAttacker** out)
{
    float minTime = 3.40282347e+38f;
    int oldestIndex = -1;
    int emptyIndex = -1;
    for (int index = 0; index < 8; ++index)
    {
        SpaceObjAttacker& slot = m_Attackers[index];
        if (slot.victimID == victimID)
        {
            *out = &slot;
            return true;
        }
        if (slot.victimID == 0)
            emptyIndex = index;
        if (minTime > slot.lastTime)
        {
            oldestIndex = index;
            minTime = slot.lastTime;
        }
    }

    int chosen = emptyIndex;
    if (chosen == -1)
        chosen = oldestIndex;
    SpaceObjAttacker* slot = &m_Attackers[0] + chosen;
    *out = slot;
    slot->victimID = 0;
    slot->hostility = 0.0f;
    slot->firstTime = 0.0f;
    slot->lastTime = 0.0f;
    slot->hostilityTime = 0.0f;
    slot->warned = 0;
    slot->provoked = 0;
    return true;
}

// FUN_06f34670 (result dropped).
void CContentSpaceObj::DestroySpaceObj()
{
    pub::SpaceObj::Destroy(m_SpaceObjID, DESTROY_VANISH);
}
