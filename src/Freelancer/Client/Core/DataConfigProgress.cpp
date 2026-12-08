// The client's pass over freelancer.ini: the [Data] keys the client loads itself (fonts, sounds,
// voices, effects, shapes, debris, intro screens, HUD, curves), the [Resources] DLLs, the audio
// config, and the intro.ini [Images] reader.
//
// The entry points and the intro state are declared in DataConfigProgress.h.
//
// Retail: freelancer.exe, Client\main.cpp (FUN_005b0c30).

#include "DataConfigProgress.h"

#include "Space/Objects/Debris.h" // LoadDebrisArchFile (FUN_00530d20)
#include "Common/INIReader.h"
#include "Common/CmnMisc.h" // GetFileSysPath
#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "Globals.h"
#include "Common/Fonts/FontImp.h"
#include "Common/Graphics/GraphLibrary.h"
#include "Space/HUD/HUD.h"
#include "Common/Fonts/IDsStrings.h"   // RegisterIDsResourceModule (FUN_0057d800)
#include "Common/Fonts/RichFonts.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Common/Audio/SoundConfig.h"  // LoadClientSoundCfgINI (FUN_00427a70)
#include "Common/Graphics/ShapeDB.h"
#include "Common/Graphics/VisEffectArch.h"
#include "Common/Audio/Voice.h"

#include <stdlib.h>
#include <string.h>

// Helpers local to this file.
namespace
{
    // .rdata 0x005e6a08, the source path FUN_005b0c30's FDUMP names.
    const char g_MainCppPath[] = "E:\\FL\\Scratch\\Source\\Client\\main.cpp";

    // Every string field starts {0, ""} (static initializers LAB_00564a60 on); drawScripts is
    // DAT_00614a9c, 01 in the PE image.
    IntroConfigState g_IntroConfigState = {
        {0u, {0}}, {0u, {0}}, {0u, {0}}, {0u, {0}},
        {{0u, {0}}, {0u, {0}}, {0u, {0}}, {0u, {0}}},
        {0u, {0}}, 0, true};

    // FUN_00564b30 per-key store: a null value clears the field, otherwise FUN_00417c50 copies
    // at most 0x3f chars and the length is stored in front.
    void ReadIntroPathValue(INIReader& reader, IntroPathString& field)
    {
        char const* const value = reader.GetValueString();
        if (value == nullptr)
        {
            field.Length = 0;
            field.Text[0] = '\0';
            return;
        }
        field.Length = CopyBoundedString(field.Text, 0x40, value);
    }

    // FUN_00564b30 (through a thunk from FUN_005b0c30). No reset on entry: a key the file does
    // not carry keeps its previous value. An open failure only runs the reader's cleanup: no
    // logo, no pick.
    void LoadIntroConfigFromINI(char const* introINIPath)
    {
        INIReader reader;
        // The argument -- already resolved by the caller -- goes through GetFileSysPath against
        // DALib::g_DataFileSystem a second time.
        char resolvedPath[MAX_PATH];
        GetFileSysPath(resolvedPath, introINIPath, DALib::g_DataFileSystem);
        if (!reader.Open(resolvedPath, false))
            return;

        while (reader.ReadHeader())
        {
            if (!reader.IsHeader("Images") || !reader.ReadValue())
                continue;

            do
            {
                if (reader.IsValue("TgaPath"))
                    ReadIntroPathValue(reader, g_IntroConfigState.TGAPath);
                else if (reader.IsValue("ScreenType"))
                    ReadIntroPathValue(reader, g_IntroConfigState.ScreenType);
                else if (reader.IsValue("ScreenExit"))
                    ReadIntroPathValue(reader, g_IntroConfigState.ScreenExit);
                else if (reader.IsValue("ScreenReset"))
                    ReadIntroPathValue(reader, g_IntroConfigState.ScreenReset);
                else if (reader.IsValue("Screen1"))
                    ReadIntroPathValue(reader, g_IntroConfigState.Screen[0]);
                else if (reader.IsValue("Screen2"))
                    ReadIntroPathValue(reader, g_IntroConfigState.Screen[1]);
                else if (reader.IsValue("Screen3"))
                    ReadIntroPathValue(reader, g_IntroConfigState.Screen[2]);
                else if (reader.IsValue("Screen4"))
                    ReadIntroPathValue(reader, g_IntroConfigState.Screen[3]);
                else if (reader.IsValue("bDrawScripts"))
                    g_IntroConfigState.DrawScripts = reader.GetValueBool(0);
                else
                    reader.LogLink("unknown ini parameter");
            } while (reader.ReadValue());
        }

        g_IntroConfigState.Logo.Length =
            CopyBoundedString(g_IntroConfigState.Logo.Text, 0x40, "FRONT_freelancerlogo.tga");
        // (rand() * 3) >> 15, i.e. 0, 1 or 2.
        g_IntroConfigState.IntroBasePick = (rand() * 3) / 0x8000;
    }

    // One [Data] value of FUN_005b0c30: an is_value chain in retail order. Every key but fonts /
    // rich_fonts / intro resolves the value with GetFileSysPath(path, value, 0) first; intro
    // resolves against DALib::g_DataFileSystem into a second buffer. Loader results are dropped.
    void LoadClientDataValue(INIReader& reader)
    {
        char path[MAX_PATH];
        if (reader.IsValue("fonts"))
        {
            LoadFonts(reader.GetValueString(), DALib::g_DataFileSystem); // FUN_00417800
        }
        else if (reader.IsValue("rich_fonts"))
        {
            LoadRichFontsFromINI(reader.GetValueString(), DALib::g_DataFileSystem); // FUN_0057e310
        }
        else if (reader.IsValue("sounds"))
        {
            GetFileSysPath(path, reader.GetValueString(), nullptr);
            LoadClientSoundArchINI(path, false); // FUN_0042b030
        }
        else if (reader.IsValue("voices"))
        {
            GetFileSysPath(path, reader.GetValueString(), nullptr);
            CVoiceProfile::LoadClientVoicesINI(path); // FUN_00430b00
        }
        else if (reader.IsValue("effects"))
        {
            GetFileSysPath(path, reader.GetValueString(), nullptr);
            EffectArchLoadINI(path, false); // FUN_0040eac0
        }
        else if (reader.IsValue("effect_shapes"))
        {
            // FUN_004f7230 -- queued; FUN_004f70d0 drains it at the end of InitializeEngine.
            GetFileSysPath(path, reader.GetValueString(), nullptr);
            AddEffectShapesFile(path);
        }
        else if (reader.IsValue("debris"))
        {
            GetFileSysPath(path, reader.GetValueString(), nullptr);
            LoadDebrisArchFile(path, false); // FUN_00530d20
        }
        else if (reader.IsValue("intro"))
        {
            char introPath[MAX_PATH];
            GetFileSysPath(introPath, reader.GetValueString(), DALib::g_DataFileSystem);
            LoadIntroConfigFromINI(introPath);
        }
        else if (reader.IsValue("HUD"))
        {
            // FUN_004c7370 stores the path only; FUN_004c73d0 instantiates the elements later.
            GetFileSysPath(path, reader.GetValueString(), nullptr);
            SetHUDINIPath(path);
        }
        else if (reader.IsValue("igraph"))
        {
            // FUN_004197e0.
            GetFileSysPath(path, reader.GetValueString(), nullptr);
            GraphLibraryLoad(path);
        }
    }
} // namespace

IntroConfigState const* GetIntroConfigState()
{
    return &g_IntroConfigState;
}

bool LoadClientINIData(char const* iniPath)
{
    // FUN_005b0c30. Retail also calls FUN_004b6c50 (returns true) and drops the result.
    INIReader reader;
    if (!reader.Open(iniPath, false))
        return true;

    while (reader.ReadHeader())
    {
        if (reader.IsHeader("Data"))
        {
            if (reader.ReadValue())
            {
                do
                {
                    LoadClientDataValue(reader);
                } while (reader.ReadValue());
            }
        }
        else if (reader.IsHeader("Resources"))
        {
            // A failed DLL is reported and the null handle is still pushed onto the ids
            // module list (FUN_0057d800), so the ids of the DLLs after it keep their index.
            if (reader.ReadValue())
            {
                do
                {
                    if (!reader.IsValue("DLL"))
                        continue;

                    HMODULE const module = LoadLibraryA(reader.GetValueString());
                    if (module == nullptr)
                    {
                        char const* const name = reader.GetValueString();
                        DWORD const error = GetLastError();
                        g_Fdump(FDUMP_ERROR,
                              "%s(%d) : *** ERROR: Couldn't load %s! Error code %d\n",
                              g_MainCppPath, 0x22c, name, error);
                    }
                    RegisterIDsResourceModule(module);
                } while (reader.ReadValue());
            }
        }
    }

    // Only after a successful open -- FUN_00427a70.
    char soundCfgPath[MAX_PATH];
    GetFileSysPath(soundCfgPath, "audio\\SoundCFG.ini", nullptr);
    LoadClientSoundCfgINI(soundCfgPath);
    return true;
}
