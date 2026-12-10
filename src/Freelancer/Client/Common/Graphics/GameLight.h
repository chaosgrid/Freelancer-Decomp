// CGameLight, the game light: a CEngineLight with a reference count, a place in the gamelit
// enable list, a script-driven animation (the Light::CAnimationArch records of
// fx\lightanim.ini) and an engine instance it can follow.
//
// The code is in GameLight.cpp; the base class is in EngineLight.h.
//
// Retail: freelancer.exe, Client\space\gamelit.cpp.

#pragma once

#include "EngineLight.h"
#include "Common/MetaList.h"

#include <stddef.h>

// The gamelit enable list (CGameLight::Enable links, CGameLight::Disable unlinks), chained
// through CGameLight::m_ListNext. LightGridRebuild walks head → next. Only game lights (a
// CGameLight, or the equipment light built on one) are ever on it.
CEngineLight* EngineLightGameListHead();
CEngineLight* EngineLightGameListNext(CEngineLight* light);

// ---------------------------------------------------------------------------
// CGameLight (gamelit.cpp) — extends CEngineLight.
// ---------------------------------------------------------------------------

// fx\lightanim.ini -- [LightAnim] sections, loaded by LightAnimationLoad into the global
// COwnerList<Light::CAnimationArch>.
namespace Light
{
    // One "frame = time, r, g, b, intensity" line.
    struct AnimFrame
    {
        float Time;              // GetValueFloat(0); scaled by the bind's time scale
        unsigned char Color[3];    // GetValueFloat(1..3), truncated
        float Intensity;         // GetValueFloat(4); <= 0 becomes 0.01; scaled at bind
        int EndMarker;           // 0; -1 on the last frame of a section (one-shot)
    };

    // One [LightAnim] section: its name, its frames and the spare key buffers bound lights
    // have handed back.
    struct CAnimationArch : public COwnerList<AnimFrame>  // retail: AnimationArch
    {
        // Inlined in LightAnimationLoad: COwnerList<AnimFrame>(), empty name,
        // KeyBuffers(true).
        CAnimationArch();
        // free() every spare key buffer, then ~CMetaList<void>, then
        // ~COwnerList<AnimFrame>.
        virtual ~CAnimationArch();

        unsigned NameLen;          // CopyBoundedString's return
        char Name[0x20];           // "name"; GameLightFindAnimByName stricmps it
        // malloc'd copies of the frame list that bound lights have handed back
        // (BindAnimKeys, CGameLight::AnimDetach and the CGameLight destructor append,
        // BindAnimKeys reuses the head).
        CMetaList<void> KeyBuffers;
    };
}

// COwnerList<Light::CAnimationArch>::Free and its destructor release each element through its
// virtual deleting destructor, not a bare operator delete.
template <>
inline void OwnerListDeleteData<Light::CAnimationArch>(Light::CAnimationArch* data)
{
    delete data;
}

// Called at space startup with GetFileSysPath("fx\lightanim.ini").
// Appends one CAnimationArch per [LightAnim] section.
void LightAnimationLoad(char const* path);
// COwnerList::Free on the global list; the space teardown calls it.
void LightAnimationFreeAll();

struct CGameLight;

struct GameLightAnimSlot
{
    Light::AnimFrame* Keys;      // private copy of Def's frames
    int KeyCount;
    Light::CAnimationArch* Def;
    int CurrentIndex;            // -1 = past end
    float Elapsed;
    float RangeScale;            // light Range at bind

    // Hands any previous key copy back to its CAnimationArch, then takes anim's first spare
    // KeyBuffers entry (or mallocs count * 0x10), copies the frames in with Time *= timeScale
    // and Intensity *= intensityScale, and seeds CurrentIndex from startTime.
    void BindAnimKeys(Light::CAnimationArch* anim, float rangeScale, float intensityScale,
                      float timeScale, float startTime);

    // Advance the slot by dt and push colour/radius onto light.
    void TickAnim(float dt, CGameLight* light);
};

class INIReader;

struct CGameLight : CEngineLight
{
    CGameLight();
    ~CGameLight() override;
    bool Enable() override;
    void Disable() override;
    virtual void Tick(float dt);
    static void operator delete(void* memory);

    static CGameLight* CreatePoint(Vector const* pos3, unsigned char const rgb[3], float range);

    // Caller: StarSysLeave. Every game light on the gamelit list gets ++m_RefCount, its
    // animation detached (AnimDetach's body), Disable and --m_RefCount with a delete at <= 0;
    // the ones still referenced are chained on a local list and, in a second pass, unlinked
    // from it and re-enabled through Enable.
    static void LeaveSystem();

    // Caller: the space teardown. --m_RefCount on every game light of the gamelit list (next
    // read first), deleted at <= 0. The list itself is left as is.
    static void ReleaseAll();

    CGameLight* GetListNext() const { return m_ListNext; }
    GameLightAnimSlot const& GetAnim() const { return m_Anim; }
    unsigned GetEngineIndex() const { return m_EngineIndex; }
    void SetLocalXform(Transform const& value) { m_LocalXform = value; }

private:
    CGameLight* m_ListNext;       // the gamelit enable list
    CGameLight* m_ListPrev;
    int m_RefCount;
    GameLightAnimSlot m_Anim;
    unsigned m_EngineIndex;       // -1 none
    Transform m_LocalXform;
    // Free-motion velocity: SetFreeMotionOffset sets it, Tick adds dt * it while
    // m_EngineIndex is -1.
    float m_VelocityX;
    float m_VelocityY;
    float m_VelocityZ;

public:
    // m_Anim.BindAnimKeys(anim, m_D3d.Range, intensityScale, timeScale, startTime), then
    // ++m_RefCount and true when the slot holds keys.
    bool AttachAnim(Light::CAnimationArch* anim, float intensityScale, float timeScale,
                    float startTime);

    // ++m_RefCount.
    void AddRef();

    // Drop one ref; destroy at 0.
    int Release();

    // Feed every value of the current section to CEngineLight::ReadValue, then Enable.
    // Caller: the [LightSource] branch of the system loader.
    void Load(INIReader* reader);

    // If m_Anim.Keys is set: hand the keys back to Def->KeyBuffers (when Def is set),
    // then Disable, --m_RefCount, and delete at <= 0.
    void AnimDetach();

    // Copy the free-motion velocity float[3] in.
    void SetFreeMotionOffset(float const* offset);

    // Bind to engineIndex with localXform as the local frame, place the light
    // at the instance's world transform times it, zero the free-motion velocity. No null
    // test: every caller tests the light first.
    void AttachLocalXform(int engineIndex, Transform const* localXform);
};

// A virtual Disable call, the shape of every disable site of the original.
inline void GameLightVirtualDisable(CGameLight* light)
{
    light->Disable();
}

// The game light unit's lazily acquired CI3DMathEngine. Its only readers are
// CGameLight::AttachLocalXform and CGameLight::Tick.
struct CI3DMathEngine;
extern CI3DMathEngine* g_GameLightMath;

// Construct a CGameLight in place (the CEngineLight part with LIGHT_NONE, then the CGameLight
// fields).
CGameLight* GameLightConstruct(CGameLight* light);


// The first CAnimationArch whose Name stricmps equal, else null.
Light::CAnimationArch* GameLightFindAnimByName(char const* name);


// Walks the gamelit list calling CGameLight::Tick(dt). Called from the space frame update
// immediately before LightGridRebuild, gated by GetGameOption(GAME_OPT_LIGHTING).
void GameLightTickAll(float dt);

// CGameLight's operator new: size 0x12c → Heap::Malloc on the game light pool; any other
// size → malloc. Every CGameLight goes back through CGameLight::operator delete's Heap::Free,
// whichever way it was allocated.
void* GameLightHeapAlloc(size_t size);

// Heap::Shrink on the game light pool. The space teardown calls it, right before
// LightAnimationFreeAll.
void GameLightHeapShrink();

// ---- The light grid (gamelit.cpp; read by SpaceCollectNearbyLights in SceneObjDraw.cpp) ----

// An XZ quadtree of the enabled game lights: each node covers a square cell, each payload
// holds one light and its reach.
struct FLightGridPayload
{
    FLightGridPayload* Next;
    CEngineLight* Light;
    int Ix;
    int Iz;
    int Range;
};

struct FLightGridNode
{
    FLightGridNode* Child[4];
    FLightGridPayload* Payload;
    int CellX;
    int CellZ;
    int HalfSize;
};

extern FLightGridNode g_LightGridRoot;

// The static initializer: extent 0x8ca0, halfSize 0x4650, pools threaded.
bool LightGridStaticInit();

// Rebuild the light XZ quadtree from the gamelit list.
void LightGridRebuild();
// Callers: the space teardown and StarSysLeave. The grid root emptied with halfSize = the grid
// extent / 2 (the extent is left as is) and both node pools rethreaded as free lists.
void LightGridReset();
