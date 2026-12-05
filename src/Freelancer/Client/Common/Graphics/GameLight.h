// CGameLight, the game light: a CEngineLight with a reference count, a place in the gamelit
// enable list, a script-driven animation (the Light::CAnimationArch records of
// fx\lightanim.ini) and an engine instance it can follow.
//
// The code is in GameLight.cpp; the base class is in EngineLight.h.
//
// Retail: freelancer.exe, Client\space\gamelit.cpp.

#pragma once

#include "EngineLight.h" // CEngineLight
#include "Common/MetaList.h"              // COwnerList, CMetaList, OwnerListDeleteData

#include <stddef.h>

// DAT_00675570 — gamelit enable list head (FUN_00537690 links, FUN_005376f0 unlinks), chained
// through CGameLight::ListNext (+0xC8). LightGridRebuild (FUN_00537c30) walks Head → Next.
// Only GameLights (0x12C, or the 0x130 CliEquipLight light) are ever on it.
CEngineLight* EngineLightGameListHead();
CEngineLight* EngineLightGameListNext(CEngineLight* light);

// ---------------------------------------------------------------------------
// GameLight (gamelit.cpp) — extends EngineLight to 300 bytes (0x12C).
// Retail Heap DAT_006789a4 block size is 300 (FUN_00537a90).
// ---------------------------------------------------------------------------

// Layout beyond CEngineLight (0xC8):
//   +0xC8 / +0xCC  DAT_00675570 gamelit list Next/Prev (FUN_00537690 / FUN_005376f0)
//   +0xD0          refcount (FUN_00537ac0 / FUN_00537ad0)
//   +0xD4..+0xE8   GameLightAnimSlot (FUN_005388e0 this)
//   +0xEC          engine instance (-1 = none)
//   … through +0x128
// fx\lightanim.ini -- [m_LightAnim] sections, loaded by LightAnimationLoad (FUN_00538b20) into the
// global OwnerList<Light::AnimationArch> DAT_00675558 (static constructor LAB_00538a40, atexit
// FUN_00539000). Names are retail's (RTTI .?AUAnimationArch@Light@@, .?AUAnimFrame@Light@@,
// .?AV?$MetaList@X@@ for the key-buffer list).
namespace Light
{
    // One "frame = time, r, g, b, intensity" line: operator new(0x10) in FUN_00538b20.
    struct AnimFrame
    {
        float time;              // +0x00 get_value_float(0); scaled by the bind's time scale
        unsigned char rgb[3];    // +0x04 ftol(get_value_float(1..3))
        float intensity;         // +0x08 get_value_float(4); <= 0 becomes 0.01; scaled at bind
        int endMarker;           // +0x0C 0; -1 on the last frame of a section (one-shot)
    };

    static_assert(sizeof(AnimFrame) == 0x10, "Light::AnimFrame is 0x10 bytes");

    // operator new(0x4C). vtable PTR_FUN_005de730 { FUN_00538690 deleting dtor }.
    struct CAnimationArch : public COwnerList<AnimFrame>  // retail: AnimationArch
    {
        // Inlined in FUN_00538b20: OwnerList<AnimFrame>(false) (FUN_00538ed0), empty name,
        // m_KeyBuffers(true) (FUN_00538fe0).
        CAnimationArch();
        // FUN_00538560: free() every spare key buffer, then ~MetaList<void>, then
        // ~OwnerList<AnimFrame>.
        virtual ~CAnimationArch();

        unsigned m_NameLen;          // +0x14 FUN_00417c50's return
        char m_Name[0x20];           // +0x18 "name"; FUN_00538e80 stricmps it
        // +0x38 malloc'd copies of the frame list that bound lights have handed back
        // (FUN_005388e0 / FUN_005379b0 / FUN_005375d0 append, FUN_005388e0 reuses the head).
        CMetaList<void> m_KeyBuffers;
    };
}

// OwnerList<Light::AnimationArch>::free (FUN_00538ab0) and its destructor (FUN_00539000) release
// each element through its virtual deleting destructor, not a bare operator delete.
template <>
inline void OwnerListDeleteData<Light::CAnimationArch>(Light::CAnimationArch* data)
{
    delete data;
}

static_assert(offsetof(Light::CAnimationArch, m_NameLen) == 0x14, "CAnimationArch NameLen +0x14");
static_assert(offsetof(Light::CAnimationArch, m_Name) == 0x18, "CAnimationArch Name +0x18");

// FUN_00538b20 -- __cdecl, called from FUN_0054aa80 with GetFileSysPath("fx\lightanim.ini").
// Appends one AnimationArch per [m_LightAnim] section.
void LightAnimationLoad(char const* path);
// FUN_00538ab0 -- OwnerList<Light::AnimationArch>::free on the global list; retail calls it
// from the space teardown FUN_0054aec0.
void LightAnimationFreeAll();

struct CGameLight;

struct GameLightAnimSlot
{
    Light::AnimFrame* m_Keys;      // +0x00 / Light+0xD4 private copy of Def's frames
    int m_KeyCount;                // +0x04 / +0xD8
    Light::CAnimationArch* m_Def;   // +0x08 / +0xDC
    int m_CurrentIndex;            // +0x0C / +0xE0  (-1 = past end)
    float m_Elapsed;               // +0x10 / +0xE4
    float m_RangeScale;            // +0x14 / +0xE8  light Range at bind

    // FUN_005388e0 — __thiscall on Anim slot at Light+0xD4, RET 0x14
    //   Anim, RangeScale, IntensityScale, TimeScale, StartTime
    // Hands any previous key copy back to its AnimationArch, then takes Anim's first spare
    // m_KeyBuffers entry (or mallocs count * 0x10), copies the frames in with Time *= TimeScale and
    // Intensity *= IntensityScale, and seeds m_CurrentIndex from StartTime.
    void BindAnimKeys(Light::CAnimationArch* anim, float rangeScale, float intensityScale,
                      float timeScale, float startTime);

    // FUN_005386d0 — advance Slot by Dt and push colour/radius onto Light.
    void TickAnim(float dt, CGameLight* light);
};

static_assert(sizeof(GameLightAnimSlot) == 0x18, "anim slot 0x18");

class INIReader;

struct CGameLight : CEngineLight
{
    CGameLight();
    ~CGameLight() override;
    bool Enable() override;
    void Disable() override;
    virtual void Tick(float dt);
    static void operator delete(void* memory);

    CGameLight* m_ListNext;       // +0xC8 DAT_00675570 list
    CGameLight* m_ListPrev;       // +0xCC
    int m_RefCount;               // +0xD0
    GameLightAnimSlot m_Anim;    // +0xD4
    unsigned m_EngineIndex;       // +0xEC  -1 none
    Transform m_LocalXform;       // +0xF0
    float m_VelocityX;             // +0x120 free-motion velocity: FUN_005377a0 sets it,
                                 // CGameLight::Tick adds Dt * it while EngineIndex is -1
    float m_VelocityY;             // +0x124
    float m_VelocityZ;             // +0x128

    // FUN_00537960 — __thiscall on GameLight, RET 0x10
    // GameLightAnimSlot::BindAnimKeys(slot, Anim, Light->m_D3d.Range, IntensityScale, TimeScale, StartTime);
    // then RefCount++ and true when the slot holds keys.
    bool AttachAnim(Light::CAnimationArch* anim, float intensityScale, float timeScale,
                    float startTime);

    // FUN_00537ac0 — RefCount++ at +0xD0.
    void AddRef();

    // FUN_00537ad0 — drop one ref; destroy at 0.
    int Release();

    // FUN_00537a40 — __thiscall(INI_Reader*): feed every value of the current section to
    // CEngineLight::ReadValue, then vtable slot 1 (enable). Retail caller: the [LightSource] branch of
    // the system loader.
    void Load(INIReader* reader);

    // FUN_005379b0 — if Anim.Keys is set: hand the keys back to Def->m_KeyBuffers (when Def is set),
    // then vtable slot 2 (disable), RefCount--, and the deleting destructor (slot 0) at <= 0.
    void AnimDetach();

    // FUN_005377a0 — copy velocity/offset float[3] into GameLight+0x120.
    void SetFreeMotionOffset(float const* offset3);

    // FUN_005377c0 -- bind to EngineIndex with LocalXform as the local frame, place the light
    // at the instance's world transform times it, zero the free-motion velocity. No null
    // test: every caller tests the light first.
    void AttachLocalXform(int engineIndex, Transform const* localXform);
};

static_assert(offsetof(CGameLight, m_RefCount) == 0xD0, "GameLight RefCount +0xD0");
static_assert(offsetof(CGameLight, m_Anim) == 0xD4, "GameLight Anim +0xD4");
static_assert(offsetof(CGameLight, m_Anim.m_Def) == 0xDC, "Anim.Def +0xDC");
static_assert(sizeof(CGameLight) == 0x12C, "GameLight 300 bytes");

// A GameLight's vtable slot 2 (+8), the shape of every retail disable site (none calls
// FUN_005376f0 directly).
inline void GameLightVirtualDisable(CGameLight* light)
{
    light->Disable();
}

// DAT_006789c0 -- the game light unit's lazily filled CI3DMathEngine (FUN_005b73e0 on first
// use). Its only readers are FUN_005377c0 (CGameLight::AttachLocalXform) and FUN_00537860
// (CGameLight::Tick).
struct CI3DMathEngine;
extern CI3DMathEngine* g_GameLightMath;

// FUN_005374e0 — construct GameLight in place (EngineLightInit(-1) + GameLight fields).
CGameLight* GameLightConstruct(CGameLight* light);

// FUN_00537af0 — __cdecl
CGameLight* GameLightCreatePoint(Vector const* pos3, unsigned char const rgb[3], float range);

// FUN_00538e80 — __cdecl; the first AnimationArch whose Name stricmps equal, else null.
Light::CAnimationArch* GameLightFindAnimByName(char const* name);


// FUN_00538390 — walk DAT_00675570, vtable+0xc(Dt) = CGameLight::Tick. Retail call site
// LAB_0054b000 (space ClientObj Update) immediately before LightGridRebuild, gated by
// GetGameOption(LIGHTING=0x18).
void GameLightTickAll(float dt);

// FUN_005383c0 (cdecl, caller StarSysLeave): every GameLight on DAT_00675570 gets
// ++RefCount, its animation detached (the inlined FUN_005379b0), vtable slot 2 (disable) and
// --RefCount with slot 0 (1) at <= 0; the ones still referenced are chained on a local list
// and, in a second pass, unlinked from it and re-enabled through vtable slot 1.
void GameLightLeaveSystem();

// FUN_00538520 (cdecl, caller the space teardown): --RefCount on every GameLight of
// DAT_00675570 (next read first), vtable slot 0 (1) at <= 0. The list itself is left as is.
void GameLightReleaseAll();

// FUN_00537a90 — GameLight::operator new: size==0x12c → Heap::Malloc on the GameLight pool
// (DAT_006789a4); any other size → malloc. Every GameLight goes back through FUN_005375a0's
// Heap::Free, whichever way it was allocated.
void* GameLightHeapAlloc(size_t size);

// FUN_00537ab0 — Heap::Shrink on the GameLight pool. Retail calls it from the space teardown
// FUN_0054aec0 (SpaceApp::Destroy), right before FUN_00538ab0.
void GameLightHeapShrink();

// ---- The light grid (retail gamelit.cpp; read by SpaceCollectNearbyLights in SceneObjDraw.cpp) ----

// DAT_00678980..9c — embedded light-grid root node (FUN_00537c30 / FUN_00537d20).
// Layout: Child[4] @+0, Payload @+0x10, CellX @+0x14, CellZ @+0x18, halfSize @+0x1c.
struct FLightGridPayload
{
    FLightGridPayload* next; // +0
    CEngineLight* light;     // +4
    int ix;                  // +8
    int iz;                  // +0xc
    int range;               // +0x10
};
static_assert(sizeof(FLightGridPayload) == 0x14, "payload node 0x14");

struct FLightGridNode
{
    FLightGridNode* child[4]; // +0,+4,+8,+0xc
    FLightGridPayload* payload; // +0x10
    int cellX;                // +0x14
    int cellZ;                // +0x18
    int halfSize;             // +0x1c
};
static_assert(sizeof(FLightGridNode) == 0x20, "tree node 0x20");

extern FLightGridNode g_LightGridRoot;

// LAB_00537ba0 (XC static initializer): extent 0x8ca0, halfSize 0x4650, pools threaded.
bool LightGridStaticInit();

// FUN_00537c30 — rebuild DAT_00678980 light XZ quadtree from gamelit list.
void LightGridRebuild();
// FUN_005382f0 (callers: the space teardown and StarSysLeave): the grid root emptied with halfSize = DAT_006789a0 / 2 (the extent is left as is) and both node pools
// rethreaded as free lists.
void LightGridReset();
