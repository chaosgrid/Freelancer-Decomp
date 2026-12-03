// Declarations of the solar game object (CClientSolarGameobj) and its factory
// ClientGameobjCreateSolar.
//
// Retail: freelancer.exe, Client\space\solar.cpp.

#pragma once

#include "EquippedObj.h" // CClientEquippedObj
#include "Common/FixedString.h"        // FixedString (+0xe8)
#include "Common/FLIDMaker.h"          // IDString (+0x200)
#include "../../Common/ColorRGB.h"     // ColorRGB (+0x1f4)

class CClientSolarGameobj : public CClientEquippedObj
{
public:
    // FUN_005475b0.
    CClientSolarGameobj();
    // FUN_00547680; deleting wrapper FUN_00547650.
    ~CClientSolarGameobj() override;

    // INotify -- FUN_005478f0.
    void Notify(Event code, void* param) override;

    // 90 +0x168 FUN_005477d0: FUN_00539bc0(0x303, Arch), open, CEqObj::connect(INotify*).
    void Create(Archetype::CRootArchetype* arch) override;
    // 91 +0x16c FUN_00547760.
    bool Find(unsigned const& id) override;
    // 92 +0x170 FUN_00547850.
    void PostCreateInit() override;
    // 93 +0x174 FUN_00547880.
    void Update(float dt) override;
    // 94 +0x178 FUN_00548110.
    float GetPhysicalRadiusAndCenter(Vector& center) override;
    // 98 +0x188 FUN_00548220.
    unsigned* SubmitDraw(unsigned* outLOD, CSpaceCamera* camera, unsigned cachedLOD, Transform const* xform,
                      void* extra) override;
    // 104 +0x1a0 FUN_00548520.
    void OnSurfaceCollisionHit(ClientCollisionRecord const* contact, void const* b, CClientGameobj* other,
                 void const* d) override;
    // 105 +0x1a4 FUN_00548570.
    void OnMunitionHit(ClientCollisionRecord const* a, void const* b, CClientGameobj* munition) override;
    // 108 +0x1b0 FUN_005485b0.
    void Explode(Vector const* pos) override;

    // FUN_005485c0 -- the client half of an [Object] section, read after the spawn FUN_00548a20
    // rewound the reader: ring, burn_color, dock_script, voice, m_JumpEffect, star; then the
    // nebula at the position.
    void ReadINI(INIReader& reader);

    // ---- data -------------------------------------------------------------------------
    // +0xe4 -- the star (StarEffects::Star, CStarSphere, vtable 005db658) a sun solar gets from
    // its "star" key (FUN_0050c630); the update ticks it through its slot 2.
    // SceneObjDraw.cpp tests it.
    CStarSphere* m_StarSphere;           // +0xe4  ctor 0
    // +0xe8 -- "dock_script". The ctor zeroes the length and the first char only.
    FixedString<0x104> m_DockScript;         // +0xe8 .. +0x1ef
    unsigned char m_TradeLaneIdle;         // +0x1f0 ctor 1
    ColorRGB m_BurnColor;                // +0x1f4 ctor 1.0f x3; "burn_color" / 255 (ReadINI)
    IDString m_JumpEffectID;             // +0x200 ctor ID_String::clear; "m_JumpEffect" CreateID
    JumpGateEffect* m_JumpGateEffect;                 // +0x204 ctor 0; the dtor runs FUN_00502e40 and frees it
};
static_assert(offsetof(CClientSolarGameobj, m_DockScript) == 0xe8, "Solar +0xe8 dock_script");
static_assert(offsetof(CClientSolarGameobj, m_BurnColor) == 0x1f4, "Solar +0x1f4 burn_color");
static_assert(offsetof(CClientSolarGameobj, m_TradeLaneIdle) == 0x1f0, "Solar +0x1f0");
static_assert(offsetof(CClientSolarGameobj, m_JumpEffectID) == 0x200, "Solar +0x200");
static_assert(sizeof(CClientSolarGameobj) == 0x208, "Solar sizeof 0x208");

// operator new + the Solar constructor FUN_005475b0 (SolarWorld.cpp's solar build).
CClientGameobj* ClientGameobjCreateSolar();
