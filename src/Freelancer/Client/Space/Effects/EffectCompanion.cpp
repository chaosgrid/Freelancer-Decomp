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
    EffectListNode* oldPrev = head->prev;
    EffectListNode* node =
        static_cast<EffectListNode*>(::operator new(sizeof(EffectListNode)));
    node->next = head;
    if (oldPrev == nullptr)
        oldPrev = node;
    node->prev = oldPrev;
    head->prev = node;
    node->prev->next = node;

    CliEffectListCopyPayload(&node->companion, static_cast<EffectCompanion const*>(payload));
    countRef = countRef + 1;
}

unsigned char GameobjEffectListStorage::Remove(EffectCompanion* payload)
{
    // FUN_004fcef0 (list base, companion). No test of the list, its head or the companion. The
    // node is not unlinked.
    EffectListNode* const head = m_Head;

    for (EffectListNode* cursor = head->next; cursor != head; cursor = cursor->next)
    {
        if (cursor->companion.m_Effect != payload->m_Effect || cursor->companion.m_Sound != payload->m_Sound ||
            cursor->companion.m_Light != payload->m_Light)
            continue;

        // Clear node-owned copies first.
        EffectCompanion nodeSlots = {cursor->companion.m_EffectArch, cursor->companion.m_Sound,
                                      cursor->companion.m_Effect, cursor->companion.m_Light};
        if (nodeSlots.m_Effect != nullptr)
        {
            nodeSlots.m_Effect->Release();
            cursor->companion.m_Effect = nullptr;
        }
        if (nodeSlots.m_Sound != nullptr)
        {
            nodeSlots.m_Sound->Release();
            cursor->companion.m_Sound = nullptr;
        }
        if (nodeSlots.m_Light != nullptr)
        {
            nodeSlots.m_Light->Release();
            cursor->companion.m_Light = nullptr;
        }
        cursor->companion.m_EffectArch = nullptr;

        CliEffectCompanionArmStop(payload);
        payload->Clear();
        return 1;
    }
    return 0;
}

// FUN_004fd040 (thiscall on GameObject+0x28) -- walk from the sentinel's next until the
// node is the sentinel again. A node whose particle is live (non-null, +8 bit 1 clear) is
// kept. So is one whose sound's IsActive returns non-zero, and one whose light's anim keys
// (+0xd4) are null. Every other node is unlinked (prev->next = next, next->prev = prev), its companion cleared (FUN_00502d90),
// the node freed (FUN_005b7e1d), and the count (+8) decremented. A kept node with a particle
// gets particle +8 |= 1 and FUN_004f7af0. No test of the list or the sentinel.
void GameobjEffectList::Sweep()
{
    EffectListNode* node = m_Head->next;
    while (node != m_Head)
    {
        EffectCompanion* const companion = &node->companion;
        bool keep = companion->m_Effect != nullptr && (companion->m_Effect->m_EffectFlags & 2) == 0;
        if (!keep && companion->m_Sound != nullptr && companion->m_Sound->IsActive() != 0)
            keep = true;
        if (!keep && companion->m_Light != nullptr && companion->m_Light->m_Anim.m_Keys == nullptr)
            keep = true;

        if (!keep)
        {
            EffectListNode* const next = node->next;
            node->prev->next = next;
            node->next->prev = node->prev;
            companion->Clear();
            ::operator delete(node);
            m_Count = m_Count - 1;
            node = next;
            continue;
        }

        if (companion->m_Effect != nullptr)
        {
            companion->m_Effect->m_EffectFlags = (unsigned char)(companion->m_Effect->m_EffectFlags | 1u);
            companion->m_Effect->LinkToTypeList();
        }
        node = node->next;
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
    for (EffectListNode* node = head->next; node != head; node = node->next)
    {
        if (effectType != 0)
        {
            if (node->companion.m_EffectArch == nullptr ||
                node->companion.m_EffectArch->m_EffectType != effectType)
                continue;
        }
        CliEffectCompanionArmStop(&node->companion);
        node->companion.Clear();
    }

    // Pass 2: erase every node, filtered or not (the clear is a no-op for those pass 1 cleared).
    EffectListNode* node = head->next;
    while (node != head)
    {
        EffectListNode* const next = node->next;
        node->prev->next = node->next;
        node->next->prev = node->prev;
        node->companion.Clear();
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

    EffectListNode* next = (*headSlot)->next;
    while (next != *headSlot)
    {
        EffectListNode* const node = next;
        next = node->next;
        EffectCompanion* const companion = &node->companion;
        CEffectBase* const particle = companion->m_Effect;
        ISoundSource* const sound = companion->m_Sound;

        // The node's engine instance: the particle's (+0x40), else the sound's attach handle
        // (slot 39). A node with neither, or with instance -1, stays. Retail (0x004fd27f) reads
        // the particle's +0x40 through null for a node that holds only a light and faults; the
        // port leaves such a node where it is, as one with nothing.
        long instIndex = 0;
        if (particle != nullptr)
            instIndex = particle->m_EngineIndex;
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
            if (particle != nullptr && (particle->m_EffectFlags & EFFECT_FLAG_DEACTIVATED) == 0)
                alive = true;
            else if (sound != nullptr && sound->IsActive() != 0)
                alive = true;
            else if (companion->m_Light != nullptr &&
                     companion->m_Light->m_Anim.m_Keys == nullptr)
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
        node->prev->next = node->next;
        node->next->prev = node->prev;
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
    node->next = where;
    EffectListNode* prev = where->prev;
    if (prev == nullptr)
        prev = node;
    node->prev = prev;
    where->prev = node;
    node->prev->next = node;
    CliEffectListCopyPayload(&node->companion, payload);
    countRef = countRef + 1;
    return node;
}

void CliEffectListCopyPayload(EffectCompanion* dstSlots, EffectCompanion const* srcSlots)
{
    // FUN_004fd480: the companion copy constructor run as a placement new. Only the destination
    // is tested (the placement-new null test); the source is read unconditionally.
    if (dstSlots == nullptr)
        return;

    void** dst = reinterpret_cast<void**>(dstSlots);
    void* const* src = reinterpret_cast<void* const*>(srcSlots);
    dst[0] = src[0];
    dst[1] = src[1];
    dst[2] = src[2];
    dst[3] = src[3];

    if (dst[2] != nullptr)
    {
        static_cast<CEffectBase*>(dst[2])->AddRef();
    }
    if (dst[1] != nullptr)
    {
        // The sound's IDAComponent::AddRef; no test of the vtable.
        static_cast<ISoundSource*>(dst[1])->AddRef();
    }
    if (dst[3] != nullptr)
        static_cast<CGameLight*>(dst[3])->AddRef();
}

void EffectCompanion::Clear()
{
    // FUN_00502d90. No test of the companion pointer; every caller passes an embedded member.
    if (m_Effect != nullptr)
    {
        m_Effect->Release();
        m_Effect = nullptr;
    }
    if (m_Sound != nullptr)
    {
        ISoundSource* const source = m_Sound;
        source->Release();
        m_Sound = nullptr;
    }
    if (m_Light != nullptr)
    {
        m_Light->Release();
        m_Light = nullptr;
    }
    m_EffectArch = nullptr;
}

void EffectCompanion::Init(EffectArch* arch, CEffectBase* particle, ISoundSource* newSound,
                           CGameLight* newLight)
{
    // FUN_005154a0: +0x00 = Arch, +0x04 = Sound (third argument), +0x08 = Particle (second),
    // +0x0c = Light; then AddRef each non-null one.
    m_Sound = newSound;
    m_EffectArch = arch;
    m_Effect = particle;
    m_Light = newLight;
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
    EffectListNode* node = listHead->next;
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
    EffectListNode* const next = node->next;
    node->prev->next = node->next;
    node->next->prev = node->prev;
    node->companion.Clear();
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
    if (companion->m_Effect != nullptr)
    {
        companion->m_Effect->Kill();
    }
    if (companion->m_Sound != nullptr)
    {
        ISoundSource* const sound = companion->m_Sound;
        float ident[12];
        ident[0] = 1.0f;
        ident[1] = 0.0f;
        ident[2] = 0.0f;
        ident[3] = 0.0f;
        ident[4] = 1.0f;
        ident[5] = 0.0f;
        ident[6] = 0.0f;
        ident[7] = 0.0f;
        ident[8] = 1.0f;
        ident[9] = 0.0f;
        ident[10] = 0.0f;
        ident[11] = 0.0f;
        sound->SetPose(-1, reinterpret_cast<const Transform*>(ident));
        companion->m_Sound->Stop();
    }
    // FUN_005379b0, then the light's own vtable slot 2 -- FUN_005376f0 on a GameLight and on the
    // CliEquipLight table PTR_FUN_005da424 alike, but dispatched.
    if (companion->m_Light != nullptr)
    {
        CGameLight* const light = companion->m_Light;
        light->AnimDetach();
        GameLightVirtualDisable(companion->m_Light);
    }
}

GameobjEffectListStorage::GameobjEffectListStorage(unsigned char inAllocatorByte)
{
    // Inlined in FUN_005392d0.
    m_AllocatorByte = inAllocatorByte;
    EffectListNode* const newHead =
        static_cast<EffectListNode*>(::operator new(sizeof(EffectListNode)));
    newHead->next = newHead;
    newHead->prev = newHead;
    m_Head = newHead;
    m_Count = 0;
}
