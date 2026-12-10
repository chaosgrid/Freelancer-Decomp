// The rear-view camera, one of the cockpit cameras the in-flight controller owns.
//
// Retail: freelancer.exe, Client\space\Cockpit.cpp (the rear-view camera).

#pragma once

// The smallest of the four cockpit cameras: one field, an ini loader that reads one key, and
// its own Update(). Every other method except GetName() is shared with its siblings, and the
// key handler is CHUDCamera's.

#include "GameCam.h"

#include <stddef.h>

struct CRearViewCamera : CHUDCamera
{
    char const* GetName() override;
    void Deactivate() override;
    void Update(float deltaSeconds) override;
    void DrawScene(unsigned layerFlags, unsigned param2) override;

private:
    Vector m_ViewPosition;  // [RearViewCamera] view_position, default (0, 5, 20)

public:
    // Chains to the HUDCamera ctor and then plants the default view position (0, 5, 20).
    void Construct();

    // Taking the cockpit ini path. Reads the single key
    // [RearViewCamera] view_position and warns about the obsolete [RearView] section. Returns false
    // when the file could not be opened, which is the one case the original also reports.
    bool Load(const char* cockpitINIPath);
};

// The class name, a plain string literal.
const char* RearViewCameraGetName();
