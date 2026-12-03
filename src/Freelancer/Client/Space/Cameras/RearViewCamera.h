// The rear-view camera: the object at retail in-flight-controller + 0x500, vtable .rdata
// 0x005dbe24, ctor 0x0051ad30, retail size 0x10c (the gap to the death camera at retail
// + 0x60c); the port's is 0x108.
//
// Retail: freelancer.exe, Client\space\Cockpit.cpp (the rear-view camera).

#pragma once

// The smallest of the four cockpit cameras: one field, an ini loader that reads one key, and
// its own update in slot 0x6c. Every slot except 0x54 and 0x6c is shared with its siblings:
//
//   +0x50  0x0051c8b0   shared    +0x64  0x0051b0a0   shared with m_FirstPerson
//   +0x54  0x0051ad70   its own, the name literal
//   +0x58  0x0051cbb0   shared with HUDCamera (install the watch)
//   +0x5c  0x0051cb90   shared    +0x68  0x0051b0b0   shared
//   +0x60  0x005172f0   shared (has-no-target)
//   +0x6c  0x0051b0d0   its own    +0x70  0x0051ad20   shared (tail-jumps to 0x0051da40)
//   +0x74  0x0051da70   shared     +0x78  0x0051b250   shared
//
// Its secondary (input) vptr is 0x005dbe18, whose single method is 0x0051d7f0 -- the same
// implementation HUDCamera uses, so m_RearView does not override the key handler.

#include "GameCam.h"

#include <stddef.h>

struct CRearViewCamera : CHUDCamera
{
    char const* GetName() override;
    void Deactivate() override;
    void Update(float deltaSeconds) override;
    void DrawScene(unsigned layerFlags, unsigned param2) override;

    Vector m_ViewPosition;  // +0xfc (retail +0x100)  [RearViewCamera] view_position, default (0, 5, 20)

    // FUN_0051ad30. Chains to the HUDCamera ctor and then plants the default view position (0, 5, 20).
    void Construct();

    // FUN_0051ad80, taking the cockpit ini path. Reads the single key
    // [RearViewCamera] view_position and warns about the obsolete [m_RearView] section. Returns false
    // when the file could not be opened, which is the one case retail also reports.
    bool Load(const char* cockpitINIPath);
};

// The death camera sits at retail controller + 0x60c and this one at + 0x500.
static_assert(sizeof(CRearViewCamera) == 0x108, "CRearViewCamera must be 0x108 (retail 0x10c)");
static_assert(offsetof(CRearViewCamera, m_ViewPosition) == 0xfc, "RV +0xfc");

// Slot 0x54 (0x0051ad70): the class name, a plain .rdata literal.
const char* RearViewCameraGetName();
