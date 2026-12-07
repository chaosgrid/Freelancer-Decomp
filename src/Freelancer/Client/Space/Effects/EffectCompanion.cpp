// The effect companion (an effect, its sound and its light kept as one record) and the game
// object's effect list of companions: insert, remove, sweep, clear, the part detach, the
// payload copy, the list destructors and erase, the list constructor and the stop helper.
//
// EffectCompanion is declared in EffectBase.h, the list in Objects/GameObj.h, the two Cli*
// helpers in CliLauncher.h. The members are in retail address order.
//
// Retail: freelancer.exe, no single file (FUN_004fcea0..FUN_004fd480 follow Effect.cpp's
// BeamEffect, FUN_005154a0 / FUN_00515640 lie in tradelane.cpp's range, FUN_005393e0..
// FUN_0053aab0 in Gameobj.cpp's; FUN_00502d90's file is not known).

#include "EffectBase.h"       // EffectCompanion, EffectListNode, CEffectBase
#include "Space/Objects/GameObj.h"            // GameobjEffectListStorage, GameobjEffectList, CClientGameobj
#include "CliLauncher.h"      // CliEffectListCopyPayload, CliEffectCompanionArmStop
#include "Common/Graphics/GameLight.h"       // CGameLight, GameLightVirtualDisable
#include "Common/Graphics/VisEffectArch.h" // EffectArch::m_EffectType
#include "Common/Hierarchy.h"                // IsDescendant (DetachPart)
#include "SoundManager/SoundManager.h"       // ISoundSource

#include <new>

void GameobjEffectListStorage::Insert(void const* payload)
{
    // FUN_004fcea0, on the list base (+0 allocator byte, +4 head, +8 count). No null tests: the
    // owner's constructor allocates the head (GameobjEffectListStorage).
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

unsigned char GameobjEffectListStorage::Remove(EffectCompanion* payload)
{
    // FUN_004fcef0 (list base, companion). No test of the list, its head or the companion. The
    // node is not unlinked.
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

// FUN_004fd040 (thiscall on GameObject+0x28) -- walk from the sentinel's next until the
// node is the sentinel again. A node whose particle is live (non-null, +8 bit 1 clear) is
// kept. So is one whose sound's IsActive returns non-zero, and one whose light's anim keys
// (+0xd4) are null. Every other node is unlinked (prev->Next = next, next->Prev = prev), its companion cleared (FUN_00502d90),
// the node freed (FUN_005b7e1d), and the count (+8) decremented. A kept node with a particle
// gets particle +8 |= 1 and FUN_004f7af0. No test of the list or the sentinel.
void GameobjEffectList::Sweep()
{
    EffectListNode* node = m_Head->Next;
    while (node != m_Head)
    {
        EffectCompanion* const companion = &node->Companion;
        bool keep = companion->Effect != nullptr && (companion->Effect->GetEffectFlags() & 2) == 0;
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
            companion->Effect->AddEffectFlags(1u);
            companion->Effect->LinkToTypeList();
        }
        node = node->Next;
    }
}

void GameobjEffectListStorage::Clear(int effectType)
{
    // FUN_004fd0d0. No null tests: the owner's ctor allocates the head.
    EffectListNode* const head = m_Head;
    int& countRef = m_Count;

    // Pass 1. With a filter (EffectType != 0), a node whose slot 0 is null or whose arch has
    // another EffectType is skipped. Every other node is stopped and released (both sequences
    // inlined in retail).
    for (EffectListNode* node = head->Next; node != head; node = node->Next)
    {
        if (effectType != 0)
        {
            if (node->Companion.EffectArchetype == nullptr ||
                node->Companion.EffectArchetype->GetEffectType() != effectType)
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

void GameobjEffectListStorage::DetachPart(long partIndex, CClientGameobj* newOwner)
{
    // FUN_004fd230 (on the list). Every effect node attached to PartIndex or
    // one of its descendants leaves this list: with NewOwner, one that is still alive moves to
    // the end of NewOwner's list; everything else is stopped and released.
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

        // The node's engine instance: the particle's (+0x40), else the sound's attach handle
        // (slot 39). A node with neither, or with instance -1, stays. Retail (0x004fd27f) reads
        // the particle's +0x40 through null for a node that holds only a light and faults; the
        // port leaves such a node where it is, as one with nothing.
        long instIndex = 0;
        if (particle != nullptr)
            instIndex = particle->GetEngineIndex();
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
            // Still alive: a particle without the dead bit (m_EffectFlags & 2), else an active sound,
            // else a light with no animation keys (+0xd4).
            bool alive = false;
            if (particle != nullptr && (particle->GetEffectFlags() & EFFECT_FLAG_DEACTIVATED) == 0)
                alive = true;
            else if (sound != nullptr && sound->IsActive() != 0)
                alive = true;
            else if (companion->Light != nullptr &&
                     companion->Light->GetAnim().Keys == nullptr)
                alive = true;

            if (alive)
            {
                // At the end of NewOwner's list, then the particle's owner watcher.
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

// FUN_004fd420: a new 0x18 node linked in before Where, the payload copied in with its
// references taken, ++count. A node with a null Prev links to itself.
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

void CliEffectListCopyPayload(EffectCompanion* dstSlots, EffectCompanion const* srcSlots)
{
    // FUN_004fd480: the companion copy constructor run as a placement new. Only the destination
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

void EffectCompanion::Clear()
{
    // FUN_00502d90. No test of the companion pointer; every caller passes an embedded member.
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

void EffectCompanion::Init(EffectArch* arch, CEffectBase* particle, ISoundSource* newSound,
                           CGameLight* newLight)
{
    // FUN_005154a0: +0x00 = Arch, +0x04 = Sound (third argument), +0x08 = Particle (second),
    // +0x0c = Light; then AddRef each non-null one.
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

// FUN_00515640 (on a companion) -- the stop sequence, then the release FUN_00502d90
// inlined. Also inlined at five other sites.
void EffectCompanion::StopAndClear()
{
    CliEffectCompanionArmStop(this);
    Clear();
}

GameobjEffectList::~GameobjEffectList()
{
    // FUN_005393e0: FUN_004fd0d0(0) under EH state 0 (its unwind action is FUN_0053aa40, the
    // storage destructor), then the storage destructor (the base) on the normal path.
    Clear(0);
}

GameobjEffectListStorage::~GameobjEffectListStorage()
{
    // FUN_0053aa40 (also inlined in FUN_005393e0 and FUN_005394b0).
    EffectListNode* const listHead = m_Head;
    EffectListNode* node = listHead->Next;
    while (node != listHead)
        node = Erase(node);
    ::operator delete(m_Head);
    m_Head = nullptr;
    m_Count = 0;
}

EffectListNode* GameobjEffectListStorage::Erase(EffectListNode* where)
{
    // FUN_0053aab0. Next is read before the unlink; the companion teardown is FUN_00502d90's
    // sequence inlined.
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
    // Prelude shared by FUN_004fcef0 / FUN_005139d0 / FUN_005137c0 before clear; the
    // JumpShipEffect dtor FUN_00503a80 inlines it three times. No copy tests the companion
    // pointer itself.
    // The effect's own slot 1 (dispatched): the slot holds a particle, a beam or a
    // CliEquipLight, whose slot 1 is FUN_004f7bd0 (CEffectBase::Kill).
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
    // FUN_005379b0, then the light's own vtable slot 2 -- FUN_005376f0 on a GameLight and on the
    // CliEquipLight table PTR_FUN_005da424 alike, but dispatched.
    if (companion->Light != nullptr)
    {
        CGameLight* const light = companion->Light;
        light->AnimDetach();
        GameLightVirtualDisable(companion->Light);
    }
}

GameobjEffectListStorage::GameobjEffectListStorage(unsigned char inAllocatorByte)
{
    // Inlined in FUN_005392d0.
    m_AllocatorByte = inAllocatorByte;
    EffectListNode* const newHead =
        static_cast<EffectListNode*>(::operator new(sizeof(EffectListNode)));
    newHead->Next = newHead;
    newHead->Prev = newHead;
    m_Head = newHead;
    m_Count = 0;
}
