// TargetManager, the AI's target arbiter: it selects the attack target from the candidates,
// handles forced targets and attack orders, and answers scan queries.
//
// It is embedded in SystemManager at +0x142C. Only submit_forced_target, remove_forced_target
// and set_player_enemy_clamp are exported. The class is declared in common_iface.h.
//
// Retail: Common.dll, class TargetManager (062ed570..062eec50).

#include "Common/IObjInspectImpl.h"         // TargetManager, IBehaviorManager, IObjRW, ObjInspectOf
#include "Common/SystemManager.h" // SystemManager
#include "Common/AISteer.h"       // AITarget, ClampedDot3, AITarget::GetCachedRange, GetIfacePositionOrZero
#include "AISteerInternal.h" // CmnAiSteer::InlineFastLength (retail's inlined x87 fast length)
#include "Port/BitCast.h"  // BitCast
#include "AI/common_aitargetlist.h"  // SystemManagerTimerTable::BuildAITargetList / GetAITargetList / SystemManagerTimerTable::ResetAITargetList
#include "Common/PathfindManager.h"      // PathfindManager user-zone probes (FUN_062ddcd0 / FUN_062db830)
#include "Common/Object.h"       // CShip::get_targeted_enemy_count / get_formation_followers
#include "Common/IObjDB.h"        // IObjDB -- TargetManager::GetScanResponse's FindByID call
#include "Common/CmnMisc.h"          // FastInvSqrt, SUBOBJ_ID_NONE
#include "Common/Universe.h"      // Universe::ISystem::Slot08, Geometry::Sphere
#include "Port/OptionalFixes.h"       // FL_FIX_NPC_ATTACK_CANDIDATE_SKIP

#include <cstdlib>
#include <cstring>

// ============================================================================
// FUN_062ed780 (UpdateAttackTargetOverride) cluster -- sibling callees
// ============================================================================
//
// The receiver of this cluster is SystemManager+0x142C, i.e. SystemManager::Targeting: callers
// pass `*(IBehaviorManager+0x08) + 0x142C`. Its +4 is the SystemManager, whose +4 is the owning
// IBehaviorManager (two hops reach IBehaviorManager::get_current_directive and m_ContentCbPtr at
// +0x110). There is no separate "IUStateGraph" class: every field this cluster touches is a
// SystemManager field (+0x34 AI target list, +0x1364 m_FormationLeaders, +0x14FC the
// owner's AITarget, +0x1580 ExternalIface, +0x1584 m_PersonalityData).

// FUN_062ee240 (fastcall). Severity vector -> the first tier of .rdata DAT_063a0818
// ({0,0,0}, {1,0,0}, {2,1,1}) that dominates it component-wise, or 3. Tier meanings are not
// recovered. Only caller: TargetManager::UpdateAttackTargetOverride.
static int ClassifyZoneLevelTier(int const* severity)
{
    static int const TIERS[3][3] = { { 0, 0, 0 }, { 1, 0, 0 }, { 2, 1, 1 } };

    for (int tier = 0; tier < 3; ++tier)
    {
        bool dominates = true;
        for (int i = 0; i < 3; ++i)
        {
            if (TIERS[tier][i] < severity[i])
            {
                dominates = false;
            }
        }
        if (dominates)
        {
            return tier;
        }
    }
    return 3;
}

// FUN_062ed670, thiscall (probeSrc, out3). Zone properties of a 20.0f sphere around probeSrc
// (the same query PathfindManager::Update makes). Bit 0x40000 fails (returns 0, out3
// untouched); otherwise out3 = {level from bits 0x1/0x2/0x4, level from 0x8/0x10/0x20,
// bit 0x8000 (Ghidra's `(char)(x>>8) < 0`)} and 1.
int CTargetManager::QueryZonePropertyLevels(IObjInspect const* probeSrc, int* out3)
{
    Vector const& pos = probeSrc->GetPosition();

    Universe::ISystem const* const system = m_Owner->m_ObjectDB->GetZoneDB();

    Geometry::Sphere probe;
    probe.center = pos;
    probe.radius = 20.0f;

    unsigned const mask = system->GetSphereProperties(&probe);

    if ((mask & Universe::ZONE_PROP_DAMAGE) != 0)
    {
        return 0;
    }

    out3[0] = 0;
    out3[1] = 0;
    out3[2] = 0;
    if (mask & 1) out3[0] = 1;
    if (mask & 2) out3[0] = 2;
    if (mask & 4) out3[0] = 3;
    if (mask & 8) out3[1] = 1;
    if (mask & 0x10) out3[1] = 2;
    if (mask & 0x20) out3[1] = 3;
    if (mask & Universe::ZONE_PROP_NEBULA) out3[2] = 1;
    return 1;
}

// FUN_062ee280, thiscall, RET 4 (retail name not exported). Callers: ScanAutoTurretTargets
// (0 or 2) and four sites in UpdateAttackTargetOverride. No-op when m_AttackState (+0x08)
// already equals NewState; otherwise stores it and, when the owning IBehaviorManager has a
// content callback (+0x110), reports combat_state_notification: state 0 -> (0, owner id,
// owner's target id or 0), 1 -> (2, owner id, 0), 2 -> (4, owner id, 0); other states only
// store. State 0 also refreshes m_AnchorPosition (+0x3C), callback or not. The owner object is
// resolved with no null guard, as in retail.
void CTargetManager::SetAttackState(int newState)
{
    if (m_AttackState == newState)
    {
        return;
    }

    SystemManager* const sys = m_Owner;
    m_AttackState = newState;
    pub::AI::CContentCallback* const listener = sys->m_Owner->m_ContentCbPtr;

    switch (newState)
    {
    case ATTACK_STATE_ENGAGED:
    {
        if (listener != nullptr)
        {
            unsigned int targetID = 0;
            IObjRW* target = nullptr;
            WatchedObject(sys->m_Watcher)->GetTarget(target);
            if (target != nullptr)
            {
                targetID = target->GetID();
            }

            // The owner is re-resolved here.
            unsigned int const ownerID = WatchedObject(sys->m_Watcher)->GetID();
            listener->CombatStateNotification(pub::AI::CContentCallback::CSN_ENGAGE, ownerID, targetID);
        }

        // Slot 4 (get_orientation) is the /OPT:ICF fold of get_transform; retail reads the
        // Translation at +0x24 of its result.
        Transform const& xform = (Transform const&)sys->m_SelfTarget.m_Iface->GetOrientation();
        m_AnchorPosition = xform.translation;
        break;
    }
    case ATTACK_STATE_NO_ENGAGE:
        if (listener != nullptr)
        {
            unsigned int const ownerID = WatchedObject(sys->m_Watcher)->GetID();
            listener->CombatStateNotification(pub::AI::CContentCallback::CSN_NO_ENGAGE, ownerID, 0);
        }
        break;
    case ATTACK_STATE_COMBAT_OVER:
        if (listener != nullptr)
        {
            unsigned int const ownerID = WatchedObject(sys->m_Watcher)->GetID();
            listener->CombatStateNotification(pub::AI::CContentCallback::CSN_COMBAT_OVER, ownerID, 0);
        }
        break;
    default:
        break;
    }
}

// FUN_062e77e0 is SystemManagerTimerTable::ResetAITargetList (common_aitargetlist.cpp); FUN_062ee390 is
// TargetManager::GetHostilePowerRatio (below).

// TargetManager's two enemy-count clamp bounds, .data dwords initialised to 2. Written only by
// set_player_enemy_clamp; read only by FUN_062ee600 below.
namespace
{
    int g_TargetManagerEnemyClampMin = 2; // DAT_063ec754
    int g_TargetManagerEnemyClampMax = 2; // DAT_063ec758
}

void CTargetManager::SetPlayerEnemyClamp(int minClamp, int maxClamp)
{
    // FUN_062ee5e0; `this` is not touched.
    g_TargetManagerEnemyClampMin = minClamp;
    g_TargetManagerEnemyClampMax = maxClamp;
}

int CTargetManager::SubmitForcedTarget(unsigned int targetID)
{
    // FUN_062eec10
    int const count = m_NumForcedTargets;
    if (count >= MAX_FORCED_TARGETS)
        return 0;
    for (int index = 0; index < count; ++index)
    {
        if (m_ForcedTargets[index] == targetID)
            return 0;
    }
    m_ForcedTargets[count] = targetID;
    ++m_NumForcedTargets;
    return 1;
}

int CTargetManager::RemoveForcedTarget(unsigned int targetID)
{
    // FUN_062eec50; the shift loop re-reads the count each pass.
    int const count = m_NumForcedTargets;
    int index = 0;
    for (; index < count; ++index)
    {
        if (m_ForcedTargets[index] == targetID)
            break;
    }
    if (index >= count)
        return 0;
    for (int move = index; move < m_NumForcedTargets - 1; ++move)
        m_ForcedTargets[move] = m_ForcedTargets[move + 1];
    --m_NumForcedTargets;
    return 1;
}

CTargetManager::CTargetManager()
{
    // FUN_062ed570. Only these are written; Owner, m_AttackState, m_AggressionRatio,
    // m_SubtargetDistanceSq, m_NumForcedTargets, m_ForcedTargets, m_AnchorPosition, m_Committed,
    // m_CommitTimer and m_SelectionPriority are left as the allocation found them.
    m_NumCandidatesA = 0;
    m_NumCandidatesB = 0;
    m_NumSelected = 0;
    m_SelectedIsPlayer = false;
    m_TargetedEnemyCount = 0;
    m_PlayerOverClampKept = false;
    m_PlayerOverClampDropped = false;
    m_SubtargetID = SUBOBJ_ID_NONE;
}

// The cache refresh retail inlines twice in EnumerateEquip (the same block FaceBehavior and
// FUN_062e6d40 inline); the latch is raised before the call.
static void TargetManagerEnsurePhysicalCacheFresh(SystemManager* sys)
{
    if (sys->m_SelfTarget.m_PosValid != 0)
        return;
    sys->m_SelfTarget.m_PosValid = 1;
    sys->m_SelfTarget.m_Iface->GetPhysicalRadius(sys->m_SelfTarget.m_CachedRadius,
                                                         sys->m_SelfTarget.m_CachedPos);
}

bool CTargetManager::EnumerateEquip(unsigned short id, unsigned type)
{
    // LAB_062ee9d0, vftable .rdata:063a0888 slot 0, RET 8. Only guns (Type 0x80) score: a
    // subpart facing the owner (dot < 0; unordered does not) scores the squared distance to the
    // target; anything else scores FLT_MAX. The value stays unrounded to the compare. Owner's
    // object and the target are not null-tested, as in retail. Never stops the walk.
    double value = 3.4028235e+38f; // DAT_0639c39c
    if (type == EQUIP_TYPE_GUN)
    {
        TargetManagerEnsurePhysicalCacheFresh(m_Owner);

        IObjRW* target = nullptr;
        IObjRW* const obj = WatchedObject(m_Owner->m_Watcher);
        obj->GetTarget(target);

        Vector subCenter;
        subCenter.x = 0.0f;
        subCenter.y = 0.0f;
        subCenter.z = 0.0f;
        target->GetSubObjCenterOfMass(id, subCenter);

        Vector targetPos;
        GetIfacePositionOrZero(&targetPos, target);

        Vector toTarget;
        toTarget.x = targetPos.x - m_Owner->m_SelfTarget.m_CachedPos.x;
        toTarget.y = targetPos.y - m_Owner->m_SelfTarget.m_CachedPos.y;
        toTarget.z = targetPos.z - m_Owner->m_SelfTarget.m_CachedPos.z;
        Vector subOffset;
        subOffset.x = subCenter.x - targetPos.x;
        subOffset.y = subCenter.y - targetPos.y;
        subOffset.z = subCenter.z - targetPos.z;

        if (ClampedDot3(subOffset, toTarget) < 0.0f)
        {
            TargetManagerEnsurePhysicalCacheFresh(m_Owner);
            double const dx = (double)(targetPos.x) - m_Owner->m_SelfTarget.m_CachedPos.x;
            double const dy = (double)(targetPos.y) - m_Owner->m_SelfTarget.m_CachedPos.y;
            double const dz = (double)(targetPos.z) - m_Owner->m_SelfTarget.m_CachedPos.z;
            value = (dz * dz + dy * dy) + dx * dx;
        }
    }

    // Only strictly less (ordered) is kept.
    if (value < (double)(m_SubtargetDistanceSq))
    {
        m_SubtargetDistanceSq = (float)(value);
        m_SubtargetID = id;
    }
    return false;
}

bool CTargetManager::EnumerateSubpart(unsigned short id, unsigned collisionGroup)
{
    // 0x0632c0c0 (ICF-folded), vftable slot 1.
    (void)id;
    (void)collisionGroup;
    return false;
}

bool CTargetManager::Attach(SystemManager* newOwner)
{
    // FUN_062ed620, RET 4. The target - 8 test cannot fail for a non-null target but is
    // retail's own.
    if (newOwner == nullptr)
        return false;
    CWatchable const* const watched = newOwner->m_Watcher.Target();
    if (watched == nullptr)
        return false;
    if (ObjRwFromWatchable(watched) == nullptr)
        return false;
    m_Owner = newOwner;
    m_AttackState = ATTACK_STATE_COMBAT_OVER;
    m_NumForcedTargets = 0;
    m_AggressionRatio = 0.5f;
    m_AnchorPosition.z = 0.0f;
    m_AnchorPosition.y = 0.0f;
    m_AnchorPosition.x = 0.0f;
    m_CommitTimer = 0.0f;
    m_Committed = false;
    return true;
}

void CTargetManager::UpdateCommitTimer(float dt)
{
    // FUN_062ed740, RET 4. The stored sum is rounded, the compare with 10.0f (DAT_063a0814)
    // reads the unrounded one; the commit lapses only on strictly greater.
    if (!m_Committed)
        return;
    double const sum = (double)(dt) + m_CommitTimer;
    m_CommitTimer = (float)(sum);
    if (!(sum > 10.0))
        return;

    m_CommitTimer = 0.0f;
    m_AnchorPosition.z = 0.0f;
    m_AnchorPosition.y = 0.0f;
    m_AnchorPosition.x = 0.0f;
    m_Committed = false;
}

IObjRW* CTargetManager::GetTarget() const
{
    // FUN_062ed5a0. The owner object is not null-tested, as in retail.
    IObjRW* target = nullptr;
    IObjRW* const obj = WatchedObject(m_Owner->m_Watcher);
    obj->GetTarget(target);
    return target;
}

unsigned short CTargetManager::GetSubTarget() const
{
    // FUN_062ed5e0; resolved as in GetTarget.
    unsigned short subTarget = SUBOBJ_ID_NONE;
    IObjRW* const obj = WatchedObject(m_Owner->m_Watcher);
    obj->GetSubtarget(subTarget);
    return subTarget;
}

double CTargetManager::GetHostilePowerRatio()
{
    // FUN_062ee390
    float hostile = 0.0f;

    // The owner object is not null-tested, as in retail.
    IObjRW* const self = WatchedObject(m_Owner->m_Watcher);
    float own = (float)(self->GetToughness());

    TargetManagerEnsurePhysicalCacheFresh(m_Owner);

    // FUN_062e7580; End is re-read on every pass.
    AITargetVector* const list = GetAITargetList(m_Owner)->BuildAITargetList();
    for (AITarget* elem = list->m_Begin; elem != list->m_End; ++elem)
    {
        // The lazily cached type; the guard is raised after the get_type call.
        if (elem->m_FlagsValid == 0)
        {
            elem->m_Iface->GetType(elem->m_CachedFlags);
            elem->m_FlagsValid = 1;
        }

        if ((elem->m_CachedFlags & (OBJ_SHIP_MASK | OBJ_MISSION_SATELLITE | OBJ_STATION | OBJ_SATELLITE)) == 0)
            continue;

        // Three FUN_062e6a80 calls: reverse attitude, then attitude, <= -0.6f (DAT_063a0808,
        // ordered) add to the hostile sum; otherwise a reverse attitude >= 0.6f (DAT_063a080c,
        // ordered) adds to our own.
        float attitude = 0.0f;
        float reverse = 0.0f;
        elem->GetCachedRange(&attitude, &reverse);
        bool hostileFlag = (reverse <= -0.6f);
        if (!hostileFlag)
        {
            elem->GetCachedRange(&attitude, &reverse);
            hostileFlag = (attitude <= -0.6f);
        }

        if (hostileFlag)
        {
            hostile = (float)((double)(elem->m_Iface->GetToughness())
                                         + (double)(hostile));
            continue;
        }

        elem->GetCachedRange(&attitude, &reverse);
        if (reverse >= 0.6f)
        {
            own = (float)((double)(elem->m_Iface->GetToughness())
                                     + (double)(own));
        }
    }

    float const total = own + hostile;

    // 0.01 is the double DAT_0639e6b0; unordered returns 0. The quotient is returned unrounded.
    if ((double)(total) > 0.01)
        return (double)(hostile) / total;
    return 0.0;
}

pub::AI::ScanResponse CTargetManager::GetScanResponse(Uint type)
{
    // FUN_062eeb70, RET 4. Retail looks Type up as an object id and drops the result.
    m_Owner->m_ObjectDB->FindByID(&type);

    // FUN_062e77e0: drop the cached AI target list.
    GetAITargetList(m_Owner)->ResetAITargetList();

    double const ratio = GetHostilePowerRatio(); // unrounded, compared below

    // m_JobParams.lootFleeThreshold (Personality+0x37C), a TOUGHNESS_TYPE. The range test is
    // unsigned, so anything outside 0..4 takes 0.5f. Constants: DAT_0639e0e0 / 0639e0dc /
    // 0639e0d8 / 0639e0d4 / 0639a1d0 / 0639c13c. Retail inlines this rather than calling
    // Personality::get_toughness_ratio, whose table is the same.
    float threshold;
    switch (m_Owner->m_PersonalityData.m_JobParams.lootFleeThreshold)
    {
    case pub::AI::Personality::TOUGHNESS_EASIEST:
        threshold = 0.15f;
        break;
    case pub::AI::Personality::TOUGHNESS_EASY:
        threshold = 0.35f;
        break;
    case pub::AI::Personality::TOUGHNESS_EQUAL:
        threshold = 0.65f;
        break;
    case pub::AI::Personality::TOUGHNESS_HARD:
        threshold = 0.85f;
        break;
    case pub::AI::Personality::TOUGHNESS_HARDEST:
        threshold = 1.0f;
        break;
    default:
        threshold = 0.5f;
        break;
    }

    // 1 when Ratio is below the threshold or unordered with it.
    if (!(ratio >= (double)(threshold)))
        return (pub::AI::ScanResponse)(1);
    return (pub::AI::ScanResponse)(0);
}

// The job attack-order class-mask table, .rdata DAT_063a0848..DAT_063a087b. Indexed by an
// attack-order record's class id; class 12 is the terminator. The last dword (DAT_063a087c)
// looks like a pointer, not a mask -- copied verbatim since no observed record indexes that
// far. Read by MatchesAttackOrder (FUN_062ee530) and SelectAttackCandidate (FUN_062ee600).
static unsigned const g_AttackOrderClassMasks[14] = {
    OBJ_FIGHTER, OBJ_FREIGHTER, OBJ_TRANSPORT, OBJ_GUNBOAT, OBJ_CRUISER, OBJ_CAPITAL,
    OBJ_TRADELANE_RING, OBJ_JUMP_GATE, OBJ_WEAPONS_PLATFORM, OBJ_DESTROYABLE_DEPOT,
    OBJ_MOON | OBJ_PLANET | OBJ_SUN | OBJ_BLACKHOLE | OBJ_SATELLITE | OBJ_DOCKING_RING | OBJ_STATION |
        OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE | OBJ_NON_TARGETABLE | OBJ_MISSION_SATELLITE,
    0xffffffff,
    0x00000000u, 0x063a9df4u,
};

// Retail (FUN_062ee530, FUN_062ee600) indexes g_AttackOrderClassMasks with a record's class id
// and no bounds test. The loaders only write 0..11 and the terminator 12, but a personality
// set through set_personality / SetPersonalityParams can carry any value; for an id outside
// 0..ATTACK_CLASS_ANYTHING the port answers mask 0, which matches no candidate.
static unsigned AttackOrderClassMask(int32_t shipClass)
{
    if (shipClass < 0 || shipClass > pub::AI::Personality::JobStruct::ATTACK_CLASS_ANYTHING)
        return 0;
    return g_AttackOrderClassMasks[shipClass];
}

bool CTargetManager::MatchesAttackOrder(AITarget* candidate)
{
    // FUN_062ee530, RET 4. Counts the 12-byte attackPreferences records (Sys+0x1834) up to
    // class 12 with no bound, and indexes the mask table through AttackOrderClassMask.
    // The type guard is raised after get_type.
    pub::AI::Personality::JobStruct::AttackPreference const* const records =
        m_Owner->m_PersonalityData.m_JobParams.attackPreferences;
    int count = 0;
    while (records[count].shipClass != pub::AI::Personality::JobStruct::ATTACK_CLASS_END)
        ++count;

    for (int index = 0; index < count; ++index)
    {
        unsigned const mask = AttackOrderClassMask(
            m_Owner->m_PersonalityData.m_JobParams.attackPreferences[index].shipClass);

        if (candidate->m_FlagsValid == 0)
        {
            candidate->m_Iface->GetType(candidate->m_CachedFlags);
            candidate->m_FlagsValid = 1;
        }

        if ((mask & candidate->m_CachedFlags) != 0)
            return true;
    }
    return false;
}

// FUN_062ee600: candidate/target arbitration. Walks the attackPreferences tiers (Sys+0x1834,
// stride 0xc: class id, float range, weapon flags), keeps the first non-empty tier's matches
// within range, then prefers players whose targeted-enemy count is below the clamp minimum
// (dropping over-clamp players when others remain), before falling back to a random pick
// with a sticky-target tie-break. Ghidra's 65517-int `aiStackY_40040` array is a frame
// artifact (the frame is 0x70 bytes) and is omitted.
AITarget* CTargetManager::SelectAttackCandidate(
    AITarget** candidates, int candidateCount, IObjRW const* stickyTarget, int* outPriority)
{
    // DAT_063ec754 / DAT_063ec758, read live as retail does.
    int const ENEMY_CLAMP_MIN = g_TargetManagerEnemyClampMin;
    int const ENEMY_CLAMP_MAX = g_TargetManagerEnemyClampMax;

    *outPriority = 0xf;

    // Sys+0x1834: the personality's m_JobParams.attackPreferences, ended by ShipClass 12.
    pub::AI::Personality::JobStruct::AttackPreference const* const prefs =
        m_Owner->m_PersonalityData.m_JobParams.attackPreferences;

    int tierCount = 0;
    while (prefs[tierCount].shipClass != pub::AI::Personality::JobStruct::ATTACK_CLASS_END)
    {
        ++tierCount;
    }

    AITarget* candidatesOut[16] = {};
    int matchCount = 0;

    for (int tier = 0; tier < tierCount; ++tier)
    {
        pub::AI::Personality::JobStruct::AttackPreference const& pref = prefs[tier];
        unsigned const classMask = AttackOrderClassMask(pref.shipClass);

        matchCount = 0;
        for (int i = 0; i < candidateCount; ++i)
        {
            AITarget* const cand = candidates[i];

            if (cand->m_FlagsValid == 0)
            {
                cand->m_Iface->GetType(cand->m_CachedFlags);
                cand->m_FlagsValid = 1;
            }

            unsigned typeFlags = classMask & cand->m_CachedFlags;

            if (cand->m_Iface->IsPlayer() != 0)
            {
                typeFlags = classMask & (OBJ_FIGHTER | OBJ_FREIGHTER);
            }

            if (typeFlags == 0)
            {
                continue;
            }

            // The owner object is not null-tested, as in retail.
            Vector const ownerPos =
                WatchedObject(m_Owner->m_Watcher)->GetPosition();

            // AITarget::RefreshPos inlined (guard raised before the call).
            if (cand->m_PosValid == 0)
            {
                cand->m_PosValid = 1;
                cand->m_Iface->GetPhysicalRadius(cand->m_CachedRadius, cand->m_CachedPos);
            }

            // Unrounded throughout; retail's inlined fast length.
            double const dx = (double)cand->m_CachedPos.x - ownerPos.x;
            double const dy = (double)cand->m_CachedPos.y - ownerPos.y;
            double const dz = (double)cand->m_CachedPos.z - ownerPos.z;
            double const dist = CmnAiSteer::InlineFastLength((dz * dz + dy * dy) + dx * dx);

            if (dist <= (double)pref.range)
            {
                // Stored with no bound; cannot overflow, since the only caller passes at most 16
                // candidates and only one tier's matches survive.
                candidatesOut[matchCount] = cand;
                ++matchCount;
                // The record's +8 dword (the weapon-type mask) is what retail reports.
                *outPriority = (int)pref.weaponFlags;
            }
        }

        if (matchCount > 0)
        {
            break;
        }
    }

    int bestIndex = -1;
    if (matchCount > 0)
    {
        for (int i = 0; i < matchCount; ++i)
        {
            IObjInspect const* const candIface = candidatesOut[i]->m_Iface;
            if (!candIface->IsPlayer())
            {
                continue;
            }

            // Slot 0x150 is cobject(), declared as returning CObject const*. This site needs
            // the CShip it actually is -- the 0x503 class mask below is CObject::m_ObjectClass.
            CShip* ship = (CShip*)candIface->Cobject();
            if (ship == nullptr || !IsObjectClass(ship, CObject::CLASS_SHIP))
            {
                continue;
            }

            int const enemyCount = ship->GetTargetedEnemyCount();
            if (enemyCount > ENEMY_CLAMP_MAX)
            {
                if (matchCount < 2)
                {
                    m_PlayerOverClampKept = true;
                }
                else
                {
                    std::memmove(&candidatesOut[i], &candidatesOut[i + 1],
                                 (size_t)(matchCount - (i + 1)) * sizeof(AITarget*));
                    --matchCount;
                    m_PlayerOverClampDropped = true;
#if FL_FIX_NPC_ATTACK_CANDIDATE_SKIP
                    // Retail (FUN_062ee600, 062ee8a5) steps i forward after the shift, so the
                    // candidate moved into slot i escapes the clamp test. This re-examines it.
                    --i;
                    continue;
#else
                    // Retail: i is not stepped back, so the candidate shifted into slot i is
                    // skipped.
#endif
                }
            }

            if (enemyCount < ENEMY_CLAMP_MIN)
            {
                bestIndex = i;
                break;
            }
        }

        if (matchCount > 0)
        {
            // rand() runs before the bestIndex test, so a clamp-selected pick still advances
            // the CRT generator.
            int const r = rand();
            int const scaledIndex = (int)((r * matchCount + ((r * matchCount) >> 0x1f & 0x7fff)) >> 0xf);
            if (bestIndex != -1)
            {
                return candidatesOut[bestIndex];
            }
            int pickIndex = scaledIndex;

            if (stickyTarget == nullptr)
                return candidatesOut[pickIndex];

            bool found = false;
            int j = 0;
            for (; j < matchCount; ++j)
            {
                // The candidate's +0x84 Iface compared with the sticky object (IObjInspect
                // is IObjRW's base at offset 0, so the pointer values are the same).
                if (candidatesOut[j]->m_Iface == stickyTarget)
                {
                    found = true;
                    break;
                }
            }
            pickIndex = found ? j : scaledIndex;

            return candidatesOut[pickIndex];
        }
    }

    return nullptr;
}

// Shared tail FUN_062ed780 jumps into from two sites (LAB_062ed80f / LAB_062ed811): when the
// owner has a target, clear it through the owner's IObjAffect sub-object (+4):
// set_target(nullptr, SUBOBJ_ID_NONE, -1). Retail pushes a dword whose high word is stale
// (the Pathfind seed), but SubTarget is an unsigned short, so it never reaches the callee.
// Neither owner resolution has a null guard in retail.
static void NotifyOverrideCommitTail(SystemManager* sys)
{
    IObjRW* ownerTarget = nullptr;
    WatchedObject(sys->m_Watcher)->GetTarget(ownerTarget);
    if (ownerTarget == nullptr)
    {
        return;
    }
    IObjRW* const owner = WatchedObject(sys->m_Watcher);
    static_cast<IObjAffect*>(owner)->SetTarget(nullptr, SUBOBJ_ID_NONE, -1);
}

// FUN_062ed780 (no exported name): the per-tick wingman attack-coordination dispatcher on
// SystemManager::Targeting. It (a) resolves/commits a leader-driven target override via the
// Sys+0x1364 block, (b) handles the already-committed / drift case, (c) decodes the zone
// tier and the aggression-ratio gate (FUN_062ee390) that can short-circuit into
// SetAttackState, and (d) gathers nearby attack candidates in two neighbour scans and
// arbitrates them via FUN_062ee600.
void CTargetManager::UpdateAttackTargetOverride()
{
    SystemManager* const sys = m_Owner;
    IBehaviorManager* behaviorMgr = sys->m_Owner;
    // Loaded at entry; the receiver of the two user-zone probes.
    PathfindManager* const probe = behaviorMgr->m_Pathfind;
    IObjRW* const owner0 = WatchedObject(sys->m_Watcher);
    // Sys+0x1584, the personality; m_JobParams is at +0x2A0 (Sys+0x1824).
    pub::AI::Personality::JobStruct const& job = sys->m_PersonalityData.m_JobParams;

    m_NumCandidatesA = 0;
    m_NumCandidatesB = 0;
    m_NumSelected = 0;
    m_SelectedIsPlayer = false;
    m_TargetedEnemyCount = 0;
    m_PlayerOverClampKept = false;
    m_PlayerOverClampDropped = false;

    // --- (a) leader override ---
    // FUN_062ecaf0 on the Sys+0x1364 block.
    IObjRW* const overrideTarget = sys->m_FormationLeaders.GetCurrentLeader();

    bool skipDirectiveGate = false; // retail's LAB_062ed83d falls into LAB_062ed896 directly
    // Retail's `local_f4`, read again deep in the arbitration tail, so hoisted here.
    IObjRW* directiveProbeTarget = nullptr;
    if (overrideTarget != nullptr && overrideTarget != owner0)
    {
        unsigned char const committedFlag = sys->m_FormationLeaders.m_LeaderIdleFormation;
        if (committedFlag == 1)
        {
            NotifyOverrideCommitTail(sys);
            return;
        }

        // LAB_062ed83d: with m_JobParams.waitForLeaderTarget set and a leader without a
        // target, suppress this tick. Otherwise skip the directive gate and go on to the
        // committed check; the override is not applied on this path either way.
        overrideTarget->GetTarget(directiveProbeTarget);
        if (job.waitForLeaderTarget == 1 && directiveProbeTarget == nullptr)
        {
            return;
        }
        skipDirectiveGate = true;
    }

    // --- LAB_062ed866: directive gate ---
    if (!skipDirectiveGate)
    {
        IDirectiveInfo const* directive = behaviorMgr->GetCurrentDirective();
        int const directiveKind = directive->m_Kind;
        int const directiveArg = directive->m_Priority;
        int const directiveTag = (int)directive->m_BehaviorID;
        bool const isIdleDirective = (directiveKind == 1 && directiveArg == 0);
        if (directiveTag != BEHAVIOR_DELAY && directiveTag != BEHAVIOR_IDLE && isIdleDirective)
        {
            return;
        }
    }

    // --- (b) LAB_062ed896: already committed / drifted from the anchor ---
    if (m_Committed == 1)
    {
        return;
    }

    // The owner object is not null-tested, as in retail.
    Vector const selfPos =
        WatchedObject(sys->m_Watcher)->GetPosition();

    bool committedThisTick = false;
    if (m_AttackState == ATTACK_STATE_ENGAGED)
    {
        // The differences are rounded to float; the length runs on the unrounded sum.
        float const dx = m_AnchorPosition.x - selfPos.x;
        float const dy = m_AnchorPosition.y - selfPos.y;
        float const dz = m_AnchorPosition.z - selfPos.z;
        double const dist = CmnAiSteer::InlineFastLength(
            ((double)dx * dx + (double)dz * dz) + (double)dy * dy);

        // m_JobParams.combatDriftDistance (Sys+0x1830); below or unordered skips.
        if (dist >= (double)job.combatDriftDistance)
        {
            pub::AI::CContentCallback* const listener = behaviorMgr->m_ContentCbPtr;
            if (listener != nullptr)
            {
                listener->CombatDriftEvent();
            }
            m_Committed = true;
            SetAttackState(ATTACK_STATE_COMBAT_OVER);
            committedThisTick = true;
        }
    }

    // Retail falls into the same shared tail (LAB_062ed811) as (a).
    if (committedThisTick)
    {
        NotifyOverrideCommitTail(sys);
        return;
    }

    // --- (c) zone tier ---
    // AmbientScriptInfo::clear (exported) is a 3-dword zero-fill of this local buffer; its
    // class is not modelled.
    int ambientFlags[3] = { 0, 0, 0 };
    bool const decoded = QueryZonePropertyLevels(sys->m_SelfTarget.m_Iface, ambientFlags) != 0;
    bool useAmbientTier = false;
    if (decoded)
    {
        int const ambientTier = ClassifyZoneLevelTier(ambientFlags);
        useAmbientTier = (ambientTier <= job.fieldTargeting);   // Sys+0x18f8
    }
    // `useAmbientTier` (retail's frame byte +0x1e) gates one filter in the second neighbour
    // scan below.

    // --- (d) first neighbour scan (LAB_062eda00-LAB_062edb4e) ---
    // Walks the owner's AI target list: every hostile entry bumps the counters, and anything
    // maximally hostile and close tightens the hostility threshold the second scan uses.
    float hostileThreshold = -0.6f;              // .rdata:063a0808
    // Retail keeps the vector pointer in a frame slot and the second scan walks the same
    // object, so it is hoisted here.
    AITargetVector* savedTargets = nullptr;
    {
        AITargetList* const targetList = GetAITargetList(sys);
        AITargetVector* const targets = targetList->BuildAITargetList();
        savedTargets = targets;

        // m_JobParams.rangeThreshold (Sys+0x1824) picks a fraction of 5000.0f (.rdata:063a0810): the
        // doubles 2/3 and 1/3 at .rdata:0639e0f0 / 0639e0e8 for 1 and 2, else all of it. The
        // compare below is done in double.
        int const proximityTierSel = job.rangeThreshold;
        double proximityLimit = 5000.0;
        if (proximityTierSel == 1)
        {
            proximityLimit = 5000.0 * 0.66666666666666663;
        }
        else if (proximityTierSel == 2)
        {
            proximityLimit = 5000.0 * 0.33333333333333331;
        }

        for (AITarget* elem = targets->m_Begin; elem != targets->m_End; ++elem)
        {
            float attitude = 0.0f;
            float reverseAttitude = 0.0f;
            elem->GetCachedRange(&attitude, &reverseAttitude);

            if (!(attitude <= -0.6f))
            {
                continue;
            }
            ++m_NumCandidatesA;

            // Only maximally hostile entries (.rdata:063a0804) reach the proximity test.
            if (!(attitude <= -1.0f))
            {
                continue;
            }
            ++m_NumCandidatesB;

            // Slot +0x10 (get_orientation), ICF-folded with get_transform; retail reads the
            // Translation past the Matrix.
            Vector const& elemPos = ((Transform const&)elem->m_Iface->GetOrientation()).translation;

            // selfPos is retail's stack snapshot of the owner position. The differences are
            // rounded to float; the length runs unrounded.
            float const ndx = elemPos.x - selfPos.x;
            float const ndy = elemPos.y - selfPos.y;
            float const ndz = elemPos.z - selfPos.z;
            double const nDist = CmnAiSteer::InlineFastLength(
                ((double)ndx * ndx + (double)ndz * ndz) + (double)ndy * ndy);

            // Only strictly below passes.
            if (nDist < proximityLimit)
            {
                hostileThreshold = -1.0f;
            }
        }
    }

    // --- aggression-ratio early return ---
    // Retail's raw float bit patterns (0.15/0.35/0.65/0.85/1.0, default 0.5).
    static unsigned const AGGRESSION_THRESHOLD_BITS[5] = {
        0x3e19999au, 0x3eb33333u, 0x3f266666u, 0x3f59999au, 0x3f800000u,
    };
    static unsigned const AGGRESSION_THRESHOLD_DEFAULT_BITS = 0x3f000000;
    int const aggressionTierSel = job.sceneToughnessThreshold;   // Sys+0x1828
    unsigned const aggressionThresholdBits =
        (aggressionTierSel >= 0 && aggressionTierSel <= 4)
            ? AGGRESSION_THRESHOLD_BITS[aggressionTierSel]
            : AGGRESSION_THRESHOLD_DEFAULT_BITS;
    float const aggressionThreshold = BitCast<float>(aggressionThresholdBits);

    // The stored copy is rounded; both compares read the unrounded ratio.
    double const aggressionRatio = GetHostilePowerRatio();
    m_AggressionRatio = (float)aggressionRatio;
    if (aggressionRatio != 0.0 && (double)aggressionThreshold < aggressionRatio)
    {
        SetAttackState(ATTACK_STATE_NO_ENGAGE);
        return;
    }

    // --- second neighbour scan (.text:062edbdf-062edf33) ---
    // The probe receiver is the PathfindManager loaded at entry.

    // One up-front probe query whose direction is discarded; only "did it answer" is kept.
    Vector probeDirScratch = { 0.0f, 0.0f, 0.0f };
    bool const skipContainmentTest =
        (probe->GetUserZoneApproachDirection(&probeDirScratch) == 0); // FUN_062ddcd0

    // 16 entries; retail's own guard at both insertion points drops a candidate rather than
    // growing.
    AITarget* candidateSlots[16] = {};
    int matchCount = 0;

    for (AITarget* cand = savedTargets->m_Begin; cand != savedTargets->m_End; ++cand)
    {
        // A side effect, not a filter: refresh the targeted-enemy count from any player CShip
        // in the list.
        if (cand->m_Iface->IsPlayer())
        {
            CShip* const candShip =
                (CShip*)cand->m_Iface->Cobject();
            if (candShip != nullptr && IsObjectClass(candShip, CObject::CLASS_SHIP))
            {
                m_TargetedEnemyCount = candShip->GetTargetedEnemyCount();
            }
        }

        // Forced targets are admitted immediately -- and retail still runs the whole filter
        // chain on them, so one that also passes is inserted twice. Retail quirk kept; no
        // early break, count re-read each pass.
        for (int pinned = 0; pinned < m_NumForcedTargets; ++pinned)
        {
            if (cand->m_Iface->GetID() != m_ForcedTargets[pinned])
            {
                continue;
            }
            if (matchCount < 16)
            {
                candidateSlots[matchCount] = cand;
                ++matchCount;
            }
        }

        if (cand->m_FlagsValid == 0)
        {
            cand->m_Iface->GetType(cand->m_CachedFlags);
            cand->m_FlagsValid = 1;
        }

        // Anything whose flags survive the 0xFDFF mask must also be alive. The threshold is
        // the double 0.0 at DAT_0639c430 and only exact equality rejects: NaN passes.
        if ((cand->m_CachedFlags & OBJ_SOLAR_NO_WAYPOINT_MASK) != 0)
        {
            float health = 1.0f; // retail seeds the out slot with 1.0f
            cand->m_Iface->GetStatus(health);
            if ((double)health == 0.0)
            {
                continue;
            }
        }

        // m_JobParams.allowPlayerTargeting (Sys+0x1952).
        if (job.allowPlayerTargeting == 0 && cand->m_Iface->IsPlayer())
        {
            continue;
        }

        // The first scan's gate, against its possibly tightened threshold.
        float candAttitude = 0.0f;
        float candReverseAttitude = 0.0f;
        cand->GetCachedRange(&candAttitude, &candReverseAttitude);
        if (!(candAttitude <= hostileThreshold))
        {
            continue;
        }

        // Proximity to the owner against the same scaled 5000.0f limit, all unrounded with
        // retail's inlined fast length; only strictly closer passes. Slot +0x10 again.
        Vector const& candPos = ((Transform const&)cand->m_Iface->GetOrientation()).translation;
        double const cdx = (double)candPos.x - selfPos.x;
        double const cdy = (double)candPos.y - selfPos.y;
        double const cdz = (double)candPos.z - selfPos.z;
        double const candDist = CmnAiSteer::InlineFastLength((cdz * cdz + cdy * cdy) + cdx * cdx);

        int const proximityTierSel2 = job.rangeThreshold;   // Sys+0x1824
        double proximityLimit2 = 5000.0; // .rdata:DAT_063a0810
        if (proximityTierSel2 == 1)
        {
            proximityLimit2 = 5000.0 * 0.66666666666666663; // DAT_0639e0f0
        }
        else if (proximityTierSel2 == 2)
        {
            proximityLimit2 = 5000.0 * 0.33333333333333331; // DAT_0639e0e8
        }
        if (!(candDist < proximityLimit2))
        {
            continue;
        }

        // With a leader override, the candidate must also be within
        // m_JobParams.maximumLeaderTargetDistance (Sys+0x18f4) of the leader; strictly greater
        // rejects.
        if (overrideTarget != nullptr && overrideTarget != owner0)
        {
            Vector const& candPos2 = ((Transform const&)cand->m_Iface->GetOrientation()).translation;
            Vector const& ovrPos = overrideTarget->GetPosition();
            double const odx = (double)candPos2.x - ovrPos.x;
            double const ody = (double)candPos2.y - ovrPos.y;
            double const odz = (double)candPos2.z - ovrPos.z;
            double const ovrDist = CmnAiSteer::InlineFastLength((odz * odz + ody * ody) + odx * odx);
            if (ovrDist > (double)job.maximumLeaderTargetDistance)
            {
                continue;
            }
        }

        // The zone-tier gate, per candidate this time.
        if (useAmbientTier)
        {
            int candAmbientFlags[3] = { 0, 0, 0 };
            if (QueryZonePropertyLevels(cand->m_Iface, candAmbientFlags) == 0)
            {
                continue;
            }
            if (ClassifyZoneLevelTier(candAmbientFlags) > job.fieldTargeting)   // Sys+0x18f8
            {
                continue;
            }
        }

        // The volume-containment test, skipped when the up-front probe query returned 0.
        if (!skipContainmentTest)
        {
            if (cand->m_PosValid == 0)
            {
                cand->m_Iface->GetPhysicalRadius(cand->m_CachedRadius, cand->m_CachedPos);
                cand->m_PosValid = 1;
            }
            float radiusScratch = cand->m_CachedRadius; // the arg FUN_062db830 never reads
            // Retail repeats the m_PosValid refresh here; dead, not reproduced.
            if (!probe->UserZoneContainsPoint(&cand->m_CachedPos)) // FUN_062db830
            {
                continue;
            }
            (void)radiusScratch;
        }

        if (matchCount < 16)
        {
            candidateSlots[matchCount] = cand;
            ++matchCount;
        }
    }

    // --- LAB_062edf39: arbitration ---
    m_NumSelected = matchCount;
    int selectionPriority = 0xf; // retail's own seed
    if (matchCount > 0)
    {
        // The current target is the sticky candidate; retail re-reads the owner here, with no
        // null guard.
        IObjRW* stickyTarget = nullptr;
        WatchedObject(m_Owner->m_Watcher)->GetTarget(stickyTarget);

        AITarget* const selected = SelectAttackCandidate(candidateSlots, matchCount,
                                                          stickyTarget, &selectionPriority);
        if (selected != nullptr)
        {
            IObjInspect* const selectedIface = selected->m_Iface;

            if (selectedIface->IsPlayer())
            {
                m_SelectedIsPlayer = true;
            }
            m_SelectionPriority = selectionPriority;

            // Commit the new target unless the owner is already on it (same pointer, or same
            // id when both are non-null). SUBOBJ_ID_NONE (.rdata:063a4aa4) is 0.
            unsigned const subObjNone = 0; // SUBOBJ_ID_NONE
            // The owner is re-resolved with no null guard, as in retail.
            IObjRW* currentTarget = nullptr;
            WatchedObject(m_Owner->m_Watcher)->GetTarget(currentTarget);

            bool alreadyOnTarget = (static_cast<void*>(currentTarget) == static_cast<void*>(selectedIface));
            if (!alreadyOnTarget && currentTarget != nullptr && selectedIface != nullptr)
            {
                // The current target's get_id runs first.
                unsigned int const currentID = currentTarget->GetID();
                alreadyOnTarget = (currentID == selectedIface->GetID());
            }
            if (!alreadyOnTarget)
            {
                (void)static_cast<IObjAffect*>(WatchedObject(m_Owner->m_Watcher))
                    ->SetTarget(static_cast<IObjRW*>(selectedIface), (unsigned short)subObjNone, -1);
            }

            SetAttackState(ATTACK_STATE_ENGAGED);
            // m_JobParams.bForceAttackFormation (Sys+0x1958).
            if (job.forceAttackFormation == 0)
            {
                return;
            }

            if (skipDirectiveGate)
            {
                // Leader-override path: the owner is re-pointed at the leader's target
                // (directiveProbeTarget) unless already on it. No null guards on the owner.
                IObjRW* ownerTargetD = nullptr;
                WatchedObject(m_Owner->m_Watcher)->GetTarget(ownerTargetD);
                if (directiveProbeTarget == ownerTargetD)
                {
                    return;
                }
                IObjRW* ownerTargetE = nullptr;
                WatchedObject(m_Owner->m_Watcher)->GetTarget(ownerTargetE);
                if (ownerTargetE == directiveProbeTarget)
                {
                    return;
                }
                if (ownerTargetE != nullptr && directiveProbeTarget != nullptr)
                {
                    // The owner's target's get_id runs first.
                    unsigned int const ownerTargetID = ownerTargetE->GetID();
                    if (ownerTargetID == directiveProbeTarget->GetID())
                    {
                        return;
                    }
                }
                (void)static_cast<IObjAffect*>(WatchedObject(m_Owner->m_Watcher))
                    ->SetTarget(directiveProbeTarget, (unsigned short)subObjNone, -1);
                return;
            }

            // No leader override: push the new target onto every non-player formation
            // follower of the owner's ship instead.
            CShip* ownerShip = (CShip*)
                WatchedObject(m_Owner->m_Watcher)->Cobject();
            if (ownerShip == nullptr || !IsObjectClass(ownerShip, CObject::CLASS_SHIP))
            {
                ownerShip = nullptr;
            }
            IObjRW* followers[0x20] = { nullptr };
            // Retail calls get_formation_followers even on a null ship (it faults in the
            // callee, 062ee149); the port counts no followers for a non-ship owner.
            unsigned const followerCount =
                ownerShip != nullptr ? (unsigned)ownerShip->GetFormationFollowers(followers, 0x20) : 0;
            // Unsigned count and index.
            for (unsigned f = 0; f < followerCount; ++f)
            {
                IObjRW* const follower = followers[f];
                if (follower == nullptr || follower->IsPlayer())
                {
                    continue;
                }
                (void)ObjAffectOf(follower)->SetTarget(static_cast<IObjRW*>(selectedIface),
                                                   (unsigned short)subObjNone, -1);
            }
            return;
        }
        // A null pick falls through to LAB_062ee1ab below.
    }

    // --- LAB_062ee1ab: nothing selected ---
    // When the owner still holds a target, retail clears it. No null guards on the owner.
    {
        IObjRW* previousTarget = nullptr;
        WatchedObject(m_Owner->m_Watcher)->GetTarget(previousTarget);
        if (previousTarget != nullptr)
        {
            (void)static_cast<IObjAffect*>(WatchedObject(m_Owner->m_Watcher))
                ->SetTarget(nullptr, SUBOBJ_ID_NONE, -1);
        }
    }
    SetAttackState(ATTACK_STATE_COMBAT_OVER);
}

// ---------------------------------------------------------------------------
// TargetManager::RetargetOwner -- FUN_062ee940, RET 8. Used by FaceBehavior::evaluate.
// ---------------------------------------------------------------------------
bool CTargetManager::RetargetOwner(IObjRW* target, unsigned short subTarget)
{
    // No null guard on the ship, as in retail.
    IObjRW* current = nullptr;
    IObjRW* const ship = WatchedObject(m_Owner->m_Watcher);
    ship->GetTarget(current);

    if (current == target)
        return false;
    if (current != nullptr && target != nullptr &&
        current->GetID() == target->GetID())
        return true;

    // The ship is re-resolved, then its IObjAffect sub-object.
    IObjRW* const again = WatchedObject(m_Owner->m_Watcher);
    static_cast<IObjAffect*>(again)->SetTarget(target, subTarget, -1);
    return true;
}
