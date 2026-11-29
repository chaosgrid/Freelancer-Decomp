// The client's reader of the [Developer] section of freelancer.ini, and the two nav map switch
// bytes it fills. The keys are described in developer_switches.h.
//
// Port-only: no retail counterpart.

#include "Core/developer_switches.h"

#include "Core/game_options.h"
#include "Core/globals.h"
#include "Interface/UIPage/ui_page.h" // G_bUiPageLayoutFrames (DAT_0067dbc4)

#include "common_ini.h"
#include "dacom.h" // FDUMP

#include <string.h>

unsigned char G_bDevNavMapTeleport = 0;
unsigned char G_bDevNavMapZoneOutlines = 0;

namespace
{
    char const kDeveloperSwitchesSource[] = "developer_switches.cpp";

    // The value into every descriptor row called Name (index 0x2f has two rows). The descriptor
    // table is read only by LoadStartupConfig's scatter, so setting the value right after the
    // scatter is setting the row's default. Names compare without case, as INI_Reader compares
    // section and key names. False when no row has the name.
    bool SetGameOptionByName(const char* Name, int Value)
    {
        bool bFound = false;
        for (int Row = 0; Row < GGameOptionDescCount; ++Row)
        {
            if (_stricmp(GGameOptionDescs[Row].Name, Name) == 0)
            {
                g_display.options[GGameOptionDescs[Row].Index] = Value;
                bFound = true;
            }
        }
        return bFound;
    }

    unsigned char ReadSwitch(INI_Reader& Reader)
    {
        return Reader.get_value_bool(0) ? 1 : 0;
    }

    // One notice per switch that is on.
    void LogSwitchOn(unsigned char bOn, const char* Key)
    {
        if (bOn != 0)
        {
            FDUMP(kFdumpNotice, "%s(%d) : NOTICE:General:Developer: %s is on\n",
                  kDeveloperSwitchesSource, __LINE__, Key);
        }
    }
}

void LoadDeveloperSwitches(const char* IniPath)
{
    INI_Reader Reader;
    if (!Reader.open(IniPath, false))
        return;
    if (!Reader.read_header())
        return;
    do
    {
        if (!Reader.is_header("Developer"))
            continue;
        while (Reader.read_value())
        {
            if (Reader.is_value("nav_map_teleport"))
            {
                G_bDevNavMapTeleport = ReadSwitch(Reader);
            }
            else if (Reader.is_value("nav_map_zone_outlines"))
            {
                G_bDevNavMapZoneOutlines = ReadSwitch(Reader);
            }
            else if (Reader.is_value("run_when_inactive"))
            {
                // Retail's only store is LoadStartupConfig's 0 (0x00562225).
                g_display.present_when_inactive = static_cast<char>(ReadSwitch(Reader));
            }
            else if (Reader.is_value("menu_layout_frames"))
            {
                G_bUiPageLayoutFrames = ReadSwitch(Reader);
            }
            else if (Reader.is_value("option"))
            {
                // Field 0 lives in the reader's scratch buffer until the next get_value_* call.
                char Name[0x40];
                Name[0] = '\0';
                CopyBoundedString(Name, sizeof(Name), Reader.get_value_string(0));
                // A missing or empty value ("option = HUD" or "option = HUD,") is not applied.
                bool bApplied = false;
                int Value = 0;
                if (Reader.get_num_parameters() >= 2 && Reader.get_value_string(1)[0] != '\0')
                {
                    Value = Reader.get_value_int(1);
                    bApplied = SetGameOptionByName(Name, Value);
                }
                if (bApplied)
                {
                    FDUMP(kFdumpNotice, "%s(%d) : NOTICE:General:Developer: option %s is %d\n",
                          kDeveloperSwitchesSource, __LINE__, Name, Value);
                }
                else
                {
                    FDUMP(kFdumpWarning,
                          "%s(%d) : *** WARNING: Developer: option \"%s\" ignored: no option of "
                          "that name, or no value\n",
                          kDeveloperSwitchesSource, __LINE__, Name);
                }
            }
            // allow_multiple_instances and missions_cannot_fail have their own readers.
        }
    } while (Reader.read_header());

    LogSwitchOn(G_bDevNavMapTeleport, "nav_map_teleport");
    LogSwitchOn(G_bDevNavMapZoneOutlines, "nav_map_zone_outlines");
    LogSwitchOn(static_cast<unsigned char>(g_display.present_when_inactive), "run_when_inactive");
    LogSwitchOn(G_bUiPageLayoutFrames, "menu_layout_frames");
}
