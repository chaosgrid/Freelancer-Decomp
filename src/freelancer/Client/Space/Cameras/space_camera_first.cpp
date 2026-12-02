// The first-person (cockpit) camera: ctor, ini loader, attach, mesh release, per-frame update
// and the cockpit scene draw.
//
// The class is declared in space_camera_first.h.
//
// Retail: freelancer.exe, Cockpit.cpp.

#include "Space/Cameras/space_camera_first.h"

#include "DALib/DALib.h"
#include "Common/Object.h"   // CompoundInstanceAnalyze
#include "Common/Csys.h"      // Acquire3DMathEngine (FUN_005b73e0)
#include "Common/Goods.h"     // FindHardpoint_PS, HardpointInfo
#include "Common/IObjInspectImpl.h"     // IObjRW / IObjInspect (thiscall getters)
#include "Common/INIReader.h"
#include "DACOM/DACOM.h"
#include "EngBase/EngBase.h"
#include "Space/client_gameobj.h"   // CClientShipGameobj (+0x158 / +0x188, slot 0x18c)
#include "Common/Graphics/engine_light.h"     // EngineLightClearRegisteredList / EngineLightSetAmbientRGBBytes
#include "Core/game_options.h"     // GetGameOption (FUN_005792b0)
#include "Core/globals.h"          // CopyBoundedString (FUN_00417c50)
#include "Space/Effects/jump_effect.h"      // JumpShipEffect::Ambient (FUN_00504870)
#include "Space/player_behavior.h"  // GetPlayerObjRW (FUN_0054baf0)
#include "Space/HUD/hud_target.h"       // HUDIsMousePickBlocked (FUN_0045a740)
#include "Core/perf_options.h"     // FindPerfOption (FUN_005b36b0)
#include "Space/space_scene_obj_draw.h" // CGameCamera::DrawScene (FUN_0051c200), FUN_0051c970 / FUN_0051c9e0
#include "Interface/win3d_render.h"     // ClearWin3DBuffers (FUN_004215e0)
#include "X86Math/X86Math.h"

#include <cstddef>

#include <math.h>
#include <string.h>

// In-flight controller + 0x00c, vtable .rdata 0x005db944.

// Written only by the [Cockpit] head_turn loader; nothing in the PE reads them.
float g_CockpitHeadTurnX = 30.0f;   // DAT_006135a0
float g_CockpitHeadTurnY = 25.0f;   // DAT_006135a4

// DAT_00675220: this file's own lazily-filled math engine cache (FUN_005b73e0).
CI3DMathEngine* g_FirstPersonMathEngine = nullptr;

namespace
{
    const float  DEGREES_TO_RADIANS = 0.01745329238474369f;   // .rdata 0x005c77f4
    const double EXPECTED_ASPECT = 1.333;
    const double ASPECT_TOLERANCE = 0.05;

    // FUN_00417c50's capacity at both call sites in the loader.
    const unsigned INI_STRING_CAPACITY = 0x104;

    const char g_CockpitCpp[] = "E:\\FL\\Scratch\\Source\\Client\\space\\Cockpit.cpp";

    // LAB_00517ba0's head-motion state (.bss) and tuning (.data), each read only by that update.
    float g_CockpitLastForwardSpeed = 0.0f;   // DAT_00675228
    float g_CockpitHeadLag = 0.0f;            // DAT_0067522c
    float g_CockpitLagScale = 0.3f;           // DAT_006135a8 (0x3e99999a)
    float g_CockpitHeadPivot = 1.5f;          // DAT_006135ac
    float g_CockpitRollPerSpin = -4.0f;       // DAT_006135b8
    float g_CockpitRollLimit = 4.0f;          // DAT_006135bc

    // Event::Handler face table .rdata 0x005db93c: one slot, FUN_005183e0.

    // Slot 0x50 is IDPMsgHandler::OnDisconnect (0x00401e90, a bare RET), not GameCamera's
    // FUN_0051c8b0 -- the scene slot runs the two list walks itself around the cockpit draw.

    CI3DMathEngine* FirstPersonMathEngine()
    {
        if (g_FirstPersonMathEngine == nullptr)
            g_FirstPersonMathEngine = Acquire3DMathEngine();
        return g_FirstPersonMathEngine;
    }

    Matrix const& AsMatrix(const float* nine)
    {
        return *reinterpret_cast<Matrix const*>(nine);
    }

    Vector const& AsVector(const Vector* three)
    {
        return *reinterpret_cast<Vector const*>(three);
    }

    // FUN_00517130 -- the CompoundInstanceAnalyze callback. Asks the engine for the part's name
    // (IEngine slot 0x68, GetInstanceName, into a stack EngineName), treats a null name as ""
    // (.rdata 0x005c865c), and records the part in the context when the name contains "cam"
    // (.rdata 0x005db934). No early out: a later match overwrites an earlier one.
    void __cdecl FindCockpitCameraPart(long instance, void* context)
    {
        EngineName name;
        const char* text =
            DALib::g_Engine->GetInstanceName(&name, instance)->text;
        if (text == nullptr)
            text = "";
        if (strstr(text, "cam") != nullptr)
            *static_cast<long*>(context) = instance;
    }

    void SetIdentity(float* m)
    {
        for (int i = 0; i < 9; ++i)
            m[i] = 0.0f;
        m[0] = 1.0f;
        m[4] = 1.0f;
        m[8] = 1.0f;
    }
}

void CFirstPersonCamera::Construct()
{
    // FUN_00517180.
    CHUDCamera::Construct();

    // FUN_00420d40 constructs the cockpit mesh holder in place at retail +0x190.
    m_Mesh.Construct();

    // Three transforms, each a zero position and an identity matrix (retail stores them in a
    // different order, same result).
    m_CockpitHPPosition = {0.0f, 0.0f, 0.0f};
    SetIdentity(&m_CockpitHPOrientation.e[0][0]);

    m_HeadPosition = {0.0f, 0.0f, 0.0f};
    SetIdentity(&m_HeadOrientation.e[0][0]);

    m_EyePosition = {0.0f, 0.0f, 0.0f};
    SetIdentity(m_EyeOrientation);

    // Clears BOTH HUDCamera bytes retail +0xfc and retail +0xfd -- the only evidence retail +0xfd is a field rather
    // than padding. retail +0xfe keeps the 1 the HUDCamera ctor put there.
    m_FlagFC = 0;
    m_FlagFD = 0;

    m_JustAttached = 1;
}

const char* FirstPersonCameraGetName()
{
    return "FirstPerson";       // 0x00517330 -> .rdata
}

bool CFirstPersonCamera::OnEvent(unsigned msgID)
{
    // FUN_005183e0 (on the face): FUN_0045a740 -> false; otherwise HUDCamera's FUN_0051d7f0 on
    // the same face, its answer normalised to 0 / 1.
    if (HUDIsMousePickBlocked())
        return false;
    return CHUDCamera::OnEvent(msgID) != false;
}

void CFirstPersonCamera::ReleaseMesh()
{
    // FUN_00518410: a tail jump to FUN_00420f70 on retail +0x190.
    m_Mesh.Release();
}

void CFirstPersonCamera::Attach(IObjRW* object)
{
    // LAB_005178e0 (slot 0x58).
    CHUDCamera::Attach(object);

    CSpaceCamera* const space = SpaceCameraOf(this);

    IObjRW* const watched = GameCameraGetTarget(this);
    if (watched != nullptr)
    {
        IObjInspect* const inspect = watched;

        // Retail calls slot 4 (get_orientation), whose body is folded with slot 3 and returns
        // the whole transform: twelve dwords into the world rotation + position.
        Transform const& objectXform = inspect->GetTransform();
        space->m_ViewDirty = 1;
        space->m_World = objectXform.rotation;
        space->m_WorldPos = objectXform.translation;

        long handle = 0;
        HardpointInfo info;
        if (FindHardpointPS(inspect->GetIndex(), "HpCockpit", handle, info))
        {
            m_CockpitHPPosition.x = info.position.x;                           // retail +0x100
            m_CockpitHPPosition.y = info.position.y;
            m_CockpitHPPosition.z = info.position.z;
            m_CockpitHPOrientation = info.orient; // retail +0x10c
        }
        else
        {
            // No cockpit hardpoint: four units behind the origin, identity.
            m_CockpitHPPosition.x = 0.0f;
            m_CockpitHPPosition.y = 0.0f;
            m_CockpitHPPosition.z = -4.0f;                                     // 0xc0800000
            MatrixSetIdentity(m_CockpitHPOrientation);
        }
    }

    // Retail tests the watcher again.
    IObjRW* const again = GameCameraGetTarget(this);
    if (again != nullptr)
    {
        CI3DMathEngine* const math = FirstPersonMathEngine();

        // The head's base orientation in world space; kept in a second stack copy.
        Matrix product;
        math->MulMatrix(product, space->m_World, m_CockpitHPOrientation);
        Matrix const head = product;

        Vector const& objectPosition = static_cast<IObjInspect*>(again)->GetPosition();
        Vector position = {objectPosition.x, objectPosition.y, objectPosition.z};

        // + world rotation x hardpoint position.
        Vector offset;
        FirstPersonMathEngine()->TransformMatrix(offset, space->m_World,
                                                 m_CockpitHPPosition);
        position.x = offset.x + position.x;
        position.y = offset.y + position.y;
        position.z = offset.z + position.z;

        // + head orientation x the cockpit mesh's camera-part position (retail +0x130).
        FirstPersonMathEngine()->TransformMatrix(offset, head, m_HeadPosition);
        position.x = offset.x + position.x;
        position.y = offset.y + position.y;
        position.z = offset.z + position.z;

        // retail +0x160 keeps the eye point; world = {head orientation, eye point}.
        m_EyePosition = position;
        space->m_ViewDirty = 1;
        space->m_World = head;
        space->m_WorldPos = position;
    }

    m_JustAttached = 1;
}

void CFirstPersonCamera::Update(float deltaSeconds)
{
    // LAB_00517ba0 (slot 0x6c).
    CHUDCamera* const hud = this;
    CSpaceCamera* const space = SpaceCameraOf(hud);

    // Only with a watched client ship.
    if (GameCameraWatchedShip(hud) != nullptr)
    {
        IObjRW* const object = GameCameraGetTarget(hud);

        // The ship's rotation is read through this reference for the rest of the function.
        Transform const& shipXform = object->GetTransform();
        Matrix const& shipRot = shipXform.rotation;

        // Ship rotation x cockpit hardpoint orientation (retail +0x10c) -> this frame's mesh rotation.
        Matrix cockpitRot;
        FirstPersonMathEngine()->MulMatrix(cockpitRot, shipRot, m_CockpitHPOrientation);
        Matrix meshRot = cockpitRot;

        Vector const& shipPos = object->GetPosition();
        Vector eye = {shipPos.x, shipPos.y, shipPos.z};

        // On the first update after an attach (retail +0x1a0), back to the normal camera mode.
        IBehaviorManager* const manager = GetBehaviorManager(object);
        if (m_JustAttached != 0 && manager != nullptr)
            manager->SetCameraMode(IBehaviorManager::CAMERA_MODE_NORMAL);

        // + ship rotation x cockpit hardpoint position (retail +0x100), kept in retail +0x160.
        Vector offset;
        FirstPersonMathEngine()->TransformMatrix(offset, shipRot, m_CockpitHPPosition);
        eye.x = offset.x + eye.x;
        m_EyePosition.x = eye.x;
        eye.y = offset.y + eye.y;
        m_EyePosition.y = eye.y;
        eye.z = offset.z + eye.z;
        m_EyePosition.z = eye.z;

        // The cockpit mesh follows.
        m_Mesh.SetPosition(&eye);
        m_Mesh.SetOrientation(&meshRot.e[0][0]);
        m_Mesh.Update();

        // Velocity into ship space.
        const Vector velocity = object->GetVelocity();
        Vector localVelocity;
        FirstPersonMathEngine()->TransposeTransform(localVelocity, shipRot,
                                                    velocity);

        // Forward acceleration, 0 unless dt > 0.
        float accel = 0.0f;
        if (deltaSeconds > 0.0)
        {
            accel = (float)(
                ((double)localVelocity.z - g_CockpitLastForwardSpeed) / deltaSeconds);
        }

        // The lag the head wants, (1 - 1/(|a| + 1)) * 0.3f with a's sign, less the current lag,
        // times 0.01.
        double step = (1.0 - 1.0 / (fabs((double)accel) + 1.0)) * g_CockpitLagScale;
        if (accel < 0.0f)
            step = -step;
        step = step - g_CockpitHeadLag;
        g_CockpitLastForwardSpeed = localVelocity.z;
        step = step * 0.01;

        // At most 3 * dt either way.
        const float limit = (float)(deltaSeconds * 3.0);
        const float negLimit = -limit;
        if (step < negLimit)
            step = negLimit;
        else if (step > limit)
            step = limit;
        g_CockpitHeadLag = (float)(step + g_CockpitHeadLag);
        const float lag = g_CockpitHeadLag;

        // The mesh's orientation back from the engine.
        meshRot = *m_Mesh.GetOrientation();

        // The rigid eye: mesh position + mesh rotation x the camera part's position (retail +0x130).
        Vector headOffset;
        FirstPersonMathEngine()->TransformMatrix(headOffset, meshRot, m_HeadPosition);
        {
            const float* const meshPos = (const float*)m_Mesh.GetPosition();
            eye.x = meshPos[0] + headOffset.x;
            eye.y = meshPos[1] + headOffset.y;
            eye.z = meshPos[2] + headOffset.z;
        }
        // Retail also writes an identity to a stack matrix the roll overwrites before any read.

        // A function-local static (guard DAT_00675210 bit 0) takes the angular velocity, then
        // its ship-space version.
        static Vector localSpin = {0.0f, 0.0f, 0.0f};   // DAT_00675204..DAT_0067520c
        localSpin = object->GetAngularVelocity();
        Vector spin;
        FirstPersonMathEngine()->TransposeTransform(spin, shipRot, localSpin);
        localSpin = spin;

        // Roll from the ship-space spin about Y, clamped.
        double roll = (double)localSpin.y * g_CockpitRollPerSpin;
        const float negRollLimit = -g_CockpitRollLimit;
        if (roll < negRollLimit)
            roll = negRollLimit;
        else if (roll > g_CockpitRollLimit)
            roll = g_CockpitRollLimit;
        Vector rollAngles;
        rollAngles.z = (float)roll;
        rollAngles.x = 0.0f;
        rollAngles.y = 0.0f;
        const Matrix rollMatrix = RotateMatrix(rollAngles);

        // The head pivot (0, pivot, 0) through the camera part's orientation (retail +0x13c), taken off
        // the part's position (retail +0x130).
        Vector pivot;
        pivot = {0.0f, g_CockpitHeadPivot, 0.0f};
        Vector pivotOffset;
        FirstPersonMathEngine()->TransformMatrix(pivotOffset, m_HeadOrientation,
                                                 pivot);
        Vector base;
        base.x = m_HeadPosition.x - pivotOffset.x;
        base.y = m_HeadPosition.y - pivotOffset.y;
        base.z = m_HeadPosition.z - pivotOffset.z;

        // The pivot pushed back by the lag, rolled, put back on the base.
        Vector swing;
        swing.x = pivot.x;
        swing.y = pivot.y;
        swing.z = (float)((double)pivot.z + -(double)lag);
        Vector swung;
        FirstPersonMathEngine()->TransformMatrix(swung, rollMatrix,
                                                 swing);
        Vector local;
        local.x = swung.x + base.x;
        local.y = swung.y + base.y;
        local.z = swung.z + base.z;

        // Into the mesh's frame, onto the mesh position -> retail +0x160.
        Vector moved;
        FirstPersonMathEngine()->TransformMatrix(moved, meshRot, AsVector(&local));
        {
            const Vector* const meshPos = m_Mesh.GetPosition();
            m_EyePosition.x = moved.x + meshPos->x;
            m_EyePosition.y = moved.y + meshPos->y;
            m_EyePosition.z = moved.z + meshPos->z;
        }

        // The "cockpit" perf option (no null test) under 0.999 keeps the head rigid; otherwise
        // the lag and roll stay.
        Matrix final;
        if (FindPerfOption("cockpit")->applied < 0.999)
        {
            // The eye back to the rigid point; mesh x part (retail +0x13c) x retail +0x16c.
            m_EyePosition = eye;
            Matrix head;
            FirstPersonMathEngine()->MulMatrix(head, meshRot, m_HeadOrientation);
            const Matrix headCopy = head;
            FirstPersonMathEngine()->MulMatrix(final, headCopy, AsMatrix(m_EyeOrientation));
        }
        else
        {
            // The same product, then x the roll.
            Matrix head;
            FirstPersonMathEngine()->MulMatrix(head, meshRot, m_HeadOrientation);
            const Matrix headCopy = head;
            Matrix offsetted;
            FirstPersonMathEngine()->MulMatrix(offsetted, headCopy, AsMatrix(m_EyeOrientation));
            const Matrix offsettedCopy = offsetted;
            FirstPersonMathEngine()->MulMatrix(final, offsettedCopy, rollMatrix);
        }

        hud->ApplyShake(&final);

        space->m_World = final;
        space->m_WorldPos = m_EyePosition;
        space->m_ViewDirty = 1;
    }

    // HUDCamera's update, then the attach flag drops.
    hud->CHUDCamera::Update(deltaSeconds);
    m_JustAttached = 0;
}

void CFirstPersonCamera::DrawScene(unsigned layerFlags, unsigned param2)
{
    // LAB_00518420 (slot 0x78).
    CHUDCamera* const hud = this;
    CSpaceCamera* const space = SpaceCameraOf(hud);

    // The watcher at +0xc0 set, and the object (watcher - 8) non-null.
    const unsigned char* const held =
        reinterpret_cast<const unsigned char*>(hud->m_Watched.Target());
    if (held == nullptr)
        return;
    if (held - 8 == nullptr)
        return;

    hud->CGameCamera::DrawScene(layerFlags, param2);

    // The "cockpit" perf option's applied value (no null test), read once for both compares.
    const float applied = FindPerfOption("cockpit")->applied;

    // Strictly greater (ordered) clears depth outright; otherwise only with the HUD option on.
    if ((double)applied > 0.999 || GetGameOption(GAME_OPT_HUD) != 0)
        ClearWin3DBuffers(WIN3D_CLEAR_DEPTH);

    space->EnvFXBeginCockpitPass();

    if ((double)applied > 0.999)
    {
        // The cockpit mesh pass, under near/far 0.05 / 500 (.rdata 0x005c8914 / 0x005c8918).
        ICamera* const camera = AsCamera(space);
        const float savedNear = camera->GetZNear();
        const float savedFar = camera->GetZFar();
        space->SetNearFar(0.05f, 500.0f);
        Win3DApplyCamera(camera);

        // The player in the jump arm (+0x158 == 2 or 3, read without a class test): registered
        // lights cleared, then the jump effect's ambient when both are set.
        CClientShipGameobj* const ship =
            static_cast<CClientShipGameobj*>(GetPlayerObjRW());
        if (ship != nullptr && (ship->m_JumpState == JUMP_STATE_JUMP_OUT_TUNNEL ||
                                ship->m_JumpState == JUMP_STATE_JUMP_IN_TUNNEL))
        {
            EngineLightClearRegisteredList();
            JumpShipEffect* const jumpFX = ship->m_JumpEffect;
            if (jumpFX != nullptr && jumpFX->m_Ambient != nullptr)
                EngineLightSetAmbientRGBBytes(jumpFX->m_Ambient);
        }
        else
        {
            // Object lighting for the cockpit mesh's bounding sphere, with the ship's slot 0x18c
            // draw state (0.999: DAT_005c8b68). A missing player reaches the slot call through
            // null, as in retail.
            Vector center;
            const float radius = m_Mesh.GetBoundingSphere(&center.x);
            unsigned char flag = 1;
            if (SpaceEffectPerfOneMinus() < 0.999)
                flag = 0;
            float drawStateB = 0.0f;
            const unsigned drawStateA = ship->GetNebula(&drawStateB);
            SpaceApplyObjectLighting(&center, radius, space, drawStateA, drawStateB, flag);
        }

        // The cockpit draws in depth range [0.75, 1], the world in [0, 0.75].
        DALib::g_Pipeline->SetDepthRange(0.75f, 1.0f);
        if (m_Mesh.HasInstance())
            m_Mesh.Render(space, 0x100);
        DALib::g_Pipeline->SetDepthRange(0.0f, 0.75f);
        space->SetNearFar(savedNear, savedFar);
    }

    // HUDCamera's slot 0x78 body, called directly.
    hud->CHUDCamera::DrawScene(layerFlags, param2);

    space->EnvFXEndCockpitPass();
}

void CFirstPersonCamera::Load(const char* cockpitINIPath)
{
    // FUN_005173c0.

    // Two length-prefixed 0x104-byte strings, both {0, ""} before the reader opens.
    unsigned meshLength = 0;
    char meshName[INI_STRING_CAPACITY];
    meshName[0] = 0;
    unsigned materialLibraryLength = 0;
    char materialLibrary[INI_STRING_CAPACITY];
    materialLibrary[0] = 0;

    INIReader reader;
    if (!reader.Open(cockpitINIPath, false))
    {
        // Client\space\Cockpit.cpp:0xe4 -- a warning only; the rest of the loader still runs.
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: cockpit file not found '%s'\n",
              g_CockpitCpp, 0xe4, cockpitINIPath);
    }

    while (reader.ReadHeader())
    {
        if (reader.IsHeader("Cockpit"))
        {
            while (reader.ReadValue())
            {
                if (reader.IsValue("mesh"))
                {
                    // A null value clears the string; otherwise at most 0x103 characters are
                    // copied and the length is stored.
                    const char* const value = reader.GetValueString();
                    if (value == nullptr)
                    {
                        meshLength = 0;
                        meshName[0] = 0;
                    }
                    else
                    {
                        meshLength = CopyBoundedString(meshName, INI_STRING_CAPACITY, value);
                    }
                }
                else if (reader.IsValue("material_library"))
                {
                    const char* const value = reader.GetValueString();
                    if (value == nullptr)
                    {
                        materialLibraryLength = 0;
                        materialLibrary[0] = 0;
                    }
                    else
                    {
                        materialLibraryLength =
                            CopyBoundedString(materialLibrary, INI_STRING_CAPACITY, value);
                    }
                }
                else if (reader.IsValue("head_turn"))
                {
                    g_CockpitHeadTurnX = reader.GetValueFloat(0);
                    g_CockpitHeadTurnY = reader.GetValueFloat(1);
                }
            }
            continue;
        }

        if (!reader.IsHeader("Camera"))
            continue;

        // Client\space\Cockpit.cpp:0xf9
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: header [Camera] is no longer supported, found in file (%s)\n",
              g_CockpitCpp, 0xf9, cockpitINIPath);
    }
    (void)materialLibraryLength;

    // Loaded only when the stored LENGTH is non-zero; the material library is passed as an
    // empty string, never null, when not given.
    if (meshLength != 0)
        m_Mesh.Load(meshName, materialLibrary);

    // Placed at the origin and updated, unconditionally.
    const Vector origin = {0.0f, 0.0f, 0.0f};
    m_Mesh.SetPosition(&origin);    // FUN_00420fd0
    m_Mesh.Update();                 // FUN_00421070

    // The head transform comes from the part whose name contains "cam", if any: IEngine slot
    // 0x98 into retail +0x13c and slot 0x90 into retail +0x130.
    long cameraPart = -1;
    CompoundInstanceAnalyze(reinterpret_cast<long>(m_Mesh.m_EngineInstance),
                            &FindCockpitCameraPart, &cameraPart);
    if (cameraPart != -1)
    {
        const InstanceIndex part = cameraPart;
        m_HeadOrientation = *DALib::g_Engine->GetInstanceOrientation(part);
        const Vector* position = DALib::g_Engine->GetInstancePosition(part);
        m_HeadPosition = *position;
    }

    // The closing 4:3 check, read through the vtable as the third-person loader does.
    ICamera* const space = AsCamera(SpaceCameraOf(this));

    const double tanX = tan((double)space->GetHalfFovXDeg() *
                            (double)DEGREES_TO_RADIANS);
    const double tanY = tan((double)space->GetFovYDeg() *
                            (double)DEGREES_TO_RADIANS);
    const double aspect = tanX / tanY;

    // Warns only for an ordered >= (a NaN ratio stays silent).
    if (fabs(aspect - EXPECTED_ASPECT) >= ASPECT_TOLERANCE)
    {
        // Client\space\Cockpit.cpp:0x113
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: cockpit aspect (%f) is not PC-compatible?\n",
              g_CockpitCpp, 0x113, aspect);
    }
}

char const* CFirstPersonCamera::GetName()
{
    return FirstPersonCameraGetName();
}

void CFirstPersonCamera::ScaleEnvironmentEffects()
{
}

void CFirstPersonCamera::Deactivate()
{
    DerivedDeactivate();
}
