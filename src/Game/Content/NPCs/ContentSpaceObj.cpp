// Implementation of the space object base class declared in ContentSpaceObj.h.
//
// Retail: Content.dll.

#include "ContentSpaceObj.h"
#include "Core/ContentPlayerState.h"
#include "Universe/SystemInfo.h"
#include "Core/StaticIDs.h"   // TU20's 16 static-init thunks 06eb6c00-06eb6de0
#include "Server/Pub.h"
#include "Server/SpaceObjInfo.h"     // pub::SpaceObj::Destroy, DestroyType

// Nickname chars past [0] are left as they are.
// Retail: 0x06eb7260
CContentSpaceObjParams::CContentSpaceObjParams()
{
    Nickname.Clear();
}

// FUN_06f28e10 (ICF-shared releasing-handle dtor) on +0.
CContentSpaceObjParams::~CContentSpaceObjParams()
{
    if (ReputationHandle != nullptr)
    {
        ReputationHandle->Release();
        ReputationHandle = nullptr;
    }
}

// Inlined in FUN_06f73680.
CContentSpaceObjParams::CContentSpaceObjParams(CContentSpaceObjParams const& other)
    : ReputationHandle(other.ReputationHandle)
    , Base(other.Base)
    , Nickname(other.Nickname)
    , System(other.System)
    , HitPoints(other.HitPoints)
{
    if (ReputationHandle != nullptr)
        ReputationHandle->AddRef();
}

// The attacker loop leaves each slot's padding unwritten.
// Retail: 0x06eb7190
CContentSpaceObj::CContentSpaceObj(CContentSpaceObjParams const* params)
    : SpaceObjID(0)
    , ReputationHandle(params->ReputationHandle)
    , Base(params->Base)
    , System(params->System)
    , Nickname(params->Nickname)
{
    for (int index = 0; index < 8; ++index)
    {
        SpaceObjAttacker& slot = Attackers[index];
        slot.VictimID = 0;
        slot.Hostility = 0.0f;
        slot.FirstTime = 0.0f;
        slot.LastTime = 0.0f;
        slot.HostilityTime = 0.0f;
        slot.Warned = 0;
        slot.Provoked = 0;
    }
}

// FUN_06eb7230. ReputationHandle is not released here.
CContentSpaceObj::~CContentSpaceObj() = default;

// Only the first match is sent and erased.
// Retail: 0x06eb6e00
void CContentSpaceObj::SendPendingComm(unsigned int unused1, unsigned int key, unsigned int unused3)
{
    (void)unused1;
    (void)unused3;
    for (std::vector<SpaceObjPendingComm>::iterator it = PendingComms.begin();
         it != PendingComms.end(); ++it)
    {
        if (it->Key != key)
            continue;

        // SendComm = FUN_06f72930.
        System->SendComm(SpaceObjID, it->TargetID, it->TextID, 0, 0, nullptr, 0.5f);
        PendingComms.erase(it);
        return;
    }
}

// Retail: 0x06eb7070
unsigned int CContentSpaceObj::GetAffiliation() const
{
    if (ReputationHandle != nullptr)
        return ReputationHandle->GetAffiliation();
    return 0xffffffff;
}

// Retail: 0x06eb7080
int CContentSpaceObj::GetReputation() const
{
    if (ReputationHandle != nullptr)
        return ReputationHandle->GetReputation();
    return -1;
}

// Retail: 0x06eb7090
void CContentSpaceObj::SetSystem(CSystemInfo* inSystem)
{
    System = inSystem;
}

// GetLocation's status is ignored here and in the two getters below.
// Retail: 0x06eb70a0
void CContentSpaceObj::GetPlacement(SpaceObjPlacement* out) const
{
    Vector position;
    Matrix orientation;
    pub::SpaceObj::GetLocation(SpaceObjID, position, orientation);
    out->Orientation = orientation;
    out->Position = position;
}

// Retail: 0x06eb70f0
void CContentSpaceObj::GetPosition(Vector* out) const
{
    Vector position;
    Matrix orientation;
    pub::SpaceObj::GetLocation(SpaceObjID, position, orientation);
    *out = position;
}

// Retail: 0x06eb7130
void CContentSpaceObj::GetOrientation(Matrix* out) const
{
    Vector position;
    Matrix orientation;
    pub::SpaceObj::GetLocation(SpaceObjID, position, orientation);
    *out = orientation;
}

// FUN_06eb7170 (status dropped).
void CContentSpaceObj::GetMotion(Vector& outLinear, Vector& outAngular) const
{
    pub::SpaceObj::GetMotion(SpaceObjID, outLinear, outAngular);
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
        SpaceObjAttacker& slot = Attackers[index];
        if (slot.VictimID == victimID)
        {
            *out = &slot;
            return true;
        }
        if (slot.VictimID == 0)
            emptyIndex = index;
        if (minTime > slot.LastTime)
        {
            oldestIndex = index;
            minTime = slot.LastTime;
        }
    }

    int chosen = emptyIndex;
    if (chosen == -1)
        chosen = oldestIndex;
    SpaceObjAttacker* slot = &Attackers[0] + chosen;
    *out = slot;
    slot->VictimID = 0;
    slot->Hostility = 0.0f;
    slot->FirstTime = 0.0f;
    slot->LastTime = 0.0f;
    slot->HostilityTime = 0.0f;
    slot->Warned = 0;
    slot->Provoked = 0;
    return true;
}

// FUN_06f34670 (result dropped).
void CContentSpaceObj::DestroySpaceObj()
{
    pub::SpaceObj::Destroy(SpaceObjID, DESTROY_VANISH);
}
