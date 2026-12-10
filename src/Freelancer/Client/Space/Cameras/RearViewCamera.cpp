// The rear-view camera: ctor, ini loader and per-frame update. The other slots are shared with
// the other cockpit cameras (see RearViewCamera.h).
//
// Retail: freelancer.exe, Client\space\Cockpit.cpp (the rear-view camera).

#include "RearViewCamera.h"

#include "FirstPersonCamera.h"  // g_FirstPersonMathEngine, the math engine the cockpit cameras share

#include "Common/Object.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "DACOM/DACOM.h"
#include "X86Math/X86Math.h"

#include <math.h>
#include <string.h>

// Constants local to this file.
namespace
{
    const char g_CockpitCpp[] = "E:\\FL\\Scratch\\Source\\Client\\space\\Cockpit.cpp";

    // (double)(float)pi -- the yaw the rear view turns the ship's orientation by.
    const double REAR_VIEW_YAW = 3.1415927410125732;
} // namespace

// Retail: 0x0051ad30
void CRearViewCamera::Construct()
{
    CHUDCamera::Construct();

    m_ViewPosition = {0.0f, 5.0f, 20.0f};

    // The input handler is CHUDCamera's, shared as in the original.
}

// Retail: 0x0051ad70
const char* RearViewCameraGetName()
{
    return "RearView";
}

// Retail: 0x0051b0d0
void CRearViewCamera::Update(float deltaSeconds)
{
    CSpaceCamera* const space = SpaceCameraOf(this);

    // Only with a watched client ship (CObject::CLASS_SHIP); CHUDCamera's update runs either way.
    if (GameCameraWatchedShip(this) != nullptr)
    {
        IObjRW* const object = GameCameraGetTarget(this);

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

        ApplyShake(&orientation);

        // The view position through the shaken orientation, using the math engine the cockpit
        // cameras share.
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

        space->WorldXform.rotation = orientation;
        space->WorldXform.translation = position;
        space->MarkViewDirty();
    }

    CHUDCamera::Update(deltaSeconds);
}

// Retail: 0x0051ad80
bool CRearViewCamera::Load(const char* cockpitINIPath)
{
    // In the original's order. The warnings carry the original's Cockpit.cpp line numbers.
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
        // [RearView] is recognised only to warn about it; no key is read from it.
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

            // The original reads the components in the order 1, 0, 2; reading them straight
            // through is equivalent.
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
    DrawSceneAndHUD(layerFlags, param2);
}
