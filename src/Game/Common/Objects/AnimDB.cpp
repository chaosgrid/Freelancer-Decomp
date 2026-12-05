// AnimDB: the registry of animation channels that Common ticks every frame.
//
// Two collections share one value type, AnimSub: the VChannel list, whose nodes embed a
// std::list sub-object, and the PlaybackId collection, a unique-key tree (its insert returns
// pair<iterator,bool> and Add(int) stops on false), ported as std::map<int, AnimSub>. The
// sub-lists hold CObject* (the GetInstanceUserData result; Update reads each element's +4 as an
// engine instance id). VChannel is declared in AnimDB.h.
//
// Retail: Common.dll, namespace AnimDB.

// Retail functions: Shutdown FUN_0627d470, Add(VChannel*) FUN_0627d4a0, Rem(VChannel*)
// FUN_0627d680, Add(int) FUN_0627d8a0, Rem(int) FUN_0627dc80, Update FUN_0627dda0, Count
// FUN_0627e480; the PlaybackId tree's insert (returns pair<iterator,bool>) is FUN_0627eae0.

#include "Common/Object.h"
#include "Common/Hierarchy.h"
#include "Common/Csys.h"  // Acquire3DMathEngine
#include "Common/PhySys.h"  // IVP_Controller_Golem (through ivp_controller.h), PhySys::GetCurrentTime
#include "ivp_physics/ivp_core.h"  // ::IVP_Time, GetCurrentTime's return type
#include "Common/AnimDB.h"
#include "DACOM/DACOM.h"
#include "X86Math/X86Math.h"  // CI3DMathEngine::MatrixToQuaternion, Quaternion, Matrix

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"

#include <algorithm>
#include <list>
#include <map>
#include <vector>

// AnimDB::VChannel (abstract, Tick slot 0 / GetId slot 1, both __thiscall) is declared in
// AnimDB.h.

namespace AnimDB {

// ============================================================================
// AnimSub -- the value type of both collections. Update() pushes a pointer to it from
// either collection (tree node +0x10, list node +0x0C) into one vector<AnimSub*>.
//   +0x00  Root (CObject*) -- GetRoot() of the resolved engine instance
//   +0x04  embedded std::list<CObject*>: allocator byte, _Myhead (+0x08), _Mysize (+0x0C)
// ============================================================================

struct AnimSub
{
    CObject* root = nullptr;     // +0x00
    std::list<CObject*> members; // +0x04 alloc / +0x08 _Myhead / +0x0C _Mysize
};

// ============================================================================
// AnimEntry -- node of the VChannel list (DAT_063fbff0 sentinel), 0x1c bytes in retail.
// ============================================================================

struct AnimEntry
{
    AnimEntry* next;   // +0x00
    AnimEntry* prev;   // +0x04
    CVChannel* channel;  // +0x08
    AnimSub sub;       // +0x0C .. +0x1B
};

// ============================================================================
// The PlaybackId collection (DAT_063fbffc). Retail _Tree node: +0x00 Left, +0x04 Parent,
// +0x08 Right, +0x0C key (PlaybackId), +0x10..+0x1F AnimSub, +0x20/+0x21 Color/Isnil
// (helpers FUN_0627f3b0/f600/f620/f670/f6a0/f750/f780).
// ============================================================================

using PlayMap = std::map<int, AnimSub>;

// ============================================================================
// CObject fields AnimDB::Update reads (see Object.h for how each was established).
// ============================================================================

static_assert(offsetof(CObject, m_PhysicsSystemID) == 0x50, "CObject+0x50 PhySys system id");
static_assert(offsetof(CObject, m_GolemController) == 0x60, "CObject+0x60 golem force controller");
static_assert(offsetof(CObject, m_PhysicsControlMode) == 0x74, "CObject+0x74 physics control mode");
static_assert(sizeof(CObject) == 0x9c, "CObject sizeof 0x9c -- every offset above is inside it");

static int GetTransformMode(CObject const* obj)
{
    return obj->m_PhysicsControlMode;
}

static IVP_Controller* GetGolemController(CObject const* obj)
{
    return obj->m_GolemController;
}

// ============================================================================
// Global state — mirrors retail statics
// ============================================================================

static AnimEntry* g_VChannelSentinel = nullptr;  // DAT_063fbff0
static int g_VChannelCount = 0;                    // DAT_063fbff4

static PlayMap g_PlayMap;                          // DAT_063fbffc (std::_Tree)

static AnimEntry* g_FreeList = nullptr;           // DAT_063fc01c
static int g_FreeCount = 0;                        // DAT_063fc028

// ============================================================================
// Internal helpers
// ============================================================================

static AnimEntry* AllocEntry()
{
    // Retail FUN_0627f210 pops the free list (DAT_063fc01c) or operator_new(0x1c)s a node;
    // FUN_0627f810 then copy-constructs the payload. Recycled entries stay live C++ objects,
    // so their sub-list is already empty; the clear() is defensive.
    AnimEntry* entry;
    if (g_FreeList != nullptr)
    {
        entry = g_FreeList;
        g_FreeList = g_FreeList->next;
        g_FreeCount--;
    }
    else
    {
        entry = new AnimEntry();
    }
    entry->next = nullptr;
    entry->prev = nullptr;
    entry->channel = nullptr;
    entry->sub.root = nullptr;
    entry->sub.members.clear();
    return entry;
}

static void FreeEntry(AnimEntry* entry)
{
    // No null test: every retail recycle site hands it a live node. Retail destroys the
    // embedded sub-list (FUN_0627dbb0) before recycling the node; clear() is the equivalent.
    entry->sub.members.clear();
    entry->channel = nullptr;
    entry->sub.root = nullptr;
    if (g_FreeCount < 0x7FFFFFFF)
    {
        entry->next = g_FreeList;
        g_FreeList = entry;
        g_FreeCount++;
    }
    else
    {
        delete entry;
    }
}

static void UnlinkVChannel(AnimEntry* entry)
{
    entry->prev->next = entry->next;
    entry->next->prev = entry->prev;
}

// Frees the recycled-node pool (DAT_063fc01c, depth DAT_063fc028). Retail inlines this loop
// in Shutdown, the list ctor and the list dtor.
static void FlushFreeList()
{
    AnimEntry* cur = g_FreeList;
    while (cur != nullptr)
    {
        AnimEntry* next = cur->next;
        delete cur;
        cur = next;
    }
    g_FreeList = nullptr;
    g_FreeCount = 0;
}

// DAT_063fc020: how many live lists share the node pool. Only the global VChannel list
// touches it, so it is 1 from DLL load until the atexit dtor drops it to 0 and drains the pool.
static int g_PoolListCount = 0;

// The VChannel list object DAT_063fbfec (+0 allocator, +4 head = DAT_063fbff0,
// +8 size = DAT_063fbff4). Static initialiser LAB_0627d390 (table slot 063ea04c) calls the
// ctor FUN_0627d3b0 and registers atexit(LAB_0627d460), which jumps to the dtor FUN_0627e690.
struct FVChannelList
{
    // FUN_0627d3b0
    FVChannelList()
    {
        // Two allocator copies are counted (the default-argument temporary and the list's own).
        g_PoolListCount += 2;

        AnimEntry* head;
        if (g_FreeList != nullptr)
        {
            head = g_FreeList;
            g_FreeList = head->next;
            --g_FreeCount;
        }
        else
        {
            head = new AnimEntry();
        }

        head->next = head;
        head->prev = head;
        g_VChannelSentinel = head;
        g_VChannelCount = 0;

        // The temporary allocator dies; drain the pool at zero.
        if (--g_PoolListCount == 0)
            FlushFreeList();
    }

    // FUN_0627e690
    ~FVChannelList()
    {
        AnimEntry* const head = g_VChannelSentinel;
        AnimEntry* node = head->next;
        while (node != head)
        {
            AnimEntry* const next = node->next;
            node->prev->next = node->next;
            node->next->prev = node->prev;
            FreeEntry(node);  // FUN_0627f900 payload dtor, then pool-or-delete
            --g_VChannelCount;
            node = next;
        }

        // The head goes back to the pool too.
        FreeEntry(head);

        g_VChannelSentinel = nullptr;
        g_VChannelCount = 0;

        if (--g_PoolListCount == 0)
            FlushFreeList();
    }
};

static FVChannelList g_VChannelList;   // DAT_063fbfec

// ============================================================================
// Exported functions
// ============================================================================

void __cdecl Shutdown()
{
    // FUN_0627d470. Frees only the recycled-node pool; the live VChannel list and PlaybackId
    // map are left alone (the list head lives until the atexit dtor).
    FlushFreeList();
}

void __cdecl Add(CVChannel* chan)
{
    // FUN_0627d4a0. No null test on Chan.
    AnimEntry* cur = g_VChannelSentinel->next;
    while (cur != g_VChannelSentinel)
    {
        if (cur->channel == chan)
            return;
        cur = cur->next;
    }

    int chanID = chan->GetID();
    if (chanID == -1)
        return;  // Unbound channel, skip

    AnimEntry* entry = AllocEntry();
    entry->next = g_VChannelSentinel;
    entry->prev = g_VChannelSentinel->prev;
    g_VChannelSentinel->prev->next = entry;
    g_VChannelSentinel->prev = entry;
    g_VChannelCount++;

    entry->channel = chan;

    // Retail calls GetId() three times and does not test Engine or the user data.
    CObject* const instObj = static_cast<CObject*>(DALib::g_Engine->GetInstanceUserData(chan->GetID()));
    entry->sub.root = GetRoot(instObj);

    if (instObj->m_EngineInstanceID == chan->GetID())
    {
        // The element is the engine instance's CObject, not the channel.
        entry->sub.members.push_back(instObj);
    }
}

void __cdecl Rem(CVChannel const* chan)
{
    // FUN_0627d680. First entry with Channel == Chan (pointer compare, no null test).
    AnimEntry* cur = g_VChannelSentinel->next;
    while (cur != g_VChannelSentinel)
    {
        if (cur->channel == chan)
        {
            UnlinkVChannel(cur);
            FreeEntry(cur);
            g_VChannelCount--;
            return;
        }
        cur = cur->next;
    }
}

// LAB_0627d700 (__cdecl): the IAnimation2::EnumObjects callback Add(int) passes. Context is the
// std::vector; always returns 1 so enumeration continues.
static unsigned char __cdecl CollectChannel(void* channel, void* context)
{
    static_cast<std::vector<void*>*>(context)->push_back(channel);
    return 1;
}

COMMON_API void __cdecl Add(int playbackID)
{
    // FUN_0627d8a0. No guards on the id, DALib::g_Anim / g_Channel / g_Engine or the resolved
    // instance, as in retail. An id already present is a no-op. The scratch-list pool
    // bookkeeping around the insert (DAT_063fc420/424/42c) is VC6 allocator internals.
    std::pair<PlayMap::iterator, bool> const ins = g_PlayMap.try_emplace(playbackID);
    PlayMap::iterator const it = ins.first;
    if (!ins.second)
        return;
    AnimSub& entry = it->second;

    // IAnimation2 slot 35 EnumObjects; its result is ignored.
    std::vector<void*> channels;
    DALib::g_Anim->EnumObjects(&CollectChannel, (unsigned long)playbackID, &channels);

    // LastInstance is written before the EngineInstanceId compare, so a non-matching instance
    // still counts as the last one resolved.
    CObject* lastInstance = nullptr;
    for (std::vector<void*>::const_iterator chanIt = channels.begin(); chanIt != channels.end(); ++chanIt)
    {
        unsigned long header[4];
        DALib::g_Channel->GetHeader(header, (unsigned long)*chanIt);   // IChannel slot 16
        if (header[0] != 0)
            continue;
        CObject* const inst = static_cast<CObject*>(DALib::g_Engine->GetInstanceUserData(header[3]));
        lastInstance = inst;
        if (inst->m_EngineInstanceID == (int)header[3])   // no null test
        {
            entry.members.push_back(inst);
        }
    }

    if (lastInstance != nullptr)
    {
        entry.root = GetRoot(lastInstance);
    }
    else
    {
        // Retail re-derives [lower_bound, upper_bound) for PlaybackId and erases it
        // (FUN_0627f6a0/f670/f920/f0d0), which removes the entry just inserted.
        g_PlayMap.erase(it);
    }
}

COMMON_API void __cdecl Rem(int playbackID)
{
    // FUN_0627dc80. Retail erases [lower_bound, upper_bound) with a whole-tree fast path.
    std::pair<PlayMap::iterator, PlayMap::iterator> const range = g_PlayMap.equal_range(playbackID);
    g_PlayMap.erase(range.first, range.second);
}

// ============================================================================
// Update() helpers
// ============================================================================

// FUN_0627e7d0: linear find (FUN_0627f260, not a sorted lower_bound), append on a miss, re-find
// after the insert. Update() open-codes it three more times. The scratch sets stay
// insertion-ordered vectors because that order is retail's phase-C visiting order.
template <typename T>
static std::pair<typename std::vector<T>::iterator, bool> InsertUnique(std::vector<T>& vec, T value)
{
    typename std::vector<T>::iterator it = std::find(vec.begin(), vec.end(), value);
    if (it != vec.end())
        return std::pair<typename std::vector<T>::iterator, bool>(it, false);
    vec.insert(vec.end(), 1, value);
    it = std::find(vec.begin(), vec.end(), value);
    return std::pair<typename std::vector<T>::iterator, bool>(it, true);
}

// FUN_0627e3b0, recursive scene-graph walk. A child with its own CObject (non-null and not Obj)
// is added and becomes the current object; otherwise the walk recurses with Obj. Either way it
// descends on the child's instance id, so instances without a CObject are still traversed.
static void CollectInstanceChildren(CObject* obj, long instanceID, std::vector<CObject*>& objs)
{
    // IEngine carries the instance id in a void* (EngBase/EngBase.h).
    long child = (long)(intptr_t)DALib::g_Engine->GetRelatedInstance(instanceID, 1,
                                                                   INVALID_INSTANCE_INDEX);
    while (child != -1)
    {
        CObject* const childObj = static_cast<CObject*>(DALib::g_Engine->GetInstanceUserData(child));
        if (childObj != nullptr && childObj != obj)
        {
            InsertUnique(objs, childObj);
            CollectInstanceChildren(childObj, child, objs);
        }
        else
        {
            CollectInstanceChildren(obj, child, objs);
        }
        child = (long)(intptr_t)DALib::g_Engine->GetRelatedInstance(instanceID, 1,
                                                                  (intptr_t)child);
    }
}

void __cdecl Update(float dt)
{
    // FUN_0627dda0. Phases, with three scratch sets (V1 instance ids, V2 AnimSub* whose Root
    // has a body, V3 CObject* to push into physics):
    //   A. PlaybackId map: MixerWalk each Root's instance id the first time it enters V1;
    //      record physical Roots in V2.
    //   B. VChannel list: Tick each channel, same V1 insert (no MixerWalk) and V2 insert.
    //   C. Engine->UpdateInstance for every id in V1.
    //   D. Every member of every V2 entry, plus its engine child subtree, goes into V3.
    //   E. Push each V3 object's transform into physics by m_PhysicsControlMode.
    //   F. Clear the VChannel list (FUN_0627f190): Add(VChannel*) registration is per frame.
    //   G. Erase every map entry for which FilterObjects(key) is non-zero.
    // Retail has no early-out and no null checks on Root, the members, DALib::g_Anim,
    // DALib::g_Engine or the math singleton.

    std::vector<int> seenIDs;     // retail V1
    std::vector<AnimSub*> subs;  // retail V2

    // ---- Phase A ----------------------------------------------------------
    for (PlayMap::iterator it = g_PlayMap.begin(); it != g_PlayMap.end(); ++it)
    {
        AnimSub& sub = it->second;
        int const instanceID = sub.root->m_EngineInstanceID;
        if (InsertUnique(seenIDs, instanceID).second)
        {
            // IAnimation2 slot 27. EngBase.h calls the parameter "PlaybackId", but retail
            // passes the root's engine instance id, not the map key.
            DALib::g_Anim->MixerWalk((unsigned long)instanceID, dt);
        }
        if (sub.root->m_BodyPtr != nullptr)
            subs.push_back(&sub);
    }

    // ---- Phase B ----------------------------------------------------------
    // The head always exists (static FVChannelList).
    for (AnimEntry* cur = g_VChannelSentinel->next; cur != g_VChannelSentinel; cur = cur->next)
    {
        cur->channel->Tick(dt);
        // Result discarded; the insert keeps phase C from updating an instance twice.
        InsertUnique(seenIDs, cur->sub.root->m_EngineInstanceID);
        if (cur->sub.root->m_BodyPtr != nullptr)
            subs.push_back(&cur->sub);
    }

    // ---- Phase C: IEngine slot 27 -----------------------------------------
    for (std::vector<int>::const_iterator it = seenIDs.begin(); it != seenIDs.end(); ++it)
        DALib::g_Engine->UpdateInstance(*it, 0, nullptr);

    // ---- Phase D: FUN_0627e3b0 is open-coded one level deep at the call site --
    std::vector<CObject*> objs;  // retail V3
    for (std::vector<AnimSub*>::const_iterator subIt = subs.begin(); subIt != subs.end(); ++subIt)
    {
        AnimSub const& sub = **subIt;
        for (std::list<CObject*>::const_iterator memberIt = sub.members.begin();
             memberIt != sub.members.end(); ++memberIt)
        {
            CObject* const member = *memberIt;
            InsertUnique(objs, member);
            CollectInstanceChildren(member, member->m_EngineInstanceID, objs);
        }
    }

    // ---- Phase E ----------------------------------------------------------
    for (std::vector<CObject*>::const_iterator it = objs.begin(); it != objs.end(); ++it)
    {
        CObject* const obj = *it;
        int const mode = GetTransformMode(obj);  // CObject+0x74
        if (mode == PhySys::ANIM_TECHNIQUE_GOLEM)
        {
            // Mode 1: tell the golem controller (+0x60) "be here, at rest" with the live
            // position, IVP-ordered orientation and one PhySys time; the controller's own tick
            // does the blending. Setters FUN_06343580 then FUN_06343670.
            IVP_Controller_Golem* const golem =
                static_cast<IVP_Controller_Golem*>(GetGolemController(obj));  // CObject+0x60
            if (golem == nullptr)
                continue;

            IVP_Time const now = PhySys::GetCurrentTime(obj->m_PhysicsSystemID);

            // Lazily cached singleton (DAT_063fc018), no null test.
            CI3DMathEngine* const golemMath = Acquire3DMathEngine();

            // Same (W,X,Y,Z) -> (X,Y,Z,W) rotation as the mode-2 branch.
            Quaternion golemQuat = {0.0f, 0.0f, 0.0f, 0.0f};
            golemMath->MatrixToQuaternion(golemQuat, obj->m_Orientation);
            IVP_U_Quat const golemIvpQuat = {golemQuat.x, golemQuat.y, golemQuat.z, golemQuat.w};

            Vector const golemZeroSpeed = {0.0f, 0.0f, 0.0f};

            golem->set_target_position(obj->m_WorldPosition, golemZeroSpeed, now);
            golem->set_target_quaternion(&golemIvpQuat, now, nullptr, 0.0f);
            continue;
        }
        if (mode != PhySys::ANIM_TECHNIQUE_MERGED)
            continue;

        Vector const pos = obj->m_WorldPosition;  // +0x2c..+0x34

        // Lazily cached singleton (DAT_063fc018), no null test.
        CI3DMathEngine* const math = Acquire3DMathEngine();

        Quaternion mathQuat = {0.0f, 0.0f, 0.0f, 0.0f};
        math->MatrixToQuaternion(mathQuat, obj->m_Orientation);   // slot +0x50

        // Retail rotates the dwords by one slot: Quaternion (W,X,Y,Z) becomes IVP's (X,Y,Z,W).
        IVP_U_Quat const ivpQuat = {mathQuat.x, mathQuat.y, mathQuat.z, mathQuat.w};

        // FUN_06343cc0(0, m_BodyPtr, IvpQuat, &Pos, 0), see FLControllerGolem.cpp. The fifth
        // argument is never read by the callee, so the port drops it.
        PhySys::BeamBodyToWorldPose(nullptr, obj->m_BodyPtr, &ivpQuat, pos);
    }

    // ---- Phase F: FUN_0627f190, list::erase(begin, end) ---------------------
    {
        AnimEntry* cur = g_VChannelSentinel->next;
        while (cur != g_VChannelSentinel)
        {
            AnimEntry* const next = cur->next;  // FreeEntry overwrites Cur->Next
            FreeEntry(cur);
            cur = next;
        }
        g_VChannelSentinel->next = g_VChannelSentinel;
        g_VChannelSentinel->prev = g_VChannelSentinel;
        g_VChannelCount = 0;
    }

    // ---- Phase G: IAnimation2 slot 17 FilterObjects, with the map key ------
    PlayMap::iterator playIt = g_PlayMap.begin();
    while (playIt != g_PlayMap.end())
    {
        if (DALib::g_Anim->FilterObjects((void*)(intptr_t)playIt->first) != 0)
            playIt = g_PlayMap.erase(playIt);
        else
            ++playIt;
    }
}

unsigned int __cdecl Count()
{
    // FUN_0627e480
    return (unsigned int)g_PlayMap.size() + (unsigned int)g_VChannelCount;
}

} // namespace AnimDB
