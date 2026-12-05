// The rear-view camera: ctor, ini loader and per-frame update. The other slots are shared with
// the other cockpit cameras (see RearViewCamera.h).
//
// Retail: freelancer.exe, Client\space\Cockpit.cpp (the rear-view camera, ctor 0x0051ad30).

#include "RearViewCamera.h"
#include "Space/SceneObjDraw.h"

#include "FirstPersonCamera.h"  // g_FirstPersonMathEngine (DAT_00675220, shared Cockpit.cpp cache)

#include "Common/Object.h"
#include "Common/Csys.h"         // Acquire3DMathEngine (FUN_005b73e0)
#include "Common/IObjInspectImpl.h"        // IObjRW (thiscall getters)
#include "Common/INIReader.h"
#include "DACOM/DACOM.h"
#include "X86Math/X86Math.h"

#include <math.h>
#include <string.h>

// Retail in-flight controller + 0x500, vtable .rdata 0x005dbe24.

// Constants local to this file.
namespace
{
    const char g_CockpitCpp[] = "E:\\FL\\Scratch\\Source\\Client\\space\\Cockpit.cpp";

    // .rdata 0x005dbf48: (double)(float)pi -- the yaw the rear view turns the ship's
    // orientation by.
    const double REAR_VIEW_YAW = 3.1415927410125732;
} // namespace

void CRearViewCamera::Construct()
{
    // FUN_0051ad30.
    CHUDCamera::Construct();

    m_ViewPosition = {0.0f, 5.0f, 20.0f};

    // Retail's face table 0x005dbe18 has the same one slot as HUDCamera's 0x005dc084
    // (FUN_0051d7f0); the port shares it.
}

const char* RearViewCameraGetName()
{
    // 0x0051ad70.
    return "RearView";
}

void CRearViewCamera::Update(float deltaSeconds)
{
    // LAB_0051b0d0 (slot 0x6c).
    CHUDCamera* const hud = this;
    CSpaceCamera* const space = SpaceCameraOf(hud);

    // Only with a watched client ship (CObject mask 0x503); HUDCamera's update runs either way.
    if (GameCameraWatchedShip(hud) != nullptr)
    {
        IObjRW* const object = GameCameraGetTarget(hud);

        Matrix orientation;
        orientation = object->GetTransform().rotation;

        // cos/sin kept double; per row, x' and z' both from the row's original x and z.
        // Column 1 is untouched.
        const double cosValue = cos(REAR_VIEW_YAW);
        const double sinValue = sin(REAR_VIEW_YAW);
        for (int row = 0; row < 3; ++row)
        {
            const double x = orientation.e[row][0];
            orientation.e[row][0] =
                (float)(x * cosValue - sinValue * (double)orientation.e[row][2]);
            orientation.e[row][2] =
                (float)(x * sinValue + cosValue * (double)orientation.e[row][2]);
        }

        hud->ApplyShake(&orientation);

        // The view position (retail +0x100) through the shaken orientation, using Cockpit.cpp's shared
        // math engine cache DAT_00675220.
        if (g_FirstPersonMathEngine == nullptr)
            g_FirstPersonMathEngine = Acquire3DMathEngine();
        Vector offset;
        g_FirstPersonMathEngine->TransformMatrix(
            offset, orientation,
            m_ViewPosition);

        Vector const& shipPos = object->GetPosition();
        Vector position;
        position.x = offset.x + shipPos.x;
        position.y = offset.y + shipPos.y;
        position.z = offset.z + shipPos.z;

        space->m_World = orientation;
        space->m_WorldPos = position;
        space->m_ViewDirty = 1;
    }

    hud->CHUDCamera::Update(deltaSeconds);
}

bool CRearViewCamera::Load(const char* cockpitINIPath)
{
    // FUN_0051ad80, in retail's order. The warnings carry retail's Cockpit.cpp line numbers.
    bool ok = true;

    INIReader reader;
    if (!reader.Open(cockpitINIPath, false))
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: rearview camera file not found '%s'\n",
              g_CockpitCpp, 0x6e3, cockpitINIPath);
        ok = false;
    }

    while (reader.ReadHeader())
    {
        // [m_RearView] is recognised only to warn about it; no key is read from it.
        if (reader.IsHeader("RearView"))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: [RearView] is obsolete in file %s\n",
                  g_CockpitCpp, 0x6ea, cockpitINIPath);
            continue;
        }

        if (!reader.IsHeader("RearViewCamera"))
            continue;

        while (reader.ReadValue())
        {
            if (!reader.IsValue("view_position"))
                continue;

            // Retail reads the components in the order 1, 0, 2 (FPU stack juggling); reading
            // them straight through is equivalent.
            const float x = reader.GetValueFloat(0);
            const float y = reader.GetValueFloat(1);
            const float z = reader.GetValueFloat(2);

            m_ViewPosition = {x, y, z};
        }
    }

    return ok;
}

char const* CRearViewCamera::GetName()
{
    return RearViewCameraGetName();
}

void CRearViewCamera::Deactivate()
{
    DerivedDeactivate();
}

void CRearViewCamera::DrawScene(unsigned layerFlags, unsigned param2)
{
    SpaceCameraRenderSlot78(this, layerFlags, param2);
}
