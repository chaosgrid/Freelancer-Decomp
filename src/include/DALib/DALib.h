// Public ABI of DALib.dll: the global interface pointers (DALib::g_Dacom, g_Engine, g_Renderer,
// g_Pipeline, g_Sound, g_Alchemy, ...) through which the game modules reach the engine, the
// renderer, the sound system and the effect runtime.
//
// The pointers are set up by Startup / OpenData (Core.h, included here). The DirectPlay 8
// network classes are in Net.h.
//
// Retail: DALib.dll.

#pragma once

#include "DACOM/DACOM.h"

// Keep IEngine2 a distinct incomplete type so DALib::g_Engine2 mangles as PAUIEngine2
// (EngBase.h, included after this header, would otherwise alias it to IEngine).
struct IEngine2;
#define FREELANCER_IENGINE2_DEFINED

// The interfaces of the pointers below; EngBase/EngBase.h, Deformable2/IDeformable.h and
// Render/IRenderPipeline.h define them.
struct IEngine;
struct IAnimation2;
struct IHardpoint;
struct IDeformable;
struct IChannel;
struct IRenderPipeline;

// DALIB_API, FileSystemAggDesc, g_FatalErrorFn / g_CriticalWarningFn and Startup / OpenData /
// CloseData / Shutdown (the part MFC translation units can include).
#include "Core.h"

struct IRPDraw;
struct IRPIndexBuffer;
struct IRPVertexBuffer;
struct IRenderer2;
struct IFileSystem;
struct ISoundManager;
struct IStreamer2;
struct ITextureLibrary2;
struct IMaterialLibrary;
struct IMaterialBatcher2;
struct IVertexBufferManager;
struct IAlchemy;
struct IFxRuntime;
struct IFxEffectLibrary;
struct IMatAnimLibrary;
struct IVMeshLibrary;

namespace DALib
{
    // The DirectPlay8 network classes (CDPClient, CDPServer, CDPMsgList, CGunWrapper, ...) are
    // published in Net.h; freelancer.exe calls CDPServer::CrashCleanup() and
    // CDPClient::SetSourcePort() directly, as retail does.

    DALIB_API extern ICOManager* g_Dacom;  // retail: Dacom
    DALIB_API extern IEngine* g_Engine;  // retail: Engine
    DALIB_API extern IEngine2* g_Engine2;  // retail: g_Engine2
    DALIB_API extern IRenderer2* g_Renderer;  // retail: Renderer
    DALIB_API extern IAnimation2* g_Anim;  // retail: Anim
    DALIB_API extern IHardpoint* g_Hardpoint;  // retail: Hardpoint
    DALIB_API extern IDeformable* g_Deform;  // retail: Deform
    DALIB_API extern IChannel* g_Channel;  // retail: Channel
    DALIB_API extern IRenderPipeline* g_Pipeline;  // retail: Pipeline
    DALIB_API extern IRPDraw* g_RPDraw;  // retail: RPDraw
    DALIB_API extern IRPIndexBuffer* g_RPIndexBuffer;  // retail: g_RPIndexBuffer
    DALIB_API extern IRPVertexBuffer* g_RPVertexBuffer;  // retail: g_RPVertexBuffer
    DALIB_API extern IFileSystem* g_Data;  // retail: Data
    DALIB_API extern ISoundManager* g_Sound;  // retail: Sound
    DALIB_API extern IStreamer2* g_Streamer;  // retail: Streamer
    DALIB_API extern ITextureLibrary2* g_TextureLib;  // retail: TextureLib
    DALIB_API extern IMaterialLibrary* g_MaterialLib;  // retail: MaterialLib
    DALIB_API extern IMaterialBatcher2* g_MaterialBatcher;  // retail: g_MaterialBatcher
    DALIB_API extern IVertexBufferManager* g_VertexBuffer;  // retail: VertexBuffer
    DALIB_API extern IAlchemy* g_Alchemy;  // retail: Alchemy
    DALIB_API extern IFxRuntime* g_FxRuntime;  // retail: g_FXRuntime
    DALIB_API extern IFxEffectLibrary* g_FxEffectLibrary;  // retail: g_FXEffectLibrary
    DALIB_API extern IMatAnimLibrary* g_MatAnimLibrary;  // retail: g_MatAnimLibrary
    DALIB_API extern IVMeshLibrary* g_VMeshLibrary;  // retail: g_VMeshLibrary
}
