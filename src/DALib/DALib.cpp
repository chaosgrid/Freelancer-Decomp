// Startup and shutdown of the DALib module: creates the DACOM system container from the INI
// file, queries the engine interfaces (sound, streamer, renderer, libraries) and keeps them in
// DALib's globals.
//
// DALib::Startup, OpenData, CloseData and Shutdown are the entry points; DllMain only records
// the module handle.
//
// Retail: DALib.dll, DALib\DALib.cpp, class DALib.

#include "DALib/DALib.h"
#include "Deformable2/IDeformable.h"
#include "Render/IRenderPipeline.h"
#include "DACOM/DACOM.h"
#include "Alchemy/Alchemy.h"
#include "SoundManager/SoundManager.h"
#include "SoundStreamer/SoundStreamer.h"
#include "System/System.h"

#include <io.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unknwn.h>

namespace
{
    // Retail .text:065c15d0 (FUN_065c15d0) -- cdecl debug print: a NULL format does nothing;
    // otherwise vsprintf into a 0x100-byte stack buffer (unbounded, as retail) and
    // OutputDebugStringA. Only caller: DALib::Startup's DACOM/INI failure path.
    void DebugPrint(const char* format, ...)
    {
        if (format == nullptr)
            return;
        char buffer[0x100];
        va_list args;
        va_start(args, format);
        vsprintf(buffer, format, args);
        va_end(args);
        OutputDebugStringA(buffer);
    }

    // SystemContainer uses the extended descriptor; other factories consume its prefix.
    struct NamedAggDesc
    {
        unsigned long size;
        const char* name;
        void* outer;
        void* innerOut;
        const char* extra;
    };

    // Kept across calls for Shutdown's trailing-reference checks.
    unsigned long g_LastReleaseCount = 0;
}

// Retail .data:065ca2ac -- DALib's own module handle, stored by DllMain (.text:065c5d4c) and
// passed to GetModuleFileNameA by Startup (.text:065c11b0).
static HMODULE g_Module = nullptr;

// Retail .data:065ca0b0 / 065ca0b4 -- both start NULL; the host installs its handlers before
// DALib::Startup (freelancer.exe WinMain .text:005b30e8 / 005b30f4).
FatalErrorFnType g_FatalErrorFn = nullptr;
CriticalWarningFnType g_CriticalWarningFn = nullptr;

ICOManager* DALib::g_Dacom = nullptr;
IEngine* DALib::g_Engine = nullptr;
IEngine2* DALib::g_Engine2 = nullptr;
IRenderer2* DALib::g_Renderer = nullptr;
IAnimation2* DALib::g_Anim = nullptr;
IHardpoint* DALib::g_Hardpoint = nullptr;
IDeformable* DALib::g_Deform = nullptr;
IChannel* DALib::g_Channel = nullptr;
IRenderPipeline* DALib::g_Pipeline = nullptr;
IRPDraw* DALib::g_RPDraw = nullptr;
IRPIndexBuffer* DALib::g_RPIndexBuffer = nullptr;
IRPVertexBuffer* DALib::g_RPVertexBuffer = nullptr;
IFileSystem* DALib::g_Data = nullptr;
ISoundManager* DALib::g_Sound = nullptr;
IStreamer2* DALib::g_Streamer = nullptr;
ITextureLibrary2* DALib::g_TextureLib = nullptr;
IMaterialLibrary* DALib::g_MaterialLib = nullptr;
IMaterialBatcher2* DALib::g_MaterialBatcher = nullptr;
IVertexBufferManager* DALib::g_VertexBuffer = nullptr;
IAlchemy* DALib::g_Alchemy = nullptr;
IFxRuntime* DALib::g_FxRuntime = nullptr;
IFxEffectLibrary* DALib::g_FxEffectLibrary = nullptr;
IMatAnimLibrary* DALib::g_MatAnimLibrary = nullptr;
IVMeshLibrary* DALib::g_VMeshLibrary = nullptr;

namespace
{
    // One release block of DALib's teardown, inlined per global in retail. The count is stored
    // even when 0.
    template <typename T>
    void ReleaseGlobal(T*& global)
    {
        if (global != nullptr)
        {
            g_LastReleaseCount = reinterpret_cast<IDAComponent*>(global)->Release();
            global = nullptr;
        }
    }
}

// Retail .text:065c1160 DALib::Startup(HWND, const char*).
bool __cdecl DALib::Startup(HWND hwnd, const char* iniPath)
{
    g_Dacom = DACOM_Acquire();
    if (g_Dacom == nullptr)
    {
        DebugPrint("ERROR: creating DACOM with INI file\n"); // .text:065c15aa
        return false;
    }

    // An explicit path, else DACOM.INI in the cwd if readable, else DACOM.INI next to DALib.dll.
    Genresult iniResult;
    if (iniPath != nullptr)
    {
        iniResult = g_Dacom->SetINIConfig(iniPath, 0);
    }
    else if (_access("DACOM.INI", 4) == 0)
    {
        iniResult = g_Dacom->SetINIConfig("DACOM.INI", 0);
    }
    else
    {
        char modulePath[0x104];
        char drive[0x44];
        char dir[0x100];
        char iniFile[0x100];
        GetModuleFileNameA(g_Module, modulePath, 0x104);
        _splitpath(modulePath, drive, dir, nullptr, nullptr);
        _makepath(iniFile, drive, dir, "DACOM.INI", nullptr);
        iniResult = g_Dacom->SetINIConfig(iniFile, 0);
    }
    if (iniResult != GR_OK)
    {
        DebugPrint("ERROR: creating DACOM with INI file\n");
        return false;
    }

    // The SystemContainer instance is released only once ISystemContainer was obtained from it;
    // retail leaks it on every earlier failure.
    bool result = true;
    ISystemContainer* container = nullptr;
    {
        NamedAggDesc desc = {0x14, "SystemContainer", nullptr, nullptr, nullptr};
        IDAComponent* system = nullptr;
        if (g_Dacom->CreateInstance(reinterpret_cast<Aggdesc*>(&desc), (void**)(&system)) ==
            GR_OK)
        {
            IAggregateComponent* aggregate = nullptr;
            if (system->QueryInterface(Iids::g_AggregateComponent, (void**)(&aggregate)) ==
                GR_OK)
            {
                const Genresult initResult = aggregate->Initialize();
                aggregate->Release();
                if (initResult == GR_OK &&
                    system->QueryInterface(Iids::g_SystemContainer, (void**)(&container)) ==
                        GR_OK)
                {
                    system->Release();
                }
            }
        }
    }

    if (container != nullptr)
    {
        container->LoadSystemComponents();
        container->QueryInterface(Iids::g_SoundManager, (void**)(&g_Sound));
        container->QueryInterface(Iids::g_Streamer2, (void**)(&g_Streamer));
        container->QueryInterface(Iids::g_RenderPipeline8B, (void**)(&g_Pipeline));
        if (g_Pipeline != nullptr)
        {
            g_Pipeline->QueryInterface(Iids::g_RPDraw, (void**)(&g_RPDraw));
            g_Pipeline->QueryInterface(Iids::g_RPIndexBuffer, (void**)(&g_RPIndexBuffer));
            g_Pipeline->QueryInterface(Iids::g_RPVertexBuffer, (void**)(&g_RPVertexBuffer));
        }
        container->QueryInterface(Iids::g_TextureLibrary2, (void**)(&g_TextureLib));
        container->QueryInterface(Iids::g_MaterialLibrary, (void**)(&g_MaterialLib));
        container->QueryInterface(Iids::g_MaterialBatcher2, (void**)(&g_MaterialBatcher));
        container->QueryInterface(Iids::g_VertexBufferManager, (void**)(&g_VertexBuffer));
        container->QueryInterface(Iids::g_Alchemy, (void**)(&g_Alchemy));
        container->QueryInterface(Iids::g_FXRuntime, (void**)(&g_FxRuntime));
        container->QueryInterface(Iids::g_MatAnimLibrary, (void**)(&g_MatAnimLibrary));
        container->QueryInterface(Iids::g_VMeshLibrary, (void**)(&g_VMeshLibrary));

        // A sound device that fails to start is shut down and dropped.
        bool audioFailed = false;
        if (g_Sound != nullptr && g_Sound->StartupDevice(hwnd, SOUND_FLAG_HW2D | SOUND_FLAG_HW3D | SOUND_FLAG_RIGHT_HANDED | SOUND_FLAG_ALG_LIGHT) != GR_OK)
        {
            audioFailed = true;
            g_Sound->ShutdownDevice();
            ReleaseGlobal(g_Sound);
        }

        // The DirectSound reference is released last, and its count too lands in
        // g_LastReleaseCount.
        if (g_Streamer != nullptr)
        {
            IDirectSound* directSound = nullptr;
            if (g_Sound != nullptr)
                g_Sound->GetDirectSound(&directSound);

            StreamerInitDesc desc = {};
            desc.size = 0x18;
            desc.directSound = directSound;
            desc.window = hwnd;
            if (g_Streamer->InitializeDevice(&desc) == 0)
            {
                audioFailed = true;
                ReleaseGlobal(g_Streamer);
            }
            if (directSound != nullptr)
                g_LastReleaseCount = directSound->Release();
        }

        if (audioFailed)
            result = g_CriticalWarningFn(0xd3, nullptr);
    }

    // container is NULL here when the SystemContainer failed.
    {
        NamedAggDesc desc = {8, "Engine", nullptr, nullptr, nullptr};
        if (g_Dacom->CreateInstance(reinterpret_cast<Aggdesc*>(&desc), (void**)(&g_Engine)) ==
            GR_OK)
        {
            g_Engine->LoadEngineComponents(container);
            g_Engine->QueryInterface(Iids::g_Animation2, (void**)(&g_Anim));
            g_Engine->QueryInterface(Iids::g_Renderer2, (void**)(&g_Renderer));
            g_Engine->QueryInterface(Iids::g_Hardpoint, (void**)(&g_Hardpoint));
            g_Engine->QueryInterface(Iids::g_Deformable, (void**)(&g_Deform));
            g_Engine->QueryInterface(Iids::g_Channel, (void**)(&g_Channel));
            g_Engine->QueryInterface(Iids::g_Engine2, (void**)(&g_Engine2));
        }
    }

    // No g_Alchemy check -- a NULL g_Alchemy is passed through.
    {
        NamedAggDesc desc = {8, "FxEffectLibrary", nullptr, nullptr, nullptr};
        if (g_Dacom->CreateInstance(reinterpret_cast<Aggdesc*>(&desc),
                                  (void**)(&g_FxEffectLibrary)) == GR_OK)
        {
            g_FxEffectLibrary->BindAlchemy(g_Alchemy, g_Alchemy);
        }
    }

    if (container != nullptr)
        container->Release();

    return result;
}

// Retail .text:065c1610 DALib::OpenData -- 0x34-byte "FileSystem"/"DOS" descriptor, result
// written straight into DALib::g_Data; neither g_Dacom nor the result is checked.
void __cdecl DALib::OpenData(const char* dataPath)
{
    FileSystemAggDesc desc = {};
    desc.size = 0x34;
    desc.componentName = "FileSystem";
    desc.backendName = "DOS";
    desc.dataPath = dataPath;
    desc.access = GENERIC_READ;
    desc.shareMode = FILE_SHARE_READ;
    desc.creation = OPEN_EXISTING;
    desc.flags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN;
    desc.findHandle = 0xFFFFFFFF;
    g_Dacom->CreateInstance(reinterpret_cast<Aggdesc*>(&desc), (void**)(&g_Data));
}

// Retail .text:065c1690 DALib::CloseData.
void __cdecl DALib::CloseData()
{
    ReleaseGlobal(g_Data);
}

// Retail .text:065c16b0 DALib::Shutdown. DALib::g_Data is not touched (CloseData is the host's
// job); g_MatAnimLibrary and g_VMeshLibrary are neither released nor cleared.
void __cdecl DALib::Shutdown(HWND /*hwnd*/)
{
    OutputDebugStringA("DALib::Shutdown () ENTER\n");

    if (g_FxEffectLibrary != nullptr)
        g_FxEffectLibrary->ClearEffects(); // slot +0x24
    IRenderPipeline* const savedPipeline = g_Pipeline;
    ReleaseGlobal(g_FxEffectLibrary);
    ReleaseGlobal(g_Channel);
    ReleaseGlobal(g_Anim);
    ReleaseGlobal(g_Renderer);
    ReleaseGlobal(g_Hardpoint);
    ReleaseGlobal(g_Deform);
    ReleaseGlobal(g_Engine2);
    ReleaseGlobal(g_Engine);

    if (g_LastReleaseCount != 0)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", "E:\\FL\\Scratch\\Source\\DALib\\DALib.cpp",
              0x14e, "DA ENGINE: trailing references");
    }

    ReleaseGlobal(g_TextureLib);
    ReleaseGlobal(g_MaterialBatcher);
    ReleaseGlobal(g_MaterialLib);

    if (g_Alchemy != nullptr)
    {
        g_Alchemy->ClearNodeLibrary();    // slot +0x24
        g_Alchemy->ReleaseVertexBuffer(); // slot +0x38
        ReleaseGlobal(g_Alchemy);
    }

    ReleaseGlobal(g_FxRuntime);

    if (g_VertexBuffer != nullptr)
    {
        g_VertexBuffer->VBMgrReleaseAll(); // slot +0x10
        ReleaseGlobal(g_VertexBuffer);
    }

    ReleaseGlobal(g_Streamer);

    if (g_Sound != nullptr)
    {
        g_Sound->ShutdownDevice(); // slot +0xa8
        ReleaseGlobal(g_Sound);
    }

    ReleaseGlobal(g_RPDraw);
    ReleaseGlobal(g_RPIndexBuffer);
    ReleaseGlobal(g_RPVertexBuffer);

    if (g_Pipeline != nullptr)
    {
        g_Pipeline->ShutdownPipeline(); // slot +0x10
        ReleaseGlobal(g_Pipeline);
    }

    // Retail drains the pipeline pointer saved before teardown until a Release returns 0.
    while (g_LastReleaseCount != 0)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", "E:\\FL\\Scratch\\Source\\DALib\\DALib.cpp",
              0x178, "******* DA SYSTEM: trailing references *******");
        g_LastReleaseCount = savedPipeline->Release();
    }

    if (g_Dacom != nullptr)
    {
        g_Dacom->Shutdown(); // slot +0x24
        g_Dacom = nullptr;
    }

    OutputDebugStringA("DALib::Shutdown () EXIT\n");
}

// Retail .text:065c5d40 DllMain.
BOOL WINAPI DllMain(HMODULE module, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        g_Module = module;
        DisableThreadLibraryCalls(module);
    }
    return TRUE;
}
