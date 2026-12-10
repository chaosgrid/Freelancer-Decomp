// Declarations of the solar game object (CClientSolarGameobj) and its factory
// ClientGameobjCreateSolar.
//
// Retail: freelancer.exe, Client\space\solar.cpp.

#pragma once

#include "EquippedObj.h"
#include "Common/FixedString.h"
#include "Common/FLIDMaker.h"
#include "Common/ColorRGB.h"

// The game object of a solar: stars, jump gate effects, the waypoint marker and the client keys
// of its [Object] section.
class CClientSolarGameobj : public CClientEquippedObj
{
public:
    CClientSolarGameobj();
    ~CClientSolarGameobj() override;

    // INotify.
    void Notify(Event code, void* param) override;

    // CreateOfClass(CLASS_SOLAR, arch), Open, CEqObj::Connect(INotify*).
    void Create(Archetype::CRootArchetype* arch) override;
    bool Find(unsigned const& id) override;
    void PostCreateInit() override;
    void Update(float dt) override;
    float GetPhysicalRadiusAndCenter(Vector& center) override;
    unsigned* SubmitDraw(unsigned* outLOD, CSpaceCamera* camera, unsigned cachedLOD, Transform const* xform,
                      void* extra) override;
    void OnSurfaceCollisionHit(ClientCollisionRecord const* contact, void const* b, CClientGameobj* other,
                 void const* d) override;
    void OnMunitionHit(ClientCollisionRecord const* a, void const* b, CClientGameobj* munition) override;
    void Explode(Vector const* pos) override;

    // The client half of an [Object] section, read after the spawn rewound the reader: ring,
    // burn_color, dock_script, voice, jump_effect, star; then the nebula at the position.
    void ReadINI(INIReader& reader);

    // ---- data -------------------------------------------------------------------------
    // The star (CStarSphere) a sun solar gets from its "star" key; Update ticks its intensity.
    // SceneObjDraw.cpp tests it.
    CStarSphere* StarSphere;           // constructor 0
    // "dock_script". The constructor zeroes the length and the first char only.
    FixedString<0x104> DockScript;
    unsigned char TradeLaneIdle;         // constructor 1
    ColorRGB BurnColor;                // constructor 1.0f x3; "burn_color" / 255 (ReadINI)
    IDString JumpEffectID;             // constructor IDString::Clear; "jump_effect" CreateID
    JumpGateEffect* GateEffect;                 // constructor 0; the destructor deletes it
};

// operator new + the CClientSolarGameobj constructor (SolarWorld.cpp's solar build).
CClientGameobj* ClientGameobjCreateSolar();
