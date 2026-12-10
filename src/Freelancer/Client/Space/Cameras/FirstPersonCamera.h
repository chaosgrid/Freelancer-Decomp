// The first-person (cockpit) camera, one of the cockpit cameras the in-flight controller owns.
//
// Retail: freelancer.exe, Client\space\Cockpit.cpp.

#pragma once

// This is the only one of the four cockpit cameras that owns a mesh, and the only one whose
// ScaleEnvironmentEffects() is an empty stub rather than the shared one. Its own methods are
// GetName(), Attach(), Update(), DrawScene() and the key handler OnEvent(); the rest it shares
// with its siblings.
//
// Its ini loader is the one the in-flight init calls FIRST; all four loaders are handed the
// same cockpit path.

#include "GameCam.h"

#include "Common/Graphics/MeshHolder.h"

#include <stddef.h>

// The three (position, orientation) pairs the constructor plants. The loader overwrites the
// middle one from the cockpit mesh's "cam" part; Attach() writes the first and the eye
// position, the per-frame Update() the eye position.
struct CFirstPersonCamera : CHUDCamera
{
    void ScaleEnvironmentEffects() override;
    char const* GetName() override;
    void Attach(IObjRW* object) override;
    void Deactivate() override;
    void Update(float deltaSeconds) override;
    void DrawScene(unsigned layerFlags, unsigned param2) override;
    bool OnEvent(unsigned msgID) override;


private:
    Vector m_CockpitHPPosition;        // zeroed; the attach writes the "HpCockpit" hardpoint
    Matrix m_CockpitHPOrientation;     // identity; likewise
    Vector m_HeadPosition;             // zeroed; loader fills it from GetInstancePosition()
    Matrix m_HeadOrientation;          // identity; loader fills it from GetInstanceOrientation()
    Vector m_EyePosition;              // zeroed; the eye point the attach and update place

    // Identity, never written again; the update multiplies it onto the head orientation.
    Matrix m_EyeOrientation;

    // The cockpit mesh holder. The loader loads it from the mesh and material-library names it
    // collected, and its engine instance is the compound instance CompoundInstanceAnalyze walks
    // to find the cockpit's camera hardpoint.
    CMeshHolder m_Mesh;

    unsigned char m_JustAttached;     // ctor and attach set 1, the update clears it

public:
    // Chains to the CHUDCamera constructor, builds the mesh holder, then plants three
    // identity transforms (the original also zeroes two unused CHUDCamera bytes).
    void Construct();

    // Releases the cockpit mesh holder (destroys the engine instance, drops both material-cache
    // slots). Called by the space teardown.
    void ReleaseMesh();

    // Taking the cockpit ini path. Reads [Cockpit] (mesh and
    // material_library into 0x104-byte local strings, head_turn into two globals), warns about the
    // obsolete [Camera] header, loads the cockpit mesh, takes the head transform from its "cam"
    // part and finishes with the same 4:3 sanity check the third-person loader runs. Returns
    // nothing: a missing file and an odd aspect are FDUMP warnings only.
    void Load(const char* cockpitINIPath);
};

// [Cockpit] head_turn, which the original keeps in two globals rather than on the camera
// (30.0f / 25.0f at start; written by the loader, read by nothing).
extern float g_CockpitHeadTurnX;
extern float g_CockpitHeadTurnY;

// The cockpit cameras' lazily-filled CI3DMathEngine cache (Acquire3DMathEngine() on first use),
// read by the first-person attach/update and by the rear-view and turret updates.
struct CI3DMathEngine;
extern CI3DMathEngine* g_FirstPersonMathEngine;

// The class name, a plain string literal.
const char* FirstPersonCameraGetName();
