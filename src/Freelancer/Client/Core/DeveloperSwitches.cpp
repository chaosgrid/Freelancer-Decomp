// The client's reader of the [Developer] section of freelancer.ini, and the two nav map switch
// bytes it fills. The keys are described in DeveloperSwitches.h.
//
// Port-only: no retail counterpart.

#include "DeveloperSwitches.h"

#include "GameOptions.h"
#include "Globals.h"
#include "Interface/UIPage/UIPage.h" // g_UIPageLayoutFrames (DAT_0067dbc4)

#include "Common/INIReader.h"
#include "DACOM/DACOM.h" // FDUMP

#include <string.h>

unsigned char g_DevNavMapTeleport = 0;
unsigned char g_DevNavMapZoneOutlines = 0;

// Helpers local to this file.
namespace
{
    char const g_DeveloperSwitchesSource[] = "DeveloperSwitches.cpp";

    // The value into every descriptor row called Name (index 0x2f has two rows). The descriptor
    // table is read only by LoadStartupConfig's scatter, so setting the value right after the
    // scatter is setting the row's default. Names compare without case, as INI_Reader compares
    // section and key names. False when no row has the name.
    bool SetGameOptionByName(const char* name, int value)
    {
        bool found = false;
        for (int row = 0; row < GAME_OPTION_DESC_COUNT; ++row)
        {
            if (_stricmp(g_GameOptionDescs[row].name, name) == 0)
            {
                g_Display.m_Options[g_GameOptionDescs[row].index] = value;
                found = true;
            }
        }
        return found;
    }

    unsigned char ReadSwitch(INIReader& reader)
    {
        return reader.GetValueBool(0) ? 1 : 0;
    }

    // One notice per switch that is on.
    void LogSwitchOn(unsigned char on, const char* key)
    {
        if (on != 0)
        {
            g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:Developer: %s is on\n",
                  g_DeveloperSwitchesSource, __LINE__, key);
        }
    }
} // namespace

void LoadDeveloperSwitches(const char* iniPath)
{
    INIReader reader;
    if (!reader.Open(iniPath, false))
        return;
    if (!reader.ReadHeader())
        return;
    do
    {
        if (!reader.IsHeader("Developer"))
            continue;
        while (reader.ReadValue())
        {
            if (reader.IsValue("nav_map_teleport"))
            {
                g_DevNavMapTeleport = ReadSwitch(reader);
            }
            else if (reader.IsValue("nav_map_zone_outlines"))
            {
                g_DevNavMapZoneOutlines = ReadSwitch(reader);
            }
            else if (reader.IsValue("run_when_inactive"))
            {
                // Retail's only store is LoadStartupConfig's 0 (0x00562225).
                g_Display.m_PresentWhenInactive = (char)ReadSwitch(reader);
            }
            else if (reader.IsValue("menu_layout_frames"))
            {
                g_UIPageLayoutFrames = ReadSwitch(reader);
            }
            else if (reader.IsValue("option"))
            {
                // Field 0 lives in the reader's scratch buffer until the next get_value_* call.
                char name[0x40];
                name[0] = '\0';
                CopyBoundedString(name, sizeof(name), reader.GetValueString(0));
                // A missing or empty value ("option = HUD" or "option = HUD,") is not applied.
                bool applied = false;
                int value = 0;
                if (reader.GetNumParameters() >= 2 && reader.GetValueString(1)[0] != '\0')
                {
                    value = reader.GetValueInt(1);
                    applied = SetGameOptionByName(name, value);
                }
                if (applied)
                {
                    g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:Developer: option %s is %d\n",
                          g_DeveloperSwitchesSource, __LINE__, name, value);
                }
                else
                {
                    g_Fdump(FDUMP_WARNING,
                          "%s(%d) : *** WARNING: Developer: option \"%s\" ignored: no option of "
                          "that name, or no value\n",
                          g_DeveloperSwitchesSource, __LINE__, name);
                }
            }
            // allow_multiple_instances and missions_cannot_fail have their own readers.
        }
    } while (reader.ReadHeader());

    LogSwitchOn(g_DevNavMapTeleport, "nav_map_teleport");
    LogSwitchOn(g_DevNavMapZoneOutlines, "nav_map_zone_outlines");
    LogSwitchOn((unsigned char)g_Display.m_PresentWhenInactive, "run_when_inactive");
    LogSwitchOn(g_UIPageLayoutFrames, "menu_layout_frames");
}
