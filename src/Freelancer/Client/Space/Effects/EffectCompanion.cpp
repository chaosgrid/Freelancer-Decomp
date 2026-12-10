// The effect companion (an effect, its sound and its light kept as one record) and the game
// object's effect list of companions: insert, remove, sweep, clear, the part detach, the
// payload copy, the list destructors and erase, the list constructor and the stop helper.
//
// EffectCompanion is declared in EffectBase.h, the list in Objects/GameObj.h, the two Cli*
// helpers in CliLauncher.h.
//
// Retail: freelancer.exe, no single file (the list functions follow Effect.cpp's beam effect,
// Init and StopAndClear lie among tradelane.cpp's functions, the list destructors and Erase
// among Gameobj.cpp's; the file of EffectCompanion::Clear is not known).

#include "EffectBase.h"
#include "Space/Objects/GameObj.h"
#include "CliLauncher.h"
#include "Common/Graphics/GameLight.h"
#include "Common/Graphics/VisEffectArch.h"
#include "Common/Hierarchy.h"
#include "SoundManager/SoundManager.h"

#include <new>

// Retail: 0x004fcea0
void GameobjEffectListStorage::Insert(void const* payload)
{
    // No null tests: the owner's constructor allocates the head (GameobjEffectListStorage).
    int& countRef = m_Count;

    EffectListNode* head = m_Head;
    EffectListNode* oldPrev = head->Prev;
    EffectListNode* node =
        static_cast<EffectListNode*>(::operator new(sizeof(EffectListNode)));
    node->Next = head;
    if (oldPrev == nullptr)
        oldPrev = node;
    node->Prev = oldPrev;
    head->Prev = node;
    node->Prev->Next = node;

    CliEffectListCopyPayload(&node->Companion, static_cast<EffectCompanion const*>(payload));
    countRef = countRef + 1;
}

// Retail: 0x004fcef0
unsigned char GameobjEffectListStorage::Remove(EffectCompanion* payload)
{
    // No test of the list, its head or the companion. The node is cleared but not unlinked;
    // the original does the same.
    EffectListNode* const head = m_Head;

    for (EffectListNode* cursor = head->Next; cursor != head; cursor = cursor->Next)
    {
        if (cursor->Companion.Effect != payload->Effect || cursor->Companion.Sound != payload->Sound ||
            cursor->Companion.Light != payload->Light)
            continue;

        // Clear node-owned copies first.
        EffectCompanion nodeSlots = {cursor->Companion.EffectArchetype, cursor->Companion.Sound,
                                      cursor->Companion.Effect, cursor->Companion.Light};
        if (nodeSlots.Effect != nullptr)
        {
            nodeSlots.Effect->Release();
            cursor->Companion.Effect = nullptr;
        }
        if (nodeSlots.Sound != nullptr)
        {
            nodeSlots.Sound->Release();
            cursor->Companion.Sound = nullptr;
        }
        if (nodeSlots.Light != nullptr)
        {
            nodeSlots.Light->Release();
            cursor->Companion.Light = nullptr;
        }
        cursor->Companion.EffectArchetype = nullptr;

        CliEffectCompanionArmStop(payload);
        payload->Clear();
        return 1;
    }
    return 0;
}

// Walks from the sentinel's next until the node is the sentinel again. A node whose particle
// is live (non-null, EFFECT_FLAG_DEACTIVATED clear) is kept. So is one whose sound's IsActive
// returns non-zero, and one whose light's anim keys are null. Every other node is unlinked,
// its companion cleared, the node freed and the count decremented. A kept node with a
// particle gets EFFECT_FLAG_LIVE and LinkToTypeList. No test of the list or the sentinel.
// Retail: 0x004fd040
void GameobjEffectList::Sweep()
{
    EffectListNode* node = m_Head->Next;
    while (node != m_Head)
    {
        EffectCompanion* const companion = &node->Companion;
        bool keep = companion->Effect != nullptr && (companion->Effect->EffectFlags & 2) == 0;
        if (!keep && companion->Sound != nullptr && companion->Sound->IsActive() != 0)
            keep = true;
        if (!keep && companion->Light != nullptr && companion->Light->GetAnim().Keys == nullptr)
            keep = true;

        if (!keep)
        {
            EffectListNode* const next = node->Next;
            node->Prev->Next = next;
            node->Next->Prev = node->Prev;
            companion->Clear();
            ::operator delete(node);
            m_Count = m_Count - 1;
            node = next;
            continue;
        }

        if (companion->Effect != nullptr)
        {
            companion->Effect->EffectFlags |= 1u;
            companion->Effect->LinkToTypeList();
        }
        node = node->Next;
    }
}

// Retail: 0x004fd0d0
void GameobjEffectListStorage::Clear(int effectType)
{
    // No null tests: the owner's constructor allocates the head.
    EffectListNode* const head = m_Head;
    int& countRef = m_Count;

    // Pass 1. With a filter (effectType != 0), a node whose EffectArchetype is null or whose
    // arch has another EffectType is skipped. Every other node is stopped and released.
    for (EffectListNode* node = head->Next; node != head; node = node->Next)
    {
        if (effectType != 0)
        {
            if (node->Companion.EffectArchetype == nullptr ||
                node->Companion.EffectArchetype->EffectType != effectType)
                continue;
        }
        CliEffectCompanionArmStop(&node->Companion);
        node->Companion.Clear();
    }

    // Pass 2: erase every node, filtered or not (the clear is a no-op for those pass 1 cleared).
    EffectListNode* node = head->Next;
    while (node != head)
    {
        EffectListNode* const next = node->Next;
        node->Prev->Next = node->Next;
        node->Next->Prev = node->Prev;
        node->Companion.Clear();
        ::operator delete(node);
        countRef = countRef - 1;
        node = next;
    }
}

// Retail: 0x004fd230
void GameobjEffectListStorage::DetachPart(long partIndex, CClientGameobj* newOwner)
{
    // Every effect node attached to partIndex or one of its descendants leaves this list: with
    // newOwner, one that is still alive moves to the end of newOwner's list; everything else
    // is stopped and released.
    EffectListNode* const* const headSlot = &m_Head;
    int& countRef = m_Count;

    EffectListNode* next = (*headSlot)->Next;
    while (next != *headSlot)
    {
        EffectListNode* const node = next;
        next = node->Next;
        EffectCompanion* const companion = &node->Companion;
        CEffectBase* const particle = companion->Effect;
        ISoundSource* const sound = companion->Sound;

        // The node's engine instance: the particle's EngineIndex, else the sound's attach
        // handle. A node with neither, or with instance -1, stays. The original reads the
        // particle's EngineIndex through null for a node that holds only a light and faults;
        // here such a node stays where it is, as one with nothing.
        long instIndex = 0;
        if (particle != nullptr)
            instIndex = particle->EngineIndex;
        else if (sound != nullptr)
            instIndex = sound->GetAttachHandle();
        else
            continue;
        if (instIndex == -1)
            continue;

        if (!IsDescendant(partIndex, instIndex))
            continue;

        bool moved = false;
        if (newOwner != nullptr)
        {
            // Still alive: a particle without EFFECT_FLAG_DEACTIVATED, else an active sound, else
            // a light with no animation keys.
            bool alive = false;
            if (particle != nullptr && (particle->EffectFlags & EFFECT_FLAG_DEACTIVATED) == 0)
                alive = true;
            else if (sound != nullptr && sound->IsActive() != 0)
                alive = true;
            else if (companion->Light != nullptr &&
                     companion->Light->GetAnim().Keys == nullptr)
                alive = true;

            if (alive)
            {
                // At the end of newOwner's list, then the particle's owner watcher.
                newOwner->m_EffectList.InsertBefore(newOwner->m_EffectList.m_Head, companion);
                if (particle != nullptr)
                    particle->SetOwner(newOwner);
                moved = true;
            }
        }

        if (!moved)
        {
            CliEffectCompanionArmStop(companion);
            companion->Clear();
        }

        // Unlink; the clear drops this node's references after a move.
        node->Prev->Next = node->Next;
        node->Next->Prev = node->Prev;
        companion->Clear();
        ::operator delete(node);
        countRef = countRef - 1;
    }
}

// A new node linked in before where, the payload copied in with its
// references taken, ++count. A node with a null Prev links to itself.
// Retail: 0x004fd420
EffectListNode* GameobjEffectListStorage::InsertBefore(EffectListNode* where,
                                                       EffectCompanion const* payload)
{
    int& countRef = m_Count;
    EffectListNode* const node =
        static_cast<EffectListNode*>(::operator new(sizeof(EffectListNode)));
    node->Next = where;
    EffectListNode* prev = where->Prev;
    if (prev == nullptr)
        prev = node;
    node->Prev = prev;
    where->Prev = node;
    node->Prev->Next = node;
    CliEffectListCopyPayload(&node->Companion, payload);
    countRef = countRef + 1;
    return node;
}

// Retail: 0x004fd480
void CliEffectListCopyPayload(EffectCompanion* dstSlots, EffectCompanion const* srcSlots)
{
    // The companion copy constructor run as a placement new. Only the destination
    // is tested (the placement-new null test); the source is read unconditionally.
    if (dstSlots == nullptr)
        return;

    dstSlots->EffectArchetype = srcSlots->EffectArchetype;
    dstSlots->Sound = srcSlots->Sound;
    dstSlots->Effect = srcSlots->Effect;
    dstSlots->Light = srcSlots->Light;

    if (dstSlots->Effect != nullptr)
    {
        dstSlots->Effect->AddRef();
    }
    if (dstSlots->Sound != nullptr)
    {
        // The sound's IDAComponent::AddRef; no test of the vtable.
        dstSlots->Sound->AddRef();
    }
    if (dstSlots->Light != nullptr)
        dstSlots->Light->AddRef();
}

// Retail: 0x00502d90
void EffectCompanion::Clear()
{
    // No test of the companion pointer; every caller passes an embedded member.
    if (Effect != nullptr)
    {
        Effect->Release();
        Effect = nullptr;
    }
    if (Sound != nullptr)
    {
        ISoundSource* const source = Sound;
        source->Release();
        Sound = nullptr;
    }
    if (Light != nullptr)
    {
        Light->Release();
        Light = nullptr;
    }
    EffectArchetype = nullptr;
}

// Retail: 0x005154a0
void EffectCompanion::Init(EffectArch* arch, CEffectBase* particle, ISoundSource* newSound,
                           CGameLight* newLight)
{
    // Sound from the third argument, Effect from the second; then AddRef each non-null one.
    Sound = newSound;
    EffectArchetype = arch;
    Effect = particle;
    Light = newLight;
    if (particle != nullptr)
        particle->AddRef();
    if (newSound != nullptr)
        newSound->AddRef();
    if (newLight != nullptr)
        newLight->AddRef();
}

// The stop sequence, then Clear. The original also writes it out at five other sites.
// Retail: 0x00515640
void EffectCompanion::StopAndClear()
{
    CliEffectCompanionArmStop(this);
    Clear();
}

// Retail: 0x005393e0
GameobjEffectList::~GameobjEffectList()
{
    // Clear(0), then the storage destructor (the base), which also runs when Clear throws.
    Clear(0);
}

// Retail: 0x0053aa40
GameobjEffectListStorage::~GameobjEffectListStorage()
{
    EffectListNode* const listHead = m_Head;
    EffectListNode* node = listHead->Next;
    while (node != listHead)
        node = Erase(node);
    ::operator delete(m_Head);
    m_Head = nullptr;
    m_Count = 0;
}

// Retail: 0x0053aab0
EffectListNode* GameobjEffectListStorage::Erase(EffectListNode* where)
{
    // Next is read before the unlink; the companion teardown is EffectCompanion::Clear.
    EffectListNode* const node = where;
    EffectListNode* const next = node->Next;
    node->Prev->Next = node->Next;
    node->Next->Prev = node->Prev;
    node->Companion.Clear();
    ::operator delete(node);
    m_Count = m_Count - 1;
    return next;
}

void CliEffectCompanionArmStop(EffectCompanion* companion)
{
    // The prelude GameobjEffectListStorage::Remove and two other callers run before a clear;
    // the jump-ship effect's destructor repeats it three times. No copy tests the companion
    // pointer itself.
    // The effect's own Kill (dispatched): the slot holds a particle, a beam or a
    // CCliEquipLight.
    if (companion->Effect != nullptr)
    {
        companion->Effect->Kill();
    }
    if (companion->Sound != nullptr)
    {
        ISoundSource* const sound = companion->Sound;
        Transform ident;
        TransformSetIdentity(ident);
        sound->SetPose(-1, &ident);
        companion->Sound->Stop();
    }
    // AnimDetach, then the light's own disable, the same on a CGameLight and a CCliEquipLight
    // but dispatched.
    if (companion->Light != nullptr)
    {
        CGameLight* const light = companion->Light;
        light->AnimDetach();
        GameLightVirtualDisable(companion->Light);
    }
}

GameobjEffectListStorage::GameobjEffectListStorage(unsigned char inAllocatorByte)
{
    m_AllocatorByte = inAllocatorByte;
    EffectListNode* const newHead =
        static_cast<EffectListNode*>(::operator new(sizeof(EffectListNode)));
    newHead->Next = newHead;
    newHead->Prev = newHead;
    m_Head = newHead;
    m_Count = 0;
}
