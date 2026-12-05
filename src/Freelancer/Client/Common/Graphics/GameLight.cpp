// The game light (CGameLight): the gamelit enable list, the light block pool, construction and
// destruction, the free-motion and local-transform setters, the light animations of
// fx\lightanim.ini and their tick, and the walks over all game lights (tick, system leave,
// teardown).
//
// The class is described in GameLight.h; the CEngineLight base is in EngineLight.cpp.
//
// Retail: freelancer.exe, Client\space\gamelit.cpp.

#include "GameLight.h"

#include "Common/Csys.h"          // Acquire3DMathEngine
#include "Common/Heap.h"          // Heap (g_GameLightHeap)
#include "Common/INIReader.h"     // INIReader (LightAnimationLoad, CGameLight::Load)
#include "DALib/DALib.h"          // DALib::g_Engine
#include "EngBase/EngBase.h"
#include "DACOM/DACOM.h"          // g_Fdump
#include "Core/Globals.h"         // CopyBoundedString
#include "X86Math/X86Math.h"      // CI3DMathEngine::MulTransform

#include <stdlib.h>
#include <string.h>
#include <new>

// Helpers local to this file.
namespace
{
    // DAT_0067556c / DAT_00675570 / DAT_00675574 -- the gamelit enable list: count, head, tail,
    // chained through CGameLight::ListNext (+0xc8) / ListPrev (+0xcc).
    int g_GameLightCount = 0;
    CGameLight* g_GameLightHead = nullptr;
    CGameLight* g_GameLightTail = nullptr;

    // GameLight vtable slots 0 / 1 / 2, as retail dispatches them.

    void GameLightCallDestroy(CGameLight* light)
    {
        delete light;
    }

    bool GameLightCallEnable(CGameLight* light)
    {
        return light->Enable();
    }

    void GameLightCallDisable(CGameLight* light)
    {
        light->Disable();
    }
} // namespace

// The GameLight base subobject is at +0; null remains null.
CEngineLight* EngineLightGameListHead()
{
    return g_GameLightHead;
}

CEngineLight* EngineLightGameListNext(CEngineLight* light)
{
    // +0xc8 of the GameLight containing this EngineLight base.
    return static_cast<CGameLight*>(light)->m_ListNext;
}

// FUN_00537690, thiscall on a GameLight.
bool CGameLight::Enable()
{
    if (((m_Flags >> 3) & 1) != 0)
        return true;
    if (!CEngineLight::Enable())
        return false;
    // Append at the tail, count and reference.
    m_ListPrev = g_GameLightTail;
    if (g_GameLightTail != nullptr)
        g_GameLightTail->m_ListNext = this;
    else
        g_GameLightHead = this;
    g_GameLightTail = this;
    m_ListNext = nullptr;
    ++g_GameLightCount;
    ++m_RefCount;
    return true;
}

// FUN_005376f0, thiscall on a GameLight.
void CGameLight::Disable()
{
    if ((m_Flags & LIGHT_FLAG_ENABLED) == 0)
        return;
    CEngineLight::Disable();
    CGameLight* const prev = m_ListPrev;
    if (prev == nullptr)
    {
        g_GameLightHead = m_ListNext;
        if (g_GameLightHead != nullptr)
            g_GameLightHead->m_ListPrev = nullptr;
        else
            g_GameLightTail = nullptr;
    }
    else if (m_ListNext == nullptr)
    {
        g_GameLightTail = prev;
        prev->m_ListNext = nullptr;
    }
    else
    {
        prev->m_ListNext = m_ListNext;
        m_ListNext->m_ListPrev = m_ListPrev;
    }
    // Clear the links, count and reference; slot 0 (1) at <= 0.
    m_ListPrev = nullptr;
    m_ListNext = nullptr;
    --g_GameLightCount;
    int const remaining = --m_RefCount;
    if (remaining <= 0)
        GameLightCallDestroy(this);
}

void CGameLight::SetFreeMotionOffset(float const* offset3)
{
    // FUN_005377a0: Light+0x120, the free-motion velocity FUN_00537860 integrates. No null
    // tests.
    m_VelocityX = offset3[0];
    m_VelocityY = offset3[1];
    m_VelocityZ = offset3[2];
}

void CGameLight::AttachLocalXform(int engineIndex, Transform const* localXform)
{
    // FUN_005377c0 (on the game light). No null test inside: all eight retail call sites test
    // the light first.
    m_EngineIndex = engineIndex;
    m_LocalXform = *localXform;

    const float* const instRaw = (const float*)
        DALib::g_Engine->GetInstanceTransform(engineIndex);

    // DAT_006789c0.
    if (g_GameLightMath == nullptr)
        g_GameLightMath = Acquire3DMathEngine();

    Transform world;
    g_GameLightMath->MulTransform(world, *reinterpret_cast<Transform const*>(instRaw),
                                  m_LocalXform);

    // Copied to a second local first, as retail does (FUN_00410fe0).
    Transform const copy = world;
    SetTransform(&copy.rotation.e[0][0], &copy.translation);

    // The free-motion velocity = 0.
    m_VelocityX = 0.0f;
    m_VelocityY = 0.0f;
    m_VelocityZ = 0.0f;
}

// Variables local to this file.
namespace
{
    // DAT_00675558. LAB_00538a40 constructs it (FUN_00538a70) and registers FUN_00539000 with
    // atexit -- this object's static constructor and destructor.
    COwnerList<Light::CAnimationArch> g_LightAnimations;

    // DAT_006789a4 -- the GameLight block pool {m_ElementSize 0x12C, FreeList 0, m_MaxFreeCount -1,
    // m_CurrentFreeCount 0}, stored by the static initializer LAB_005374b0. FUN_00537a90 and
    // FUN_00537af0 allocate from it, FUN_005375a0 returns every deleted GameLight to it, and
    // FUN_00537ab0 shrinks it.
    Heap g_GameLightHeap(0x12c, -1);

} // namespace

CGameLight* GameLightConstruct(CGameLight* light)
{
    return ::new (light) CGameLight;
}

CGameLight::CGameLight() : CEngineLight(LIGHT_NONE)
{
    // FUN_005374e0 (thiscall). No null test; the list links +0xc8 / +0xcc are not written
    // (CGameLight::Enable sets them).
    m_RefCount = 1;
    memset(&m_Anim, 0, sizeof(m_Anim));
    m_Anim.m_CurrentIndex = -1;
    m_Anim.m_Elapsed = -1.0f;
    m_EngineIndex = 0xffffffff;
    TransformSetIdentity(m_LocalXform);
    m_VelocityX = 0.0f;
    m_VelocityY = 0.0f;
    m_VelocityZ = 0.0f;
}

CGameLight* GameLightCreatePoint(Vector const* pos3, unsigned char const rgb[3], float range)
{
    // FUN_00537af0 — __cdecl. The block comes straight from the pool (not through
    // FUN_00537a90).
    void* const mem = g_GameLightHeap.Malloc();
    // Retail (00537afe..00537b0b) skips only the constructor on a null block and then calls the
    // setters and Enable on null. The port returns null at once, as it does when the light
    // cannot be enabled; the caller (CLauncher muzzle flash, CliLauncher.cpp) tests for null.
    if (mem == nullptr)
        return nullptr;
    CGameLight* const light = GameLightConstruct(static_cast<CGameLight*>(mem));
    light->SetType(LIGHT_POINT, true);           // FUN_004110c0(1, 1)
    light->SetPosition(pos3);          // FUN_00410ef0
    light->SetColorBytesAlt(rgb);      // FUN_004115b0
    light->SetRadius(range);           // FUN_00411300
    if (light->Enable()) // vtable slot 1
        return light;

    int const remaining = --light->m_RefCount;
    if (remaining <= 0)
    {
        delete light;
    }
    // Retail (00537b62..00537b69) pushes the range as a double for this %d; the port passes it
    // as an int (truncated). Not reached: Enable always succeeds (CEngineLight::Enable).
    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Could not load light of range %d",
          "E:\\FL\\Scratch\\Source\\Client\\space\\gamelit.cpp", 0x203,
          (int)range);
    return nullptr;
}

Light::CAnimationArch::CAnimationArch()
    : COwnerList<AnimFrame>(), m_NameLen(0), m_KeyBuffers(true)
{
    m_Name[0] = '\0';
}

Light::CAnimationArch::~CAnimationArch()
{
    // FUN_00538560: free() each spare copy and clear the slot; the member's and base's
    // destructors then run as in retail.
    for (MetaNode<void>* node = m_KeyBuffers.GetHead(); node != nullptr; node = node->next)
    {
        ::free(node->data);
        node->data = nullptr;
    }
}

void LightAnimationLoad(char const* path)
{
    INIReader reader;
    if (!reader.Open(path, false) || !reader.ReadHeader())
        return;

    do
    {
        if (!reader.IsHeader("LightAnim"))
            continue;

        Light::CAnimationArch* const anim = new Light::CAnimationArch();
        Light::AnimFrame* lastFrame = nullptr; // cleared per section
        if (reader.ReadValue())
        {
            do
            {
                if (reader.IsValue("name"))
                {
                    char const* const value = reader.GetValueString();
                    if (value == nullptr)
                    {
                        anim->m_NameLen = 0;
                        anim->m_Name[0] = '\0';
                    }
                    else
                    {
                        anim->m_NameLen = CopyBoundedString(anim->m_Name, 0x20, value);
                    }
                }
                else if (reader.IsValue("frame"))
                {
                    lastFrame = new Light::AnimFrame;
                    lastFrame->time = reader.GetValueFloat(0);
                    lastFrame->rgb[0] = (unsigned char)(
                        (int)reader.GetValueFloat(1));
                    lastFrame->rgb[1] = (unsigned char)(
                        (int)reader.GetValueFloat(2));
                    lastFrame->rgb[2] = (unsigned char)(
                        (int)reader.GetValueFloat(3));
                    lastFrame->intensity = reader.GetValueFloat(4);
                    // Only a positive (or unordered) intensity is kept.
                    if (lastFrame->intensity <= 0.0f)
                        lastFrame->intensity = 0.01f;
                    lastFrame->endMarker = 0;
                    anim->Append(lastFrame);
                }
            } while (reader.ReadValue());
        }

        if (lastFrame != nullptr)
            lastFrame->endMarker = -1;
        g_LightAnimations.Append(anim);
    } while (reader.ReadHeader());
}

void LightAnimationFreeAll()
{
    // FUN_00538ab0.
    g_LightAnimations.Free();
}

Light::CAnimationArch* GameLightFindAnimByName(char const* name)
{
    // FUN_00538e80.
    for (MetaNode<Light::CAnimationArch>* node = g_LightAnimations.GetHead(); node != nullptr;
         node = node->next)
    {
        if (_stricmp(node->data->m_Name, name) == 0)
            return node->data;
    }
    return nullptr;
}

void GameLightAnimSlot::BindAnimKeys(Light::CAnimationArch* anim, float rangeScale,
                                      float intensityScale, float timeScale, float startTime)
{
    // FUN_005388e0 — thiscall on the slot, RET 0x14.
    if (m_Def != nullptr)
    {
        m_Def->m_KeyBuffers.Append(static_cast<void*>(this->m_Keys));
        this->m_Keys = nullptr;
        m_Def = nullptr;
    }

    m_Def = anim;
    MetaNode<void>* spare = anim->m_KeyBuffers.GetHead();
    Light::AnimFrame* buffer;
    if (spare != nullptr)
        buffer = static_cast<Light::AnimFrame*>(spare->data);
    else
        buffer = static_cast<Light::AnimFrame*>(malloc(anim->Count() * sizeof(Light::AnimFrame)));
    anim->m_KeyBuffers.Remove(spare); // FUN_0043cf80; a null node is a no-op
    this->m_Keys = buffer;
    m_KeyCount = (int)m_Def->Count();

    int index = 0;
    for (MetaNode<Light::AnimFrame>* node = m_Def->GetHead(); node != nullptr;
         node = node->next)
    {
        this->m_Keys[index] = *node->data;
        this->m_Keys[index].time *= timeScale;
        this->m_Keys[index].intensity *= intensityScale;
        ++index;
    }

    m_Elapsed = startTime;
    this->m_RangeScale = rangeScale;
    m_CurrentIndex = 0;

    int const count = m_KeyCount;
    Light::AnimFrame const* const keys = this->m_Keys;
    // A last key at or before the start time (ordered) ends it here.
    if (keys[count - 1].time <= startTime)
    {
        m_CurrentIndex = -1;
        return;
    }
    for (int key = 0; key < count; ++key)
    {
        // Keys at or after the start time (and unordered ones) are skipped.
        if (keys[key].time < startTime)
            m_CurrentIndex = key;
    }
}

bool CGameLight::AttachAnim(Light::CAnimationArch* anim, float intensityScale, float timeScale,
                            float startTime)
{
    // FUN_00537960.
    this->m_Anim.BindAnimKeys(anim, m_D3d.range, intensityScale, timeScale,
                            startTime);
    bool const bound = this->m_Anim.m_Keys != nullptr;
    if (bound)
        ++m_RefCount;
    return bound;
}

void GameLightAnimSlot::TickAnim(float dt, CGameLight* light)
{
    // FUN_005386d0 — thiscall on the slot, RET 8.
    Light::AnimFrame* const keys = this->m_Keys;
    if (keys == nullptr)
        return;
    if (m_CurrentIndex < 0)
        return;

    int const count = m_KeyCount;
    Light::AnimFrame const* const last = &keys[count - 1];
    // The sum stays unrounded on the x87 stack for the compares.
    double const elapsed = (double)dt + this->m_Elapsed;
    this->m_Elapsed = (float)elapsed;

    // Before the last key (or unordered) scans forward.
    if (!(elapsed >= last->time))
    {
        for (int index = m_CurrentIndex; index < count; ++index)
        {
            // Only a key strictly before Elapsed moves the index.
            if (elapsed > keys[index].time)
                m_CurrentIndex = index;
        }
    }
    else
    {
        m_CurrentIndex = -1;
    }

    int const current = m_CurrentIndex;
    if (current != -1)
    {
        Light::AnimFrame const& from = keys[current];
        Light::AnimFrame const& to = keys[current + 1];
        // The blend is rounded to float before use.
        float const blend = (float)((elapsed - from.time) /
                                               ((double)to.time - from.time));

        // Per channel in double, truncated, low byte kept.
        unsigned char rgb[3];
        for (int channel = 0; channel < 3; ++channel)
        {
            int const delta =
                (int)to.rgb[channel] - (int)from.rgb[channel];
            rgb[channel] = (unsigned char)(
                (int)(delta * (double)blend + from.rgb[channel]));
        }
        light->SetColorBytesAlt(rgb); // FUN_004115b0

        double const intensity =
            ((double)to.intensity - from.intensity) * blend + from.intensity;
        light->SetRadius((float)(intensity * m_RangeScale));
        return;
    }

    if (last->endMarker == -1)
    {
        // FUN_005379b0, inlined in retail.
        light->AnimDetach();
        return;
    }

    light->SetColorBytesAlt(last->rgb);
    light->SetRadius(last->intensity * m_RangeScale);
}

CI3DMathEngine* g_GameLightMath = nullptr; // DAT_006789c0

void CGameLight::Tick(float dt)
{
    // FUN_00537860 (thiscall, RET 4). No null test on the light: both callers (the list walk
    // FUN_00538390 through vtable slot 3 and the equip light's tick) hand a live one.
    if ((m_Flags & LIGHT_FLAG_ENABLED) == 0)
        return;
    if (m_EngineIndex == 0xffffffff)
    {
        // x87 precision: the z product is rounded to a float before its add; x and y are
        // rounded once, after theirs.
        double const xv = (double)dt * (double)m_VelocityX;
        double const yv = (double)dt * (double)m_VelocityY;
        float const zv = (float)((double)dt * (double)m_VelocityZ);
        Vector pos;
        pos.x = (float)(xv + (double)m_Position.x);
        pos.y = (float)(yv + (double)m_Position.y);
        pos.z = (float)((double)zv + (double)m_Position.z);
        this->SetPosition(&pos);
    }
    else
    {
        // No null test on the engine or the result.
        const float* const instRaw = (const float*)DALib::g_Engine->GetInstanceTransform(
            m_EngineIndex);
        if (g_GameLightMath == nullptr)
            g_GameLightMath = Acquire3DMathEngine();
        Transform world;
        g_GameLightMath->MulTransform(world, *reinterpret_cast<Transform const*>(instRaw),
                                      m_LocalXform);
        Transform const copy = world;
        SetTransform(&copy.rotation.e[0][0], &copy.translation);
    }
    if (m_Anim.m_Keys != nullptr)
        m_Anim.TickAnim(dt, this);
}

void GameLightTickAll(float dt)
{
    // FUN_00538390: each light's next is read before its vtable slot 3 runs.
    CGameLight* light = g_GameLightHead;
    while (light != nullptr)
    {
        CGameLight* const next = light->m_ListNext;
        light->Tick(dt);
        light = next;
    }
}

void GameLightLeaveSystem()
{
    // FUN_005383c0.
    CGameLight* localHead = nullptr;
    CGameLight* localTail = nullptr;
    int localCount = 0;              // never read
    CGameLight* light = g_GameLightHead;
    while (light != nullptr)
    {
        CGameLight* const next = light->m_ListNext;
        ++light->m_RefCount;
        // FUN_005379b0, inlined in retail.
        if (light->m_Anim.m_Keys != nullptr)
        {
            if (light->m_Anim.m_Def != nullptr)
            {
                // FUN_005ae700 on Def+0x38 with Keys.
                light->m_Anim.m_Def->m_KeyBuffers.Append(static_cast<void*>(light->m_Anim.m_Keys));
                light->m_Anim.m_Keys = nullptr;
                light->m_Anim.m_Def = nullptr;
            }
            GameLightCallDisable(light);
            int const afterDetach = --light->m_RefCount;
            if (afterDetach <= 0)
            {
                GameLightCallDestroy(light);
                // Retail (0x00538441) goes on with the destroyed light: it disables it again,
                // releases it a second time and may relink and re-enable it. The port moves on
                // to the next light.
                light = next;
                continue;
            }
        }
        GameLightCallDisable(light);
        int const remaining = --light->m_RefCount;
        if (remaining <= 0)
        {
            GameLightCallDestroy(light);
            // Retail (0x0053846d) skips the relink only for exactly 0 and relinks a light whose
            // count went negative after destroying it. The port relinks no destroyed light.
            light = next;
            continue;
        }
        light->m_ListPrev = localTail;
        if (localTail != nullptr)
            localTail->m_ListNext = light;
        else
            localHead = light;
        ++localCount;
        localTail = light;
        light->m_ListNext = nullptr;
        light = next;
    }
    (void)localCount;

    // Each local entry unlinked from its neighbours, its links cleared, then re-enabled.
    light = localHead;
    while (light != nullptr)
    {
        CGameLight* const prev = light->m_ListPrev;
        CGameLight* const next = light->m_ListNext;
        if (prev == nullptr)
        {
            if (next != nullptr)
                next->m_ListPrev = nullptr;
        }
        else if (next == nullptr)
        {
            prev->m_ListNext = nullptr;
        }
        else
        {
            prev->m_ListNext = next;
            next->m_ListPrev = light->m_ListPrev;
        }
        light->m_ListPrev = nullptr;
        light->m_ListNext = nullptr;
        GameLightCallEnable(light);
        light = next;
    }
}

void GameLightReleaseAll()
{
    // FUN_00538520. The list itself is not touched.
    CGameLight* light = g_GameLightHead;
    while (light != nullptr)
    {
        CGameLight* const next = light->m_ListNext;
        int const remaining = --light->m_RefCount;
        if (remaining <= 0)
            GameLightCallDestroy(light);
        light = next;
    }
}

void* GameLightHeapAlloc(size_t size)
{
    // FUN_00537a90 — GameLight::operator new.
    if (size != 0x12c)
        return malloc(size);
    return g_GameLightHeap.Malloc();
}

void GameLightHeapShrink()
{
    // FUN_00537ab0.
    g_GameLightHeap.Shrink();
}

void CGameLight::AddRef()
{
    // FUN_00537ac0 (thiscall). No null test (every caller tests or dereferences the light
    // first).
    m_RefCount = m_RefCount + 1;
}

int CGameLight::Release()
{
    // FUN_00537ad0 (thiscall): at <= 0 the deleting destructor (vtable slot 0); the new count
    // returned. No null test.
    int const next = m_RefCount - 1;
    m_RefCount = next;
    if (next <= 0)
    {
        delete this;
    }
    return next;
}

void CGameLight::AnimDetach()
{
    // FUN_005379b0.
    if (m_Anim.m_Keys == nullptr)
        return;
    if (m_Anim.m_Def != nullptr)
    {
        m_Anim.m_Def->m_KeyBuffers.Append(static_cast<void*>(m_Anim.m_Keys));
        m_Anim.m_Keys = nullptr;
        m_Anim.m_Def = nullptr;
    }

    Disable(); // vtable slot 2
    int const remaining = --m_RefCount;
    if (remaining <= 0)
        delete this; // vtable slot 0
}

void CGameLight::Load(INIReader* reader)
{
    // FUN_00537a40 — __thiscall, RET 4: every value of the [LightSource] section goes to
    // FUN_00411690 (value string fetched before the key name, as retail does), then vtable
    // slot 1 (enable).
    while (reader->ReadValue())
    {
        char const* const value = reader->GetValueString();
        char const* const name = reader->GetNamePtr();
        this->ReadValue(name, value);
    }
    Enable(); // vtable slot 1
}

CGameLight::~CGameLight()
{
    Light::CAnimationArch* const def = m_Anim.m_Def;
    if (def != nullptr)
    {
        def->m_KeyBuffers.Append(static_cast<void*>(m_Anim.m_Keys));
        m_Anim.m_Keys = nullptr;
        m_Anim.m_Def = nullptr;
    }
}

void CGameLight::operator delete(void* memory)
{
    g_GameLightHeap.Free(memory);
}

// DAT_00678980..9c -- the grid's root node (the layout is in GameLight.h).
FLightGridNode g_LightGridRoot = {};

// Variables and helpers local to this file.
// Helpers local to this file.
namespace
{
    // DAT_00675578 — 256×0x14 payload pool; free head DAT_00676978.
    FLightGridPayload g_LightPayloadPool[256] = {};
    FLightGridPayload* g_LightPayloadFree = nullptr;

    // DAT_0067697c — 256×0x20 tree pool; free head DAT_0067897c.
    FLightGridNode g_LightTreePool[256] = {};
    FLightGridNode* g_LightTreeFree = nullptr;

    // The body shared by LAB_00537ba0, FUN_00537c30 and FUN_005382f0: the root's first seven
    // dwords (DAT_00678980..98) zeroed, halfSize (DAT_0067899c) set, and each pool rethreaded
    // through its first dword only (element i -> element i-1, the head the last element).
    void LightGridResetPools(int rootHalfSize)
    {
        g_LightGridRoot.child[0] = nullptr;
        g_LightGridRoot.child[1] = nullptr;
        g_LightGridRoot.child[2] = nullptr;
        g_LightGridRoot.child[3] = nullptr;
        g_LightGridRoot.payload = nullptr;
        g_LightGridRoot.cellX = 0;
        g_LightGridRoot.cellZ = 0;
        g_LightGridRoot.halfSize = rootHalfSize;

        FLightGridPayload* payloadPrev = nullptr;
        for (int i = 0; i < 256; ++i)
        {
            g_LightPayloadPool[i].next = payloadPrev;
            payloadPrev = &g_LightPayloadPool[i];
        }
        g_LightPayloadFree = payloadPrev;

        FLightGridNode* treePrev = nullptr;
        for (int i = 0; i < 256; ++i)
        {
            g_LightTreePool[i].child[0] = treePrev;
            treePrev = &g_LightTreePool[i];
        }
        g_LightTreeFree = treePrev;
    }

    // DAT_006789a0 -- the grid extent: 0x8ca0 from the static initializer, 0x30d40 once
    // FUN_00537c30 has run. FUN_005382f0 halves it into the root's halfSize.
    int g_LightGridExtent = 0;

    FLightGridNode* LightGridAllocTreeNode()
    {
        FLightGridNode* node = g_LightTreeFree;
        if (node == nullptr)
            return nullptr;
        g_LightTreeFree = reinterpret_cast<FLightGridNode*>(node->child[0]);
        node->child[0] = nullptr;
        node->child[1] = nullptr;
        node->child[2] = nullptr;
        node->child[3] = nullptr;
        node->payload = nullptr;
        return node;
    }

    FLightGridPayload* LightGridAllocPayload()
    {
        FLightGridPayload* node = g_LightPayloadFree;
        if (node == nullptr)
            return nullptr;
        g_LightPayloadFree = node->next;
        node->next = nullptr;
        return node;
    }

    // FUN_00537d20 — insert light record into the XZ quadtree (thiscall on pool owner).
    void LightGridInsert(FLightGridNode* node, int const* record5)
    {
        if (node == nullptr || record5 == nullptr)
            return;

        int radius = record5[4];
        FLightGridNode* cur = node;
        while (radius <= cur->halfSize)
        {
            int relX = record5[2] - cur->cellX;
            int relZ = record5[3] - cur->cellZ;

            if (relX < radius)
            {
                if (relZ < radius)
                {
                    FLightGridNode* child = cur->child[1];
                    if (child == nullptr)
                    {
                        child = LightGridAllocTreeNode();
                        if (child == nullptr)
                            goto AfterChild1;
                        int half = cur->halfSize / 2;
                        child->halfSize = half;
                        child->cellX = cur->cellX - half;
                        child->cellZ = cur->cellZ - half;
                        cur->child[1] = child;
                    }
                    LightGridInsert(child, record5);
                }
            AfterChild1:
                if (-relZ < radius)
                {
                    FLightGridNode* child = cur->child[3];
                    if (child == nullptr)
                    {
                        child = LightGridAllocTreeNode();
                        if (child == nullptr)
                            goto AfterChild3;
                        int half = cur->halfSize / 2;
                        child->halfSize = half;
                        child->cellX = cur->cellX - half;
                        child->cellZ = cur->cellZ + half;
                        cur->child[3] = child;
                    }
                    LightGridInsert(child, record5);
                }
            }
        AfterChild3:
            if (radius <= -relX)
                return;
            if (relZ < radius)
            {
                FLightGridNode* child = cur->child[0];
                if (child == nullptr)
                {
                    child = LightGridAllocTreeNode();
                    if (child == nullptr)
                        goto AfterChild0;
                    int half = cur->halfSize / 2;
                    child->halfSize = half;
                    child->cellX = cur->cellX + half;
                    child->cellZ = cur->cellZ - half;
                    cur->child[0] = child;
                }
                LightGridInsert(child, record5);
            }
        AfterChild0:
            if (radius <= -relZ)
                return;
            {
                FLightGridNode* child = cur->child[2];
                if (child == nullptr)
                {
                    child = LightGridAllocTreeNode();
                    if (child == nullptr)
                        return;
                    int half = cur->halfSize / 2;
                    child->halfSize = half;
                    child->cellX = cur->cellX + half;
                    child->cellZ = cur->cellZ + half;
                    cur->child[2] = child;
                }
                radius = record5[4];
                cur = child;
            }
        }

        FLightGridPayload* payload = LightGridAllocPayload();
        if (payload == nullptr)
            return;
        payload->next = cur->payload;
        payload->light = reinterpret_cast<CEngineLight*>((uintptr_t)(
            (unsigned)record5[1]));
        payload->ix = record5[2];
        payload->iz = record5[3];
        payload->range = record5[4];
        cur->payload = payload;
    }

    // FUN_00537c30 — reset pools + insert every Flags&8 light from DAT_00675570.
    void LightGridRebuildImpl()
    {
        g_LightGridExtent = 0x30d40;
        LightGridResetPools(0x186a0);

        for (CEngineLight* light = EngineLightGameListHead(); light != nullptr;
             light = EngineLightGameListNext(light))
        {
            if ((light->m_Flags & LIGHT_FLAG_ENABLED) == 0)
                continue;
            int record[5];
            record[0] = 0;
            record[1] = (int)reinterpret_cast<uintptr_t>(light);
            record[2] = (int)light->m_Position.x;
            record[3] = (int)light->m_Position.z;
            record[4] = (int)light->m_D3d.range;
            LightGridInsert(&g_LightGridRoot, record);
        }
    }
} // namespace

// LAB_00537ba0 (XC static initializer): extent 0x8ca0, halfSize 0x4650, pools threaded.
bool LightGridStaticInit()
{
    g_LightGridExtent = 0x8ca0;
    LightGridResetPools(0x4650);
    return true;
}

void LightGridRebuild()
{
    LightGridRebuildImpl();
}

void LightGridReset()
{
    // FUN_005382f0: halfSize = DAT_006789a0 / 2 (signed, rounds toward zero), then the same
    // root/pool reset.
    LightGridResetPools(g_LightGridExtent / 2);
}
