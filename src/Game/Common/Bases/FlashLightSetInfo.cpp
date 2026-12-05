// FlashLightSetInfo: the per-object table of resolved flashlight hardpoint frames.
//
// Fills 64 hardpoint and setpoint names and Csys frames from a HardpointSummary and a RoomData,
// either verbatim or interpolated along a line between two frames. Declared in RoomData.h.
//
// Retail: Common.dll, Common\RoomData.cpp (06273bb0..06274120).

#include "Common/RoomData.h"
#include "Common/Csys.h"  // Csys, Csys_interpolate, Acquire3DMathEngine
#include "Common/CmnMisc.h"  // malloc_strfree
#include "X86Math/X86Math.h"      // CI3DMathEngine::MulTransform
#include "DALib/DALib.h"        // DALib::g_Engine
#include "EngBase/EngBase.h"
#include "DACOM/DACOM.h"        // FDUMP
#include "DACOM/CallDacomStricmp.h"

#include <cstring>

FlashLightSetInfo::FlashLightSetInfo()
{
    // Retail 0x13bb0.
    Clear();
}

FlashLightSetInfo::~FlashLightSetInfo()
{
    // .text:06273bf0 is shared with destroy() (ICF).
    Destroy();
}

void FlashLightSetInfo::Destroy()
{
    // .text:06273bf0: frees both malloc'd-string banks (+0x20 and +0x120), then clear().
    for (int i = 0; i < 64; ++i)
    {
        MallocStrfree(const_cast<char**>(&m_HardpointNames[i]));
        MallocStrfree(const_cast<char**>(&m_SetpointNames[i]));
    }
    Clear();
}

void FlashLightSetInfo::Clear()
{
    // Common.dll.c 0x13c30.
    m_ColorR = 1.0f;
    m_ColorG = 1.0f;
    m_ColorB = 1.0f;
    m_Scale = 2.0f;
    m_Gap = 0.1f;
    m_Blink = 0.2f;
    m_EndPause = 1.0f;
    m_Mode = 0;

    for (int i = 0; i < 64; ++i)
    {
        m_HardpointNames[i] = nullptr;
        m_SetpointNames[i] = nullptr;
        m_LightFrames[i].SetIdentity();
    }

    m_NumLights = 0;
    m_NumLineLights = 0;
    m_Cursor = 0;

    for (int i = 0; i < 64; ++i)
        m_FinalFrames[i].SetIdentity();
}

void FlashLightSetInfo::AddLightCsys(Csys const& lightFrame)
{
    // Retail 0x13d70. Retail does not bounds-check Cursor against the 64-slot bank.
    m_FinalFrames[m_Cursor] = lightFrame;
    ++m_Cursor;
}

void FlashLightSetInfo::Unfixup()
{
    // Retail 0x14120.
    m_Cursor = 0;
}

void FlashLightSetInfo::Fixup(long instance, CHardpointSummary const* hpSum, RoomData const* room)
{
    // 0x06273db0. Instance (param_1) is never read.
    (void)instance;
    static char const ROOM_DATA_FILE[] = "E:\\FL\\Scratch\\Source\\Common\\RoomData.cpp";

    m_Cursor = 0;
    for (long index = 0; index < m_NumLights; ++index)
    {
        char const* const hardpointName = m_HardpointNames[index];
        if (hardpointName != nullptr)
        {
            // A miss logs and keeps the frame.
            HardpointInfo const* const info = hpSum->GetInfoByName(hardpointName);
            if (info != nullptr)
            {
                // World = instance world transform * the hardpoint's local transform.
                long const hpInstance = hpSum->FindNameInstance(hardpointName);
                Transform local;
                local.rotation = info->orient;
                local.translation = info->position;
                Transform const* const instanceXform =
                    DALib::g_Engine->GetInstanceTransform(hpInstance);
                CI3DMathEngine* const math = Acquire3DMathEngine();
                Transform world;
                math->MulTransform(world, *instanceXform, local);
                m_LightFrames[index].SetTransform(world);
            }
            else
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Cannot find hardpoint %s in the ONE room object\n",
                      ROOM_DATA_FILE, 0x187, hardpointName);
            }
        }

        // The setpoint override.
        char const* const setpointName = m_SetpointNames[index];
        if (setpointName == nullptr)
            continue;

        // Every setpoint is compared; the last case-insensitive match wins.
        SetpointInfo const* found = nullptr;
        for (unsigned setpointIndex = 0; setpointIndex < room->m_Setpoints.size(); ++setpointIndex)
        {
            // DACOM.DLL stricmp, not the CRT.
            if (CallDacomStricmp(setpointName, room->m_Setpoints[setpointIndex]->m_Name) == 0)
                found = room->m_Setpoints[setpointIndex];
        }

        if (found != nullptr)
        {
            m_LightFrames[index] = found->m_Frame;
        }
        else
        {
            // Two errors, the first with an empty script name (.rdata:063997b0).
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: script %s calls for setpoint %s which does not exist in room .ini = %s\n",
                  ROOM_DATA_FILE, 0x5a8, "", setpointName, room->m_File);
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Cannot find setpoint %s\n",
                  ROOM_DATA_FILE, 0x194, setpointName);
        }
    }

    if (m_Mode == FLASH_LIGHT_MODE_SET)
    {
        for (long index = 0; index < m_NumLights; ++index)
        {
            m_FinalFrames[m_Cursor] = m_LightFrames[index];
            ++m_Cursor;
        }
    }
    else if (m_Mode == FLASH_LIGHT_MODE_LINE)
    {
        // m_NumLineLights frames interpolated from m_LightFrames[0] to [1]; the quotient is formed
        // unrounded and rounded once.
        for (long step = 0; step < m_NumLineLights; ++step)
        {
            float const t = (float)((double)step / (m_NumLineLights - 1));
            m_FinalFrames[m_Cursor] = CsysInterpolate(m_LightFrames[0], m_LightFrames[1], t);
            ++m_Cursor;
        }
    }
}
