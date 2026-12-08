// Start-up configuration: reads freelancer.ini and the command line into the options object
// (DisplaySettings) and applies the command-line render mode overrides, plus the bounded string
// copy it uses.
//
// The structures are declared in Globals.h.
//
// Retail: freelancer.exe, Client\config.cpp (DisplaySettings and the command-line overrides).

#include "Globals.h"
#include "Port/MsvcrtCompat.h" // MsvcrtAtoi: retail MSVCRT.DLL wraps mod 2^32, the UCRT saturates
#include "Common/INIReader.h"
#include "DACOM/DACOM.h"
#include "GameOptions.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

// DAT_00679bc0. Zero-initialised like retail's .bss copy; FUN_005621a0 fills it.
// (The definition is in Window.cpp.)

// DAT_0067ecbc.
bool g_FpExceptionTrap = false;

// FUN_00417c50.
unsigned CopyBoundedString(char* dest, unsigned capacity, const char* src)
{
    if (src == nullptr)
        return 0;

    unsigned length = (unsigned)strlen(src);
    if (length >= capacity)
        length = capacity - 1;
    memcpy(dest, src, length);
    dest[length] = '\0';
    return length;
}

// FUN_005621a0, __thiscall(this = &DAT_00679bc0, ClientCommandLine*), called once from WinMain.
void DisplaySettings::LoadStartupConfig(const ClientCommandLine* commandLine)
{
    // Scatter the 71 descriptors at .data:006143b8 into this+0x28. No bound check: every Index
    // in the constant table is in range.
    for (int row = 0; row < GAME_OPTION_DESC_COUNT; ++row)
        Options[g_GameOptionDescs[row].Index] = g_GameOptionDescs[row].DefaultValue;

    INIPath.Length = CopyBoundedString(INIPath.Text, 0x104, "Freelancer.ini");
    DataPath.Length = CopyBoundedString(DataPath.Text, 0x104, "..\\Data");

    // In retail's store order.
    PresentWhenInactive = 0;
    QuickFlag = 0;
    ColorBpp = -1;
    DepthBpp = -1;
    StencilBpp = 0;
    Width = 1024;
    Height = 768;
    Interval = 1;
    BufferCount = 2;
    SwapFlip = 1;
    RefreshRate = 0x3c;
    ModeIndex = -1;
    Fullscreen = 1;

    // The movie_file counter is kept across every [Startup] section in the file.
    int movieCount = 0;

    INIReader reader;
    if (reader.Open(INIPath.Text, false))
    {
        if (reader.ReadHeader())
        {
            do
            {
                if (reader.IsHeader("Freelancer"))
                {
                    if (reader.ReadValue())
                    {
                        do
                        {
                            if (!reader.IsValue("data path"))
                                continue;

                            const char* value = reader.GetValueString();
                            if (value == nullptr)
                            {
                                DataPath.Length = 0;
                                DataPath.Text[0] = '\0';
                            }
                            else
                            {
                                DataPath.Length =
                                    CopyBoundedString(DataPath.Text, 0x104, value);
                            }
                        } while (reader.ReadValue());
                    }
                }
                else if (reader.IsHeader("Startup"))
                {
                    if (reader.ReadValue())
                    {
                        do
                        {
                            // The count is tested after the name, and bumped before the
                            // null check, so a null value still uses up a slot.
                            if (!reader.IsValue("movie_file") || movieCount >= 3)
                                continue;

                            const char* value = reader.GetValueString();
                            ClientPathString& movie = MovieFiles[movieCount];
                            ++movieCount;
                            if (value == nullptr)
                            {
                                movie.Length = 0;
                                movie.Text[0] = '\0';
                            }
                            else
                            {
                                movie.Length = CopyBoundedString(movie.Text, 0x104, value);
                            }
                        } while (reader.ReadValue());
                    }
                }
                else if (reader.IsHeader("Data"))
                {
                    if (reader.ReadValue())
                    {
                        do
                        {
                            if (reader.IsValue("gate_tunnels"))
                            {
                                const char* value = reader.GetValueString();
                                if (value == nullptr)
                                {
                                    GateTunnels.Length = 0;
                                    GateTunnels.Text[0] = '\0';
                                }
                                else
                                {
                                    GateTunnels.Length =
                                        CopyBoundedString(GateTunnels.Text, 0x104, value);
                                }
                            }
                            else if (reader.IsValue("jump_effect"))
                            {
                                const char* value = reader.GetValueString();
                                if (value == nullptr)
                                {
                                    JumpEffect.Length = 0;
                                    JumpEffect.Text[0] = '\0';
                                }
                                else
                                {
                                    JumpEffect.Length =
                                        CopyBoundedString(JumpEffect.Text, 0x104, value);
                                }
                            }
                        } while (reader.ReadValue());
                    }
                }
            } while (reader.ReadHeader());
        }
    }
    else
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Unable to read Freelancer config file (%s)",
              "E:\\FL\\Scratch\\Source\\Client\\config.cpp", 0x17f, INIPath.Text);
    }

    // "+Q"/"-Q" and "+X"/"-X". A token that does not start with '+' or
    // '-' clears both the sign and the letter, so it matches nothing. The sign is '+'
    // (anything but '-'); "Q" ignores it.
    for (unsigned index = 0; index < commandLine->Count; ++index)
    {
        const char* token = commandLine->Argv[index];
        bool plus = false;
        char letter = 0;
        if (token[0] == '+' || token[0] == '-')
        {
            plus = token[0] != '-';
            letter = (char)toupper(token[1]);
        }

        if (letter == 'Q')
            QuickFlag = 1;
        else if (letter == 'X')
            g_FpExceptionTrap = plus;
    }
}

// FUN_004242e0, __thiscall(this = render mode block, ClientCommandLine*). The only caller is
// InitializeEngine, on its local mode block after PerfOptions.ini has filled it.
bool DisplaySettings::ApplyCmdlineOverrides(const ClientCommandLine* commandLine)
{
    bool found = false;

    for (unsigned index = 0; index < commandLine->Count; ++index)
    {
        const char* token = commandLine->Argv[index];
        bool plus = false;
        char letter = 0;    // zero for a token without a sign
        const char* tail = token;
        if (token[0] == '+' || token[0] == '-')
        {
            plus = token[0] != '-';
            letter = (char)toupper(token[1]);
            tail = token + 2;
        }

        switch (letter)
        {
        case 'B':
            found = true;
            SwapFlip = plus ? 0 : 1;
            break;
        case 'F':
            found = true;
            Fullscreen = plus ? 0 : 1;
            break;
        case 'M':
        {
            found = true;
            const int size = MsvcrtAtoi(tail);
            if (size > 800)
            {
                if (size == 1024)
                {
                    Width = 1024;
                    Height = 768;
                }
                else
                {
                    Width = 640;
                    Height = 480;
                }
            }
            else if (size == 800)
            {
                Width = 800;
                Height = 600;
            }
            else if (size == 320)
            {
                Width = 320;
                Height = 240;
            }
            else if (size == 512)
            {
                Width = 512;
                Height = 384;
            }
            else
            {
                Width = 640;
                Height = 480;
            }
            break;
        }
        case 'W':
            found = true;
            Fullscreen = 0;
            break;
        default:
            break;
        }
    }

    return found;
}
