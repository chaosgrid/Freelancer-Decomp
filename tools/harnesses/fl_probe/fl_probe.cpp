// fl_probe.cpp -- In-game DACOM [Libraries] probe DLL for automated rendering,
// wireframe toggling, in-process virtual mouse/keyboard input, PNG screenshot
// capture, Media Foundation MP4 video capture, a game-event trace of Content.dll's
// Server.dll calls, JSONL logging, and clean exit.
//
// Built as a 32-bit x86 DLL matching Freelancer's DACOM/IRenderPipeline/DirectInput8
// ABI without depending on src/ headers or modifying any game binaries.

#include <winsock2.h>
#include <ws2tcpip.h>
#include <mswsock.h>
#include <windows.h>
#include <d3d9.h>
#define DIRECTINPUT_VERSION 0x0800
#include <dinput.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <objbase.h>
#include <wincodec.h>
#pragma warning(push)
#pragma warning(disable : 4091)
#include <dbghelp.h>
#include <intrin.h>
#include <iphlpapi.h>
#include <psapi.h>
#pragma warning(pop)

#include <algorithm>
#include <array>
#include <cctype>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

#include "null_d3d9.h"

#pragma comment(lib, "dbghelp.lib")
#pragma comment(lib, "dinput8.lib")
#pragma comment(lib, "dxguid.lib")
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ws2_32.lib")

namespace {

// ---------------------------------------------------------------------------
// Minimal DACOM & IRenderPipeline ABI definitions (32-bit x86 __stdcall)
// ---------------------------------------------------------------------------

using Genresult = long;
constexpr Genresult kGrOk = 0;
constexpr Genresult kGrInterfaceUnsupported = static_cast<Genresult>(0xFFFFFFFD);

struct IDAComponent {
    virtual Genresult __stdcall QueryInterface(const char* iid, void** out) = 0;
    virtual unsigned long __stdcall AddRef() = 0;
    virtual unsigned long __stdcall Release() = 0;
};

struct Aggdesc {
    unsigned long Size;
    const char* InterfaceName;
};

struct IComponentFactory : IDAComponent {
    virtual Genresult __stdcall CreateInstance(Aggdesc* desc, void** instance) = 0;
};

using ComponentEnumCallback = int(__cdecl*)(IDAComponent* factory, const char* name, void* priority,
                                          void* context);

struct ICOManager : IDAComponent {
    virtual Genresult __stdcall CreateInstance(Aggdesc* desc, void** instance) = 0;
    virtual Genresult __stdcall RegisterComponent(IDAComponent* factory, const char* name,
                                                  void* priority) = 0;
    virtual Genresult __stdcall UnregisterComponent(IDAComponent* factory, const char* name) = 0;
    virtual Genresult __stdcall EnumerateComponents(const char* name, ComponentEnumCallback callback,
                                                    void* context) = 0;
    virtual Genresult __stdcall AddLibrary(const char* dllName) = 0;
    virtual Genresult __stdcall RemoveLibrary(const char* dllName) = 0;
    virtual Genresult __stdcall Shutdown() = 0;
    virtual Genresult __stdcall SetINIConfig(const char* iniPath, unsigned int flags) = 0;
};

using DacomAcquireFn = ICOManager*(__cdecl*)();

// Matches RP9::LockBuffer 5-dword out buffer (Width, Height, Pitch, Bits, PixelFormatID).
struct RpLockData {
    uint32_t width;
    uint32_t height;
    uint32_t pitch;
    uint8_t* bits;
    uint32_t pfId;
};
static_assert(sizeof(RpLockData) == 20, "RpLockData must be 20 bytes");

// Matches RenderMode (0x28 bytes).
struct RenderModeBlob {
    int modeIndex;
    int refreshRate;
    int width;
    int height;
    int colorBpp;
    int depthBpp;
    int stencilBpp;
    int interval;
    int bufferCount;
    unsigned char swapFlip;
    unsigned char fullscreen;
    unsigned char pad[2];
};
static_assert(sizeof(RenderModeBlob) == 0x28, "RenderModeBlob must be 0x28 bytes");

// Matches Render::Transform (12 floats: 3x3 row-major rotation + translation).
struct RpTransform12 {
    float e[3][3];
    float tx;
    float ty;
    float tz;
};
static_assert(sizeof(RpTransform12) == 48, "RpTransform12 must be 48 bytes");

// Verified 0-based IRenderPipeline vtable slot indices (src/include/Render/IRenderPipeline.h).
constexpr size_t kSlotGetPipelineState = 6;
constexpr size_t kSlotCreateBuffers = 12;
constexpr size_t kSlotDestroyGpuResources = 14;
constexpr size_t kSlotClearBuffers = 15;
constexpr size_t kSlotSwapBuffers = 16;
constexpr size_t kSlotLockBuffer = 17;
constexpr size_t kSlotUnlockBuffer = 18;
constexpr size_t kSlotSetViewportRect = 21;
constexpr size_t kSlotGetViewportRect = 22;
constexpr size_t kSlotSetDepthRange = 23;
constexpr size_t kSlotGetDepthRange = 24;
constexpr size_t kSlotSetWorld = 27;
constexpr size_t kSlotGetWorld = 28;
constexpr size_t kSlotSetView = 29;
constexpr size_t kSlotGetView = 30;
constexpr size_t kSlotSetModelview = 31;
constexpr size_t kSlotSetProjection = 33;
constexpr size_t kSlotGetProjection = 34;
constexpr size_t kSlotSetLookat = 35;
constexpr size_t kSlotSetOrtho = 36;
constexpr size_t kSlotSetPerspective = 37;
constexpr size_t kSlotDestroyTexture = 46;
constexpr size_t kSlotGetTextureFormat = 50;
constexpr size_t kSlotGetTextureDim = 51;
constexpr size_t kSlotSetRenderTarget = 55;
constexpr size_t kSlotBeginScene = 57;
constexpr size_t kSlotEndScene = 58;
constexpr size_t kSlotResetRenderStates = 59;
constexpr size_t kSlotSetRenderState = 60;
constexpr size_t kSlotGetRenderState = 61;
constexpr size_t kSlotSetTextureStageState = 62;
constexpr size_t kSlotGetTextureStageState = 63;
constexpr size_t kSlotSetTextureStageTexture = 66;
constexpr size_t kSlotGetTextureStageTexture = 67;
constexpr size_t kSlotDrawPrimitive = 69;
constexpr size_t kSlotDrawIndexedPrimitiveUp = 70;
constexpr size_t kSlotDrawPrimitiveVB = 71;
constexpr size_t kSlotDrawIndexedPrimitiveVB = 72;
constexpr size_t kSlotSetWorldN = 76;

// Verified 0-based secondary interface vtable slot indices.
constexpr size_t kRpDrawSlotDrawIndexedPrimitive = 3;
constexpr size_t kRpVbSlotCreateVB = 3;
constexpr size_t kRpVbSlotDestroyVB = 4;
constexpr size_t kRpVbSlotCopyVertices = 6;
constexpr size_t kRpVbSlotSelectVB = 10;
constexpr size_t kRpVbSlotGetVBInfo = 11;

constexpr unsigned int kD3dRsFillMode = 8;
constexpr int kD3dFillWireframe = 2;
constexpr int kD3dFillSolid = 3;

using FnGetPipelineState = Genresult(__stdcall*)(void* self, int id, int* out);
using FnCreateBuffers = Genresult(__stdcall*)(void* self, HWND hwnd, const RenderModeBlob* mode,
                                              RenderModeBlob* outMode);
using FnDestroyGpuResources = Genresult(__stdcall*)(void* self);
using FnClearBuffers = Genresult(__stdcall*)(void* self, unsigned long flags, const void* rects);
using FnSwapBuffers = Genresult(__stdcall*)(void* self);
using FnLockBuffer = Genresult(__stdcall*)(void* self, void* outData);
using FnUnlockBuffer = Genresult(__stdcall*)(void* self);
using FnSetViewportRect = Genresult(__stdcall*)(void* self, int x, int y, int w, int h);
using FnGetViewportRect = Genresult(__stdcall*)(void* self, int* outX, int* outY, int* outW,
                                                int* outH);
using FnSetDepthRange = Genresult(__stdcall*)(void* self, float minZ, float maxZ);
using FnGetDepthRange = Genresult(__stdcall*)(void* self, float* outMinZ, float* outMaxZ);
using FnSetWorld = Genresult(__stdcall*)(void* self, const RpTransform12* m12);
using FnGetWorld = Genresult(__stdcall*)(void* self, RpTransform12* out12);
using FnSetView = Genresult(__stdcall*)(void* self, const RpTransform12* m12);
using FnGetView = Genresult(__stdcall*)(void* self, RpTransform12* out12);
using FnSetModelview = Genresult(__stdcall*)(void* self, const RpTransform12* m12);
using FnSetProjection = Genresult(__stdcall*)(void* self, const float* m16);
using FnGetProjection = Genresult(__stdcall*)(void* self, float* out16);
using FnSetLookat = Genresult(__stdcall*)(void* self, float eyeX, float eyeY, float eyeZ, float atX,
                                          float atY, float atZ, float upX, float upY, float upZ);
using FnSetOrtho = Genresult(__stdcall*)(void* self, float left, float right, float bottom,
                                         float top, float nearPlane, float farPlane);
using FnSetPerspective = Genresult(__stdcall*)(void* self, float fovDeg, float aspect,
                                               float nearPlane, float farPlane);
using FnDestroyTexture = Genresult(__stdcall*)(void* self, void* handle);
using FnGetTextureFormat = Genresult(__stdcall*)(void* self, void* handle, int* outFormat);
using FnGetTextureDim = Genresult(__stdcall*)(void* self, void* handle, unsigned int* outW,
                                             unsigned int* outH, int* outLevels);
using FnSetRenderTarget = Genresult(__stdcall*)(void* self, void* handle, void* unusedA,
                                                void* unusedB);
using FnBeginScene = Genresult(__stdcall*)(void* self);
using FnEndScene = Genresult(__stdcall*)(void* self);
using FnResetRenderStates = Genresult(__stdcall*)(void* self);
using FnSetRenderState = Genresult(__stdcall*)(void* self, unsigned int state, int value);
using FnGetRenderState = Genresult(__stdcall*)(void* self, unsigned int state, int* out);
using FnSetTextureStageState = Genresult(__stdcall*)(void* self, int stage, int type, int value);
using FnGetTextureStageState = Genresult(__stdcall*)(void* self, int stage, int type, int* out);
using FnSetTextureStageTexture = Genresult(__stdcall*)(void* self, int stage, void* handle);
using FnGetTextureStageTexture = Genresult(__stdcall*)(void* self, int stage, void** outHandle);
using FnDrawPrimitive = Genresult(__stdcall*)(void* self, unsigned long prim, unsigned int fvf,
                                              const void* verts, unsigned int count, void* unused);
using FnDrawIndexedPrimitiveUp = Genresult(__stdcall*)(void* self, unsigned long prim,
                                                       unsigned int fvf, const void* verts,
                                                       unsigned int vertCount, const void* indices,
                                                       unsigned int indexCount,
                                                       unsigned long unused);
using FnDrawPrimitiveVB = Genresult(__stdcall*)(void* self, unsigned long prim, void* vb,
                                                unsigned int startVertex, unsigned int count,
                                                void* unused);
using FnDrawIndexedPrimitiveVB = Genresult(__stdcall*)(void* self, unsigned long prim, void* vb,
                                                       unsigned int baseVertex,
                                                       unsigned int numVerts, const void* indices,
                                                       unsigned int indexCount,
                                                       unsigned long unused);
using FnSetWorldN = Genresult(__stdcall*)(void* self, int worldIndex, const RpTransform12* m12);

using FnRpDraw_DrawIndexedPrimitive = Genresult(__stdcall*)(void* self, unsigned long prim,
                                                             unsigned int minIndex,
                                                             unsigned int numVertices,
                                                             unsigned int startIndex,
                                                             unsigned int count);
using FnRpVb_CreateVB = Genresult(__stdcall*)(void* self, unsigned int fvf, unsigned int count,
                                              unsigned int** out, unsigned int flags);
using FnRpVb_DestroyVB = Genresult(__stdcall*)(void* self, void** handle);
using FnRpVb_CopyVertices = Genresult(__stdcall*)(void* self, void* handle, unsigned int* outOffset,
                                                  const void* srcData, unsigned int startVertex,
                                                  unsigned int count);
using FnRpVb_SelectVB = Genresult(__stdcall*)(void* self, void* handle);
using FnRpVb_GetVBInfo = Genresult(__stdcall*)(void* self, void* handle, unsigned int* outFvf,
                                               unsigned int* outCount);

// ---------------------------------------------------------------------------
// Scenario model & INI parser
// ---------------------------------------------------------------------------

enum class StepAction {
    Wait,
    FillMode,
    Screenshot,
    FrameDissect,
    VideoStart,
    VideoStop,
    KeyDown,
    KeyUp,
    KeyTap,
    MouseDown,
    MouseUp,
    MouseClick,
    MouseMove,
    WaitEvent,
    DumpControls,
    WaitControl,
    TypeText,
    WaitState,
    Quit
};

enum class CoordMode {
    Auto,
    Normalized,
    Pixel
};

enum class MoveCurve {
    Smoothstep,
    Linear
};

struct KeyCombo {
    int modifiers = 0;  // bit 0: shift, bit 1: ctrl, bit 2: alt
    int vk = 0;
};

struct ProbeStep {
    int order = 0;
    StepAction action = StepAction::Wait;
    int minSceneFrames = 0;
    int frames = 0;
    int sceneFrames = 0;
    double seconds = 0.0;
    int fillMode = kD3dFillSolid;
    std::string fillModeName = "solid";
    std::string path;

    // Video capture parameters (0 = inherit [probe] defaults)
    uint32_t videoWidth = 0;
    uint32_t videoHeight = 0;
    uint32_t videoFps = 0;
    uint32_t videoBitrate = 0;

    // frame_dissect parameters
    uint32_t thumbWidth = 384;
    uint32_t thumbHeight = 216;
    int thumbQuality = 60;
    bool assemblyVideo = true;

    // Virtual input parameters
    std::string keySpec;
    std::vector<KeyCombo> keys;
    int mouseButton = 0;  // 0=left, 1=right, 2=middle
    bool hasFrom = false;
    double fromX = 0.5;
    double fromY = 0.5;
    bool hasTo = false;
    double toX = 0.5;
    double toY = 0.5;
    CoordMode coordMode = CoordMode::Auto;
    MoveCurve curve = MoveCurve::Smoothstep;

    // type_text: the characters and the frames from one character to the next
    std::string text;
    int charFrames = 2;

    // wait_event parameters: the game-event counter name, the count to reach, the time limit
    // (also the limit of mouse_click with a selector and of wait_control; default 30 s there)
    std::string eventName;
    int eventCount = 1;
    double timeout = 60.0;
    bool hasTimeout = false;
    // on_timeout = continue (wait_event, wait_state): the time limit ends the step without a
    // failure, for a wait that also checks that nothing comes within the time (the step ends
    // early when the event does come).
    bool timeoutContinues = false;

    // wait_control: wait for the selected control to be there (state = present) or gone
    // (absent); after a timeout, go back to step retry_from (if set) at most `retries` times.
    bool expectAbsent = false;
    int retryFrom = -1;
    int retries = 5;
    // wait_control on a table (CUIFastTable): present only once it holds at least min_rows
    // selectable rows below its header.
    int minRows = 0;
    // mouse_click with a selector: the press waits until the control's screen point is the same
    // at two lookups in a row and no animation runs (settle = true, default).
    bool settle = true;

    // wait_state: every given condition must hold. animation = none: no letterboxed script
    // sequence, no room camera move and no main menu animation. hud_pick = free: the space HUD takes picks and clicks
    // (HUDIsMousePickBlocked false). target = set / none: the player's ship has a selected target
    // or none (IObjInspect::GetTarget). The player's ship: speed_below / speed_above in m/s, near =
    // x, y, z, radius, moved = metres from where the ship was when the step started (in a
    // multiplayer client the ship object's position, the speed from its change between frames).
    bool waitNoAnimation = false;
    bool waitHudPickFree = false;
    int waitTarget = -1;  // 1 set, 0 none, -1 not checked
    // npc_comm = unmuted: no NPC ship traced by trace_npc_comm has its comm muted (a directive
    // mutes it for a while).
    bool waitNpcUnmuted = false;
    double speedBelow = -1.0;
    double speedAbove = -1.0;
    bool hasNear = false;
    double nearPoint[4] = {};
    double moved = -1.0;

    // Control selector of mouse_click (and the grid of dump_controls): the target is found by
    // the game's own pick (Win3DPick) on a grid of cursor positions.
    bool hasSelector = false;
    std::string controlName;    // Win3D name of the picked object
    std::string controlClass;   // its class (RTTI name without decoration)
    std::string controlParent;  // the Win3D name of one of its ancestors
    bool hasControlData = false;
    long long controlData = 0;  // CWinControl user data (the nav bar tabs: tooltip ids)
    int grid = 16;            // grid spacing in pixels
    double region[4] = {0.0, 0.0, 1.0, 1.0};  // swept area, normalized x0, y0, x1, y1
};

struct ProbeConfig {
    bool valid = false;
    bool virtualInput = false;
    bool virtualInputExplicit = false;
    double maxSeconds = 45.0;
    uint32_t videoWidth = 960;
    uint32_t videoHeight = 540;
    uint32_t videoFps = 30;
    uint32_t videoBitrate = 2500000;
    double tracePositionsSec = 0.0;  // 0 = off
    // trace_npc_comm = <m_CommMuted offset>, <m_CommLinesLeft offset> of CContentNpcShip in the
    // staged Content.dll build; 0 = off.
    uint32_t npcCommMutedOffset = 0;
    uint32_t npcCommLinesOffset = 0;
    // trace_npc_comm = pdb: both offsets come from the staged Content.pdb.
    bool npcCommOffsetsFromPdb = false;
    // virtual_clock = <steps per second>: the game's clocks advance 1 / steps per SwapBuffers
    // (more for a late frame with realtime pace); 0 = the real clocks.
    double virtualClockFps = 0.0;
    // virtual_clock_pace = realtime (game time follows real time: no frame shorter than a step,
    // a late frame advances the clock by the time it took; StepVirtualClock) or none (as fast as
    // the game runs).
    bool virtualClockPaced = true;
    // render_device = auto (the device the session offers) or null (the null device of
    // null_d3d9.h even on a display: nothing drawn, no compositor holding Present back).
    bool forceNullDevice = false;
    // control_lookup = fast (registry lookup, spiral, scans) or full (every point of the step's
    // grid).
    bool controlLookupFast = true;
    // on_failure = quit (a failed step ends the scenario) or continue (the step is skipped and
    // the next step runs).
    bool quitOnFailure = true;
    // seed = <n>: the value srand gets in freelancer.exe and Server.dll; seed = off keeps the
    // game's own. Default with the virtual clock: 1.
    bool seedFixed = false;
    bool seedExplicit = false;
    unsigned int seed = 1;
    // trace = true: the gameplay trace file (FL_PROBE_TRACE); trace_interval in game seconds
    // between `state` samples, trace_radius in metres around the player (negative: every ship
    // of the system).
    bool trace = false;
    double traceInterval = 1.0;
    double traceRadius = 10000.0;
    // fault_log = true: a vectored exception handler logs fatal exceptions (heap corruption,
    // access violation, ...) with the stack, symbols from the staged PDBs.
    bool faultLog = false;
    // heap_check = <frames>: HeapValidate on every heap of the process every that many frames
    // and at the quit step; 0 = off.
    int heapCheckFrames = 0;
    // input_isolation = true (default): only the probe's input reaches the game (window
    // messages, key state, cursor and DirectInput mouse are virtual; real input messages are
    // dropped) and the game window is shown and kept without activation.
    bool inputIsolation = true;
    // quit_grace = <seconds>: real time after the quit until the probe ends the process itself
    // (the logs written), when the game has not ended by then (a prompt's modal loop can take the
    // WM_QUIT).
    double quitGraceSec = 5.0;
    // skip_animations = true: a skippable letterboxed script sequence (launch, landing, room
    // entry) is skipped with one Escape press as soon as it plays.
    bool skipAnimations = false;
    // run_permission_wait = false: the server role skips WaitForServerRunPermission and the client
    // role RemoteServer.dll's WaitForClientRunPermission, so neither process waits for the other's
    // frame (the run-permission events are shared by every game process of the session).
    bool runPermissionWait = true;
    // server_busy_ms = <ms>: the server role busy-waits that long at the end of every other
    // server frame (in ServerTick), so the next frame's elapsed time exceeds the frame period,
    // that frame does not sleep, and the one after it is short; 0 = off.
    double serverBusyMs = 0.0;
    // missile_test = <launches>: the server role fires that many lock-on missiles from the first
    // player's ship and traces their guidance (MissileTestTick); 0 = off. missile_trace = true
    // traces the guidance of every missile without firing any.
    int missileTestLaunches = 0;
    bool missileTrace = false;
    double missileTestRange = 700.0;      // metres from the ship to the target crate
    double missileTestAngle = 30.0;       // degrees right of the ship's nose
    double missileTestTargetSpeed = 0.0;  // m/s of the crate, at right angles to the line of sight
    double missileTestInterval = 16.0;    // real seconds between launches
    double missileTestDelay = 15.0;       // real seconds from the launch into space to the first
    std::string missileTestLoadout = "MP_ge_fighter";
    std::string missileTestHardpoint = "HpWeapon02";
    std::string missileTestLauncher = "missile01_mark01";
    std::string missileTestAmmo = "missile01_mark01_ammo";
    int missileTestAmmoCount = 60;
    std::vector<ProbeStep> steps;
};

std::string Trim(const std::string& s) {
    size_t start = 0;
    while (start < s.size() &&
           (s[start] == ' ' || s[start] == '\t' || s[start] == '\r' || s[start] == '\n')) {
        ++start;
    }
    size_t end = s.size();
    while (end > start &&
           (s[end - 1] == ' ' || s[end - 1] == '\t' || s[end - 1] == '\r' || s[end - 1] == '\n')) {
        --end;
    }
    return s.substr(start, end - start);
}

std::string ToLower(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

std::string StripInlineComment(const std::string& s) {
    const size_t pos = s.find(';');
    if (pos == std::string::npos) {
        return s;
    }
    return s.substr(0, pos);
}

bool IsAbsolutePath(const std::string& p) {
    if (p.size() >= 2 && std::isalpha(static_cast<unsigned char>(p[0])) && p[1] == ':') {
        return true;
    }
    if (p.size() >= 2 && ((p[0] == '\\' && p[1] == '\\') || (p[0] == '/' && p[1] == '/'))) {
        return true;
    }
    return !p.empty() && (p[0] == '\\' || p[0] == '/');
}

bool ParseBool(const std::string& val, bool fallback = false) {
    const std::string v = ToLower(Trim(val));
    if (v == "1" || v == "true" || v == "yes" || v == "on") {
        return true;
    }
    if (v == "0" || v == "false" || v == "no" || v == "off") {
        return false;
    }
    return fallback;
}

int ParseMouseButtonName(const std::string& val) {
    const std::string v = ToLower(Trim(val));
    if (v == "right" || v == "rmb" || v == "button1" || v == "1") {
        return 1;
    }
    if (v == "middle" || v == "mmb" || v == "button2" || v == "2") {
        return 2;
    }
    return 0;  // left / lmb / button0 / 0
}

bool ParseCoordPair(const std::string& raw, double& outX, double& outY, bool& outHasDecimal) {
    const size_t comma = raw.find(',');
    if (comma == std::string::npos) {
        return false;
    }
    const std::string sx = Trim(raw.substr(0, comma));
    const std::string sy = Trim(raw.substr(comma + 1));
    if (sx.empty() || sy.empty()) {
        return false;
    }
    char* ex = nullptr;
    char* ey = nullptr;
    const double vx = std::strtod(sx.c_str(), &ex);
    const double vy = std::strtod(sy.c_str(), &ey);
    if (ex == sx.c_str() || ey == sy.c_str()) {
        return false;
    }
    outHasDecimal = (sx.find('.') != std::string::npos) || (sy.find('.') != std::string::npos);
    outX = vx;
    outY = vy;
    return true;
}

int ParseSingleVirtualKey(const std::string& rawTok) {
    const std::string tok = ToLower(Trim(rawTok));
    if (tok.empty()) {
        return 0;
    }
    if (tok.size() == 1) {
        const unsigned char ch = static_cast<unsigned char>(tok[0]);
        if (ch >= 'a' && ch <= 'z') {
            return 'A' + (ch - 'a');
        }
        if (ch >= '0' && ch <= '9') {
            return ch;
        }
    }
    if (tok == "space" || tok == "spacebar") return VK_SPACE;
    if (tok == "tab") return VK_TAB;
    if (tok == "enter" || tok == "return") return VK_RETURN;
    if (tok == "esc" || tok == "escape") return VK_ESCAPE;
    if (tok == "back" || tok == "backspace") return VK_BACK;
    if (tok == "shift") return VK_SHIFT;
    if (tok == "lshift") return VK_LSHIFT;
    if (tok == "rshift") return VK_RSHIFT;
    if (tok == "ctrl" || tok == "control") return VK_CONTROL;
    if (tok == "lctrl" || tok == "lcontrol") return VK_LCONTROL;
    if (tok == "rctrl" || tok == "rcontrol") return VK_RCONTROL;
    if (tok == "alt" || tok == "menu") return VK_MENU;
    if (tok == "lalt") return VK_LMENU;
    if (tok == "ralt") return VK_RMENU;
    if (tok == "up") return VK_UP;
    if (tok == "down") return VK_DOWN;
    if (tok == "left") return VK_LEFT;
    if (tok == "right") return VK_RIGHT;
    if (tok == "home") return VK_HOME;
    if (tok == "end") return VK_END;
    if (tok == "pageup" || tok == "pgup" || tok == "prior") return VK_PRIOR;
    if (tok == "pagedown" || tok == "pgdn" || tok == "next") return VK_NEXT;
    if (tok == "insert" || tok == "ins") return VK_INSERT;
    if (tok == "delete" || tok == "del") return VK_DELETE;
    if (tok == "pause") return VK_PAUSE;
    if (tok == "apostrophe" || tok == "quote") return VK_OEM_7;
    if (tok[0] == 'f' && tok.size() <= 3) {
        const int fnum = std::atoi(tok.c_str() + 1);
        if (fnum >= 1 && fnum <= 12) {
            return VK_F1 + (fnum - 1);
        }
    }
    if (tok.rfind("vk_", 0) == 0) {
        const long v = std::strtol(tok.c_str() + 3, nullptr, 0);
        if (v > 0 && v < 256) return static_cast<int>(v);
    }
    if (tok.rfind("0x", 0) == 0 || std::isdigit(static_cast<unsigned char>(tok[0]))) {
        char* end = nullptr;
        const long v = std::strtol(tok.c_str(), &end, 0);
        if (end != tok.c_str() && *end == '\0' && v > 0 && v < 256) {
            return static_cast<int>(v);
        }
    }
    return 0;
}

std::vector<KeyCombo> ParseKeySpecList(const std::string& raw) {
    std::vector<KeyCombo> result;
    size_t start = 0;
    while (start <= raw.size()) {
        size_t comma = raw.find(',', start);
        if (comma == std::string::npos) {
            comma = raw.size();
        }
        std::string item = Trim(raw.substr(start, comma - start));
        if (!item.empty()) {
            KeyCombo combo;
            size_t pstart = 0;
            while (pstart <= item.size()) {
                size_t plus = item.find('+', pstart);
                if (plus == std::string::npos) {
                    plus = item.size();
                }
                const std::string part = ToLower(Trim(item.substr(pstart, plus - pstart)));
                if (plus < item.size()) {
                    if (part == "shift") combo.modifiers |= 1;
                    else if (part == "ctrl" || part == "control") combo.modifiers |= 2;
                    else if (part == "alt" || part == "menu") combo.modifiers |= 4;
                } else {
                    combo.vk = ParseSingleVirtualKey(part);
                }
                pstart = plus + 1;
            }
            if (combo.vk != 0) {
                result.push_back(combo);
            }
        }
        start = comma + 1;
    }
    return result;
}

std::string GetExeDir() {
    char buf[MAX_PATH] = {};
    DWORD len = GetModuleFileNameA(nullptr, buf, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) {
        return ".";
    }
    std::string full(buf, len);
    const size_t slash = full.find_last_of("\\/");
    return (slash == std::string::npos) ? "." : full.substr(0, slash);
}

std::string GetEnvString(const char* name) {
    DWORD needed = GetEnvironmentVariableA(name, nullptr, 0);
    if (needed == 0) {
        return "";
    }
    std::string out(needed, '\0');
    DWORD written = GetEnvironmentVariableA(name, &out[0], needed);
    if (written == 0) {
        return "";
    }
    if (!out.empty() && out.back() == '\0') {
        out.pop_back();
    }
    out.resize(written);
    return out;
}

std::string JoinPath(const std::string& dir, const std::string& leaf) {
    if (dir.empty()) {
        return leaf;
    }
    if (dir.back() == '\\' || dir.back() == '/') {
        return dir + leaf;
    }
    return dir + "\\" + leaf;
}

void EnsureParentDirectories(const std::string& filePath) {
    std::string path = filePath;
    for (char& c : path) {
        if (c == '/') {
            c = '\\';
        }
    }
    size_t pos = 0;
    while ((pos = path.find('\\', pos)) != std::string::npos) {
        if (pos > 0 && !(pos == 2 && path[1] == ':')) {
            std::string sub = path.substr(0, pos);
            CreateDirectoryA(sub.c_str(), nullptr);
        }
        ++pos;
    }
}

bool ParseStepIndex(const std::string& sectionLower, int& outIdx) {
    if (sectionLower.rfind("step_", 0) != 0) {
        return false;
    }
    const char* p = sectionLower.c_str() + 5;
    if (*p == '\0') {
        return false;
    }
    char* end = nullptr;
    long v = std::strtol(p, &end, 10);
    if (end == p || *end != '\0' || v < 0) {
        return false;
    }
    outIdx = static_cast<int>(v);
    return true;
}

bool IsInputAction(StepAction act) {
    switch (act) {
    case StepAction::KeyDown:
    case StepAction::KeyUp:
    case StepAction::KeyTap:
    case StepAction::MouseDown:
    case StepAction::MouseUp:
    case StepAction::MouseClick:
    case StepAction::MouseMove:
    case StepAction::DumpControls:
    case StepAction::WaitControl:
    case StepAction::TypeText:
        return true;
    default:
        return false;
    }
}

// One [probe] setting; also used for the FL_PROBE_SET overrides.
void ApplyProbeSetting(ProbeConfig& cfg, const std::string& key, const std::string& val) {
    if (key == "max_seconds") {
        cfg.maxSeconds = std::atof(val.c_str());
    } else if (key == "virtual_input") {
        cfg.virtualInput = ParseBool(val, true);
        cfg.virtualInputExplicit = true;
    } else if (key == "video_width") {
        const int w = std::atoi(val.c_str());
        if (w >= 64) cfg.videoWidth = static_cast<uint32_t>(w);
    } else if (key == "video_height") {
        const int h = std::atoi(val.c_str());
        if (h >= 64) cfg.videoHeight = static_cast<uint32_t>(h);
    } else if (key == "video_fps") {
        const int fps = std::atoi(val.c_str());
        if (fps >= 1 && fps <= 120) cfg.videoFps = static_cast<uint32_t>(fps);
    } else if (key == "video_bitrate") {
        const int br = std::atoi(val.c_str());
        if (br >= 100000) cfg.videoBitrate = static_cast<uint32_t>(br);
    } else if (key == "trace_positions") {
        cfg.tracePositionsSec = std::atof(val.c_str());
    } else if (key == "virtual_clock") {
        const double fps = std::atof(val.c_str());
        cfg.virtualClockFps = (fps >= 1.0 && fps <= 1000.0) ? fps : 0.0;
    } else if (key == "virtual_clock_pace") {
        cfg.virtualClockPaced = ToLower(val) != "none";
    } else if (key == "render_device") {
        cfg.forceNullDevice = ToLower(val) == "null";
    } else if (key == "control_lookup") {
        cfg.controlLookupFast = ToLower(val) != "full";
    } else if (key == "on_failure") {
        cfg.quitOnFailure = ToLower(val) != "continue";
    } else if (key == "seed") {
        cfg.seedExplicit = true;
        if (ToLower(val) == "off") {
            cfg.seedFixed = false;
        } else {
            cfg.seedFixed = true;
            cfg.seed = static_cast<unsigned int>(std::strtoul(val.c_str(), nullptr, 0));
        }
    } else if (key == "trace") {
        cfg.trace = ParseBool(val, false);
    } else if (key == "trace_interval") {
        const double sec = std::atof(val.c_str());
        if (sec > 0.0) cfg.traceInterval = sec;
    } else if (key == "trace_radius") {
        cfg.traceRadius = std::atof(val.c_str());
    } else if (key == "fault_log") {
        cfg.faultLog = ParseBool(val, false);
    } else if (key == "heap_check") {
        const int frames = std::atoi(val.c_str());
        cfg.heapCheckFrames = frames > 0 ? frames : 0;
    } else if (key == "input_isolation") {
        cfg.inputIsolation = ParseBool(val, true);
    } else if (key == "quit_grace") {
        const double sec = std::atof(val.c_str());
        if (sec >= 1.0) cfg.quitGraceSec = sec;
    } else if (key == "skip_animations") {
        cfg.skipAnimations = ParseBool(val, false);
    } else if (key == "run_permission_wait") {
        cfg.runPermissionWait = ParseBool(val, true);
    } else if (key == "server_busy_ms") {
        cfg.serverBusyMs = std::atof(val.c_str());
    } else if (key == "missile_test") {
        const int launches = std::atoi(val.c_str());
        cfg.missileTestLaunches = launches > 0 ? launches : 0;
    } else if (key == "missile_trace") {
        cfg.missileTrace = ParseBool(val, false);
    } else if (key == "missile_test_range") {
        cfg.missileTestRange = std::atof(val.c_str());
    } else if (key == "missile_test_angle") {
        cfg.missileTestAngle = std::atof(val.c_str());
    } else if (key == "missile_test_target_speed") {
        cfg.missileTestTargetSpeed = std::atof(val.c_str());
    } else if (key == "missile_test_interval") {
        cfg.missileTestInterval = std::atof(val.c_str());
    } else if (key == "missile_test_delay") {
        cfg.missileTestDelay = std::atof(val.c_str());
    } else if (key == "missile_test_loadout") {
        cfg.missileTestLoadout = val;
    } else if (key == "missile_test_hardpoint") {
        cfg.missileTestHardpoint = val;
    } else if (key == "missile_test_launcher") {
        cfg.missileTestLauncher = val;
    } else if (key == "missile_test_ammo") {
        cfg.missileTestAmmo = val;
    } else if (key == "missile_test_ammo_count") {
        cfg.missileTestAmmoCount = std::atoi(val.c_str());
    } else if (key == "trace_npc_comm" && ToLower(val) == "pdb") {
        cfg.npcCommOffsetsFromPdb = true;
    } else if (key == "trace_npc_comm") {
        const size_t comma = val.find(',');
        if (comma != std::string::npos) {
            cfg.npcCommMutedOffset = static_cast<uint32_t>(
                std::strtoul(Trim(val.substr(0, comma)).c_str(), nullptr, 0));
            cfg.npcCommLinesOffset = static_cast<uint32_t>(
                std::strtoul(Trim(val.substr(comma + 1)).c_str(), nullptr, 0));
        }
    }
}

ProbeConfig LoadScenario(const std::string& iniPath) {
    ProbeConfig cfg;
    FILE* f = std::fopen(iniPath.c_str(), "rb");
    if (!f) {
        return cfg;
    }

    std::string curSection;
    ProbeStep* curStep = nullptr;
    char lineBuf[2048];
    while (std::fgets(lineBuf, sizeof(lineBuf), f)) {
        std::string line = Trim(StripInlineComment(lineBuf));
        if (line.empty() || line[0] == '#') {
            continue;
        }
        if (line.front() == '[' && line.back() == ']') {
            curSection = ToLower(Trim(line.substr(1, line.size() - 2)));
            curStep = nullptr;
            int stepIdx = -1;
            if (ParseStepIndex(curSection, stepIdx)) {
                ProbeStep st;
                st.order = stepIdx;
                cfg.steps.push_back(st);
                curStep = &cfg.steps.back();
            }
            continue;
        }
        const size_t eq = line.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        std::string key = ToLower(Trim(line.substr(0, eq)));
        std::string val = Trim(line.substr(eq + 1));

        if (curSection == "probe") {
            ApplyProbeSetting(cfg, key, val);
        } else if (curStep != nullptr) {
            if (key == "action") {
                const std::string act = ToLower(val);
                if (act == "wait") curStep->action = StepAction::Wait;
                else if (act == "fill_mode") curStep->action = StepAction::FillMode;
                else if (act == "screenshot") curStep->action = StepAction::Screenshot;
                else if (act == "frame_dissect") curStep->action = StepAction::FrameDissect;
                else if (act == "video_start") curStep->action = StepAction::VideoStart;
                else if (act == "video_stop") curStep->action = StepAction::VideoStop;
                else if (act == "key_down") curStep->action = StepAction::KeyDown;
                else if (act == "key_up") curStep->action = StepAction::KeyUp;
                else if (act == "key_tap") curStep->action = StepAction::KeyTap;
                else if (act == "mouse_down") curStep->action = StepAction::MouseDown;
                else if (act == "mouse_up") curStep->action = StepAction::MouseUp;
                else if (act == "mouse_click") curStep->action = StepAction::MouseClick;
                else if (act == "mouse_move") curStep->action = StepAction::MouseMove;
                else if (act == "wait_event") curStep->action = StepAction::WaitEvent;
                else if (act == "dump_controls") curStep->action = StepAction::DumpControls;
                else if (act == "wait_control") curStep->action = StepAction::WaitControl;
                else if (act == "type_text") curStep->action = StepAction::TypeText;
                else if (act == "wait_state") curStep->action = StepAction::WaitState;
                else if (act == "quit") curStep->action = StepAction::Quit;
            } else if (key == "min_scene_frames") {
                curStep->minSceneFrames = std::atoi(val.c_str());
            } else if (key == "frames") {
                curStep->frames = std::atoi(val.c_str());
            } else if (key == "scene_frames") {
                curStep->sceneFrames = std::atoi(val.c_str());
            } else if (key == "seconds") {
                curStep->seconds = std::atof(val.c_str());
            } else if (key == "mode") {
                const std::string m = ToLower(val);
                if (m == "wireframe") {
                    curStep->fillMode = kD3dFillWireframe;
                    curStep->fillModeName = "wireframe";
                } else {
                    curStep->fillMode = kD3dFillSolid;
                    curStep->fillModeName = "solid";
                }
            } else if (key == "path") {
                curStep->path = val;
            } else if (key == "width" || key == "video_width") {
                const int w = std::atoi(val.c_str());
                if (w >= 64) curStep->videoWidth = static_cast<uint32_t>(w);
            } else if (key == "height" || key == "video_height") {
                const int h = std::atoi(val.c_str());
                if (h >= 64) curStep->videoHeight = static_cast<uint32_t>(h);
            } else if (key == "fps" || key == "video_fps") {
                const int fps = std::atoi(val.c_str());
                if (fps >= 1 && fps <= 120) curStep->videoFps = static_cast<uint32_t>(fps);
            } else if (key == "bitrate" || key == "video_bitrate") {
                const int br = std::atoi(val.c_str());
                if (br >= 100000) curStep->videoBitrate = static_cast<uint32_t>(br);
            } else if (key == "thumb_width") {
                const int tw = std::atoi(val.c_str());
                if (tw >= 64) curStep->thumbWidth = static_cast<uint32_t>(tw);
            } else if (key == "thumb_height") {
                const int th = std::atoi(val.c_str());
                if (th >= 64) curStep->thumbHeight = static_cast<uint32_t>(th);
            } else if (key == "thumb_quality") {
                const int tq = std::atoi(val.c_str());
                if (tq >= 10 && tq <= 100) curStep->thumbQuality = tq;
            } else if (key == "assembly_video" || key == "video") {
                curStep->assemblyVideo = ParseBool(val, true);
            } else if (key == "key" || key == "keys") {
                curStep->keySpec = val;
                curStep->keys = ParseKeySpecList(val);
            } else if (key == "button") {
                curStep->mouseButton = ParseMouseButtonName(val);
            } else if (key == "text") {
                curStep->text = val;
            } else if (key == "char_frames") {
                curStep->charFrames = (std::max)(1, std::atoi(val.c_str()));
            } else if (key == "from") {
                bool dec = false;
                if (ParseCoordPair(val, curStep->fromX, curStep->fromY, dec)) {
                    curStep->hasFrom = true;
                }
            } else if (key == "to" || key == "pos" || key == "at") {
                bool dec = false;
                if (ParseCoordPair(val, curStep->toX, curStep->toY, dec)) {
                    curStep->hasTo = true;
                }
            } else if (key == "coords") {
                const std::string cm = ToLower(val);
                if (cm == "pixel" || cm == "pixels") curStep->coordMode = CoordMode::Pixel;
                else if (cm == "norm" || cm == "normalized") curStep->coordMode = CoordMode::Normalized;
                else curStep->coordMode = CoordMode::Auto;
            } else if (key == "curve") {
                const std::string cv = ToLower(val);
                curStep->curve = (cv == "linear") ? MoveCurve::Linear : MoveCurve::Smoothstep;
            } else if (key == "event") {
                curStep->eventName = ToLower(val);
            } else if (key == "count") {
                const int n = std::atoi(val.c_str());
                if (n >= 1) curStep->eventCount = n;
            } else if (key == "timeout") {
                curStep->timeout = std::atof(val.c_str());
                curStep->hasTimeout = true;
            } else if (key == "state") {
                curStep->expectAbsent = ToLower(val) == "absent";
            } else if (key == "retry_from") {
                curStep->retryFrom = std::atoi(val.c_str());
            } else if (key == "retries") {
                curStep->retries = (std::max)(0, std::atoi(val.c_str()));
            } else if (key == "min_rows") {
                curStep->minRows = (std::max)(0, std::atoi(val.c_str()));
            } else if (key == "settle") {
                curStep->settle = ParseBool(val, true);
            } else if (key == "animation") {
                curStep->waitNoAnimation = ToLower(val) == "none";
            } else if (key == "hud_pick") {
                curStep->waitHudPickFree = ToLower(val) == "free";
            } else if (key == "on_timeout") {
                curStep->timeoutContinues = ToLower(val) == "continue";
            } else if (key == "npc_comm") {
                curStep->waitNpcUnmuted = ToLower(val) == "unmuted";
            } else if (key == "target") {
                curStep->waitTarget = ToLower(val) == "none" ? 0 : 1;
            } else if (key == "speed_below") {
                curStep->speedBelow = std::atof(val.c_str());
            } else if (key == "speed_above") {
                curStep->speedAbove = std::atof(val.c_str());
            } else if (key == "moved") {
                curStep->moved = std::atof(val.c_str());
            } else if (key == "near") {
                double p[4] = {};
                if (std::sscanf(val.c_str(), "%lf , %lf , %lf , %lf", &p[0], &p[1], &p[2], &p[3]) == 4) {
                    std::memcpy(curStep->nearPoint, p, sizeof(p));
                    curStep->hasNear = true;
                }
            } else if (key == "control") {
                curStep->controlName = val;
                curStep->hasSelector = true;
            } else if (key == "control_class") {
                curStep->controlClass = val;
                curStep->hasSelector = true;
            } else if (key == "control_parent") {
                curStep->controlParent = val;
                curStep->hasSelector = true;
            } else if (key == "control_data") {
                curStep->controlData = std::strtoll(val.c_str(), nullptr, 0);
                curStep->hasControlData = true;
                curStep->hasSelector = true;
            } else if (key == "region") {
                double r[4] = {0.0, 0.0, 1.0, 1.0};
                if (std::sscanf(val.c_str(), "%lf , %lf , %lf , %lf", &r[0], &r[1], &r[2], &r[3]) == 4) {
                    for (int i = 0; i < 4; ++i) {
                        curStep->region[i] = (std::max)(0.0, (std::min)(1.0, r[i]));
                    }
                }
            } else if (key == "grid") {
                const int g = std::atoi(val.c_str());
                if (g >= 2 && g <= 64) curStep->grid = g;
            }
        }
    }
    std::fclose(f);

    std::sort(cfg.steps.begin(), cfg.steps.end(), [](const ProbeStep& a, const ProbeStep& b) {
        return a.order < b.order;
    });
    // FL_PROBE_SET = "key=value;key=value": [probe] settings that replace the scenario's.
    const std::string overrides = GetEnvString("FL_PROBE_SET");
    size_t pos = 0;
    while (pos < overrides.size()) {
        size_t end = overrides.find(';', pos);
        if (end == std::string::npos) {
            end = overrides.size();
        }
        const std::string item = overrides.substr(pos, end - pos);
        const size_t eq = item.find('=');
        if (eq != std::string::npos) {
            ApplyProbeSetting(cfg, ToLower(Trim(item.substr(0, eq))), Trim(item.substr(eq + 1)));
        }
        pos = end + 1;
    }
    if (!cfg.seedExplicit && cfg.virtualClockFps > 0.0) {
        cfg.seedFixed = true;
        cfg.seed = 1;
    }
    if (!cfg.virtualInputExplicit) {
        for (const ProbeStep& st : cfg.steps) {
            if (IsInputAction(st.action)) {
                cfg.virtualInput = true;
                break;
            }
        }
    }
    cfg.valid = !cfg.steps.empty();
    return cfg;
}

// ---------------------------------------------------------------------------
// Structured JSONL event logger
// ---------------------------------------------------------------------------

CRITICAL_SECTION g_Lock;
FILE* g_LogFile = nullptr;
std::string g_LogPath;
std::string g_ScenarioPath;
std::string g_OutDir;
ProbeConfig g_Config;
ULONGLONG g_AttachTickMs = 0;
// Gameplay trace (trace = true): FL_PROBE_TRACE, one JSON object per line.
std::string g_TracePath;
FILE* g_TraceFile = nullptr;

std::string JsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
        case '\\':
            out += "\\\\";
            break;
        case '"':
            out += "\\\"";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (c < 0x20) {
                char hex[8];
                std::snprintf(hex, sizeof(hex), "\\u%04x", static_cast<unsigned int>(c));
                out += hex;
            } else {
                out.push_back(static_cast<char>(c));
            }
            break;
        }
    }
    return out;
}

double ElapsedSec() {
    const ULONGLONG now = GetTickCount64();
    return static_cast<double>(now - g_AttachTickMs) / 1000.0;
}

void WriteLogLine(const std::string& jsonBody) {
    EnterCriticalSection(&g_Lock);
    if (!g_LogFile && !g_LogPath.empty()) {
        EnsureParentDirectories(g_LogPath);
        g_LogFile = std::fopen(g_LogPath.c_str(), "ab");
    }
    if (g_LogFile) {
        std::fprintf(g_LogFile, "{\"t_s\":%.3f,%s}\n", ElapsedSec(), jsonBody.c_str());
        std::fflush(g_LogFile);
    }
    LeaveCriticalSection(&g_Lock);
}

// ---------------------------------------------------------------------------
// Global hook & state machine tracking
// ---------------------------------------------------------------------------

HMODULE g_SelfModule = nullptr;
uintptr_t g_SelfBase = 0;
uintptr_t g_SelfEnd = 0;
uintptr_t g_Rp9Base = 0;
uintptr_t g_Rp9End = 0;
std::string g_ScenarioRelPath;

IComponentFactory* g_OrigDirectX9Factory = nullptr;
bool g_VtableHooked = false;
bool g_SubVtablesHooked = false;
void** g_HookedVtable = nullptr;
void* g_PipelineSelf = nullptr;
ptrdiff_t g_RpDrawOffset = 0;
ptrdiff_t g_RpVbOffset = 0;

FnGetPipelineState g_OrigGetPipelineState = nullptr;
FnCreateBuffers g_OrigCreateBuffers = nullptr;
FnDestroyGpuResources g_OrigDestroyGpuResources = nullptr;
FnClearBuffers g_OrigClearBuffers = nullptr;
FnSwapBuffers g_OrigSwapBuffers = nullptr;
FnLockBuffer g_OrigLockBuffer = nullptr;
FnUnlockBuffer g_OrigUnlockBuffer = nullptr;
FnSetViewportRect g_OrigSetViewportRect = nullptr;
FnGetViewportRect g_OrigGetViewportRect = nullptr;
FnSetDepthRange g_OrigSetDepthRange = nullptr;
FnGetDepthRange g_OrigGetDepthRange = nullptr;
FnSetWorld g_OrigSetWorld = nullptr;
FnGetWorld g_OrigGetWorld = nullptr;
FnSetView g_OrigSetView = nullptr;
FnGetView g_OrigGetView = nullptr;
FnSetModelview g_OrigSetModelview = nullptr;
FnSetProjection g_OrigSetProjection = nullptr;
FnGetProjection g_OrigGetProjection = nullptr;
FnSetLookat g_OrigSetLookat = nullptr;
FnSetOrtho g_OrigSetOrtho = nullptr;
FnSetPerspective g_OrigSetPerspective = nullptr;
FnDestroyTexture g_OrigDestroyTexture = nullptr;
FnGetTextureFormat g_OrigGetTextureFormat = nullptr;
FnGetTextureDim g_OrigGetTextureDim = nullptr;
FnSetRenderTarget g_OrigSetRenderTarget = nullptr;
FnBeginScene g_OrigBeginScene = nullptr;
FnEndScene g_OrigEndScene = nullptr;
FnResetRenderStates g_OrigResetRenderStates = nullptr;
FnSetRenderState g_OrigSetRenderState = nullptr;
FnGetRenderState g_OrigGetRenderState = nullptr;
FnSetTextureStageState g_OrigSetTextureStageState = nullptr;
FnGetTextureStageState g_OrigGetTextureStageState = nullptr;
FnSetTextureStageTexture g_OrigSetTextureStageTexture = nullptr;
FnGetTextureStageTexture g_OrigGetTextureStageTexture = nullptr;
FnDrawPrimitive g_OrigDrawPrimitive = nullptr;
FnDrawIndexedPrimitiveUp g_OrigDrawIndexedPrimitiveUp = nullptr;
FnDrawPrimitiveVB g_OrigDrawPrimitiveVB = nullptr;
FnDrawIndexedPrimitiveVB g_OrigDrawIndexedPrimitiveVB = nullptr;
FnSetWorldN g_OrigSetWorldN = nullptr;

FnRpDraw_DrawIndexedPrimitive g_OrigRpDraw_DrawIndexedPrimitive = nullptr;
FnRpVb_CreateVB g_OrigRpVb_CreateVB = nullptr;
FnRpVb_DestroyVB g_OrigRpVb_DestroyVB = nullptr;
FnRpVb_CopyVertices g_OrigRpVb_CopyVertices = nullptr;
FnRpVb_SelectVB g_OrigRpVb_SelectVB = nullptr;
FnRpVb_GetVBInfo g_OrigRpVb_GetVBInfo = nullptr;

void* g_SelectedVb = nullptr;
unsigned int g_SelectedVbFvf = 0;
bool g_EverSetWorld = false;
bool g_EverSetView = false;
bool g_EverSetProjection = false;

HWND g_Hwnd = nullptr;
int g_ClientWidth = 1600;
int g_ClientHeight = 900;
HANDLE g_WatchdogThread = nullptr;
volatile LONG g_ShutdownRequested = 0;
// Virtual input (input steps, virtual_input, or input_isolation): the game reads the probe's
// key state, cursor and DirectInput mouse.
bool g_VirtualInputActive = false;

bool g_InScene = false;
bool g_DrewPerspectiveThisFrame = false;
int g_TotalFrames = 0;
int g_SceneFrames = 0;
int g_CurrentFillMode = kD3dFillSolid;

size_t g_StepIndex = 0;
bool g_StepTimerStarted = false;
ULONGLONG g_StepStartMs = 0;
int g_StepFrames = 0;
int g_StepSceneFrames = 0;
bool g_StepPhaseInitialized = false;
int g_StepSubPhase = 0;
int g_StepStartMouseX = 0;
int g_StepStartMouseY = 0;
bool g_QuitPosted = false;
// Real time (GetTickCount64) of the quit and the frame it came in; the watchdog ends a process
// that has not exited quit_grace seconds later.
volatile LONGLONG g_QuitRequestedMs = 0;
int g_QuitFrame = 0;
// Set when the probe is unloaded: the watchdog thread ends.
volatile LONG g_ProbeDetaching = 0;

// The session has no D3D9 display adapter and RP9.dll renders on nulld3d9 (null_d3d9.h):
// the game runs, but there is no picture to capture.
bool g_NullRenderDevice = false;
constexpr const char* kNoDisplayAdapterDetail =
    "this session has no D3D9 display adapter (for example a disconnected remote session); the "
    "game runs on the probe's null render device and produces no picture";

// ---------------------------------------------------------------------------
// Generic PE IAT patching helper
// ---------------------------------------------------------------------------

bool PatchModuleIat(HMODULE mod, const char* dllName, const char* procName, void* replacement,
                    void** outOrig = nullptr) {
    if (!mod) {
        return false;
    }
    auto* base = reinterpret_cast<uint8_t*>(mod);
    auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) {
        return false;
    }
    auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) {
        return false;
    }
    const IMAGE_DATA_DIRECTORY& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (dir.VirtualAddress == 0 || dir.Size == 0) {
        return false;
    }
    auto* imp = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress);
    for (; imp->Name != 0; ++imp) {
        const char* modName = reinterpret_cast<const char*>(base + imp->Name);
        if (dllName && _stricmp(modName, dllName) != 0) {
            continue;
        }
        auto* origThunk = reinterpret_cast<const IMAGE_THUNK_DATA32*>(
            base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
        auto* iatThunk = reinterpret_cast<IMAGE_THUNK_DATA32*>(base + imp->FirstThunk);
        for (; origThunk->u1.AddressOfData != 0; ++origThunk, ++iatThunk) {
            if ((origThunk->u1.Ordinal & IMAGE_ORDINAL_FLAG32) != 0) {
                continue;
            }
            auto* ibn =
                reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + origThunk->u1.AddressOfData);
            if (std::strcmp(reinterpret_cast<const char*>(ibn->Name), procName) != 0) {
                continue;
            }
            void* currentFn = reinterpret_cast<void*>(static_cast<uintptr_t>(iatThunk->u1.Function));
            if (currentFn == replacement) {
                return true;
            }
            if (outOrig && !*outOrig) {
                *outOrig = currentFn;
            }
            DWORD oldProt = 0;
            if (!VirtualProtect(&iatThunk->u1.Function, sizeof(DWORD), PAGE_READWRITE, &oldProt)) {
                return false;
            }
            iatThunk->u1.Function = static_cast<DWORD>(reinterpret_cast<uintptr_t>(replacement));
            DWORD dummy = 0;
            VirtualProtect(&iatThunk->u1.Function, sizeof(DWORD), oldProt, &dummy);
            return true;
        }
    }
    return false;
}

// ---------------------------------------------------------------------------
// Network guard
// ---------------------------------------------------------------------------
//
// Nothing a probe run does leaves this machine. The guard replaces the entry of every Winsock
// function in ws2_32.dll that names a destination or resolves a name with a jump to a check
// (inline hook), so it covers every caller: the game's modules, the system modules that do the
// sending (dpnet.dll and the DirectPlay NAT helpers dpnhupnp.dll and dpnhpast.dll, which load
// ws2_32.dll at run time) and wsock32.dll, whose exports forward to ws2_32.dll or call it.
//
// - Allowed destinations are 127.0.0.0/8, ::1, ::ffff:127.0.0.0/104 and this machine's own
//   unicast addresses (read with GetAdaptersAddresses when the guard is installed). Any other
//   destination fails with WSAEACCES: connect, WSAConnect, WSAConnectByList, WSAJoinLeaf,
//   sendto, WSASendTo, WSASendMsg, and the ConnectEx and WSASendMsg extension functions WSAIoctl
//   hands out. Broadcast addresses (255.255.255.255 and the subnets' broadcast addresses) and
//   multicast addresses are not allowed.
// - A multicast group join (setsockopt) fails with WSAEACCES.
// - Resolving any name but "localhost", this machine's own names, or a literal of an allowed
//   address fails with WSAHOST_NOT_FOUND: gethostbyname, getaddrinfo, GetAddrInfoW,
//   GetAddrInfoExA/W, WSAAsyncGetHostByName, WSAConnectByNameA/W, WSALookupServiceBeginA/W with a
//   name. A reverse lookup of an address other than loopback fails the same way: gethostbyaddr,
//   WSAAsyncGetHostByAddr, and getnameinfo and GetNameInfoW without NI_NUMERICHOST.
// - bind to the wildcard address or to an address that is neither loopback nor this machine's
//   own binds to 127.0.0.1 or ::1 instead. A bind to an own address stays: such a socket can
//   receive from the network, and every answer to another host is refused.
//
// Each refusal is logged as `net_blocked` (function, destination, calling module), each changed
// bind as `net_bind`, the own addresses and names as `net_local_addresses`, the installation as
// `net_guard` with every hooked function and its first bytes. If a function cannot be hooked the
// probe ends the process before the game reaches the network. In multiplayer roles the probe
// module is pinned so the guard lasts until the process ends; otherwise DACOM unloads the probe
// at shutdown and the guard restores the original bytes.

std::string ModuleNameOfAddress(const void* address);
std::string WideToUtf8(const wchar_t* text);

using FnConnect = int(WSAAPI*)(SOCKET, const sockaddr*, int);
using FnWSAConnect = int(WSAAPI*)(SOCKET, const sockaddr*, int, LPWSABUF, LPWSABUF, LPQOS, LPQOS);
using FnWSAConnectByNameA = BOOL(WSAAPI*)(SOCKET, LPCSTR, LPCSTR, LPDWORD, LPSOCKADDR, LPDWORD,
                                          LPSOCKADDR, const timeval*, LPWSAOVERLAPPED);
using FnWSAConnectByNameW = BOOL(WSAAPI*)(SOCKET, LPWSTR, LPWSTR, LPDWORD, LPSOCKADDR, LPDWORD,
                                          LPSOCKADDR, const timeval*, LPWSAOVERLAPPED);
using FnWSAConnectByList = BOOL(WSAAPI*)(SOCKET, PSOCKET_ADDRESS_LIST, LPDWORD, LPSOCKADDR, LPDWORD,
                                         LPSOCKADDR, const timeval*, LPWSAOVERLAPPED);
using FnWSAJoinLeaf = SOCKET(WSAAPI*)(SOCKET, const sockaddr*, int, LPWSABUF, LPWSABUF, LPQOS, LPQOS,
                                      DWORD);
using FnSendTo = int(WSAAPI*)(SOCKET, const char*, int, int, const sockaddr*, int);
using FnWSASendTo = int(WSAAPI*)(SOCKET, LPWSABUF, DWORD, LPDWORD, DWORD, const sockaddr*, int,
                                 LPWSAOVERLAPPED, LPWSAOVERLAPPED_COMPLETION_ROUTINE);
using FnWSASendMsg = int(WSAAPI*)(SOCKET, LPWSAMSG, DWORD, LPDWORD, LPWSAOVERLAPPED,
                                  LPWSAOVERLAPPED_COMPLETION_ROUTINE);
using FnWSAIoctl = int(WSAAPI*)(SOCKET, DWORD, LPVOID, DWORD, LPVOID, DWORD, LPDWORD, LPWSAOVERLAPPED,
                                LPWSAOVERLAPPED_COMPLETION_ROUTINE);
using FnSetSockOpt = int(WSAAPI*)(SOCKET, int, int, const char*, int);
using FnBind = int(WSAAPI*)(SOCKET, const sockaddr*, int);
using FnGetHostByName = hostent*(WSAAPI*)(const char*);
using FnGetHostByAddr = hostent*(WSAAPI*)(const char*, int, int);
using FnGetAddrInfo = INT(WSAAPI*)(PCSTR, PCSTR, const ADDRINFOA*, PADDRINFOA*);
using FnGetAddrInfoW = INT(WSAAPI*)(PCWSTR, PCWSTR, const ADDRINFOW*, PADDRINFOW*);
using FnGetAddrInfoExA = INT(WSAAPI*)(PCSTR, PCSTR, DWORD, LPGUID, const ADDRINFOEXA*, PADDRINFOEXA*,
                                      timeval*, LPOVERLAPPED, LPLOOKUPSERVICE_COMPLETION_ROUTINE,
                                      LPHANDLE);
using FnGetAddrInfoExW = INT(WSAAPI*)(PCWSTR, PCWSTR, DWORD, LPGUID, const ADDRINFOEXW*,
                                      PADDRINFOEXW*, timeval*, LPOVERLAPPED,
                                      LPLOOKUPSERVICE_COMPLETION_ROUTINE, LPHANDLE);
using FnAsyncGetHostByName = HANDLE(WSAAPI*)(HWND, u_int, const char*, char*, int);
using FnAsyncGetHostByAddr = HANDLE(WSAAPI*)(HWND, u_int, const char*, int, int, char*, int);
using FnGetNameInfo = INT(WSAAPI*)(const SOCKADDR*, socklen_t, PCHAR, DWORD, PCHAR, DWORD, INT);
using FnGetNameInfoW = INT(WSAAPI*)(const SOCKADDR*, socklen_t, PWCHAR, DWORD, PWCHAR, DWORD, INT);
using FnLookupServiceBeginA = INT(WSAAPI*)(LPWSAQUERYSETA, DWORD, LPHANDLE);
using FnLookupServiceBeginW = INT(WSAAPI*)(LPWSAQUERYSETW, DWORD, LPHANDLE);

FnConnect g_RealConnect = nullptr;
FnWSAConnect g_RealWSAConnect = nullptr;
FnWSAConnectByNameA g_RealWSAConnectByNameA = nullptr;
FnWSAConnectByNameW g_RealWSAConnectByNameW = nullptr;
FnWSAConnectByList g_RealWSAConnectByList = nullptr;
FnWSAJoinLeaf g_RealWSAJoinLeaf = nullptr;
FnSendTo g_RealSendTo = nullptr;
FnWSASendTo g_RealWSASendTo = nullptr;
FnWSASendMsg g_RealWSASendMsg = nullptr;
FnWSAIoctl g_RealWSAIoctl = nullptr;
FnSetSockOpt g_RealSetSockOpt = nullptr;
FnBind g_RealBind = nullptr;
FnGetHostByName g_RealGetHostByName = nullptr;
FnGetHostByAddr g_RealGetHostByAddr = nullptr;
FnGetAddrInfo g_RealGetAddrInfo = nullptr;
FnGetAddrInfoW g_RealGetAddrInfoW = nullptr;
FnGetAddrInfoExA g_RealGetAddrInfoExA = nullptr;
FnGetAddrInfoExW g_RealGetAddrInfoExW = nullptr;
FnAsyncGetHostByName g_RealAsyncGetHostByName = nullptr;
FnAsyncGetHostByAddr g_RealAsyncGetHostByAddr = nullptr;
FnGetNameInfo g_RealGetNameInfo = nullptr;
FnGetNameInfoW g_RealGetNameInfoW = nullptr;
FnLookupServiceBeginA g_RealLookupServiceBeginA = nullptr;
FnLookupServiceBeginW g_RealLookupServiceBeginW = nullptr;

// Refused attempts are counted per api, destination and calling module; the first few of each
// are logged as net_blocked lines (DirectPlay repeats its LAN enumeration many times a second),
// and net_guard_summary lists every count.
constexpr LONG kNetBlockedLinesPerDestination = 5;
constexpr size_t kNetBlockedDestinationLimit = 512;
struct NetBlockedDestination {
    std::string api;
    std::string destination;
    std::string caller;
    LONG count;
};
SRWLOCK g_NetBlockedLock = SRWLOCK_INIT;
std::vector<NetBlockedDestination> g_NetBlockedDestinations;
volatile LONG g_NetBlockedCount = 0;
volatile LONG g_NetBindCount = 0;
// sockaddr_in6 without sin6_scope_id, which older callers pass.
constexpr int kMinSockaddrIn6Length = 24;

bool IsLoopbackIpv4(const in_addr& address) {
    return (ntohl(address.s_addr) >> 24) == 127;
}

bool IsLoopbackIpv6(const in6_addr& address) {
    static const uint8_t kLoopback[16] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
    static const uint8_t kV4MappedPrefix[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};
    if (std::memcmp(address.s6_addr, kLoopback, sizeof(kLoopback)) == 0) {
        return true;
    }
    return std::memcmp(address.s6_addr, kV4MappedPrefix, sizeof(kV4MappedPrefix)) == 0 &&
           address.s6_addr[12] == 127;
}

// This machine's own unicast addresses and names, read once when the guard is installed
// (GetAdaptersAddresses, GetComputerNameEx) and logged as `net_local_addresses`. Addresses are
// compared exactly; a subnet's broadcast address is not among them.
std::vector<in_addr> g_OwnIpv4;
std::vector<in6_addr> g_OwnIpv6;
std::vector<std::string> g_OwnNames;

bool IsOwnIpv4(const in_addr& address) {
    return std::any_of(g_OwnIpv4.begin(), g_OwnIpv4.end(),
                       [&address](const in_addr& own) { return own.s_addr == address.s_addr; });
}

bool IsOwnIpv6(const in6_addr& address) {
    static const uint8_t kV4MappedPrefix[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};
    if (std::memcmp(address.s6_addr, kV4MappedPrefix, sizeof(kV4MappedPrefix)) == 0) {
        in_addr v4{};
        std::memcpy(&v4, address.s6_addr + 12, sizeof(v4));
        return IsOwnIpv4(v4);
    }
    return std::any_of(g_OwnIpv6.begin(), g_OwnIpv6.end(), [&address](const in6_addr& own) {
        return std::memcmp(own.s6_addr, address.s6_addr, sizeof(own.s6_addr)) == 0;
    });
}

void ReadOwnAddresses() {
    ULONG size = 32 * 1024;
    std::vector<unsigned char> buffer;
    ULONG rc = ERROR_BUFFER_OVERFLOW;
    for (int attempt = 0; attempt < 3 && rc == ERROR_BUFFER_OVERFLOW; ++attempt) {
        buffer.resize(size);
        rc = GetAdaptersAddresses(AF_UNSPEC,
                                  GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
                                  nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()), &size);
    }
    std::string ipv4;
    std::string ipv6;
    char text[INET6_ADDRSTRLEN] = {};
    if (rc == NO_ERROR) {
        for (auto* adapter = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()); adapter != nullptr;
             adapter = adapter->Next) {
            for (auto* unicast = adapter->FirstUnicastAddress; unicast != nullptr; unicast = unicast->Next) {
                const sockaddr* address = unicast->Address.lpSockaddr;
                if (address->sa_family == AF_INET) {
                    const in_addr v4 = reinterpret_cast<const sockaddr_in*>(address)->sin_addr;
                    if (!IsLoopbackIpv4(v4) && !IsOwnIpv4(v4)) {
                        g_OwnIpv4.push_back(v4);
                        inet_ntop(AF_INET, &v4, text, sizeof(text));
                        ipv4 += std::string(ipv4.empty() ? "\"" : ",\"") + text + "\"";
                    }
                } else if (address->sa_family == AF_INET6) {
                    const in6_addr v6 = reinterpret_cast<const sockaddr_in6*>(address)->sin6_addr;
                    if (!IsLoopbackIpv6(v6) && !IsOwnIpv6(v6)) {
                        g_OwnIpv6.push_back(v6);
                        inet_ntop(AF_INET6, &v6, text, sizeof(text));
                        ipv6 += std::string(ipv6.empty() ? "\"" : ",\"") + text + "\"";
                    }
                }
            }
        }
    }
    std::string names;
    for (COMPUTER_NAME_FORMAT format :
         {ComputerNameDnsHostname, ComputerNameDnsFullyQualified, ComputerNameNetBIOS}) {
        char name[256] = {};
        DWORD length = sizeof(name);
        if (!GetComputerNameExA(format, name, &length) || length == 0) {
            continue;
        }
        const std::string lower = ToLower(name);
        if (std::find(g_OwnNames.begin(), g_OwnNames.end(), lower) == g_OwnNames.end()) {
            g_OwnNames.push_back(lower);
            names += std::string(names.empty() ? "\"" : ",\"") + JsonEscape(lower) + "\"";
        }
    }
    WriteLogLine("\"event\":\"net_local_addresses\",\"ok\":" + std::string(rc == NO_ERROR ? "true" : "false") +
                 ",\"ipv4\":[" + ipv4 + "],\"ipv6\":[" + ipv6 + "],\"names\":[" + names + "]");
}

// A null address (connected socket) and AF_UNSPEC (dissolves a datagram association) name no
// destination.
bool IsLocalDestination(const sockaddr* address, int length) {
    if (address == nullptr) {
        return true;
    }
    if (length < static_cast<int>(sizeof(address->sa_family))) {
        return false;
    }
    switch (address->sa_family) {
    case AF_UNSPEC:
        return true;
    case AF_INET: {
        if (length < static_cast<int>(sizeof(sockaddr_in))) {
            return false;
        }
        const in_addr& v4 = reinterpret_cast<const sockaddr_in*>(address)->sin_addr;
        return IsLoopbackIpv4(v4) || IsOwnIpv4(v4);
    }
    case AF_INET6: {
        if (length < kMinSockaddrIn6Length) {
            return false;
        }
        const in6_addr& v6 = reinterpret_cast<const sockaddr_in6*>(address)->sin6_addr;
        return IsLoopbackIpv6(v6) || IsOwnIpv6(v6);
    }
    default:
        return false;
    }
}

std::string FormatSockaddr(const sockaddr* address, int length) {
    if (address == nullptr) {
        return "(none)";
    }
    char text[INET6_ADDRSTRLEN] = {};
    if (address->sa_family == AF_INET && length >= static_cast<int>(sizeof(sockaddr_in))) {
        const auto* in4 = reinterpret_cast<const sockaddr_in*>(address);
        inet_ntop(AF_INET, &in4->sin_addr, text, sizeof(text));
        return std::string(text) + ":" + std::to_string(ntohs(in4->sin_port));
    }
    if (address->sa_family == AF_INET6 && length >= kMinSockaddrIn6Length) {
        const auto* in6 = reinterpret_cast<const sockaddr_in6*>(address);
        inet_ntop(AF_INET6, &in6->sin6_addr, text, sizeof(text));
        return "[" + std::string(text) + "]:" + std::to_string(ntohs(in6->sin6_port));
    }
    return "family " + std::to_string(address->sa_family) + " length " + std::to_string(length);
}

std::string FormatRawAddress(const char* address, int length, int family) {
    char text[INET6_ADDRSTRLEN] = {};
    if (address != nullptr && family == AF_INET && length >= 4) {
        inet_ntop(AF_INET, address, text, sizeof(text));
        return text;
    }
    if (address != nullptr && family == AF_INET6 && length >= 16) {
        inet_ntop(AF_INET6, address, text, sizeof(text));
        return text;
    }
    return "family " + std::to_string(family) + " length " + std::to_string(length);
}

bool IsLocalRawAddress(const char* address, int length, int family) {
    if (address == nullptr) {
        return false;
    }
    if (family == AF_INET && length >= 4) {
        return IsLoopbackIpv4(*reinterpret_cast<const in_addr*>(address));
    }
    if (family == AF_INET6 && length >= 16) {
        return IsLoopbackIpv6(*reinterpret_cast<const in6_addr*>(address));
    }
    return false;
}

// "localhost", this machine's own names (Windows answers them from its own address list), and
// literals of loopback or own addresses; every other name would need a resolver.
bool IsLocalHostName(const std::string& rawName) {
    std::string name = ToLower(Trim(rawName));
    if (!name.empty() && name.back() == '.') {
        name.pop_back();
    }
    if (name == "localhost" || std::find(g_OwnNames.begin(), g_OwnNames.end(), name) != g_OwnNames.end()) {
        return true;
    }
    in_addr v4{};
    if (inet_pton(AF_INET, name.c_str(), &v4) == 1) {
        return IsLoopbackIpv4(v4) || IsOwnIpv4(v4);
    }
    if (name.size() > 2 && name.front() == '[' && name.back() == ']') {
        name = name.substr(1, name.size() - 2);
    }
    in6_addr v6{};
    if (inet_pton(AF_INET6, name.c_str(), &v6) == 1) {
        return IsLoopbackIpv6(v6) || IsOwnIpv6(v6);
    }
    return false;
}

void LogNetBlocked(const char* api, const char* kind, const std::string& destination,
                   const void* returnAddress) {
    InterlockedIncrement(&g_NetBlockedCount);
    const std::string caller = ToLower(ModuleNameOfAddress(returnAddress));
    const std::string shortDestination = destination.substr(0, 256);
    LONG seen = 0;
    AcquireSRWLockExclusive(&g_NetBlockedLock);
    auto entry = std::find_if(g_NetBlockedDestinations.begin(), g_NetBlockedDestinations.end(),
                              [&](const NetBlockedDestination& d) {
                                  return d.api == api && d.destination == shortDestination && d.caller == caller;
                              });
    if (entry != g_NetBlockedDestinations.end()) {
        seen = ++entry->count;
    } else if (g_NetBlockedDestinations.size() < kNetBlockedDestinationLimit) {
        g_NetBlockedDestinations.push_back({api, shortDestination, caller, 1});
        seen = 1;
    }
    ReleaseSRWLockExclusive(&g_NetBlockedLock);
    if (seen == 0 || seen > kNetBlockedLinesPerDestination) {
        return;
    }
    WriteLogLine("\"event\":\"net_blocked\",\"api\":\"" + std::string(api) + "\",\"kind\":\"" + kind +
                 "\",\"dest\":\"" + JsonEscape(shortDestination) + "\",\"caller\":\"" +
                 JsonEscape(caller) + "\"");
}

// The first allowed use of each pair of local socket address and destination is logged as
// `net_allowed` (`from` is the socket's own address); the summary lists every pair with its
// count and the times of its first and last use.
struct NetAllowedPair {
    std::string key;
    std::string api;
    std::string from;
    std::string destination;
    unsigned long count;
    double first;
    double last;
};

constexpr size_t kNetAllowedLogLimit = 256;
SRWLOCK g_NetAllowedLock = SRWLOCK_INIT;
std::vector<NetAllowedPair> g_NetAllowedPairs;
volatile LONG g_NetAllowedCount = 0;

void NoteAllowedDestination(SOCKET s, const char* api, const sockaddr* address, int length,
                            const void* returnAddress) {
    if (address == nullptr || length < static_cast<int>(sizeof(address->sa_family)) ||
        address->sa_family == AF_UNSPEC) {
        return;
    }
    InterlockedIncrement(&g_NetAllowedCount);
    const std::string destination = FormatSockaddr(address, length);
    sockaddr_storage local = {};
    int localLength = sizeof(local);
    const std::string from = getsockname(s, reinterpret_cast<sockaddr*>(&local), &localLength) == 0
                                 ? FormatSockaddr(reinterpret_cast<const sockaddr*>(&local), localLength)
                                 : std::string("unbound");
    const std::string key = std::string(api) + " " + from + " " + destination;
    const double now = ElapsedSec();
    bool fresh = false;
    AcquireSRWLockExclusive(&g_NetAllowedLock);
    const auto known = std::find_if(g_NetAllowedPairs.begin(), g_NetAllowedPairs.end(),
                                    [&key](const NetAllowedPair& pair) { return pair.key == key; });
    if (known != g_NetAllowedPairs.end()) {
        ++known->count;
        known->last = now;
    } else if (g_NetAllowedPairs.size() < kNetAllowedLogLimit) {
        g_NetAllowedPairs.push_back({key, api, from, destination, 1, now, now});
        fresh = true;
    }
    ReleaseSRWLockExclusive(&g_NetAllowedLock);
    if (fresh) {
        WriteLogLine("\"event\":\"net_allowed\",\"api\":\"" + std::string(api) + "\",\"from\":\"" +
                     JsonEscape(from) + "\",\"dest\":\"" + JsonEscape(destination) + "\",\"caller\":\"" +
                     JsonEscape(ToLower(ModuleNameOfAddress(returnAddress))) + "\"");
    }
}

// The net_guard_summary event: totals and the refused attempts per destination.
void LogNetGuardSummary() {
    std::string line = "\"event\":\"net_guard_summary\",\"blocked\":" + std::to_string(g_NetBlockedCount) +
                       ",\"bind_changed\":" + std::to_string(g_NetBindCount) + ",\"allowed\":" +
                       std::to_string(g_NetAllowedCount) + ",\"destinations\":[";
    AcquireSRWLockShared(&g_NetBlockedLock);
    for (size_t i = 0; i < g_NetBlockedDestinations.size(); ++i) {
        const NetBlockedDestination& d = g_NetBlockedDestinations[i];
        line += std::string(i == 0 ? "" : ",") + "{\"api\":\"" + d.api + "\",\"dest\":\"" +
                JsonEscape(d.destination) + "\",\"caller\":\"" + JsonEscape(d.caller) +
                "\",\"count\":" + std::to_string(d.count) + "}";
    }
    ReleaseSRWLockShared(&g_NetBlockedLock);
    line += "],\"allowed_pairs\":[";
    AcquireSRWLockShared(&g_NetAllowedLock);
    for (size_t i = 0; i < g_NetAllowedPairs.size(); ++i) {
        const NetAllowedPair& pair = g_NetAllowedPairs[i];
        char times[64];
        std::snprintf(times, sizeof(times), ",\"first_s\":%.3f,\"last_s\":%.3f}", pair.first, pair.last);
        line += std::string(i == 0 ? "" : ",") + "{\"api\":\"" + pair.api + "\",\"from\":\"" +
                JsonEscape(pair.from) + "\",\"dest\":\"" + JsonEscape(pair.destination) +
                "\",\"count\":" + std::to_string(pair.count) + times;
    }
    ReleaseSRWLockShared(&g_NetAllowedLock);
    WriteLogLine(line + "]");
}

int RefuseSocketCall(const char* api, const char* kind, const std::string& destination,
                     const void* returnAddress) {
    LogNetBlocked(api, kind, destination, returnAddress);
    WSASetLastError(WSAEACCES);
    return SOCKET_ERROR;
}

void RefuseLookup(const char* api, const std::string& name, const void* returnAddress) {
    LogNetBlocked(api, "resolve", name, returnAddress);
    WSASetLastError(WSAHOST_NOT_FOUND);
}

std::string NameOrOwnHost(const char* name) {
    return name != nullptr ? std::string(name) : std::string("(this computer)");
}

std::string NameOrOwnHost(const wchar_t* name) {
    return name != nullptr ? WideToUtf8(name) : std::string("(this computer)");
}

int WSAAPI GuardConnect(SOCKET s, const sockaddr* name, int nameLength) {
    if (!IsLocalDestination(name, nameLength)) {
        return RefuseSocketCall("connect", "connect", FormatSockaddr(name, nameLength), _ReturnAddress());
    }
    NoteAllowedDestination(s, "connect", name, nameLength, _ReturnAddress());
    return g_RealConnect(s, name, nameLength);
}

int WSAAPI GuardWSAConnect(SOCKET s, const sockaddr* name, int nameLength, LPWSABUF callerData,
                           LPWSABUF calleeData, LPQOS sqos, LPQOS gqos) {
    if (!IsLocalDestination(name, nameLength)) {
        return RefuseSocketCall("WSAConnect", "connect", FormatSockaddr(name, nameLength),
                                _ReturnAddress());
    }
    NoteAllowedDestination(s, "WSAConnect", name, nameLength, _ReturnAddress());
    return g_RealWSAConnect(s, name, nameLength, callerData, calleeData, sqos, gqos);
}

BOOL WSAAPI GuardWSAConnectByNameA(SOCKET s, LPCSTR nodeName, LPCSTR serviceName,
                                   LPDWORD localLength, LPSOCKADDR localAddress,
                                   LPDWORD remoteLength, LPSOCKADDR remoteAddress,
                                   const timeval* timeout, LPWSAOVERLAPPED reserved) {
    if (nodeName == nullptr || !IsLocalHostName(nodeName)) {
        RefuseLookup("WSAConnectByNameA", NameOrOwnHost(nodeName), _ReturnAddress());
        return FALSE;
    }
    return g_RealWSAConnectByNameA(s, nodeName, serviceName, localLength, localAddress, remoteLength,
                                   remoteAddress, timeout, reserved);
}

BOOL WSAAPI GuardWSAConnectByNameW(SOCKET s, LPWSTR nodeName, LPWSTR serviceName,
                                   LPDWORD localLength, LPSOCKADDR localAddress,
                                   LPDWORD remoteLength, LPSOCKADDR remoteAddress,
                                   const timeval* timeout, LPWSAOVERLAPPED reserved) {
    if (nodeName == nullptr || !IsLocalHostName(WideToUtf8(nodeName))) {
        RefuseLookup("WSAConnectByNameW", NameOrOwnHost(nodeName), _ReturnAddress());
        return FALSE;
    }
    return g_RealWSAConnectByNameW(s, nodeName, serviceName, localLength, localAddress, remoteLength,
                                   remoteAddress, timeout, reserved);
}

BOOL WSAAPI GuardWSAConnectByList(SOCKET s, PSOCKET_ADDRESS_LIST list, LPDWORD localLength,
                                  LPSOCKADDR localAddress, LPDWORD remoteLength,
                                  LPSOCKADDR remoteAddress, const timeval* timeout,
                                  LPWSAOVERLAPPED reserved) {
    if (list != nullptr) {
        for (INT i = 0; i < list->iAddressCount; ++i) {
            const SOCKET_ADDRESS& entry = list->Address[i];
            if (!IsLocalDestination(entry.lpSockaddr, entry.iSockaddrLength)) {
                RefuseSocketCall("WSAConnectByList", "connect",
                                 FormatSockaddr(entry.lpSockaddr, entry.iSockaddrLength),
                                 _ReturnAddress());
                return FALSE;
            }
        }
    }
    return g_RealWSAConnectByList(s, list, localLength, localAddress, remoteLength, remoteAddress,
                                  timeout, reserved);
}

SOCKET WSAAPI GuardWSAJoinLeaf(SOCKET s, const sockaddr* name, int nameLength, LPWSABUF callerData,
                               LPWSABUF calleeData, LPQOS sqos, LPQOS gqos, DWORD flags) {
    if (!IsLocalDestination(name, nameLength)) {
        RefuseSocketCall("WSAJoinLeaf", "connect", FormatSockaddr(name, nameLength), _ReturnAddress());
        return INVALID_SOCKET;
    }
    return g_RealWSAJoinLeaf(s, name, nameLength, callerData, calleeData, sqos, gqos, flags);
}

int WSAAPI GuardSendTo(SOCKET s, const char* buffer, int length, int flags, const sockaddr* to,
                       int toLength) {
    if (!IsLocalDestination(to, toLength)) {
        return RefuseSocketCall("sendto", "send", FormatSockaddr(to, toLength), _ReturnAddress());
    }
    NoteAllowedDestination(s, "sendto", to, toLength, _ReturnAddress());
    return g_RealSendTo(s, buffer, length, flags, to, toLength);
}

int WSAAPI GuardWSASendTo(SOCKET s, LPWSABUF buffers, DWORD bufferCount, LPDWORD sent, DWORD flags,
                          const sockaddr* to, int toLength, LPWSAOVERLAPPED overlapped,
                          LPWSAOVERLAPPED_COMPLETION_ROUTINE completion) {
    if (!IsLocalDestination(to, toLength)) {
        return RefuseSocketCall("WSASendTo", "send", FormatSockaddr(to, toLength), _ReturnAddress());
    }
    NoteAllowedDestination(s, "WSASendTo", to, toLength, _ReturnAddress());
    return g_RealWSASendTo(s, buffers, bufferCount, sent, flags, to, toLength, overlapped, completion);
}

int WSAAPI GuardWSASendMsg(SOCKET s, LPWSAMSG message, DWORD flags, LPDWORD sent,
                           LPWSAOVERLAPPED overlapped, LPWSAOVERLAPPED_COMPLETION_ROUTINE completion) {
    if (message != nullptr && !IsLocalDestination(message->name, message->namelen)) {
        return RefuseSocketCall("WSASendMsg", "send", FormatSockaddr(message->name, message->namelen),
                                _ReturnAddress());
    }
    if (message != nullptr) {
        NoteAllowedDestination(s, "WSASendMsg", message->name, message->namelen, _ReturnAddress());
    }
    return g_RealWSASendMsg(s, message, flags, sent, overlapped, completion);
}

// The extension functions belong to the socket's provider; the wrappers ask for the real one
// on every call.
template <typename Fn>
Fn RealExtensionFunction(SOCKET s, GUID id) {
    Fn function = nullptr;
    DWORD bytes = 0;
    if (g_RealWSAIoctl(s, SIO_GET_EXTENSION_FUNCTION_POINTER, &id, sizeof(id), &function,
                       sizeof(function), &bytes, nullptr, nullptr) != 0) {
        return nullptr;
    }
    return function;
}

BOOL PASCAL GuardConnectEx(SOCKET s, const sockaddr* name, int nameLength, PVOID sendBuffer,
                           DWORD sendLength, LPDWORD sent, LPOVERLAPPED overlapped) {
    if (!IsLocalDestination(name, nameLength)) {
        RefuseSocketCall("ConnectEx", "connect", FormatSockaddr(name, nameLength), _ReturnAddress());
        return FALSE;
    }
    const LPFN_CONNECTEX real = RealExtensionFunction<LPFN_CONNECTEX>(s, WSAID_CONNECTEX);
    if (real == nullptr) {
        return FALSE;
    }
    NoteAllowedDestination(s, "ConnectEx", name, nameLength, _ReturnAddress());
    return real(s, name, nameLength, sendBuffer, sendLength, sent, overlapped);
}

INT PASCAL GuardSendMsgExtension(SOCKET s, LPWSAMSG message, DWORD flags, LPDWORD sent,
                                 LPWSAOVERLAPPED overlapped,
                                 LPWSAOVERLAPPED_COMPLETION_ROUTINE completion) {
    if (message != nullptr && !IsLocalDestination(message->name, message->namelen)) {
        return RefuseSocketCall("WSASendMsg (extension)", "send",
                                FormatSockaddr(message->name, message->namelen), _ReturnAddress());
    }
    const LPFN_WSASENDMSG real = RealExtensionFunction<LPFN_WSASENDMSG>(s, WSAID_WSASENDMSG);
    if (real == nullptr) {
        return SOCKET_ERROR;
    }
    if (message != nullptr) {
        NoteAllowedDestination(s, "WSASendMsg (extension)", message->name, message->namelen,
                               _ReturnAddress());
    }
    return real(s, message, flags, sent, overlapped, completion);
}

int WSAAPI GuardWSAIoctl(SOCKET s, DWORD code, LPVOID input, DWORD inputLength, LPVOID output,
                         DWORD outputLength, LPDWORD returned, LPWSAOVERLAPPED overlapped,
                         LPWSAOVERLAPPED_COMPLETION_ROUTINE completion) {
    const int result = g_RealWSAIoctl(s, code, input, inputLength, output, outputLength, returned,
                                      overlapped, completion);
    if (result != 0 || code != SIO_GET_EXTENSION_FUNCTION_POINTER || input == nullptr ||
        inputLength < sizeof(GUID) || output == nullptr || outputLength < sizeof(void*)) {
        return result;
    }
    const GUID& id = *static_cast<const GUID*>(input);
    const GUID connectEx = WSAID_CONNECTEX;
    const GUID sendMsg = WSAID_WSASENDMSG;
    if (IsEqualGUID(id, connectEx)) {
        *static_cast<LPFN_CONNECTEX*>(output) = &GuardConnectEx;
    } else if (IsEqualGUID(id, sendMsg)) {
        *static_cast<LPFN_WSASENDMSG*>(output) = &GuardSendMsgExtension;
    }
    return result;
}

bool IsMulticastJoin(int level, int option) {
    if (level == IPPROTO_IP) {
        return option == IP_ADD_MEMBERSHIP || option == IP_ADD_SOURCE_MEMBERSHIP ||
               option == MCAST_JOIN_GROUP || option == MCAST_JOIN_SOURCE_GROUP;
    }
    if (level == IPPROTO_IPV6) {
        return option == IPV6_ADD_MEMBERSHIP || option == MCAST_JOIN_GROUP ||
               option == MCAST_JOIN_SOURCE_GROUP;
    }
    return false;
}

int WSAAPI GuardSetSockOpt(SOCKET s, int level, int option, const char* value, int valueLength) {
    if (IsMulticastJoin(level, option)) {
        std::string group = "group";
        if (level == IPPROTO_IP && option == IP_ADD_MEMBERSHIP && value != nullptr &&
            valueLength >= static_cast<int>(sizeof(ip_mreq))) {
            group = FormatRawAddress(value, 4, AF_INET);
        } else if (level == IPPROTO_IPV6 && option == IPV6_ADD_MEMBERSHIP && value != nullptr &&
                   valueLength >= static_cast<int>(sizeof(ipv6_mreq))) {
            group = FormatRawAddress(value, 16, AF_INET6);
        }
        return RefuseSocketCall("setsockopt", "multicast_join", group, _ReturnAddress());
    }
    return g_RealSetSockOpt(s, level, option, value, valueLength);
}

int WSAAPI GuardBind(SOCKET s, const sockaddr* name, int nameLength) {
    if (name != nullptr && name->sa_family == AF_INET &&
        nameLength >= static_cast<int>(sizeof(sockaddr_in)) &&
        !IsLoopbackIpv4(reinterpret_cast<const sockaddr_in*>(name)->sin_addr) &&
        !IsOwnIpv4(reinterpret_cast<const sockaddr_in*>(name)->sin_addr)) {
        sockaddr_in local = *reinterpret_cast<const sockaddr_in*>(name);
        local.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        InterlockedIncrement(&g_NetBindCount);
        const int result = g_RealBind(s, reinterpret_cast<sockaddr*>(&local), sizeof(local));
        const int error = result == 0 ? 0 : WSAGetLastError();
        WriteLogLine("\"event\":\"net_bind\",\"from\":\"" + FormatSockaddr(name, nameLength) +
                     "\",\"to\":\"" + FormatSockaddr(reinterpret_cast<sockaddr*>(&local), sizeof(local)) +
                     "\",\"error\":" + std::to_string(error) + ",\"caller\":\"" +
                     JsonEscape(ToLower(ModuleNameOfAddress(_ReturnAddress()))) + "\"");
        WSASetLastError(error);
        return result;
    }
    if (name != nullptr && name->sa_family == AF_INET6 && nameLength >= kMinSockaddrIn6Length &&
        !IsLoopbackIpv6(reinterpret_cast<const sockaddr_in6*>(name)->sin6_addr) &&
        !IsOwnIpv6(reinterpret_cast<const sockaddr_in6*>(name)->sin6_addr)) {
        sockaddr_in6 local{};
        const int length = (std::min)(nameLength, static_cast<int>(sizeof(local)));
        std::memcpy(&local, name, static_cast<size_t>(length));
        std::memset(&local.sin6_addr, 0, sizeof(local.sin6_addr));
        local.sin6_addr.s6_addr[15] = 1;
        local.sin6_scope_id = 0;
        InterlockedIncrement(&g_NetBindCount);
        const int result = g_RealBind(s, reinterpret_cast<sockaddr*>(&local), length);
        const int error = result == 0 ? 0 : WSAGetLastError();
        WriteLogLine("\"event\":\"net_bind\",\"from\":\"" + FormatSockaddr(name, nameLength) +
                     "\",\"to\":\"" + FormatSockaddr(reinterpret_cast<sockaddr*>(&local), length) +
                     "\",\"error\":" + std::to_string(error) + ",\"caller\":\"" +
                     JsonEscape(ToLower(ModuleNameOfAddress(_ReturnAddress()))) + "\"");
        WSASetLastError(error);
        return result;
    }
    return g_RealBind(s, name, nameLength);
}

hostent* WSAAPI GuardGetHostByName(const char* name) {
    if (name == nullptr || !IsLocalHostName(name)) {
        RefuseLookup("gethostbyname", NameOrOwnHost(name), _ReturnAddress());
        return nullptr;
    }
    return g_RealGetHostByName(name);
}

hostent* WSAAPI GuardGetHostByAddr(const char* address, int length, int family) {
    if (!IsLocalRawAddress(address, length, family)) {
        RefuseLookup("gethostbyaddr", FormatRawAddress(address, length, family), _ReturnAddress());
        return nullptr;
    }
    return g_RealGetHostByAddr(address, length, family);
}

// A null node name asks for this computer's wildcard or loopback addresses, which needs no
// resolver.
INT WSAAPI GuardGetAddrInfo(PCSTR node, PCSTR service, const ADDRINFOA* hints, PADDRINFOA* result) {
    if (node != nullptr && !IsLocalHostName(node)) {
        RefuseLookup("getaddrinfo", node, _ReturnAddress());
        return WSAHOST_NOT_FOUND;
    }
    return g_RealGetAddrInfo(node, service, hints, result);
}

INT WSAAPI GuardGetAddrInfoW(PCWSTR node, PCWSTR service, const ADDRINFOW* hints, PADDRINFOW* result) {
    if (node != nullptr && !IsLocalHostName(WideToUtf8(node))) {
        RefuseLookup("GetAddrInfoW", WideToUtf8(node), _ReturnAddress());
        return WSAHOST_NOT_FOUND;
    }
    return g_RealGetAddrInfoW(node, service, hints, result);
}

INT WSAAPI GuardGetAddrInfoExA(PCSTR name, PCSTR service, DWORD nameSpace, LPGUID providerId,
                               const ADDRINFOEXA* hints, PADDRINFOEXA* result, timeval* timeout,
                               LPOVERLAPPED overlapped,
                               LPLOOKUPSERVICE_COMPLETION_ROUTINE completion, LPHANDLE handle) {
    if (name != nullptr && !IsLocalHostName(name)) {
        RefuseLookup("GetAddrInfoExA", name, _ReturnAddress());
        return WSAHOST_NOT_FOUND;
    }
    return g_RealGetAddrInfoExA(name, service, nameSpace, providerId, hints, result, timeout,
                                overlapped, completion, handle);
}

INT WSAAPI GuardGetAddrInfoExW(PCWSTR name, PCWSTR service, DWORD nameSpace, LPGUID providerId,
                               const ADDRINFOEXW* hints, PADDRINFOEXW* result, timeval* timeout,
                               LPOVERLAPPED overlapped,
                               LPLOOKUPSERVICE_COMPLETION_ROUTINE completion, LPHANDLE handle) {
    if (name != nullptr && !IsLocalHostName(WideToUtf8(name))) {
        RefuseLookup("GetAddrInfoExW", WideToUtf8(name), _ReturnAddress());
        return WSAHOST_NOT_FOUND;
    }
    return g_RealGetAddrInfoExW(name, service, nameSpace, providerId, hints, result, timeout,
                                overlapped, completion, handle);
}

HANDLE WSAAPI GuardAsyncGetHostByName(HWND window, u_int message, const char* name, char* buffer,
                                      int bufferLength) {
    if (name == nullptr || !IsLocalHostName(name)) {
        RefuseLookup("WSAAsyncGetHostByName", NameOrOwnHost(name), _ReturnAddress());
        return nullptr;
    }
    return g_RealAsyncGetHostByName(window, message, name, buffer, bufferLength);
}

HANDLE WSAAPI GuardAsyncGetHostByAddr(HWND window, u_int message, const char* address, int length,
                                      int family, char* buffer, int bufferLength) {
    if (!IsLocalRawAddress(address, length, family)) {
        RefuseLookup("WSAAsyncGetHostByAddr", FormatRawAddress(address, length, family),
                     _ReturnAddress());
        return nullptr;
    }
    return g_RealAsyncGetHostByAddr(window, message, address, length, family, buffer, bufferLength);
}

// Only a host name wanted without NI_NUMERICHOST needs a resolver.
bool NeedsReverseLookup(const SOCKADDR* address, socklen_t length, DWORD hostLength, INT flags) {
    return hostLength != 0 && (flags & NI_NUMERICHOST) == 0 && !IsLocalDestination(address, length);
}

INT WSAAPI GuardGetNameInfo(const SOCKADDR* address, socklen_t length, PCHAR host, DWORD hostLength,
                            PCHAR service, DWORD serviceLength, INT flags) {
    if (host != nullptr && NeedsReverseLookup(address, length, hostLength, flags)) {
        RefuseLookup("getnameinfo", FormatSockaddr(address, length), _ReturnAddress());
        return WSAHOST_NOT_FOUND;
    }
    return g_RealGetNameInfo(address, length, host, hostLength, service, serviceLength, flags);
}

INT WSAAPI GuardGetNameInfoW(const SOCKADDR* address, socklen_t length, PWCHAR host,
                             DWORD hostLength, PWCHAR service, DWORD serviceLength, INT flags) {
    if (host != nullptr && NeedsReverseLookup(address, length, hostLength, flags)) {
        RefuseLookup("GetNameInfoW", FormatSockaddr(address, length), _ReturnAddress());
        return WSAHOST_NOT_FOUND;
    }
    return g_RealGetNameInfoW(address, length, host, hostLength, service, serviceLength, flags);
}

// A query without a service instance name (network list, provider enumeration) names no host.
INT WSAAPI GuardLookupServiceBeginA(LPWSAQUERYSETA query, DWORD flags, LPHANDLE lookup) {
#pragma warning(suppress : 4996)  // the ANSI query set is deprecated, still exported
    const char* name = query != nullptr ? query->lpszServiceInstanceName : nullptr;
    if (name != nullptr && *name != '\0' && !IsLocalHostName(name)) {
        RefuseLookup("WSALookupServiceBeginA", name, _ReturnAddress());
        return SOCKET_ERROR;
    }
    return g_RealLookupServiceBeginA(query, flags, lookup);
}

INT WSAAPI GuardLookupServiceBeginW(LPWSAQUERYSETW query, DWORD flags, LPHANDLE lookup) {
    const wchar_t* name = query != nullptr ? query->lpszServiceInstanceName : nullptr;
    if (name != nullptr && *name != L'\0' && !IsLocalHostName(WideToUtf8(name))) {
        RefuseLookup("WSALookupServiceBeginW", WideToUtf8(name), _ReturnAddress());
        return SOCKET_ERROR;
    }
    return g_RealLookupServiceBeginW(query, flags, lookup);
}

struct NetGuardHook {
    const char* name;
    void* replacement;
    void** original;
    uint8_t* target;
    uint8_t savedBytes[8];
    size_t savedLength;
    uint8_t* savedAt;
};

NetGuardHook g_NetGuardHooks[] = {
    {"connect", reinterpret_cast<void*>(&GuardConnect), reinterpret_cast<void**>(&g_RealConnect)},
    {"WSAConnect", reinterpret_cast<void*>(&GuardWSAConnect), reinterpret_cast<void**>(&g_RealWSAConnect)},
    {"WSAConnectByNameA", reinterpret_cast<void*>(&GuardWSAConnectByNameA),
     reinterpret_cast<void**>(&g_RealWSAConnectByNameA)},
    {"WSAConnectByNameW", reinterpret_cast<void*>(&GuardWSAConnectByNameW),
     reinterpret_cast<void**>(&g_RealWSAConnectByNameW)},
    {"WSAConnectByList", reinterpret_cast<void*>(&GuardWSAConnectByList),
     reinterpret_cast<void**>(&g_RealWSAConnectByList)},
    {"WSAJoinLeaf", reinterpret_cast<void*>(&GuardWSAJoinLeaf), reinterpret_cast<void**>(&g_RealWSAJoinLeaf)},
    {"sendto", reinterpret_cast<void*>(&GuardSendTo), reinterpret_cast<void**>(&g_RealSendTo)},
    {"WSASendTo", reinterpret_cast<void*>(&GuardWSASendTo), reinterpret_cast<void**>(&g_RealWSASendTo)},
    {"WSASendMsg", reinterpret_cast<void*>(&GuardWSASendMsg), reinterpret_cast<void**>(&g_RealWSASendMsg)},
    {"WSAIoctl", reinterpret_cast<void*>(&GuardWSAIoctl), reinterpret_cast<void**>(&g_RealWSAIoctl)},
    {"setsockopt", reinterpret_cast<void*>(&GuardSetSockOpt), reinterpret_cast<void**>(&g_RealSetSockOpt)},
    {"bind", reinterpret_cast<void*>(&GuardBind), reinterpret_cast<void**>(&g_RealBind)},
    {"gethostbyname", reinterpret_cast<void*>(&GuardGetHostByName),
     reinterpret_cast<void**>(&g_RealGetHostByName)},
    {"gethostbyaddr", reinterpret_cast<void*>(&GuardGetHostByAddr),
     reinterpret_cast<void**>(&g_RealGetHostByAddr)},
    {"getaddrinfo", reinterpret_cast<void*>(&GuardGetAddrInfo), reinterpret_cast<void**>(&g_RealGetAddrInfo)},
    {"GetAddrInfoW", reinterpret_cast<void*>(&GuardGetAddrInfoW), reinterpret_cast<void**>(&g_RealGetAddrInfoW)},
    {"GetAddrInfoExA", reinterpret_cast<void*>(&GuardGetAddrInfoExA),
     reinterpret_cast<void**>(&g_RealGetAddrInfoExA)},
    {"GetAddrInfoExW", reinterpret_cast<void*>(&GuardGetAddrInfoExW),
     reinterpret_cast<void**>(&g_RealGetAddrInfoExW)},
    {"WSAAsyncGetHostByName", reinterpret_cast<void*>(&GuardAsyncGetHostByName),
     reinterpret_cast<void**>(&g_RealAsyncGetHostByName)},
    {"WSAAsyncGetHostByAddr", reinterpret_cast<void*>(&GuardAsyncGetHostByAddr),
     reinterpret_cast<void**>(&g_RealAsyncGetHostByAddr)},
    {"getnameinfo", reinterpret_cast<void*>(&GuardGetNameInfo), reinterpret_cast<void**>(&g_RealGetNameInfo)},
    {"GetNameInfoW", reinterpret_cast<void*>(&GuardGetNameInfoW), reinterpret_cast<void**>(&g_RealGetNameInfoW)},
    {"WSALookupServiceBeginA", reinterpret_cast<void*>(&GuardLookupServiceBeginA),
     reinterpret_cast<void**>(&g_RealLookupServiceBeginA)},
    {"WSALookupServiceBeginW", reinterpret_cast<void*>(&GuardLookupServiceBeginW),
     reinterpret_cast<void**>(&g_RealLookupServiceBeginW)},
};

uint8_t* g_TrampolineArena = nullptr;
size_t g_TrampolineArenaUsed = 0;
constexpr size_t kTrampolineArenaSize = 4096;
constexpr size_t kTrampolineSlotSize = 32;
constexpr size_t kJumpLength = 5;

uint8_t* AllocateTrampoline() {
    if (g_TrampolineArena == nullptr) {
        g_TrampolineArena = static_cast<uint8_t*>(VirtualAlloc(
            nullptr, kTrampolineArenaSize, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        if (g_TrampolineArena == nullptr) {
            return nullptr;
        }
        std::memset(g_TrampolineArena, 0xCC, kTrampolineArenaSize);
    }
    if (g_TrampolineArenaUsed + kTrampolineSlotSize > kTrampolineArenaSize) {
        return nullptr;
    }
    uint8_t* slot = g_TrampolineArena + g_TrampolineArenaUsed;
    g_TrampolineArenaUsed += kTrampolineSlotSize;
    return slot;
}

int32_t RelativeOffset(const uint8_t* instructionEnd, const void* destination) {
    return static_cast<int32_t>(reinterpret_cast<uintptr_t>(destination) -
                                reinterpret_cast<uintptr_t>(instructionEnd));
}

// The bytes after an opcode taken by its ModRM operand (ModRM, SIB, displacement), 32-bit
// addressing.
size_t ModRmLength(const uint8_t* modRm) {
    const uint8_t mod = static_cast<uint8_t>(modRm[0] >> 6);
    const uint8_t rm = static_cast<uint8_t>(modRm[0] & 7);
    if (mod == 3) {
        return 1;
    }
    size_t length = 1;
    if (rm == 4) {
        length += 1;
        if (mod == 0 && (modRm[1] & 7) == 5) {
            length += 4;
        }
    } else if (mod == 0 && rm == 5) {
        length += 4;
    }
    if (mod == 1) {
        length += 1;
    } else if (mod == 2) {
        length += 4;
    }
    return length;
}

// Length of a function-entry instruction that still works when copied to the trampoline
// (relative is set for a call or jump whose rel32 operand needs adjusting); 0 for anything the
// guard does not move.
size_t MovableInstructionLength(const uint8_t* code, bool& relative) {
    relative = false;
    size_t prefixes = 0;
    bool operandSize16 = false;
    while (prefixes < 2 && (code[prefixes] == 0x64 || code[prefixes] == 0x65 || code[prefixes] == 0x66)) {
        operandSize16 = operandSize16 || code[prefixes] == 0x66;
        ++prefixes;
    }
    const uint8_t* op = code + prefixes;
    if (op[0] >= 0x50 && op[0] <= 0x5F) {  // push / pop register
        return prefixes + 1;
    }
    if (op[0] >= 0xB8 && op[0] <= 0xBF) {  // mov register, immediate
        return prefixes + (operandSize16 ? 3 : 5);
    }
    switch (op[0]) {
    case 0x90:  // nop
        return prefixes + 1;
    case 0x6A:  // push imm8
        return prefixes + 2;
    case 0x68:  // push imm32
        return prefixes + 5;
    case 0xA1:  // mov eax, [moffs32]
    case 0xA3:  // mov [moffs32], eax
        return prefixes + 5;
    case 0xE8:  // call rel32
    case 0xE9:  // jmp rel32
        if (prefixes != 0) {
            return 0;
        }
        relative = true;
        return 5;
    case 0x01: case 0x03: case 0x09: case 0x0B: case 0x21: case 0x23: case 0x29: case 0x2B:
    case 0x31: case 0x33: case 0x39: case 0x3B: case 0x84: case 0x85: case 0x87: case 0x88:
    case 0x89: case 0x8A: case 0x8B: case 0x8D:
        return prefixes + 1 + ModRmLength(op + 1);
    case 0x80: case 0x83: case 0xC6:  // group 1 / mov with imm8
        return prefixes + 1 + ModRmLength(op + 1) + 1;
    case 0x81: case 0xC7:  // group 1 / mov with imm32
        return prefixes + 1 + ModRmLength(op + 1) + (operandSize16 ? 2 : 4);
    case 0xFF: {  // inc, dec, call, jmp, push r/m: absolute or register operand
        const uint8_t reg = static_cast<uint8_t>((op[1] >> 3) & 7);
        if (reg == 7) {
            return 0;
        }
        return prefixes + 1 + ModRmLength(op + 1);
    }
    default:
        return 0;
    }
}

bool WriteCode(uint8_t* at, const uint8_t* bytes, size_t length) {
    DWORD oldProtect = 0;
    if (!VirtualProtect(at, length, PAGE_EXECUTE_READWRITE, &oldProtect)) {
        return false;
    }
    std::memcpy(at, bytes, length);
    DWORD ignored = 0;
    VirtualProtect(at, length, oldProtect, &ignored);
    FlushInstructionCache(GetCurrentProcess(), at, length);
    return true;
}

std::string HexBytes(const uint8_t* bytes, size_t length) {
    static const char kDigits[] = "0123456789abcdef";
    std::string out;
    for (size_t i = 0; i < length; ++i) {
        out.push_back(kDigits[bytes[i] >> 4]);
        out.push_back(kDigits[bytes[i] & 15]);
    }
    return out;
}

// A hot-patchable entry (mov edi, edi after five bytes of padding) takes a long jump in the
// padding and a two-byte short jump over the entry; the original continues after mov edi, edi.
bool InstallHotpatchHook(NetGuardHook& hook) {
    uint8_t* target = hook.target;
    if (target[0] != 0x8B || target[1] != 0xFF) {
        return false;
    }
    for (int i = 1; i <= static_cast<int>(kJumpLength); ++i) {
        if (target[-i] != 0xCC && target[-i] != 0x90) {
            return false;
        }
    }
    uint8_t* pad = target - kJumpLength;
    std::memcpy(hook.savedBytes, pad, kJumpLength + 2);
    hook.savedAt = pad;
    hook.savedLength = kJumpLength + 2;
    uint8_t longJump[kJumpLength] = {0xE9};
    const int32_t rel = RelativeOffset(pad + kJumpLength, hook.replacement);
    std::memcpy(longJump + 1, &rel, sizeof(rel));
    if (!WriteCode(pad, longJump, sizeof(longJump))) {
        return false;
    }
    *hook.original = target + 2;
    const uint8_t shortJump[2] = {0xEB, static_cast<uint8_t>(-static_cast<int>(kJumpLength + 2))};
    return WriteCode(target, shortJump, sizeof(shortJump));
}

// Any other entry: whole instructions covering five bytes move to a trampoline that jumps back,
// and the entry becomes a jump to the replacement.
bool InstallTrampolineHook(NetGuardHook& hook) {
    uint8_t* target = hook.target;
    uint8_t* trampoline = AllocateTrampoline();
    if (trampoline == nullptr) {
        return false;
    }
    size_t copied = 0;
    while (copied < kJumpLength) {
        bool relative = false;
        const size_t length = MovableInstructionLength(target + copied, relative);
        if (length == 0 || copied + length + kJumpLength > kTrampolineSlotSize) {
            return false;
        }
        std::memcpy(trampoline + copied, target + copied, length);
        if (relative) {
            int32_t rel = 0;
            std::memcpy(&rel, target + copied + 1, sizeof(rel));
            const uint8_t* destination = target + copied + length + rel;
            const int32_t moved = RelativeOffset(trampoline + copied + length, destination);
            std::memcpy(trampoline + copied + 1, &moved, sizeof(moved));
        }
        copied += length;
    }
    trampoline[copied] = 0xE9;
    const int32_t back = RelativeOffset(trampoline + copied + kJumpLength, target + copied);
    std::memcpy(trampoline + copied + 1, &back, sizeof(back));

    uint8_t entry[kTrampolineSlotSize];
    std::memset(entry, 0xCC, sizeof(entry));
    entry[0] = 0xE9;
    const int32_t rel = RelativeOffset(target + kJumpLength, hook.replacement);
    std::memcpy(entry + 1, &rel, sizeof(rel));
    if (copied > sizeof(hook.savedBytes)) {
        return false;
    }
    hook.savedLength = copied;
    std::memcpy(hook.savedBytes, target, copied);
    hook.savedAt = target;
    *hook.original = trampoline;
    return WriteCode(target, entry, copied);
}

bool g_NetGuardInstalled = false;
// Exit code of a process whose guard could not be completed.
constexpr UINT kNetGuardFailedExitCode = 0x4E47;
// FL_PROBE_ROLE: "server" (FLServer.exe, also taken from the executable name), "client" (the
// game in a multiplayer run) or "guard_test" (the network guard test program); empty in
// single-player runs.
std::string g_ProbeRole;

// Logs net_guard; false when a function that exists could not be hooked.
bool InstallNetworkGuard() {
    ReadOwnAddresses();
    HMODULE ws2 = GetModuleHandleA("ws2_32.dll");
    std::string functions;
    std::string failed;
    std::string absent;
    int hooked = 0;
    for (NetGuardHook& hook : g_NetGuardHooks) {
        hook.target = ws2 != nullptr ? reinterpret_cast<uint8_t*>(GetProcAddress(ws2, hook.name)) : nullptr;
        if (hook.target == nullptr) {
            absent += std::string(absent.empty() ? "" : ",") + hook.name;
            continue;
        }
        const NetGuardHook* alias = nullptr;
        for (const NetGuardHook& other : g_NetGuardHooks) {
            if (&other == &hook) {
                break;
            }
            if (other.target == hook.target) {
                alias = &other;
            }
        }
        const std::string prologue = HexBytes(hook.target, 8);
        std::string method;
        if (alias != nullptr) {
            *hook.original = *alias->original;
            method = std::string("alias of ") + alias->name;
        } else if (InstallHotpatchHook(hook)) {
            method = "hotpatch";
        } else if (InstallTrampolineHook(hook)) {
            method = "trampoline";
        } else {
            failed += std::string(failed.empty() ? "" : ",") + hook.name + " (" + prologue + ")";
            continue;
        }
        ++hooked;
        if (!functions.empty()) {
            functions += ",";
        }
        functions += "{\"name\":\"" + std::string(hook.name) + "\",\"module\":\"" +
                     JsonEscape(ToLower(ModuleNameOfAddress(hook.target))) + "\",\"method\":\"" + method +
                     "\",\"entry\":\"" + prologue + "\"}";
    }
    if (g_TrampolineArena != nullptr) {
        DWORD ignored = 0;
        VirtualProtect(g_TrampolineArena, kTrampolineArenaSize, PAGE_EXECUTE_READ, &ignored);
    }

    // wsock32.dll forwards its socket functions to ws2_32.dll; its own setsockopt calls
    // ws2_32.dll's after translating the Winsock 1 option numbers.
    std::string wsock32 = "not loaded";
    if (HMODULE ws1 = GetModuleHandleA("wsock32.dll")) {
        wsock32 = "forwards";
        for (const char* name : {"connect", "sendto", "bind", "gethostbyname", "gethostbyaddr"}) {
            if (GetProcAddress(ws1, name) != GetProcAddress(ws2, name)) {
                wsock32 = std::string("own ") + name;
            }
        }
    }
    const bool ok = ws2 != nullptr && failed.empty();
    g_NetGuardInstalled = hooked > 0;
    WriteLogLine("\"event\":\"net_guard\",\"ok\":" + std::string(ok ? "true" : "false") +
                 ",\"hooked\":" + std::to_string(hooked) + ",\"failed\":\"" + JsonEscape(failed) +
                 "\",\"absent\":\"" + absent + "\",\"wsock32\":\"" + wsock32 + "\",\"functions\":[" +
                 functions + "]");
    return ok;
}

// The original bytes go back before DACOM unloads the probe.
void RemoveNetworkGuard() {
    if (!g_NetGuardInstalled) {
        return;
    }
    for (NetGuardHook& hook : g_NetGuardHooks) {
        if (hook.savedAt != nullptr && hook.savedLength != 0) {
            WriteCode(hook.savedAt, hook.savedBytes, hook.savedLength);
            hook.savedAt = nullptr;
        }
    }
    g_NetGuardInstalled = false;
}

// IDirectPlay8Server::Host starts dpnsvr.exe, a separate process outside the guard that answers
// enumeration queries from the network on port 6073, unless the session flags carry
// DPNSESSION_NODPNSVR. The probe adds the flag: DALib.dll's CoCreateInstance is hooked, and the
// Host entry of the DirectPlay server's interface table is replaced when the first server
// object is created. The client finds the server at its own port, so DPNSVR is not needed.
struct DpnApplicationDesc {
    DWORD size;
    DWORD flags;
    GUID instance;
    GUID application;
    DWORD maxPlayers;
    DWORD currentPlayers;
    WCHAR* sessionName;
    WCHAR* password;
    void* reservedData;
    DWORD reservedDataSize;
    void* applicationReservedData;
    DWORD applicationReservedDataSize;
};

constexpr DWORD kDpnSessionNoDpnSvr = 0x40;
constexpr size_t kDirectPlay8ServerHostSlot = 13;
const GUID kClsidDirectPlay8Server = {
    0xda825e1b, 0x6830, 0x43d7, {0x83, 0x5d, 0x0b, 0x5a, 0xd8, 0x29, 0x56, 0xa2}};

using FnCoCreateInstance = HRESULT(WINAPI*)(REFCLSID, LPUNKNOWN, DWORD, REFIID, LPVOID*);
using FnDirectPlay8ServerHost = HRESULT(STDMETHODCALLTYPE*)(void*, const DpnApplicationDesc*, void**,
                                                            DWORD, const void*, const void*, void*,
                                                            DWORD);
FnCoCreateInstance g_RealCoCreateInstance = nullptr;
FnDirectPlay8ServerHost g_RealDirectPlay8ServerHost = nullptr;

HRESULT STDMETHODCALLTYPE HookDirectPlay8ServerHost(void* server, const DpnApplicationDesc* desc,
                                                    void** devices, DWORD deviceCount,
                                                    const void* security, const void* credentials,
                                                    void* playerContext, DWORD flags) {
    if (desc == nullptr) {
        return g_RealDirectPlay8ServerHost(server, desc, devices, deviceCount, security, credentials,
                                           playerContext, flags);
    }
    DpnApplicationDesc local = *desc;
    local.flags |= kDpnSessionNoDpnSvr;
    const HRESULT hr = g_RealDirectPlay8ServerHost(server, &local, devices, deviceCount, security,
                                                   credentials, playerContext, flags);
    char msg[192];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"dplay_host\",\"session_flags\":%lu,\"applied\":%lu,\"devices\":%lu,"
                  "\"hr\":\"0x%08lX\",\"ok\":%s",
                  static_cast<unsigned long>(desc->flags), static_cast<unsigned long>(local.flags),
                  static_cast<unsigned long>(deviceCount), static_cast<unsigned long>(hr),
                  SUCCEEDED(hr) ? "true" : "false");
    WriteLogLine(msg);
    return hr;
}

void PatchDirectPlay8ServerHost(void* server) {
    void** table = *static_cast<void***>(server);
    void** slot = &table[kDirectPlay8ServerHostSlot];
    if (*slot == reinterpret_cast<void*>(&HookDirectPlay8ServerHost)) {
        return;
    }
    DWORD oldProtect = 0;
    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &oldProtect)) {
        WriteLogLine("\"event\":\"error\",\"detail\":\"DirectPlay server Host entry not writable\"");
        return;
    }
    g_RealDirectPlay8ServerHost = reinterpret_cast<FnDirectPlay8ServerHost>(*slot);
    *slot = reinterpret_cast<void*>(&HookDirectPlay8ServerHost);
    DWORD ignored = 0;
    VirtualProtect(slot, sizeof(void*), oldProtect, &ignored);
}

// DirectPlay messages and connects (multiplayer roles): the message handler DALib passes to
// Initialize is wrapped, and the session-level messages are logged as `dplay_message` (connect
// result, a client's connect indication with its address and the answer, players created and
// destroyed, the end of the session); IDirectPlay8Client::Connect is logged as `dplay_connect`
// with the host and device addresses.
using FnDpnMessageHandler = HRESULT(WINAPI*)(void* context, DWORD type, void* message);
using FnDirectPlay8Initialize = HRESULT(STDMETHODCALLTYPE*)(void* self, void* context, FnDpnMessageHandler handler,
                                                            DWORD flags);
using FnDirectPlay8ClientConnect = HRESULT(STDMETHODCALLTYPE*)(void* self, const void* appDesc, void* host,
                                                               void* device, const void* security,
                                                               const void* credentials, const void* userData,
                                                               DWORD userDataSize, void* asyncContext,
                                                               DWORD* asyncHandle, DWORD flags);
using FnDirectPlay8AddressGetUrlA = HRESULT(STDMETHODCALLTYPE*)(void* self, char* url, DWORD* chars);
constexpr size_t kDirectPlay8InitializeSlot = 3;
constexpr size_t kDirectPlay8ClientConnectSlot = 7;
constexpr size_t kDirectPlay8AddressGetUrlASlot = 10;
constexpr DWORD kDpnMsgConnectComplete = 0xFFFF0005;
constexpr DWORD kDpnMsgCreatePlayer = 0xFFFF0007;
constexpr DWORD kDpnMsgDestroyPlayer = 0xFFFF0009;
constexpr DWORD kDpnMsgIndicateConnect = 0xFFFF000E;
constexpr DWORD kDpnMsgIndicatedConnectAborted = 0xFFFF000F;
constexpr DWORD kDpnMsgTerminateSession = 0xFFFF0016;
const GUID kClsidDirectPlay8Client = {
    0x743f1dc6, 0x5aba, 0x429f, {0x8b, 0xdf, 0xc5, 0x4d, 0x03, 0x25, 0x3d, 0xc2}};

FnDirectPlay8Initialize g_RealServerInitialize = nullptr;
FnDirectPlay8Initialize g_RealClientInitialize = nullptr;
FnDirectPlay8ClientConnect g_RealClientConnect = nullptr;
SRWLOCK g_DpnHandlerLock = SRWLOCK_INIT;
std::vector<std::pair<void*, FnDpnMessageHandler>> g_DpnHandlers;

void ReplaceVtableSlot(void* object, size_t slot, void* replacement, void** original);

std::string DirectPlayAddressUrl(void* address) {
    if (address == nullptr) {
        return "";
    }
    char url[512] = {};
    DWORD chars = sizeof(url);
    const auto getUrl = reinterpret_cast<FnDirectPlay8AddressGetUrlA>(
        (*static_cast<void***>(address))[kDirectPlay8AddressGetUrlASlot]);
    return SUCCEEDED(getUrl(address, url, &chars)) ? std::string(url) : std::string("?");
}

void CountGameEvent(const std::string& name);

// Logs the session-level DirectPlay messages as `dplay_message` and counts each under
// `dplay.<kind>` for wait_event. The answers to the client's host enumeration reach a handler the
// probe does not wrap; HookOnAddHost counts them.
HRESULT WINAPI HookDpnMessageHandler(void* context, DWORD type, void* message) {
    FnDpnMessageHandler original = nullptr;
    AcquireSRWLockShared(&g_DpnHandlerLock);
    for (const auto& entry : g_DpnHandlers) {
        if (entry.first == context) {
            original = entry.second;
        }
    }
    ReleaseSRWLockShared(&g_DpnHandlerLock);
    const HRESULT result = original != nullptr ? original(context, type, message) : E_FAIL;
    const auto* words = static_cast<const DWORD*>(message);
    char msg[640];
    msg[0] = '\0';
    const char* kind = nullptr;
    switch (type) {
    case kDpnMsgConnectComplete:
        kind = "connect_complete";
        std::snprintf(msg, sizeof(msg), "\"event\":\"dplay_message\",\"kind\":\"connect_complete\",\"hr\":\"0x%08lX\"",
                      static_cast<unsigned long>(words[3]));
        break;
    case kDpnMsgTerminateSession:
        kind = "terminate_session";
        std::snprintf(msg, sizeof(msg), "\"event\":\"dplay_message\",\"kind\":\"terminate_session\",\"hr\":\"0x%08lX\"",
                      static_cast<unsigned long>(words[1]));
        break;
    case kDpnMsgCreatePlayer:
        kind = "create_player";
        std::snprintf(msg, sizeof(msg), "\"event\":\"dplay_message\",\"kind\":\"create_player\",\"player\":\"0x%08lX\"",
                      static_cast<unsigned long>(words[1]));
        break;
    case kDpnMsgDestroyPlayer:
        kind = "destroy_player";
        std::snprintf(msg, sizeof(msg),
                      "\"event\":\"dplay_message\",\"kind\":\"destroy_player\",\"player\":\"0x%08lX\",\"reason\":%lu",
                      static_cast<unsigned long>(words[1]), static_cast<unsigned long>(words[3]));
        break;
    case kDpnMsgIndicateConnect:
        kind = "indicate_connect";
        std::snprintf(msg, sizeof(msg),
                      "\"event\":\"dplay_message\",\"kind\":\"indicate_connect\",\"player_address\":\"%s\","
                      "\"answer\":\"0x%08lX\"",
                      JsonEscape(DirectPlayAddressUrl(reinterpret_cast<void*>(static_cast<uintptr_t>(words[7]))))
                          .c_str(),
                      static_cast<unsigned long>(result));
        break;
    case kDpnMsgIndicatedConnectAborted:
        kind = "indicated_connect_aborted";
        std::snprintf(msg, sizeof(msg), "\"event\":\"dplay_message\",\"kind\":\"indicated_connect_aborted\"");
        break;
    default:
        break;
    }
    if (kind != nullptr) {
        WriteLogLine(msg);
        CountGameEvent(std::string("dplay.") + kind);
    }
    return result;
}

HRESULT DirectPlayInitialize(FnDirectPlay8Initialize real, void* self, void* context,
                             FnDpnMessageHandler handler, DWORD flags) {
    if (handler == nullptr) {
        return real(self, context, handler, flags);
    }
    AcquireSRWLockExclusive(&g_DpnHandlerLock);
    g_DpnHandlers.emplace_back(context, handler);
    ReleaseSRWLockExclusive(&g_DpnHandlerLock);
    return real(self, context, &HookDpnMessageHandler, flags);
}

HRESULT STDMETHODCALLTYPE HookServerInitialize(void* self, void* context, FnDpnMessageHandler handler, DWORD flags) {
    return DirectPlayInitialize(g_RealServerInitialize, self, context, handler, flags);
}

HRESULT STDMETHODCALLTYPE HookClientInitialize(void* self, void* context, FnDpnMessageHandler handler, DWORD flags) {
    return DirectPlayInitialize(g_RealClientInitialize, self, context, handler, flags);
}

HRESULT STDMETHODCALLTYPE HookClientConnect(void* self, const void* appDesc, void* host, void* device,
                                            const void* security, const void* credentials,
                                            const void* userData, DWORD userDataSize, void* asyncContext,
                                            DWORD* asyncHandle, DWORD flags) {
    const HRESULT hr = g_RealClientConnect(self, appDesc, host, device, security, credentials, userData,
                                           userDataSize, asyncContext, asyncHandle, flags);
    char result[16];
    std::snprintf(result, sizeof(result), "0x%08lX", static_cast<unsigned long>(hr));
    WriteLogLine("\"event\":\"dplay_connect\",\"host\":\"" + JsonEscape(DirectPlayAddressUrl(host)) +
                 "\",\"device\":\"" + JsonEscape(DirectPlayAddressUrl(device)) + "\",\"hr\":\"" + result + "\"");
    return hr;
}

HRESULT WINAPI HookCoCreateInstance(REFCLSID clsid, LPUNKNOWN outer, DWORD context, REFIID iid,
                                    LPVOID* object) {
    const HRESULT hr = g_RealCoCreateInstance(clsid, outer, context, iid, object);
    if (FAILED(hr) || object == nullptr || *object == nullptr) {
        return hr;
    }
    if (IsEqualCLSID(clsid, kClsidDirectPlay8Server)) {
        PatchDirectPlay8ServerHost(*object);
        if (!g_ProbeRole.empty()) {
            ReplaceVtableSlot(*object, kDirectPlay8InitializeSlot, reinterpret_cast<void*>(&HookServerInitialize),
                              reinterpret_cast<void**>(&g_RealServerInitialize));
        }
    } else if (IsEqualCLSID(clsid, kClsidDirectPlay8Client) && !g_ProbeRole.empty()) {
        ReplaceVtableSlot(*object, kDirectPlay8InitializeSlot, reinterpret_cast<void*>(&HookClientInitialize),
                          reinterpret_cast<void**>(&g_RealClientInitialize));
        ReplaceVtableSlot(*object, kDirectPlay8ClientConnectSlot, reinterpret_cast<void*>(&HookClientConnect),
                          reinterpret_cast<void**>(&g_RealClientConnect));
    }
    return hr;
}

void InstallDirectPlayHostHook() {
    PatchModuleIat(GetModuleHandleA("DALib.dll"), "ole32.dll", "CoCreateInstance",
                   reinterpret_cast<void*>(&HookCoCreateInstance),
                   reinterpret_cast<void**>(&g_RealCoCreateInstance));
}

// ---------------------------------------------------------------------------
// Multiplayer runs: user folders, virtual registry, server tick, packet trace
// ---------------------------------------------------------------------------
//
// User folders: with FL_PROBE_USER_DIR set, SHGetFolderPathA in the game modules answers
// CSIDL_PERSONAL, CSIDL_LOCAL_APPDATA and CSIDL_MYPICTURES with Documents, LocalAppData and
// Pictures under that folder, so the accounts (Accts\MultiPlayer), FLServer.cfg, PerfOptions.ini
// and the logs of the run stay out of the owner's folders.
//
// Virtual registry (multiplayer roles): the keys HKCU\Software\Microsoft\Microsoft Games\
// Freelancer (the client's multiplayer account) and HKCU\Software\Microsoft\FLServer (MFC's
// recent file list and settings of FLServer.exe) and everything below them live in memory.
// RegOpenKeyA, RegOpenKeyExA, RegCreateKeyExA, RegQueryValueExA, RegSetValueExA, RegDeleteKeyA,
// RegDeleteValueA and RegCloseKey of the game modules (and of mfc140.dll in the server) serve
// these trees; other keys pass through. A key opened through the real functions below HKCU keeps
// its path, so a virtual key opened relative to it (MFC opens Software, then Microsoft, then
// FLServer) is found. The Freelancer tree starts with the multiplayer account of
// FL_PROBE_MP_ACCOUNT ("<MPAccountName>,<MPAccountNameSig>"); each write is logged as
// `registry_write`.

constexpr int kCsidlPersonal = 0x0005;
constexpr int kCsidlLocalAppData = 0x001c;
constexpr int kCsidlMyPictures = 0x0027;
constexpr int kCsidlFolderMask = 0x00ff;

std::string g_UserDirRoot;
using FnSHGetFolderPathA = HRESULT(WINAPI*)(HWND, int, HANDLE, DWORD, LPSTR);
FnSHGetFolderPathA g_RealSHGetFolderPathA = nullptr;

HRESULT WINAPI HookSHGetFolderPathA(HWND owner, int folder, HANDLE token, DWORD flags, LPSTR path) {
    const int id = folder & kCsidlFolderMask;
    const char* leaf = id == kCsidlPersonal       ? "Documents"
                       : id == kCsidlLocalAppData ? "LocalAppData"
                       : id == kCsidlMyPictures   ? "Pictures"
                                                  : nullptr;
    if (leaf == nullptr || path == nullptr) {
        return g_RealSHGetFolderPathA(owner, folder, token, flags, path);
    }
    const std::string dir = JoinPath(g_UserDirRoot, leaf);
    CreateDirectoryA(g_UserDirRoot.c_str(), nullptr);
    CreateDirectoryA(dir.c_str(), nullptr);
    if (dir.size() >= MAX_PATH) {
        return E_FAIL;
    }
    std::memcpy(path, dir.c_str(), dir.size() + 1);
    return S_OK;
}

struct VirtualRegistryValue {
    DWORD type;
    std::vector<BYTE> data;
};

const char kFreelancerRegistryRoot[] = "hkcu\\software\\microsoft\\microsoft games\\freelancer";
const char* const kVirtualRegistryRoots[] = {kFreelancerRegistryRoot, "hkcu\\software\\microsoft\\flserver"};
bool g_VirtualRegistry = false;
SRWLOCK g_RegistryLock = SRWLOCK_INIT;
std::map<std::string, std::map<std::string, VirtualRegistryValue>> g_VirtualKeys;
std::map<HKEY, std::string> g_VirtualHandles;
// Real keys below HKCU opened through the hooks, with their paths.
std::map<HKEY, std::string> g_RealKeyPaths;
uintptr_t g_NextVirtualHandle = 0x5F100000;

using FnRegOpenKeyA = LSTATUS(WINAPI*)(HKEY, LPCSTR, PHKEY);
using FnRegOpenKeyExA = LSTATUS(WINAPI*)(HKEY, LPCSTR, DWORD, REGSAM, PHKEY);
using FnRegCreateKeyExA = LSTATUS(WINAPI*)(HKEY, LPCSTR, DWORD, LPSTR, DWORD, REGSAM,
                                           const LPSECURITY_ATTRIBUTES, PHKEY, LPDWORD);
using FnRegQueryValueExA = LSTATUS(WINAPI*)(HKEY, LPCSTR, LPDWORD, LPDWORD, LPBYTE, LPDWORD);
using FnRegSetValueExA = LSTATUS(WINAPI*)(HKEY, LPCSTR, DWORD, DWORD, const BYTE*, DWORD);
using FnRegDeleteKeyA = LSTATUS(WINAPI*)(HKEY, LPCSTR);
using FnRegDeleteValueA = LSTATUS(WINAPI*)(HKEY, LPCSTR);
using FnRegCloseKey = LSTATUS(WINAPI*)(HKEY);
FnRegOpenKeyA g_RealRegOpenKeyA = nullptr;
FnRegOpenKeyExA g_RealRegOpenKeyExA = nullptr;
FnRegCreateKeyExA g_RealRegCreateKeyExA = nullptr;
FnRegQueryValueExA g_RealRegQueryValueExA = nullptr;
FnRegSetValueExA g_RealRegSetValueExA = nullptr;
FnRegDeleteKeyA g_RealRegDeleteKeyA = nullptr;
FnRegDeleteValueA g_RealRegDeleteValueA = nullptr;
FnRegCloseKey g_RealRegCloseKey = nullptr;

std::string NormalizeKeyPath(const char* text) {
    std::string out;
    for (const char* p = text; p != nullptr && *p != '\0'; ++p) {
        const char c = *p == '/' ? '\\' : static_cast<char>(std::tolower(static_cast<unsigned char>(*p)));
        if (c == '\\' && (out.empty() || out.back() == '\\')) {
            continue;
        }
        out.push_back(c);
    }
    while (!out.empty() && out.back() == '\\') {
        out.pop_back();
    }
    return out;
}

// The path of base + subKey ("hkcu\..."; empty when base is neither HKCU nor a key the hooks
// know), and whether it lies in a virtual tree. Called with g_RegistryLock held.
bool VirtualKeyPath(HKEY base, const char* subKey, std::string& path) {
    path.clear();
    if (base == HKEY_CURRENT_USER) {
        path = "hkcu";
    } else if (const auto handle = g_VirtualHandles.find(base); handle != g_VirtualHandles.end()) {
        path = handle->second;
    } else if (const auto real = g_RealKeyPaths.find(base); real != g_RealKeyPaths.end()) {
        path = real->second;
    } else {
        return false;
    }
    const std::string relative = NormalizeKeyPath(subKey);
    if (!relative.empty()) {
        path += "\\" + relative;
    }
    for (const char* root : kVirtualRegistryRoots) {
        const size_t rootLength = std::strlen(root);
        if (path.compare(0, rootLength, root) == 0 && (path.size() == rootLength || path[rootLength] == '\\')) {
            return true;
        }
    }
    return false;
}

// Keeps the path of a real key opened below HKCU.
void NoteRealKey(const std::string& path, LSTATUS status, PHKEY result) {
    if (status != ERROR_SUCCESS || path.empty() || result == nullptr || *result == nullptr) {
        return;
    }
    AcquireSRWLockExclusive(&g_RegistryLock);
    g_RealKeyPaths[*result] = path;
    ReleaseSRWLockExclusive(&g_RegistryLock);
}

bool VirtualKeyExists(const std::string& path) {
    for (const auto& key : g_VirtualKeys) {
        if (key.first == path || key.first.compare(0, path.size() + 1, path + "\\") == 0) {
            return true;
        }
    }
    return false;
}

HKEY NewVirtualHandle(const std::string& path) {
    const HKEY handle = reinterpret_cast<HKEY>(g_NextVirtualHandle);
    g_NextVirtualHandle += 4;
    g_VirtualHandles[handle] = path;
    return handle;
}

// Open (create = false) or create a key of a virtual tree; -1 when the key is not in one (path
// then holds its path for NoteRealKey, or is empty).
LSTATUS OpenVirtualKey(HKEY base, const char* subKey, bool create, PHKEY result, LPDWORD disposition,
                       std::string& path) {
    AcquireSRWLockExclusive(&g_RegistryLock);
    LSTATUS status = -1;
    if (VirtualKeyPath(base, subKey, path)) {
        const bool exists = VirtualKeyExists(path);
        if (!exists && !create) {
            status = ERROR_FILE_NOT_FOUND;
        } else {
            g_VirtualKeys[path];
            if (disposition != nullptr) {
                *disposition = exists ? REG_OPENED_EXISTING_KEY : REG_CREATED_NEW_KEY;
            }
            *result = NewVirtualHandle(path);
            status = ERROR_SUCCESS;
        }
    }
    ReleaseSRWLockExclusive(&g_RegistryLock);
    return status;
}

LSTATUS WINAPI HookRegOpenKeyA(HKEY base, LPCSTR subKey, PHKEY result) {
    std::string path;
    LSTATUS status = result != nullptr ? OpenVirtualKey(base, subKey, false, result, nullptr, path) : -1;
    if (status == -1) {
        status = g_RealRegOpenKeyA(base, subKey, result);
        NoteRealKey(path, status, result);
    }
    return status;
}

LSTATUS WINAPI HookRegOpenKeyExA(HKEY base, LPCSTR subKey, DWORD options, REGSAM access, PHKEY result) {
    std::string path;
    LSTATUS status = result != nullptr ? OpenVirtualKey(base, subKey, false, result, nullptr, path) : -1;
    if (status == -1) {
        status = g_RealRegOpenKeyExA(base, subKey, options, access, result);
        NoteRealKey(path, status, result);
    }
    return status;
}

LSTATUS WINAPI HookRegCreateKeyExA(HKEY base, LPCSTR subKey, DWORD reserved, LPSTR keyClass,
                                   DWORD options, REGSAM access, const LPSECURITY_ATTRIBUTES security,
                                   PHKEY result, LPDWORD disposition) {
    std::string path;
    LSTATUS status = result != nullptr ? OpenVirtualKey(base, subKey, true, result, disposition, path) : -1;
    if (status == -1) {
        status = g_RealRegCreateKeyExA(base, subKey, reserved, keyClass, options, access, security,
                                       result, disposition);
        NoteRealKey(path, status, result);
    }
    return status;
}

LSTATUS WINAPI HookRegQueryValueExA(HKEY key, LPCSTR name, LPDWORD reserved, LPDWORD type, LPBYTE data,
                                    LPDWORD size) {
    AcquireSRWLockShared(&g_RegistryLock);
    const auto handle = g_VirtualHandles.find(key);
    if (handle == g_VirtualHandles.end()) {
        ReleaseSRWLockShared(&g_RegistryLock);
        return g_RealRegQueryValueExA(key, name, reserved, type, data, size);
    }
    LSTATUS status = ERROR_FILE_NOT_FOUND;
    const auto values = g_VirtualKeys.find(handle->second);
    if (values != g_VirtualKeys.end()) {
        const auto value = values->second.find(ToLower(name != nullptr ? name : ""));
        if (value != values->second.end()) {
            std::vector<BYTE> bytes = value->second.data;
            const bool text = value->second.type == REG_SZ || value->second.type == REG_EXPAND_SZ;
            if (text && (bytes.empty() || bytes.back() != 0)) {
                bytes.push_back(0);
            }
            if (type != nullptr) {
                *type = value->second.type;
            }
            status = ERROR_SUCCESS;
            if (size != nullptr) {
                if (data != nullptr && *size < bytes.size()) {
                    status = ERROR_MORE_DATA;
                } else if (data != nullptr && !bytes.empty()) {
                    std::memcpy(data, bytes.data(), bytes.size());
                }
                *size = static_cast<DWORD>(bytes.size());
            }
        }
    }
    ReleaseSRWLockShared(&g_RegistryLock);
    return status;
}

LSTATUS WINAPI HookRegSetValueExA(HKEY key, LPCSTR name, DWORD reserved, DWORD type, const BYTE* data,
                                  DWORD size) {
    AcquireSRWLockExclusive(&g_RegistryLock);
    const auto handle = g_VirtualHandles.find(key);
    if (handle == g_VirtualHandles.end()) {
        ReleaseSRWLockExclusive(&g_RegistryLock);
        return g_RealRegSetValueExA(key, name, reserved, type, data, size);
    }
    const std::string path = handle->second;
    VirtualRegistryValue& value = g_VirtualKeys[path][ToLower(name != nullptr ? name : "")];
    value.type = type;
    value.data.assign(data, data + (data != nullptr ? size : 0));
    ReleaseSRWLockExclusive(&g_RegistryLock);
    WriteLogLine("\"event\":\"registry_write\",\"key\":\"" + JsonEscape(path) + "\",\"value\":\"" +
                 JsonEscape(name != nullptr ? name : "") + "\",\"type\":" + std::to_string(type) +
                 ",\"size\":" + std::to_string(size));
    return ERROR_SUCCESS;
}

LSTATUS WINAPI HookRegDeleteKeyA(HKEY base, LPCSTR subKey) {
    AcquireSRWLockExclusive(&g_RegistryLock);
    std::string path;
    if (!VirtualKeyPath(base, subKey, path)) {
        ReleaseSRWLockExclusive(&g_RegistryLock);
        return g_RealRegDeleteKeyA(base, subKey);
    }
    const LSTATUS status = g_VirtualKeys.erase(path) != 0 ? ERROR_SUCCESS : ERROR_FILE_NOT_FOUND;
    ReleaseSRWLockExclusive(&g_RegistryLock);
    WriteLogLine("\"event\":\"registry_write\",\"key\":\"" + JsonEscape(path) + "\",\"deleted\":true");
    return status;
}

LSTATUS WINAPI HookRegDeleteValueA(HKEY key, LPCSTR name) {
    AcquireSRWLockExclusive(&g_RegistryLock);
    const auto handle = g_VirtualHandles.find(key);
    if (handle == g_VirtualHandles.end()) {
        ReleaseSRWLockExclusive(&g_RegistryLock);
        return g_RealRegDeleteValueA(key, name);
    }
    const LSTATUS status = g_VirtualKeys[handle->second].erase(ToLower(name != nullptr ? name : "")) != 0
                               ? ERROR_SUCCESS
                               : ERROR_FILE_NOT_FOUND;
    ReleaseSRWLockExclusive(&g_RegistryLock);
    return status;
}

LSTATUS WINAPI HookRegCloseKey(HKEY key) {
    AcquireSRWLockExclusive(&g_RegistryLock);
    const bool isVirtual = g_VirtualHandles.erase(key) != 0;
    g_RealKeyPaths.erase(key);
    ReleaseSRWLockExclusive(&g_RegistryLock);
    return isVirtual ? ERROR_SUCCESS : g_RealRegCloseKey(key);
}

// Seeds the Freelancer tree with the account of FL_PROBE_MP_ACCOUNT.
void StartVirtualRegistry() {
    g_VirtualRegistry = true;
    const std::string account = GetEnvString("FL_PROBE_MP_ACCOUNT");
    const size_t comma = account.find(',');
    const std::string key = std::string(kFreelancerRegistryRoot) + "\\1.0";
    auto& values = g_VirtualKeys[key];
    if (comma != std::string::npos) {
        const std::string name = account.substr(0, comma);
        const std::string signature = account.substr(comma + 1);
        values["mpaccountname"] = {REG_SZ, std::vector<BYTE>(name.begin(), name.end())};
        values["mpaccountnamesig"] = {REG_SZ, std::vector<BYTE>(signature.begin(), signature.end())};
    }
    WriteLogLine("\"event\":\"virtual_registry\",\"key\":\"" + JsonEscape(key) + "\",\"account\":\"" +
                 JsonEscape(account.substr(0, comma)) + "\"");
}

void PatchRegistryImports(HMODULE mod) {
    PatchModuleIat(mod, nullptr, "RegOpenKeyA", reinterpret_cast<void*>(&HookRegOpenKeyA),
                   reinterpret_cast<void**>(&g_RealRegOpenKeyA));
    PatchModuleIat(mod, nullptr, "RegOpenKeyExA", reinterpret_cast<void*>(&HookRegOpenKeyExA),
                   reinterpret_cast<void**>(&g_RealRegOpenKeyExA));
    PatchModuleIat(mod, nullptr, "RegCreateKeyExA", reinterpret_cast<void*>(&HookRegCreateKeyExA),
                   reinterpret_cast<void**>(&g_RealRegCreateKeyExA));
    PatchModuleIat(mod, nullptr, "RegQueryValueExA", reinterpret_cast<void*>(&HookRegQueryValueExA),
                   reinterpret_cast<void**>(&g_RealRegQueryValueExA));
    PatchModuleIat(mod, nullptr, "RegSetValueExA", reinterpret_cast<void*>(&HookRegSetValueExA),
                   reinterpret_cast<void**>(&g_RealRegSetValueExA));
    PatchModuleIat(mod, nullptr, "RegDeleteKeyA", reinterpret_cast<void*>(&HookRegDeleteKeyA),
                   reinterpret_cast<void**>(&g_RealRegDeleteKeyA));
    PatchModuleIat(mod, nullptr, "RegDeleteValueA", reinterpret_cast<void*>(&HookRegDeleteValueA),
                   reinterpret_cast<void**>(&g_RealRegDeleteValueA));
    PatchModuleIat(mod, nullptr, "RegCloseKey", reinterpret_cast<void*>(&HookRegCloseKey),
                   reinterpret_cast<void**>(&g_RealRegCloseKey));
}

// Packet trace: the remote DLLs encode each packet into a buffer that starts with its 16-bit
// id and hand it to DALib.dll: the client through CDPClient::Send (imported by
// remoteserver.dll), the server through CDPClientProxy::Send (imported by RemoteClient.dll, once
// per receiving client). Each call becomes a `packet` trace line with the side that sent it,
// the receiving client's number in order of appearance (server side), the id, the size and an
// FNV-1a hash of the bytes. DALib combines and compresses the buffers afterwards.
using FnDpClientSend = bool(__fastcall*)(void* self, void* unused, unsigned char* data, unsigned long size);
using FnDpProxySend = bool(__fastcall*)(void* self, void* unused, void* data, unsigned long size);
FnDpClientSend g_RealDpClientSend = nullptr;
FnDpProxySend g_RealDpProxySend = nullptr;
SRWLOCK g_PacketLock = SRWLOCK_INIT;
std::vector<void*> g_PacketReceivers;
volatile LONG g_PacketCount = 0;

void WriteTraceLine(const std::string& body);

uint32_t Fnv1a(const unsigned char* data, unsigned long size) {
    uint32_t hash = 2166136261u;
    for (unsigned long i = 0; i < size; ++i) {
        hash = (hash ^ data[i]) * 16777619u;
    }
    return hash;
}

void TracePacket(const char* side, int receiver, const void* data, unsigned long size) {
    InterlockedIncrement(&g_PacketCount);
    const auto* bytes = static_cast<const unsigned char*>(data);
    const unsigned int id = (bytes != nullptr && size >= 2) ? static_cast<unsigned int>(bytes[0] | (bytes[1] << 8)) : 0u;
    char body[160];
    std::snprintf(body, sizeof(body),
                  "\"event\":\"packet\",\"side\":\"%s\",\"to\":%d,\"id\":%u,\"size\":%lu,\"hash\":\"%08x\"",
                  side, receiver, id, size, bytes != nullptr ? Fnv1a(bytes, size) : 0u);
    WriteTraceLine(body);
}

bool __fastcall HookDpClientSend(void* self, void* unused, unsigned char* data, unsigned long size) {
    TracePacket("client", 0, data, size);
    return g_RealDpClientSend(self, unused, data, size);
}

bool __fastcall HookDpProxySend(void* self, void* unused, void* data, unsigned long size) {
    AcquireSRWLockExclusive(&g_PacketLock);
    auto known = std::find(g_PacketReceivers.begin(), g_PacketReceivers.end(), self);
    if (known == g_PacketReceivers.end()) {
        g_PacketReceivers.push_back(self);
        known = g_PacketReceivers.end() - 1;
    }
    const int receiver = static_cast<int>(known - g_PacketReceivers.begin()) + 1;
    ReleaseSRWLockExclusive(&g_PacketLock);
    TracePacket("server", receiver, data, size);
    return g_RealDpProxySend(self, unused, data, size);
}

// Server tick (server role): FLServer.exe's server thread calls GiveClientRunPermission
// (Common.dll) once per server frame; the hook counts the frame and runs the trace there.
using FnGiveClientRunPermission = void(__cdecl*)();
FnGiveClientRunPermission g_RealGiveClientRunPermission = nullptr;
void ServerTick();

void __cdecl HookGiveClientRunPermission() {
    ServerTick();
    g_RealGiveClientRunPermission();
}

// run_permission_wait = false: the wait for the other process's frame is left out.
void __cdecl SkipRunPermissionWait() {}

void PatchRunPermissionWait(HMODULE mod, const char* procName) {
    if (g_Config.runPermissionWait) {
        return;
    }
    void* original = nullptr;
    const bool ok = PatchModuleIat(mod, "Common.dll", procName, reinterpret_cast<void*>(&SkipRunPermissionWait),
                                   &original);
    WriteLogLine(std::string("\"event\":\"run_permission_wait_skipped\",\"proc\":\"") + procName + "\",\"ok\":" +
                 (ok ? "true" : "false"));
}

// The imports of a game module that multiplayer runs replace.
void PatchMultiplayerImports(HMODULE mod, const std::string& nameLower) {
    if (!g_UserDirRoot.empty()) {
        PatchModuleIat(mod, nullptr, "SHGetFolderPathA", reinterpret_cast<void*>(&HookSHGetFolderPathA),
                       reinterpret_cast<void**>(&g_RealSHGetFolderPathA));
    }
    if (g_VirtualRegistry) {
        PatchRegistryImports(mod);
    }
    if (nameLower == "remoteserver.dll") {
        const bool ok = PatchModuleIat(mod, "DALib.dll", "?Send@CDPClient@@QAE_NPAEK@Z",
                                       reinterpret_cast<void*>(&HookDpClientSend),
                                       reinterpret_cast<void**>(&g_RealDpClientSend));
        WriteLogLine(std::string("\"event\":\"packet_hook\",\"module\":\"remoteserver.dll\",\"ok\":") +
                     (ok ? "true" : "false"));
        PatchRunPermissionWait(mod, "?WaitForClientRunPermission@@YAXXZ");
    } else if (nameLower == "remoteclient.dll") {
        const bool ok = PatchModuleIat(mod, "DALib.dll", "?Send@CDPClientProxy@@QAE_NPAXK@Z",
                                       reinterpret_cast<void*>(&HookDpProxySend),
                                       reinterpret_cast<void**>(&g_RealDpProxySend));
        WriteLogLine(std::string("\"event\":\"packet_hook\",\"module\":\"remoteclient.dll\",\"ok\":") +
                     (ok ? "true" : "false"));
    } else if (nameLower == "flserver.exe" && g_ProbeRole == "server") {
        PatchModuleIat(mod, "Common.dll", "?GiveClientRunPermission@@YAXXZ",
                       reinterpret_cast<void*>(&HookGiveClientRunPermission),
                       reinterpret_cast<void**>(&g_RealGiveClientRunPermission));
        PatchRunPermissionWait(mod, "?WaitForServerRunPermission@@YAXXZ");
    }
}

// ---------------------------------------------------------------------------
// Repeatable runs: virtual clock, fixed seed, rand counter
// ---------------------------------------------------------------------------
//
// With virtual_clock = <fps>, every module of the game folder (the staged bin/, without
// fl_probe.dll) reads QueryPerformanceCounter, GetTickCount and timeGetTime from one virtual
// clock. It advances by 1 / fps seconds per SwapBuffers call and by the requested time when the
// game thread calls Sleep, and stands still otherwise, so a frame always lasts one step and a
// loading pause lasts none. Timing::Delta (Common.dll) falls back to GetTickCount when it and
// QueryPerformanceCounter disagree by more than 50 ms, so both come from the same tick count.
// The clock starts at fixed values far above a real QueryPerformanceCounter reading, so a Delta
// started before its module was patched never sees time run backwards.
//
// srand in freelancer.exe and Server.dll (both seed with timeGetTime) gets the scenario's seed;
// Content.dll's srand (random missions, which seed from their own saved value) is left alone.
// rand is counted in every game module; the count goes into each trace `state` sample.

constexpr double kVirtualQpcBaseSeconds = 8.0e6;  // about 93 days of uptime
constexpr DWORD kVirtualTickBase = 0x40000000u;

using FnQueryPerformanceCounter = BOOL(WINAPI*)(LARGE_INTEGER* counter);
using FnGetTickCount = DWORD(WINAPI*)();
using FnTimeGetTime = DWORD(WINAPI*)();
using FnSleep = void(WINAPI*)(DWORD ms);
using FnSrand = void(__cdecl*)(unsigned int seed);
using FnRand = int(__cdecl*)();
using FnLoadLibraryA = HMODULE(WINAPI*)(LPCSTR name);
using FnLoadLibraryExA = HMODULE(WINAPI*)(LPCSTR name, HANDLE file, DWORD flags);

bool g_VirtualClock = false;
LONGLONG g_QpcFrequency = 10000000;
LONGLONG g_VirtualQpcBase = 0;
LONGLONG g_VirtualStepTicks = 0;
// Ticks since the clock started; written by the game thread, read by every thread.
volatile LONGLONG g_VirtualTicks = 0;
DWORD g_GameThreadId = 0;
int g_VirtualSleepCalls = 0;
volatile LONG g_RandCalls = 0;

FnQueryPerformanceCounter g_OrigQueryPerformanceCounter = nullptr;
FnGetTickCount g_OrigGetTickCount = nullptr;
FnTimeGetTime g_OrigTimeGetTime = nullptr;
FnSleep g_OrigSleep = nullptr;
FnSrand g_OrigSrand = nullptr;
FnRand g_OrigRand = nullptr;
FnLoadLibraryA g_OrigLoadLibraryA = nullptr;
FnLoadLibraryExA g_OrigLoadLibraryExA = nullptr;

LONGLONG VirtualTicksNow() {
    return InterlockedCompareExchange64(&g_VirtualTicks, 0, 0);
}

void AdvanceVirtualClock(LONGLONG ticks) {
    InterlockedExchange64(&g_VirtualTicks, VirtualTicksNow() + ticks);
}

// Seconds since the clock started: virtual with the virtual clock, real otherwise.
double GameClockSeconds() {
    if (g_VirtualClock) {
        return static_cast<double>(VirtualTicksNow()) / static_cast<double>(g_QpcFrequency);
    }
    return static_cast<double>(GetTickCount64() - g_AttachTickMs) / 1000.0;
}

// Milliseconds for the step machine and the trace interval (virtual or real).
ULONGLONG ProbeClockMs() {
    if (g_VirtualClock) {
        return static_cast<ULONGLONG>(VirtualTicksNow() * 1000 / g_QpcFrequency);
    }
    return GetTickCount64();
}

DWORD VirtualTickCount() {
    return kVirtualTickBase + static_cast<DWORD>(VirtualTicksNow() * 1000 / g_QpcFrequency);
}

BOOL WINAPI HookQueryPerformanceCounter(LARGE_INTEGER* counter) {
    if (!counter) {
        return FALSE;
    }
    counter->QuadPart = g_VirtualQpcBase + VirtualTicksNow();
    return TRUE;
}

DWORD WINAPI HookGetTickCount() {
    return VirtualTickCount();
}

DWORD WINAPI HookTimeGetTime() {
    return VirtualTickCount();
}

void WINAPI HookSleep(DWORD ms) {
    if (GetCurrentThreadId() == g_GameThreadId && ms != 0 && ms != INFINITE) {
        AdvanceVirtualClock(static_cast<LONGLONG>(ms) * g_QpcFrequency / 1000);
        ++g_VirtualSleepCalls;
    }
    g_OrigSleep(ms);
}

std::string ModuleNameOfAddress(const void* address) {
    HMODULE mod = nullptr;
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            static_cast<LPCSTR>(address), &mod)) {
        return "";
    }
    char path[MAX_PATH] = {};
    const DWORD len = GetModuleFileNameA(mod, path, MAX_PATH);
    const std::string full(path, len);
    const size_t slash = full.find_last_of("\\/");
    return slash == std::string::npos ? full : full.substr(slash + 1);
}

void WriteTraceLine(const std::string& body);

void __cdecl HookSrand(unsigned int seed) {
    const unsigned int applied = g_Config.seedFixed ? g_Config.seed : seed;
    const std::string module = ModuleNameOfAddress(_ReturnAddress());
    char msg[256];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"srand\",\"frame\":%d,\"module\":\"%s\",\"requested\":%u,\"applied\":%u",
                  g_TotalFrames, JsonEscape(module).c_str(), seed, applied);
    WriteLogLine(msg);
    std::snprintf(msg, sizeof(msg), "\"event\":\"srand\",\"module\":\"%s\",\"seed\":%u",
                  JsonEscape(module).c_str(), applied);
    WriteTraceLine(msg);
    g_OrigSrand(applied);
}

int __cdecl HookRand() {
    InterlockedIncrement(&g_RandCalls);
    return g_OrigRand();
}

// Every module of the process seen so far (handle and lower-case path); the ones from the game
// folder are patched once each.
std::vector<std::pair<HMODULE, std::string>> g_SeenModules;
std::string g_GameDirLower;

std::string ModulePathLower(HMODULE mod) {
    char path[MAX_PATH] = {};
    const DWORD len = GetModuleFileNameA(mod, path, MAX_PATH);
    return ToLower(std::string(path, len));
}

// A module just loaded at the address of one freed earlier (the client frees rpclocal.dll and
// loads RemoteServer.dll in its place) is forgotten, so PatchGameModules patches it.
void ForgetReusedModule(HMODULE mod) {
    if (mod == nullptr) {
        return;
    }
    for (auto it = g_SeenModules.begin(); it != g_SeenModules.end(); ++it) {
        if (it->first == mod) {
            if (it->second != ModulePathLower(mod)) {
                g_SeenModules.erase(it);
            }
            return;
        }
    }
}

HMODULE WINAPI HookLoadLibraryA(LPCSTR name);
HMODULE WINAPI HookLoadLibraryExA(LPCSTR name, HANDLE file, DWORD flags);
void InstallContentHooks();
void PatchInputIatOnModule(HMODULE mod);


void PatchGameModule(HMODULE mod, const std::string& nameLower) {
    WriteLogLine("\"event\":\"game_module\",\"name\":\"" + JsonEscape(nameLower) + "\",\"frame\":" +
                 std::to_string(g_TotalFrames));
    // The input hooks (virtual input, isolation) in every module of the game folder.
    if (g_VirtualInputActive) {
        PatchInputIatOnModule(mod);
    }
    PatchModuleIat(mod, "KERNEL32.dll", "LoadLibraryA", reinterpret_cast<void*>(&HookLoadLibraryA),
                   reinterpret_cast<void**>(&g_OrigLoadLibraryA));
    PatchModuleIat(mod, "KERNEL32.dll", "LoadLibraryExA",
                   reinterpret_cast<void*>(&HookLoadLibraryExA),
                   reinterpret_cast<void**>(&g_OrigLoadLibraryExA));
    if (g_VirtualClock) {
        PatchModuleIat(mod, nullptr, "QueryPerformanceCounter",
                       reinterpret_cast<void*>(&HookQueryPerformanceCounter),
                       reinterpret_cast<void**>(&g_OrigQueryPerformanceCounter));
        PatchModuleIat(mod, nullptr, "GetTickCount", reinterpret_cast<void*>(&HookGetTickCount),
                       reinterpret_cast<void**>(&g_OrigGetTickCount));
        PatchModuleIat(mod, nullptr, "timeGetTime", reinterpret_cast<void*>(&HookTimeGetTime),
                       reinterpret_cast<void**>(&g_OrigTimeGetTime));
        PatchModuleIat(mod, nullptr, "Sleep", reinterpret_cast<void*>(&HookSleep),
                       reinterpret_cast<void**>(&g_OrigSleep));
    }
    if (g_Config.seedFixed && (nameLower == "freelancer.exe" || nameLower == "server.dll")) {
        PatchModuleIat(mod, nullptr, "srand", reinterpret_cast<void*>(&HookSrand),
                       reinterpret_cast<void**>(&g_OrigSrand));
    }
    if (g_Config.trace) {
        PatchModuleIat(mod, nullptr, "rand", reinterpret_cast<void*>(&HookRand),
                       reinterpret_cast<void**>(&g_OrigRand));
    }
    PatchMultiplayerImports(mod, nameLower);
}

// Patches the modules of the game folder that are new since the last call.
void PatchGameModules() {
    if (g_GameDirLower.empty()) {
        return;
    }
    HMODULE mods[512];
    DWORD needed = 0;
    if (!K32EnumProcessModules(GetCurrentProcess(), mods, sizeof(mods), &needed)) {
        return;
    }
    const DWORD count = (std::min)(needed / static_cast<DWORD>(sizeof(HMODULE)), 512ul);
    for (DWORD i = 0; i < count; ++i) {
        const HMODULE mod = mods[i];
        if (mod == g_SelfModule ||
            std::find_if(g_SeenModules.begin(), g_SeenModules.end(),
                         [mod](const std::pair<HMODULE, std::string>& seen) { return seen.first == mod; }) !=
                g_SeenModules.end()) {
            continue;
        }
        const std::string full = ModulePathLower(mod);
        g_SeenModules.emplace_back(mod, full);
        const size_t slash = full.find_last_of("\\/");
        if (slash == std::string::npos || full.substr(0, slash) != g_GameDirLower) {
            continue;
        }
        PatchGameModule(mod, full.substr(slash + 1));
    }
}

// Content.dll can be loaded and receive its first messages (the story mission start of a
// loaded save) within a single frame, and a module loaded later must read the virtual clock
// from its first call, so every game module's LoadLibraryA / LoadLibraryExA patches the new
// modules (and Content.dll's trace imports) before returning.
HMODULE WINAPI HookLoadLibraryA(LPCSTR name) {
    const HMODULE mod = g_OrigLoadLibraryA(name);
    ForgetReusedModule(mod);
    PatchGameModules();
    InstallContentHooks();
    return mod;
}

HMODULE WINAPI HookLoadLibraryExA(LPCSTR name, HANDLE file, DWORD flags) {
    const HMODULE mod = g_OrigLoadLibraryExA(name, file, flags);
    ForgetReusedModule(mod);
    PatchGameModules();
    InstallContentHooks();
    return mod;
}

void StartVirtualClock() {
    g_GameThreadId = GetCurrentThreadId();
    g_GameDirLower = ToLower(GetExeDir());
    LARGE_INTEGER freq = {};
    if (QueryPerformanceFrequency(&freq) && freq.QuadPart > 0) {
        g_QpcFrequency = freq.QuadPart;
    }
    if (g_Config.virtualClockFps > 0.0) {
        g_VirtualClock = true;
        g_VirtualQpcBase = static_cast<LONGLONG>(kVirtualQpcBaseSeconds) * g_QpcFrequency;
        g_VirtualStepTicks = static_cast<LONGLONG>(
            std::llround(static_cast<double>(g_QpcFrequency) / g_Config.virtualClockFps));
        nulld3d9::g_PacePresent = g_Config.virtualClockPaced;
    }
    char msg[256];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"virtual_clock\",\"enabled\":%s,\"fps\":%.3f,\"step_ticks\":%lld,\"qpc_frequency\":%lld,\"paced\":%s,\"seed_fixed\":%s,\"seed\":%u",
                  g_VirtualClock ? "true" : "false", g_Config.virtualClockFps, g_VirtualStepTicks,
                  g_QpcFrequency, g_Config.virtualClockPaced ? "true" : "false",
                  g_Config.seedFixed ? "true" : "false", g_Config.seed);
    WriteLogLine(msg);
    char header[320];
    std::snprintf(header, sizeof(header),
                  "\"event\":\"trace_start\",\"virtual_clock\":%.3f,\"seed\":%s,\"interval\":%.3f,\"radius\":%.1f",
                  g_VirtualClock ? g_Config.virtualClockFps : 0.0,
                  g_Config.seedFixed ? std::to_string(g_Config.seed).c_str() : "null",
                  g_Config.traceInterval, g_Config.traceRadius);
    WriteTraceLine(header);
    PatchGameModules();
}

// Real time between frames (SwapBuffers to SwapBuffers, after the pace's wait) and the game time
// they advanced, by whether the game window was the foreground window; logged as `frame_rate` at
// the quit. Stalls (frames longer than kPaceMaxSteps clock steps, as while a screen loads) are
// counted apart. Short frames: shorter than 0.95 of a clock step (pace = realtime only).
struct FrameRateStats {
    LONGLONG lastQpc = 0;
    LONGLONG ticks[2] = {};
    LONGLONG gameTicks[2] = {};
    int frames[2] = {};
    LONGLONG stallTicks = 0;
    int stalls = 0;
    int shortFrames = 0;
    int lateFrames = 0;
};
FrameRateStats g_FrameRate;
bool g_GameInForeground = false;

LONGLONG RealQpcNow() {
    LARGE_INTEGER now = {};
    QueryPerformanceCounter(&now);
    return now.QuadPart;
}

// The pace (virtual_clock_pace = realtime): no frame is shorter than one clock step of real time
// (the wait before the present), and a frame that took longer advances the game clock by the
// real time it took, at most kPaceMaxSteps steps (a longer stall, such as a blocked game thread,
// is not made up). So the game runs at real-time speed whether its frames come at 60 per second
// or fewer (a window in the background, a slow device), and never faster.
constexpr LONGLONG kPaceMaxSteps = 6;
LONGLONG g_PaceLastQpc = 0;

// Called once per SwapBuffers on the game thread: one clock step, the pace's wait, the frame rate.
void StepVirtualClock() {
    if (!g_VirtualClock) {
        return;
    }
    g_GameThreadId = GetCurrentThreadId();
    LONGLONG step = g_VirtualStepTicks;
    LONGLONG now = RealQpcNow();
    if (g_Config.virtualClockPaced && g_PaceLastQpc != 0) {
        const LONGLONG due = g_PaceLastQpc + step;
        if (now > due) {
            step = (std::min)(now - g_PaceLastQpc, step * kPaceMaxSteps);
            ++g_FrameRate.lateFrames;
        } else {
            const LONGLONG remainingMs = (due - now) * 1000 / g_QpcFrequency;
            if (remainingMs >= 2) {
                Sleep(static_cast<DWORD>(remainingMs - 1));
            }
            while ((now = RealQpcNow()) < due) {
                Sleep(0);
            }
        }
    }
    AdvanceVirtualClock(step);
    if (g_Config.virtualClockPaced) {
        g_PaceLastQpc = now;
    }
    if (g_FrameRate.lastQpc != 0) {
        const LONGLONG interval = now - g_FrameRate.lastQpc;
        const int side = g_GameInForeground ? 1 : 0;
        if (interval > g_VirtualStepTicks * kPaceMaxSteps) {
            g_FrameRate.stallTicks += interval;
            ++g_FrameRate.stalls;
        } else {
            g_FrameRate.ticks[side] += interval;
            g_FrameRate.gameTicks[side] += step;
            ++g_FrameRate.frames[side];
        }
        if (g_Config.virtualClockPaced && interval * 20 < g_VirtualStepTicks * 19) {
            ++g_FrameRate.shortFrames;
        }
    }
    g_FrameRate.lastQpc = now;
}

// One side of `frame_rate`: frames, real seconds, frames per real second and game seconds per
// real second.
std::string FrameRateSide(int side) {
    const double seconds = (double)g_FrameRate.ticks[side] / (double)g_QpcFrequency;
    const double gameSeconds = (double)g_FrameRate.gameTicks[side] / (double)g_QpcFrequency;
    char text[160];
    std::snprintf(text, sizeof(text), "{\"frames\":%d,\"seconds\":%.2f,\"fps\":%.1f,\"speed\":%.3f}",
                  g_FrameRate.frames[side], seconds, seconds > 0.0 ? g_FrameRate.frames[side] / seconds : 0.0,
                  seconds > 0.0 ? gameSeconds / seconds : 0.0);
    return text;
}

void LogFrameRate() {
    if (!g_VirtualClock || g_FrameRate.lastQpc == 0) {
        return;
    }
    char tail[200];
    std::snprintf(tail, sizeof(tail),
                  ",\"stalls\":{\"frames\":%d,\"seconds\":%.2f},\"short_frames\":%d,\"late_frames\":%d,\"game_s\":%.2f",
                  g_FrameRate.stalls, (double)g_FrameRate.stallTicks / (double)g_QpcFrequency,
                  g_FrameRate.shortFrames, g_FrameRate.lateFrames, GameClockSeconds());
    WriteLogLine(std::string("\"event\":\"frame_rate\",\"paced\":") +
                 (g_Config.virtualClockPaced ? "true" : "false") + ",\"foreground\":" + FrameRateSide(1) +
                 ",\"background\":" + FrameRateSide(0) + tail);
}

// One trace line: {"f":<frame>,"t":<game clock seconds>,<body>}. Written only with trace = true.
void WriteTraceLine(const std::string& body) {
    if (!g_Config.trace || g_TracePath.empty()) {
        return;
    }
    EnterCriticalSection(&g_Lock);
    if (!g_TraceFile) {
        EnsureParentDirectories(g_TracePath);
        g_TraceFile = std::fopen(g_TracePath.c_str(), "wb");
    }
    if (g_TraceFile) {
        std::fprintf(g_TraceFile, "{\"f\":%d,\"t\":%.4f,%s}\n", g_TotalFrames, GameClockSeconds(),
                     body.c_str());
        std::fflush(g_TraceFile);
    }
    LeaveCriticalSection(&g_Lock);
}

// A game event goes to the probe log and to the trace.
void WriteGameEvent(const std::string& body) {
    WriteLogLine(body);
    WriteTraceLine(body);
}

// ---------------------------------------------------------------------------
// Game-event trace: IAT hooks on the Server.dll imports of Content.dll
// ---------------------------------------------------------------------------
//
// Content.dll is loaded by Server.dll when the first controller is created, after the probe
// attaches, so HookSwapBuffers calls InstallContentHooks every frame; it patches the IAT of
// each newly loaded Content.dll image. Every hooked call writes one JSONL event and counts it
// under its event name (and "<name>.<type>" for mission messages) for the wait_event step.
// The single-player server runs on the render thread, so the hooks and the step machine run
// on the same thread; the counters still go through g_Lock.

using FnControllerSendMessage = int(__cdecl*)(const unsigned int& controller, int message,
                                              const void* data);
using FnDisplayMissionMessage = int(__cdecl*)(const unsigned int& player, const void* fmtStr,
                                              int type, bool broadcast);
using FnSendComm = int(__cdecl*)(unsigned int sender, unsigned int target, unsigned int voice,
                                 const void* costume, unsigned int captionIds,
                                 unsigned int* textIds, int textCount,
                                 unsigned int permutationIds, float duration, bool interrupt);
using FnSubmitDirective = int(__cdecl*)(unsigned int ship, void* op);
using FnSetTimer = int(__cdecl*)(const unsigned int& controller, const void* timer, float timeout);

constexpr const char* kImportControllerSendMessage =
    "?_SendMessage@Controller@pub@@YAHABIW4Message@12@PBX@Z";
constexpr const char* kImportDisplayMissionMessage =
    "?DisplayMissionMessage@Player@pub@@YAHABIABUFmtStr@@W4MissionMessageType@@_N@Z";
constexpr const char* kImportSendComm = "?SendComm@SpaceObj@pub@@YAHIIIPBUCostume@@IPAIHIM_N@Z";
constexpr const char* kImportSubmitDirective =
    "?SubmitDirective@AI@pub@@YA?AW4OpRtype@12@IPAVCBaseOp@12@@Z";
constexpr const char* kImportSetTimer = "?SetTimer@pub@@YAHABIABUTimerExpired@Controller@1@M@Z";

// pub::Controller::Message ids that Content.dll sends (src/include/Server/Controller.h).
constexpr int kMsgGuideNotFollowed = 0x1006;
constexpr int kMsgLeadObject = 0x1008;
constexpr int kMsgTetherObject = 0x1011;
constexpr int kMsgPlayerMissionChanged = 0x100b;
constexpr int kMsgNpcShipCreated = 0x1010;

// CContentNpcShip objects announced by NPC_SHIP_CREATED, sampled by trace_positions (at most 16).
std::vector<uintptr_t> g_NpcShipObjects;

FnControllerSendMessage g_OrigControllerSendMessage = nullptr;
FnDisplayMissionMessage g_OrigDisplayMissionMessage = nullptr;
FnSendComm g_OrigSendComm = nullptr;
FnSubmitDirective g_OrigSubmitDirective = nullptr;
FnSetTimer g_OrigSetTimer = nullptr;
HMODULE g_ContentModule = nullptr;
std::map<std::string, int> g_GameEventCounts;

void CountGameEvent(const std::string& name) {
    EnterCriticalSection(&g_Lock);
    ++g_GameEventCounts[name];
    LeaveCriticalSection(&g_Lock);
}

int GetGameEventCount(const std::string& name) {
    EnterCriticalSection(&g_Lock);
    const auto it = g_GameEventCounts.find(name);
    const int count = (it == g_GameEventCounts.end()) ? 0 : it->second;
    LeaveCriticalSection(&g_Lock);
    return count;
}

// Copies count dwords from src; false when src is null or the read faults.
bool ReadDwordsGuarded(const void* src, unsigned int* out, int count) {
    if (!src) {
        return false;
    }
    __try {
        std::memcpy(out, src, static_cast<size_t>(count) * sizeof(unsigned int));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return true;
}

const char* ControllerMessageName(int message) {
    switch (message) {
    case 0x1000: return "mission_start";
    case 0x1001: return "combat_state";
    case 0x1002: return "combat_drift";
    case 0x1003: return "npc_turned_hostile";
    case 0x1004: return "flee_request";
    case 0x1005: return "damage_reputation";
    case kMsgGuideNotFollowed: return "guide_not_followed";
    case 0x1007: return "jumpgate_act";
    case kMsgLeadObject: return "lead_object";
    case 0x1009: return "formation_leader_changed";
    case 0x100a: return "npc_system_exit";
    case kMsgPlayerMissionChanged: return "player_mission_changed";
    case 0x100c: return "encounter_launched";
    case 0x100d: return "rumor_heard";
    case 0x100e: return "ship_in_sights";
    case 0x100f: return "npc_system_enter";
    case kMsgNpcShipCreated: return "npc_ship_created";
    case kMsgTetherObject: return "tether_object";
    default: return "controller_message";
    }
}

const char* MissionMessageTypeName(int type) {
    switch (type) {
    case 0: return "failure";
    case 1: return "success";
    case 2: return "random_failure";
    case 3: return "random_success";
    case 5: return "ship_lost";
    case 7: return "objective";
    case 8: return "history";
    case 9: return "objective_history";
    case 10: return "prune_history";
    default: return "other";
    }
}

int __cdecl HookControllerSendMessage(const unsigned int& controller, int message,
                                      const void* data) {
    const char* name = ControllerMessageName(message);
    char msg[512];
    int len = std::snprintf(msg, sizeof(msg),
                            "\"event\":\"%s\",\"frame\":%d,\"controller\":%u,\"msg\":\"0x%x\"", name,
                            g_TotalFrames, controller, static_cast<unsigned int>(message));
    unsigned int words[5] = {};
    int leadProgress = -1;
    if (message == kMsgGuideNotFollowed && ReadDwordsGuarded(data, words, 3)) {
        len += std::snprintf(msg + len, sizeof(msg) - len,
                             ",\"ship_id\":%u,\"no_fail\":%u,\"fail_text_id\":%u,\"fail_text_id_hex\":\"0x%08x\"",
                             words[0], words[1], words[2], words[2]);
    } else if (message == kMsgLeadObject && ReadDwordsGuarded(data, words, 4)) {
        float value = 0.0f;
        std::memcpy(&value, &words[3], sizeof(value));
        leadProgress = static_cast<int>(words[2]);
        len += std::snprintf(msg + len, sizeof(msg) - len,
                             ",\"ship_id\":%u,\"watched_id\":%u,\"progress\":%u,\"value\":%.3f", words[0],
                             words[1], words[2], value);
    } else if (message == kMsgTetherObject && ReadDwordsGuarded(data, words, 4)) {
        len += std::snprintf(msg + len, sizeof(msg) - len,
                             ",\"ship_id\":%u,\"watched_id\":%u,\"released\":%u", words[0], words[1],
                             words[3] & 0xFFu);
    } else if (message == kMsgNpcShipCreated && ReadDwordsGuarded(data, words, 1)) {
        // Payload: CContentNpcShip* (src/Game/Content/Universe/SystemInfo.cpp).
        unsigned int shipId = 0;
        ReadDwordsGuarded(reinterpret_cast<const void*>(static_cast<uintptr_t>(words[0]) + 4),
                          &shipId, 1);
        if (g_NpcShipObjects.size() < 16) {
            g_NpcShipObjects.push_back(static_cast<uintptr_t>(words[0]));
        }
        len += std::snprintf(msg + len, sizeof(msg) - len, ",\"ship_id\":%u", shipId);
    } else if (message == kMsgPlayerMissionChanged && ReadDwordsGuarded(data, words, 2)) {
        len += std::snprintf(msg + len, sizeof(msg) - len,
                             ",\"mission_controller\":%u,\"player_id\":%u", words[0], words[1]);
    }
    (void)len;
    WriteGameEvent(msg);
    CountGameEvent(name);
    // A lead_object report is also counted under its progress (pub::AI LEAD_*, e.g.
    // lead_object.progress_2 for LEAD_GOTO_FLAT).
    if (leadProgress >= 0) {
        CountGameEvent(std::string(name) + ".progress_" + std::to_string(leadProgress));
    }
    return g_OrigControllerSendMessage(controller, message, data);
}

int __cdecl HookDisplayMissionMessage(const unsigned int& player, const void* fmtStr, int type,
                                      bool broadcast) {
    // FmtStr: +0x00 head of the value list, +0x04 mad-lib id (src/include/Common/FmtStr.h).
    unsigned int words[2] = {};
    const bool haveText = ReadDwordsGuarded(fmtStr, words, 2);
    const char* typeName = MissionMessageTypeName(type);
    char msg[384];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"mission_message\",\"frame\":%d,\"player_id\":%u,\"type\":\"%s\",\"type_id\":%d,\"text_id\":%u,\"text_id_hex\":\"0x%08x\",\"has_values\":%s,\"broadcast\":%s",
                  g_TotalFrames, player, typeName, type, haveText ? words[1] : 0u,
                  haveText ? words[1] : 0u, (haveText && words[0] != 0) ? "true" : "false",
                  broadcast ? "true" : "false");
    WriteGameEvent(msg);
    CountGameEvent("mission_message");
    CountGameEvent(std::string("mission_message.") + typeName);
    return g_OrigDisplayMissionMessage(player, fmtStr, type, broadcast);
}

int __cdecl HookSendComm(unsigned int sender, unsigned int target, unsigned int voice,
                         const void* costume, unsigned int captionIds, unsigned int* textIds,
                         int textCount, unsigned int permutationIds, float duration,
                         bool interrupt) {
    unsigned int firstLine = 0;
    if (textCount > 0) {
        ReadDwordsGuarded(textIds, &firstLine, 1);
    }
    char msg[384];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"send_comm\",\"frame\":%d,\"sender\":%u,\"target\":%u,\"voice\":%u,\"line_count\":%d,\"first_line\":%u,\"first_line_hex\":\"0x%08x\",\"duration\":%.2f",
                  g_TotalFrames, sender, target, voice, textCount, firstLine, firstLine, duration);
    WriteGameEvent(msg);
    CountGameEvent("send_comm");
    return g_OrigSendComm(sender, target, voice, costume, captionIds, textIds, textCount,
                          permutationIds, duration, interrupt);
}

// Ships that got a directive, sampled by the trace_positions option (at most 16).
std::vector<unsigned int> g_TracedShips;

int __cdecl HookSubmitDirective(unsigned int ship, void* op) {
    if (g_TracedShips.size() < 16 &&
        std::find(g_TracedShips.begin(), g_TracedShips.end(), ship) == g_TracedShips.end()) {
        g_TracedShips.push_back(ship);
    }
    // CBaseOp: +0x04 OpType, +0x08 priority (src/include/Common/DirectiveOps.h).
    unsigned int words[3] = {};
    const bool haveOp = ReadDwordsGuarded(op, words, 3);
    // CDirectiveGotoOp (op type 3): +0x0C kind, +0x10 destination, +0x54 max speed,
    // +0x5C tether object, +0x60 / +0x64 tether near / far range.
    unsigned int gotoWords[0x68 / 4] = {};
    const bool haveGoto = haveOp && words[1] == 3 && ReadDwordsGuarded(op, gotoWords, 0x68 / 4);
    // CDirectiveInstantTradelaneOp (op type 15): +0x0C trade lane ring, +0x10 exit ring,
    // +0x14 lane speed (float bits).
    unsigned int laneWords[6] = {};
    const bool haveLane = haveOp && words[1] == 15 && ReadDwordsGuarded(op, laneWords, 6);
    const int result = g_OrigSubmitDirective(ship, op);
    char msg[512];
    int len = std::snprintf(msg, sizeof(msg),
                            "\"event\":\"submit_directive\",\"frame\":%d,\"ship_id\":%u,\"op_type\":%d,\"priority\":%u,\"result\":%d",
                            g_TotalFrames, ship, haveOp ? static_cast<int>(words[1]) : -1,
                            haveOp ? words[2] : 0u, result);
    if (haveGoto) {
        float f[0x68 / 4];
        std::memcpy(f, gotoWords, sizeof(f));
        len += std::snprintf(msg + len, sizeof(msg) - len,
                             ",\"goto_kind\":%d,\"dest\":[%.0f,%.0f,%.0f],\"max_speed\":%.1f,\"tether_object\":%u,\"tether_near\":%.0f,\"tether_far\":%.0f",
                             static_cast<int>(gotoWords[3]), f[4], f[5], f[6], f[0x54 / 4],
                             gotoWords[0x5C / 4], f[0x60 / 4], f[0x64 / 4]);
    }
    (void)len;
    WriteGameEvent(msg);
    CountGameEvent("submit_directive");
    if (haveLane) {
        char laneMsg[384];
        std::snprintf(laneMsg, sizeof(laneMsg),
                      "\"event\":\"instant_tradelane\",\"frame\":%d,\"ship_id\":%u,\"lane_id\":%u,\"exit_ring\":%u,\"lane_speed_bits\":%u,\"lane_speed_hex\":\"0x%08x\",\"result\":%d",
                      g_TotalFrames, ship, laneWords[3], laneWords[4], laneWords[5], laneWords[5],
                      result);
        WriteGameEvent(laneMsg);
        CountGameEvent("instant_tradelane");
    }
    return result;
}

int __cdecl HookSetTimer(const unsigned int& controller, const void* timer, float timeout) {
    // pub::Controller::TimerExpired: +0x00 timer id, +0x04 user data.
    unsigned int words[2] = {};
    ReadDwordsGuarded(timer, words, 2);
    char msg[256];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"set_timer\",\"frame\":%d,\"controller\":%u,\"timer_id\":%u,\"user_data\":%u,\"timeout\":%.2f",
                  g_TotalFrames, controller, words[0], words[1], timeout);
    WriteLogLine(msg);
    // The user data is often a heap address, which differs between runs: not in the trace.
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"set_timer\",\"frame\":%d,\"controller\":%u,\"timer_id\":%u,\"timeout\":%.2f",
                  g_TotalFrames, controller, words[0], timeout);
    WriteTraceLine(msg);
    CountGameEvent("set_timer");
    return g_OrigSetTimer(controller, timer, timeout);
}

void ResolveNpcCommOffsetsFromPdb(HMODULE content);

void InstallContentHooks() {
    HMODULE content = GetModuleHandleA("content.dll");
    if (!content) {
        return;
    }
    const bool newImage = (content != g_ContentModule);
    const bool sendMessage = PatchModuleIat(
        content, "Server.dll", kImportControllerSendMessage,
        reinterpret_cast<void*>(&HookControllerSendMessage),
        reinterpret_cast<void**>(&g_OrigControllerSendMessage));
    const bool displayMessage = PatchModuleIat(
        content, "Server.dll", kImportDisplayMissionMessage,
        reinterpret_cast<void*>(&HookDisplayMissionMessage),
        reinterpret_cast<void**>(&g_OrigDisplayMissionMessage));
    const bool sendComm = PatchModuleIat(content, "Server.dll", kImportSendComm,
                                         reinterpret_cast<void*>(&HookSendComm),
                                         reinterpret_cast<void**>(&g_OrigSendComm));
    const bool submitDirective = PatchModuleIat(
        content, "Server.dll", kImportSubmitDirective,
        reinterpret_cast<void*>(&HookSubmitDirective),
        reinterpret_cast<void**>(&g_OrigSubmitDirective));
    const bool setTimer = PatchModuleIat(content, "Server.dll", kImportSetTimer,
                                         reinterpret_cast<void*>(&HookSetTimer),
                                         reinterpret_cast<void**>(&g_OrigSetTimer));
    if (!newImage) {
        return;
    }
    g_ContentModule = content;
    char msg[320];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"content_hooks\",\"frame\":%d,\"base\":\"0x%p\",\"send_message\":%s,\"display_mission_message\":%s,\"send_comm\":%s,\"submit_directive\":%s,\"set_timer\":%s",
                  g_TotalFrames, static_cast<void*>(content), sendMessage ? "true" : "false",
                  displayMessage ? "true" : "false", sendComm ? "true" : "false",
                  submitDirective ? "true" : "false", setTimer ? "true" : "false");
    WriteLogLine(msg);
    if (g_Config.npcCommOffsetsFromPdb) {
        ResolveNpcCommOffsetsFromPdb(content);
    }
}

// trace_positions: every interval a `positions` event with the player's ship (player id 1, the
// single-player client) and every ship that got a directive, read through Server.dll's
// pub::Player::GetShip and pub::SpaceObj::GetLocation.
using FnPlayerGetShip = int(__cdecl*)(const unsigned int& player, unsigned int& ship);
using FnSpaceObjGetLocation = int(__cdecl*)(unsigned int obj, float* position, float* orientation);

ULONGLONG g_LastPositionSampleMs = 0;

void MaybeTracePositions() {
    if (g_Config.tracePositionsSec <= 0.0) {
        return;
    }
    const ULONGLONG now = ProbeClockMs();
    if (now - g_LastPositionSampleMs < static_cast<ULONGLONG>(g_Config.tracePositionsSec * 1000.0)) {
        return;
    }
    g_LastPositionSampleMs = now;
    HMODULE server = GetModuleHandleA("server.dll");
    if (!server) {
        return;
    }
    const auto getShip = reinterpret_cast<FnPlayerGetShip>(
        GetProcAddress(server, "?GetShip@Player@pub@@YAHABIAAI@Z"));
    const auto getLocation = reinterpret_cast<FnSpaceObjGetLocation>(
        GetProcAddress(server, "?GetLocation@SpaceObj@pub@@YAHIAAVVector@@AAVMatrix@@@Z"));
    if (!getShip || !getLocation) {
        return;
    }
    std::vector<unsigned int> ids;
    unsigned int playerShip = 0;
    const unsigned int playerId = 1;
    if (getShip(playerId, playerShip) == 0 && playerShip != 0) {
        ids.push_back(playerShip);
    }
    for (unsigned int id : g_TracedShips) {
        if (id != playerShip) {
            ids.push_back(id);
        }
    }
    if (ids.empty()) {
        return;
    }
    std::string body = "\"event\":\"positions\",\"frame\":" + std::to_string(g_TotalFrames) +
                       ",\"player_ship\":" + std::to_string(playerShip) + ",\"objects\":[";
    bool first = true;
    for (unsigned int id : ids) {
        float position[3] = {};
        float orientation[9] = {};
        if (getLocation(id, position, orientation) != 0) {
            continue;
        }
        char item[128];
        std::snprintf(item, sizeof(item), "%s{\"id\":%u,\"pos\":[%.0f,%.0f,%.0f]}", first ? "" : ",",
                      id, position[0], position[1], position[2]);
        body += item;
        first = false;
    }
    body += "]";
    // CContentNpcShip (src/Game/Content/NPCs/ContentNpcShip.h): +0x04 SpaceObjID; the comm
    // fields at the offsets the scenario gives for the staged build.
    if (g_Config.npcCommLinesOffset != 0) {
        body += ",\"npc_comm\":[";
        first = true;
        for (uintptr_t object : g_NpcShipObjects) {
            unsigned int id = 0;
            unsigned int mutedWord = 0;
            unsigned int linesLeft = 0;
            if (!ReadDwordsGuarded(reinterpret_cast<const void*>(object + 4), &id, 1) ||
                !ReadDwordsGuarded(reinterpret_cast<const void*>(object + g_Config.npcCommMutedOffset),
                                   &mutedWord, 1) ||
                !ReadDwordsGuarded(reinterpret_cast<const void*>(object + g_Config.npcCommLinesOffset),
                                   &linesLeft, 1)) {
                continue;
            }
            char item[128];
            std::snprintf(item, sizeof(item), "%s{\"id\":%u,\"muted\":%u,\"lines_left\":%d}",
                          first ? "" : ",", id, mutedWord & 0xFFu, static_cast<int>(linesLeft));
            body += item;
            first = false;
        }
        body += "]";
    }
    WriteGameEvent(body);
}

// Whether any NPC ship traced by trace_npc_comm has its comm muted; false when none is traced.
bool ReadNpcCommMuted(bool& anyMuted) {
    anyMuted = false;
    if (g_Config.npcCommMutedOffset == 0 || g_NpcShipObjects.empty()) {
        return false;
    }
    bool read = false;
    for (uintptr_t object : g_NpcShipObjects) {
        unsigned int mutedWord = 0;
        if (ReadDwordsGuarded(reinterpret_cast<const void*>(object + g_Config.npcCommMutedOffset), &mutedWord, 1)) {
            read = true;
            anyMuted = anyMuted || (mutedWord & 0xFFu) != 0;
        }
    }
    return read;
}

// trace_npc_comm = pdb: m_CommMuted and m_CommLinesLeft of CContentNpcShip, read from the
// Content.pdb next to the loaded Content.dll (DbgHelp type information, base classes
// included), so that two builds with different layouts can both be traced.
constexpr DWORD kSymTagData = 7;        // cvconst.h SymTagData
constexpr DWORD kSymTagBaseClass = 18;  // cvconst.h SymTagBaseClass

long PdbMemberOffset(HANDLE symHandle, DWORD64 modBase, ULONG typeIndex, const wchar_t* member,
                     int depth) {
    DWORD count = 0;
    if (!SymGetTypeInfo(symHandle, modBase, typeIndex, TI_GET_CHILDRENCOUNT, &count) || count == 0) {
        return -1;
    }
    std::vector<char> buffer(sizeof(TI_FINDCHILDREN_PARAMS) + count * sizeof(ULONG));
    auto* params = reinterpret_cast<TI_FINDCHILDREN_PARAMS*>(buffer.data());
    params->Count = count;
    params->Start = 0;
    if (!SymGetTypeInfo(symHandle, modBase, typeIndex, TI_FINDCHILDREN, params)) {
        return -1;
    }
    for (DWORD i = 0; i < count; ++i) {
        const ULONG child = params->ChildId[i];
        DWORD tag = 0;
        SymGetTypeInfo(symHandle, modBase, child, TI_GET_SYMTAG, &tag);
        if (tag == kSymTagData) {
            WCHAR* name = nullptr;
            if (!SymGetTypeInfo(symHandle, modBase, child, TI_GET_SYMNAME, &name) || !name) {
                continue;
            }
            const bool match = std::wcscmp(name, member) == 0;
            LocalFree(name);
            DWORD offset = 0;
            if (match && SymGetTypeInfo(symHandle, modBase, child, TI_GET_OFFSET, &offset)) {
                return static_cast<long>(offset);
            }
        } else if (tag == kSymTagBaseClass && depth < 8) {
            ULONG baseType = 0;
            DWORD baseOffset = 0;
            if (!SymGetTypeInfo(symHandle, modBase, child, TI_GET_TYPEID, &baseType) ||
                !SymGetTypeInfo(symHandle, modBase, child, TI_GET_OFFSET, &baseOffset)) {
                continue;
            }
            const long inner = PdbMemberOffset(symHandle, modBase, baseType, member, depth + 1);
            if (inner >= 0) {
                return static_cast<long>(baseOffset) + inner;
            }
        }
    }
    return -1;
}

void ResolveNpcCommOffsetsFromPdb(HMODULE content) {
    // DbgHelp accepts any unique value as the handle when no process is read.
    HANDLE symHandle = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(0x0F1F1F1F));
    long muted = -1;
    long lines = -1;
    const std::string exeDir = GetExeDir();
    if (SymInitialize(symHandle, exeDir.c_str(), FALSE)) {
        char path[MAX_PATH] = {};
        GetModuleFileNameA(content, path, MAX_PATH);
        MODULEINFO info = {};
        K32GetModuleInformation(GetCurrentProcess(), content, &info, sizeof(info));
        const DWORD64 base =
            SymLoadModuleEx(symHandle, nullptr, path, nullptr,
                            static_cast<DWORD64>(reinterpret_cast<uintptr_t>(content)),
                            info.SizeOfImage, nullptr, 0);
        if (base != 0) {
            std::vector<char> symBuffer(sizeof(SYMBOL_INFO) + 256);
            auto* sym = reinterpret_cast<SYMBOL_INFO*>(symBuffer.data());
            sym->SizeOfStruct = sizeof(SYMBOL_INFO);
            sym->MaxNameLen = 255;
            if (SymGetTypeFromName(symHandle, base, "CContentNpcShip", sym)) {
                muted = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_CommMuted", 0);
                lines = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_CommLinesLeft", 0);
            }
            SymUnloadModule64(symHandle, base);
        }
        SymCleanup(symHandle);
    }
    if (muted >= 0 && lines >= 0) {
        g_Config.npcCommMutedOffset = static_cast<uint32_t>(muted);
        g_Config.npcCommLinesOffset = static_cast<uint32_t>(lines);
    }
    char msg[200];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"npc_comm_offsets\",\"source\":\"pdb\",\"ok\":%s,\"muted\":\"0x%lx\",\"lines_left\":\"0x%lx\"",
                  (muted >= 0 && lines >= 0) ? "true" : "false", static_cast<unsigned long>(muted),
                  static_cast<unsigned long>(lines));
    WriteLogLine(msg);
}

// The game's own cursor (g_CursorX / g_CursorY in freelancer.exe, Client/Common/Mouse.cpp) is
// the sum of the DirectInput mouse deltas times the mouse speed, so the virtual DirectInput
// mouse cannot place it at an absolute point. The probe writes the two globals instead; their
// addresses come from the staged freelancer.pdb.
int* g_GameCursorX = nullptr;
int* g_GameCursorY = nullptr;
bool g_GameCursorResolved = false;

struct PdbGlobalSearch {
    const char* name;
    DWORD64 address;
    ULONG typeIndex = 0;  // the type of the global
};

BOOL CALLBACK FindPdbGlobal(PSYMBOL_INFO sym, ULONG /*size*/, PVOID context) {
    auto* search = static_cast<PdbGlobalSearch*>(context);
    const size_t nameLen = std::strlen(search->name);
    const size_t symLen = std::strlen(sym->Name);
    if (symLen < nameLen || std::strcmp(sym->Name + symLen - nameLen, search->name) != 0) {
        return TRUE;
    }
    if (symLen > nameLen && sym->Name[symLen - nameLen - 1] != ':') {
        return TRUE;
    }
    search->address = sym->Address;
    search->typeIndex = sym->TypeIndex;
    return FALSE;
}

void ResolveGameCursor() {
    if (g_GameCursorResolved) {
        return;
    }
    g_GameCursorResolved = true;
    HMODULE exe = GetModuleHandleA(nullptr);
    HANDLE symHandle = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(0x0F1F1F2F));
    PdbGlobalSearch cursorX = {"g_CursorX", 0};
    PdbGlobalSearch cursorY = {"g_CursorY", 0};
    if (SymInitialize(symHandle, GetExeDir().c_str(), FALSE)) {
        char path[MAX_PATH] = {};
        GetModuleFileNameA(exe, path, MAX_PATH);
        MODULEINFO info = {};
        K32GetModuleInformation(GetCurrentProcess(), exe, &info, sizeof(info));
        const DWORD64 base = SymLoadModuleEx(symHandle, nullptr, path, nullptr,
                                             static_cast<DWORD64>(reinterpret_cast<uintptr_t>(exe)),
                                             info.SizeOfImage, nullptr, 0);
        if (base != 0) {
            SymEnumSymbols(symHandle, base, "*g_CursorX", FindPdbGlobal, &cursorX);
            SymEnumSymbols(symHandle, base, "*g_CursorY", FindPdbGlobal, &cursorY);
            SymUnloadModule64(symHandle, base);
        }
        SymCleanup(symHandle);
    }
    if (cursorX.address != 0 && cursorY.address != 0) {
        g_GameCursorX = reinterpret_cast<int*>(static_cast<uintptr_t>(cursorX.address));
        g_GameCursorY = reinterpret_cast<int*>(static_cast<uintptr_t>(cursorY.address));
    }
    char msg[160];
    std::snprintf(msg, sizeof(msg), "\"event\":\"game_cursor\",\"source\":\"pdb\",\"ok\":%s",
                  g_GameCursorX != nullptr ? "true" : "false");
    WriteLogLine(msg);
}

// ---------------------------------------------------------------------------
// Interface controls through the game's own hover
// ---------------------------------------------------------------------------
//
// The interface (nav bar, dealer windows, dialogs) is a tree of Win3D objects in a 3D
// interface scene. On every mouse move the game builds the cursor ray and picks the object
// under the cursor into its hover (g_Hover in Win3D.cpp). The probe sweeps the virtual mouse
// over a grid, one point per frame, and reads the hover after each move, so it sees exactly
// what a click at that point would hit. The hover address and the member offsets it reads
// (CWin3D name and parent, CWinControl user data) come from freelancer.pdb; the class name
// comes from the object's RTTI. The game's own pick functions are not called: link-time code
// generation gives them a register calling convention that differs between builds.

struct Win3DAccess {
    bool resolved = false;
    bool ok = false;
    void* const* hover = nullptr;
    long nameOffset = -1;
    long parentOffset = -1;
    long userDataOffset = -1;
    // The direct lookup: g_Registry (count, head, tail), the interface camera
    // g_Win3DSceneCamera, CWin3D::Flags and CWin3D::Placement, and the CSpaceCamera members of
    // the screen mapping.
    bool registryOk = false;
    const uint8_t* registry = nullptr;
    const uint8_t* camera = nullptr;
    long flagsOffset = -1;
    long placementOffset = -1;
    long camRotationOffset = -1;
    long camCenterXOffset = -1;
    long camCenterYOffset = -1;
    long camXScaleOffset = -1;
    long camYScaleOffset = -1;
    // CWinControl::Offset and m_HitOffset: a control's hit box sits at Placement.translation +
    // Offset + m_HitOffset (CWinControl::HitTest); SetPosition gives children the parent's
    // translation, so the offset is what places a button on its bar.
    long controlOffsetOffset = -1;
    long hitOffsetOffset = -1;
    // Text windows hit a rectangle hanging from Placement.translation (its top-left corner):
    // CTextWin::m_Width / m_Height, CBaseRichTextWin::m_WorldRect (left, top, right, bottom).
    long textWidthOffset = -1;
    long textHeightOffset = -1;
    long richRectOffset = -1;
    // NeuroNet and HUD text controls (CNNTextControl::HitTest) hit a rectangle of m_Width x
    // m_Height hanging from Placement.translation + Offset (its top-left corner), without
    // m_HitOffset.
    long nnTextWidthOffset = -1;
    long nnTextHeightOffset = -1;
    // The texts of controls (FindOpenPrompts): CNNTextControl::m_FontString (a FontString*,
    // whose first member is its wchar_t* text), CRichTextWin::m_Content (a RenderDisplayList:
    // +4 the list's head sentinel, cells Next, Prev, Node), CTextNode::m_Text (std::wstring) and
    // CTextPtrNode::m_TextPtr / m_TextLen.
    long nnTextFontStringOffset = -1;
    long richContentOffset = -1;
    long textNodeTextOffset = -1;
    long textPtrNodePtrOffset = -1;
    long textPtrNodeLenOffset = -1;
};
Win3DAccess g_Win3D;

void ResolveWin3DAccess() {
    if (g_Win3D.resolved) {
        return;
    }
    g_Win3D.resolved = true;
    HMODULE exe = GetModuleHandleA(nullptr);
    HANDLE symHandle = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(0x0F1F1F3F));
    if (SymInitialize(symHandle, GetExeDir().c_str(), FALSE)) {
        char path[MAX_PATH] = {};
        GetModuleFileNameA(exe, path, MAX_PATH);
        MODULEINFO info = {};
        K32GetModuleInformation(GetCurrentProcess(), exe, &info, sizeof(info));
        const DWORD64 base = SymLoadModuleEx(symHandle, nullptr, path, nullptr,
                                             static_cast<DWORD64>(reinterpret_cast<uintptr_t>(exe)),
                                             info.SizeOfImage, nullptr, 0);
        if (base != 0) {
            PdbGlobalSearch hover = {"g_Hover", 0};
            SymEnumSymbols(symHandle, base, "*g_Hover", FindPdbGlobal, &hover);
            g_Win3D.hover = reinterpret_cast<void* const*>(static_cast<uintptr_t>(hover.address));
            std::vector<char> symBuffer(sizeof(SYMBOL_INFO) + 256);
            auto* sym = reinterpret_cast<SYMBOL_INFO*>(symBuffer.data());
            sym->SizeOfStruct = sizeof(SYMBOL_INFO);
            sym->MaxNameLen = 255;
            if (SymGetTypeFromName(symHandle, base, "CWin3D", sym)) {
                g_Win3D.nameOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"Name", 0);
                g_Win3D.parentOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_Parent", 0);
                g_Win3D.flagsOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"Flags", 0);
                g_Win3D.placementOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"Placement", 0);
            }
            sym->SizeOfStruct = sizeof(SYMBOL_INFO);
            sym->MaxNameLen = 255;
            if (SymGetTypeFromName(symHandle, base, "CWinControl", sym)) {
                g_Win3D.userDataOffset =
                    PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_UserData", 0);
                g_Win3D.controlOffsetOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"Offset", 0);
                g_Win3D.hitOffsetOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_HitOffset", 0);
            }
            sym->SizeOfStruct = sizeof(SYMBOL_INFO);
            sym->MaxNameLen = 255;
            if (SymGetTypeFromName(symHandle, base, "CTextWin", sym)) {
                g_Win3D.textWidthOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_Width", 0);
                g_Win3D.textHeightOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_Height", 0);
            }
            sym->SizeOfStruct = sizeof(SYMBOL_INFO);
            sym->MaxNameLen = 255;
            if (SymGetTypeFromName(symHandle, base, "CBaseRichTextWin", sym)) {
                g_Win3D.richRectOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_WorldRect", 0);
            }
            sym->SizeOfStruct = sizeof(SYMBOL_INFO);
            sym->MaxNameLen = 255;
            if (SymGetTypeFromName(symHandle, base, "CNNTextControl", sym)) {
                g_Win3D.nnTextWidthOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_Width", 0);
                g_Win3D.nnTextHeightOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_Height", 0);
                g_Win3D.nnTextFontStringOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_FontString", 0);
            }
            const struct {
                const char* type;
                const wchar_t* member;
                long* offset;
            } textMembers[] = {
                {"CRichTextWin", L"m_Content", &g_Win3D.richContentOffset},
                {"CTextNode", L"m_Text", &g_Win3D.textNodeTextOffset},
                {"CTextPtrNode", L"m_TextPtr", &g_Win3D.textPtrNodePtrOffset},
                {"CTextPtrNode", L"m_TextLen", &g_Win3D.textPtrNodeLenOffset},
            };
            for (const auto& member : textMembers) {
                sym->SizeOfStruct = sizeof(SYMBOL_INFO);
                sym->MaxNameLen = 255;
                if (SymGetTypeFromName(symHandle, base, member.type, sym)) {
                    *member.offset = PdbMemberOffset(symHandle, base, sym->TypeIndex, member.member, 0);
                }
            }
            sym->SizeOfStruct = sizeof(SYMBOL_INFO);
            sym->MaxNameLen = 255;
            if (SymGetTypeFromName(symHandle, base, "CSpaceCamera", sym)) {
                g_Win3D.camRotationOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"WorldXform", 0);
                g_Win3D.camCenterXOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"ScreenCenterX", 0);
                g_Win3D.camCenterYOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"ScreenCenterY", 0);
                g_Win3D.camXScaleOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"XScale", 0);
                g_Win3D.camYScaleOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"YScale", 0);
            }
            PdbGlobalSearch registry = {"g_Registry", 0};
            SymEnumSymbols(symHandle, base, "*g_Registry", FindPdbGlobal, &registry);
            g_Win3D.registry = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(registry.address));
            PdbGlobalSearch camera = {"g_Win3DSceneCamera", 0};
            SymEnumSymbols(symHandle, base, "*g_Win3DSceneCamera", FindPdbGlobal, &camera);
            g_Win3D.camera = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(camera.address));
            SymUnloadModule64(symHandle, base);
        }
        SymCleanup(symHandle);
    }
    g_Win3D.ok = g_Win3D.hover != nullptr && g_Win3D.nameOffset >= 0 && g_Win3D.parentOffset >= 0;
    g_Win3D.registryOk = g_Win3D.ok && g_Win3D.registry != nullptr && g_Win3D.camera != nullptr &&
                         g_Win3D.flagsOffset >= 0 && g_Win3D.placementOffset >= 0 &&
                         g_Win3D.camRotationOffset >= 0 && g_Win3D.camCenterXOffset >= 0 &&
                         g_Win3D.camCenterYOffset >= 0 && g_Win3D.camXScaleOffset >= 0 &&
                         g_Win3D.camYScaleOffset >= 0 && g_Win3D.controlOffsetOffset >= 0 &&
                         g_Win3D.hitOffsetOffset >= 0;
    char msg[400];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"win3d_access\",\"source\":\"pdb\",\"ok\":%s,\"name\":\"0x%lx\","
                  "\"parent\":\"0x%lx\",\"user_data\":\"0x%lx\",\"registry\":%s,\"camera\":%s,"
                  "\"flags\":\"0x%lx\",\"placement\":\"0x%lx\",\"direct_lookup\":%s",
                  g_Win3D.ok ? "true" : "false", static_cast<unsigned long>(g_Win3D.nameOffset),
                  static_cast<unsigned long>(g_Win3D.parentOffset),
                  static_cast<unsigned long>(g_Win3D.userDataOffset),
                  g_Win3D.registry != nullptr ? "true" : "false", g_Win3D.camera != nullptr ? "true" : "false",
                  static_cast<unsigned long>(g_Win3D.flagsOffset),
                  static_cast<unsigned long>(g_Win3D.placementOffset), g_Win3D.registryOk ? "true" : "false");
    WriteLogLine(msg);
    // CTextNode (Common.dll) has no data before m_Text but its vtable pointer; its members are
    // not in every freelancer.pdb.
    if (g_Win3D.textNodeTextOffset < 0) {
        g_Win3D.textNodeTextOffset = 4;
    }
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"win3d_text_access\",\"nn_text_font_string\":%ld,\"rich_content\":%ld,"
                  "\"text_node_text\":%ld,\"text_ptr_node\":[%ld,%ld]",
                  g_Win3D.nnTextFontStringOffset, g_Win3D.richContentOffset, g_Win3D.textNodeTextOffset,
                  g_Win3D.textPtrNodePtrOffset, g_Win3D.textPtrNodeLenOffset);
    WriteLogLine(msg);
}

// ---------------------------------------------------------------------------
// Client state read as data (freelancer.pdb)
// ---------------------------------------------------------------------------
//
// - Script sequences (GameFlow/Thorn/ScriptSequence.cpp): g_GFScriptManager.m_Sequences, a
//   std::list<GFScriptSequence*>. A letterboxed sequence (m_Letterbox, m_Active) is an animation
//   the player watches: launch, landing, room entry. The game skips one on Escape (USER_CANCEL)
//   when it is playing and skippable (m_Playing, m_Skippable); afterwards it leaves the list.
// - The room camera (RoomControl.cpp): g_LocationCurrentRoomEntry->Runtime->m_CameraMoving, a
//   camera move between room views (the NavBar ignores clicks while it runs).
// - The main menu (TypeSelect.cpp): g_TypeSelect.m_Animating, during which it ignores commands.
// - The player's base on the client (Core/Player.cpp): g_PlayerBaseID, 0 in space.
// - Table rows (UIFastTable.h): CUIFastTable::m_Rows, a std::vector<UIFastTableRow>; row 0 is the
//   header, a row below it with Selectable set holds an entry (a server, a character).
// Offsets come from the types of the globals and members, container layouts from their sizes
// (the elements' pointers are the last members of std::list and std::vector).
struct GameStateAccess {
    bool resolved = false;
    const uint8_t* scriptManager = nullptr;
    long sequencesOffset = -1;  // the list's head pointer within CGFScriptManager
    long seqLetterbox = -1;
    long seqSkippable = -1;
    long seqPlaying = -1;
    long seqActive = -1;
    void* const* roomEntry = nullptr;
    long roomRuntimeOffset = -1;
    long cameraMovingOffset = -1;
    const uint8_t* typeSelect = nullptr;
    long typeSelectAnimatingOffset = -1;
    const unsigned int* playerBase = nullptr;
    long tableRowsOffset = -1;  // the vector's first-element pointer within CUIFastTable
    ULONG64 rowSize = 0;
    long rowSelectableOffset = -1;
    // The build moves the corner windows on a widescreen surface (WidescreenHUDShiftPixelsFor
    // in the PDB, Space/HUD/WidescreenHUDShiftScope.cpp); HudShiftPixels follows its rule.
    bool hudShift = false;
    // The inputs of HUDIsMousePickBlocked (Space/HUD/HUDTargetBase.cpp): g_NNScreenUp,
    // g_MouseCursorDrawFlag (Common/Mouse.cpp), g_ServerTickPauseDepth (Core/FrameTimer.cpp),
    // g_LocationInTransition (GameFlow/LocationController.cpp) and the player's ship,
    // g_PlayerShipWatcher (Space/PlayerSpawn.cpp), whose first member BaseWatcher::m_Watched is
    // the ship's CWatchable.
    const bool* nnScreenUp = nullptr;
    const unsigned char* cursorDrawFlag = nullptr;
    const int* serverTickPauseDepth = nullptr;
    const bool* locationInTransition = nullptr;
    // The full-screen fade (g_FadeAnimating, FadeToBlack.cpp): true while the fade level moves.
    const bool* fadeAnimating = nullptr;
    const uint8_t* const* playerShipWatched = nullptr;
    // The ship object (IObjRW) from its CWatchable: the CWatchable base's offset in IObjRW, and
    // the IObjInspect base's offset, whose first virtual function is GetPosition.
    long watchableInObjRW = -1;
    long inspectInObjRW = -1;
    // The vtable slot of IObjInspect::GetTarget (the ship's selected target).
    long getTargetSlot = -1;
    // The multiplayer login (Network/LoginMgr.cpp): g_LoginMgr and its CDPClient base, whose
    // OnAddHost receives each answer to the host enumeration.
    uint8_t* loginMgr = nullptr;
    long loginClientBase = -1;
    // Who takes key events first (key_down / key_up / key_tap log them): the input focus of the
    // command registry, g_HUDCmdMode1Filter (Interface/EventHandler.cpp; while set, only it gets
    // key commands), and the Win3D key focus, g_KeyFocus (Interface/Win3D.cpp; while set, only it
    // gets raw keys).
    void* const* commandFocus = nullptr;
    void* const* keyFocus = nullptr;
};
GameStateAccess g_GameState;

// A data member of a type (base classes included): its offset, its type and the type's size.
long PdbMemberInfo(HANDLE symHandle, DWORD64 modBase, ULONG typeIndex, const wchar_t* member, ULONG* memberType,
                   ULONG64* memberSize, int depth) {
    DWORD count = 0;
    if (!SymGetTypeInfo(symHandle, modBase, typeIndex, TI_GET_CHILDRENCOUNT, &count) || count == 0) {
        return -1;
    }
    std::vector<char> buffer(sizeof(TI_FINDCHILDREN_PARAMS) + count * sizeof(ULONG));
    auto* params = reinterpret_cast<TI_FINDCHILDREN_PARAMS*>(buffer.data());
    params->Count = count;
    params->Start = 0;
    if (!SymGetTypeInfo(symHandle, modBase, typeIndex, TI_FINDCHILDREN, params)) {
        return -1;
    }
    for (DWORD i = 0; i < count; ++i) {
        const ULONG child = params->ChildId[i];
        DWORD tag = 0;
        SymGetTypeInfo(symHandle, modBase, child, TI_GET_SYMTAG, &tag);
        if (tag == kSymTagData) {
            WCHAR* name = nullptr;
            if (!SymGetTypeInfo(symHandle, modBase, child, TI_GET_SYMNAME, &name) || !name) {
                continue;
            }
            const bool match = std::wcscmp(name, member) == 0;
            LocalFree(name);
            DWORD offset = 0;
            if (!match || !SymGetTypeInfo(symHandle, modBase, child, TI_GET_OFFSET, &offset)) {
                continue;
            }
            ULONG type = 0;
            ULONG64 size = 0;
            SymGetTypeInfo(symHandle, modBase, child, TI_GET_TYPEID, &type);
            SymGetTypeInfo(symHandle, modBase, type, TI_GET_LENGTH, &size);
            if (memberType != nullptr) *memberType = type;
            if (memberSize != nullptr) *memberSize = size;
            return static_cast<long>(offset);
        }
        if (tag == kSymTagBaseClass && depth < 8) {
            ULONG baseType = 0;
            DWORD baseOffset = 0;
            if (!SymGetTypeInfo(symHandle, modBase, child, TI_GET_TYPEID, &baseType) ||
                !SymGetTypeInfo(symHandle, modBase, child, TI_GET_OFFSET, &baseOffset)) {
                continue;
            }
            const long inner = PdbMemberInfo(symHandle, modBase, baseType, member, memberType, memberSize, depth + 1);
            if (inner >= 0) {
                return static_cast<long>(baseOffset) + inner;
            }
        }
    }
    return -1;
}

// The type a pointer type points to (0 when the type is no pointer).
ULONG PdbPointee(HANDLE symHandle, DWORD64 modBase, ULONG pointerType) {
    DWORD tag = 0;
    ULONG pointee = 0;
    if (SymGetTypeInfo(symHandle, modBase, pointerType, TI_GET_SYMTAG, &tag) && tag == 14 /* SymTagPointerType */ &&
        SymGetTypeInfo(symHandle, modBase, pointerType, TI_GET_TYPEID, &pointee)) {
        return pointee;
    }
    return 0;
}

// The offset of base class `baseName` (direct or indirect) within a type; -1 when it is none.
long PdbBaseOffset(HANDLE symHandle, DWORD64 modBase, ULONG typeIndex, const wchar_t* baseName, int depth) {
    DWORD count = 0;
    if (depth > 8 || !SymGetTypeInfo(symHandle, modBase, typeIndex, TI_GET_CHILDRENCOUNT, &count) || count == 0) {
        return -1;
    }
    std::vector<char> buffer(sizeof(TI_FINDCHILDREN_PARAMS) + count * sizeof(ULONG));
    auto* params = reinterpret_cast<TI_FINDCHILDREN_PARAMS*>(buffer.data());
    params->Count = count;
    params->Start = 0;
    if (!SymGetTypeInfo(symHandle, modBase, typeIndex, TI_FINDCHILDREN, params)) {
        return -1;
    }
    for (DWORD i = 0; i < count; ++i) {
        const ULONG child = params->ChildId[i];
        DWORD tag = 0;
        ULONG baseType = 0;
        DWORD baseOffset = 0;
        if (!SymGetTypeInfo(symHandle, modBase, child, TI_GET_SYMTAG, &tag) || tag != kSymTagBaseClass ||
            !SymGetTypeInfo(symHandle, modBase, child, TI_GET_TYPEID, &baseType) ||
            !SymGetTypeInfo(symHandle, modBase, child, TI_GET_OFFSET, &baseOffset)) {
            continue;
        }
        WCHAR* name = nullptr;
        bool match = false;
        if (SymGetTypeInfo(symHandle, modBase, baseType, TI_GET_SYMNAME, &name) && name != nullptr) {
            match = std::wcscmp(name, baseName) == 0;
            LocalFree(name);
        }
        if (match) {
            return static_cast<long>(baseOffset);
        }
        const long inner = PdbBaseOffset(symHandle, modBase, baseType, baseName, depth + 1);
        if (inner >= 0) {
            return static_cast<long>(baseOffset) + inner;
        }
    }
    return -1;
}

// The vtable slot of a virtual member function of a type (its first declaration); -1 when absent.
long PdbVirtualSlot(HANDLE symHandle, DWORD64 modBase, ULONG typeIndex, const wchar_t* function) {
    DWORD count = 0;
    if (!SymGetTypeInfo(symHandle, modBase, typeIndex, TI_GET_CHILDRENCOUNT, &count) || count == 0) {
        return -1;
    }
    std::vector<char> buffer(sizeof(TI_FINDCHILDREN_PARAMS) + count * sizeof(ULONG));
    auto* params = reinterpret_cast<TI_FINDCHILDREN_PARAMS*>(buffer.data());
    params->Count = count;
    params->Start = 0;
    if (!SymGetTypeInfo(symHandle, modBase, typeIndex, TI_FINDCHILDREN, params)) {
        return -1;
    }
    for (DWORD i = 0; i < count; ++i) {
        const ULONG child = params->ChildId[i];
        DWORD tag = 0;
        if (!SymGetTypeInfo(symHandle, modBase, child, TI_GET_SYMTAG, &tag) || tag != 5 /* SymTagFunction */) {
            continue;
        }
        WCHAR* name = nullptr;
        if (!SymGetTypeInfo(symHandle, modBase, child, TI_GET_SYMNAME, &name) || name == nullptr) {
            continue;
        }
        const bool match = std::wcscmp(name, function) == 0;
        LocalFree(name);
        DWORD offset = 0;
        if (match && SymGetTypeInfo(symHandle, modBase, child, TI_GET_VIRTUALBASEOFFSET, &offset)) {
            return static_cast<long>(offset / sizeof(void*));
        }
    }
    return -1;
}

// A global's address from the PDB (the name with or without a namespace in front); 0 when absent.
DWORD64 PdbGlobalAddress(HANDLE symHandle, DWORD64 modBase, const char* name, ULONG* typeIndex = nullptr) {
    PdbGlobalSearch search = {name, 0};
    const std::string mask = std::string("*") + name;
    SymEnumSymbols(symHandle, modBase, mask.c_str(), FindPdbGlobal, &search);
    if (typeIndex != nullptr) {
        *typeIndex = search.typeIndex;
    }
    return search.address;
}

void InstallLoginEnumHook();

void ResolveGameState() {
    if (g_GameState.resolved) {
        return;
    }
    g_GameState.resolved = true;
    HMODULE exe = GetModuleHandleA(nullptr);
    HANDLE symHandle = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(0x0F1F1F4F));
    if (!SymInitialize(symHandle, GetExeDir().c_str(), FALSE)) {
        return;
    }
    char path[MAX_PATH] = {};
    GetModuleFileNameA(exe, path, MAX_PATH);
    MODULEINFO info = {};
    K32GetModuleInformation(GetCurrentProcess(), exe, &info, sizeof(info));
    const DWORD64 base = SymLoadModuleEx(symHandle, nullptr, path, nullptr,
                                         static_cast<DWORD64>(reinterpret_cast<uintptr_t>(exe)), info.SizeOfImage,
                                         nullptr, 0);
    GameStateAccess& gs = g_GameState;
    if (base != 0) {
        PdbGlobalSearch manager = {"g_GFScriptManager", 0};
        SymEnumSymbols(symHandle, base, "*g_GFScriptManager", FindPdbGlobal, &manager);
        ULONG listType = 0;
        ULONG64 listSize = 0;
        const long listOffset =
            manager.address != 0
                ? PdbMemberInfo(symHandle, base, manager.typeIndex, L"m_Sequences", &listType, &listSize, 0)
                : -1;
        std::vector<char> symBuffer(sizeof(SYMBOL_INFO) + 256);
        auto* sym = reinterpret_cast<SYMBOL_INFO*>(symBuffer.data());
        sym->SizeOfStruct = sizeof(SYMBOL_INFO);
        sym->MaxNameLen = 255;
        if (listOffset >= 0 && listSize >= 8 && SymGetTypeFromName(symHandle, base, "GFScriptSequence", sym)) {
            gs.scriptManager = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(manager.address));
            gs.sequencesOffset = listOffset + static_cast<long>(listSize) - 8;  // head, size
            gs.seqLetterbox = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_Letterbox", 0);
            gs.seqSkippable = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_Skippable", 0);
            gs.seqPlaying = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_Playing", 0);
            gs.seqActive = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_Active", 0);
        }
        PdbGlobalSearch room = {"g_LocationCurrentRoomEntry", 0};
        SymEnumSymbols(symHandle, base, "*g_LocationCurrentRoomEntry", FindPdbGlobal, &room);
        const ULONG entryType = room.address != 0 ? PdbPointee(symHandle, base, room.typeIndex) : 0;
        ULONG runtimePointer = 0;
        const long runtimeOffset =
            entryType != 0 ? PdbMemberInfo(symHandle, base, entryType, L"Runtime", &runtimePointer, nullptr, 0) : -1;
        const ULONG runtimeType = runtimeOffset >= 0 ? PdbPointee(symHandle, base, runtimePointer) : 0;
        if (runtimeType != 0) {
            gs.roomEntry = reinterpret_cast<void* const*>(static_cast<uintptr_t>(room.address));
            gs.roomRuntimeOffset = runtimeOffset;
            gs.cameraMovingOffset = PdbMemberOffset(symHandle, base, runtimeType, L"m_CameraMoving", 0);
        }
        PdbGlobalSearch typeSelect = {"g_TypeSelect", 0};
        SymEnumSymbols(symHandle, base, "*g_TypeSelect", FindPdbGlobal, &typeSelect);
        if (typeSelect.address != 0) {
            gs.typeSelect = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(typeSelect.address));
            gs.typeSelectAnimatingOffset = PdbMemberOffset(symHandle, base, typeSelect.typeIndex, L"m_Animating", 0);
        }
        PdbGlobalSearch playerBase = {"g_PlayerBaseID", 0};
        SymEnumSymbols(symHandle, base, "*g_PlayerBaseID", FindPdbGlobal, &playerBase);
        gs.playerBase = reinterpret_cast<const unsigned int*>(static_cast<uintptr_t>(playerBase.address));
        PdbGlobalSearch shift = {"WidescreenHUDShiftPixelsFor", 0};
        SymEnumSymbols(symHandle, base, "*WidescreenHUDShiftPixelsFor*", FindPdbGlobal, &shift);
        gs.hudShift = shift.address != 0;
        sym->SizeOfStruct = sizeof(SYMBOL_INFO);
        sym->MaxNameLen = 255;
        if (SymGetTypeFromName(symHandle, base, "CUIFastTable", sym)) {
            ULONG64 vectorSize = 0;
            const long rows = PdbMemberInfo(symHandle, base, sym->TypeIndex, L"m_Rows", nullptr, &vectorSize, 0);
            if (rows >= 0 && vectorSize >= 12) {
                gs.tableRowsOffset = rows + static_cast<long>(vectorSize) - 12;  // first, last, end
            }
        }
        sym->SizeOfStruct = sizeof(SYMBOL_INFO);
        sym->MaxNameLen = 255;
        if (SymGetTypeFromName(symHandle, base, "UIFastTableRow", sym)) {
            SymGetTypeInfo(symHandle, base, sym->TypeIndex, TI_GET_LENGTH, &gs.rowSize);
            gs.rowSelectableOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"Selectable", 0);
        }
        gs.nnScreenUp = reinterpret_cast<const bool*>(
            static_cast<uintptr_t>(PdbGlobalAddress(symHandle, base, "g_NNScreenUp")));
        gs.cursorDrawFlag = reinterpret_cast<const unsigned char*>(
            static_cast<uintptr_t>(PdbGlobalAddress(symHandle, base, "g_MouseCursorDrawFlag")));
        gs.serverTickPauseDepth = reinterpret_cast<const int*>(
            static_cast<uintptr_t>(PdbGlobalAddress(symHandle, base, "g_ServerTickPauseDepth")));
        gs.locationInTransition = reinterpret_cast<const bool*>(
            static_cast<uintptr_t>(PdbGlobalAddress(symHandle, base, "g_LocationInTransition")));
        gs.playerShipWatched = reinterpret_cast<const uint8_t* const*>(
            static_cast<uintptr_t>(PdbGlobalAddress(symHandle, base, "g_PlayerShipWatcher")));
        gs.fadeAnimating = reinterpret_cast<const bool*>(
            static_cast<uintptr_t>(PdbGlobalAddress(symHandle, base, "g_FadeAnimating")));
        sym->SizeOfStruct = sizeof(SYMBOL_INFO);
        sym->MaxNameLen = 255;
        if (SymGetTypeFromName(symHandle, base, "IObjRW", sym)) {
            gs.watchableInObjRW = PdbBaseOffset(symHandle, base, sym->TypeIndex, L"CWatchable", 0);
            gs.inspectInObjRW = PdbBaseOffset(symHandle, base, sym->TypeIndex, L"IObjInspect", 0);
        }
        sym->SizeOfStruct = sizeof(SYMBOL_INFO);
        sym->MaxNameLen = 255;
        if (SymGetTypeFromName(symHandle, base, "IObjInspect", sym)) {
            gs.getTargetSlot = PdbVirtualSlot(symHandle, base, sym->TypeIndex, L"GetTarget");
        }
        gs.commandFocus = reinterpret_cast<void* const*>(
            static_cast<uintptr_t>(PdbGlobalAddress(symHandle, base, "g_HUDCmdMode1Filter")));
        gs.keyFocus = reinterpret_cast<void* const*>(
            static_cast<uintptr_t>(PdbGlobalAddress(symHandle, base, "g_KeyFocus")));
        ULONG loginType = 0;
        gs.loginMgr = reinterpret_cast<uint8_t*>(
            static_cast<uintptr_t>(PdbGlobalAddress(symHandle, base, "g_LoginMgr", &loginType)));
        if (gs.loginMgr != nullptr) {
            gs.loginClientBase = PdbBaseOffset(symHandle, base, loginType, L"CDPClient", 0);
        }
        SymUnloadModule64(symHandle, base);
    }
    SymCleanup(symHandle);
    const bool hudPick = gs.nnScreenUp != nullptr && gs.cursorDrawFlag != nullptr &&
                         gs.serverTickPauseDepth != nullptr && gs.locationInTransition != nullptr &&
                         gs.playerShipWatched != nullptr && gs.playerBase != nullptr;
    if (!hudPick) {
        gs.nnScreenUp = nullptr;
    }
    if (g_ProbeRole == "client") {
        InstallLoginEnumHook();
    }
    const bool scripts = gs.scriptManager != nullptr && gs.seqLetterbox >= 0 && gs.seqSkippable >= 0 &&
                         gs.seqPlaying >= 0 && gs.seqActive >= 0;
    if (!scripts) {
        gs.scriptManager = nullptr;
    }
    if (gs.cameraMovingOffset < 0) {
        gs.roomEntry = nullptr;
    }
    if (gs.typeSelectAnimatingOffset < 0) {
        gs.typeSelect = nullptr;
    }
    char msg[480];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"game_state_access\",\"source\":\"pdb\",\"script_sequences\":%s,\"room_camera\":%s,"
                  "\"main_menu\":%s,\"player_base\":%s,\"table_rows\":%s,\"hud_shift\":%s,\"hud_pick\":%s,"
                  "\"ship_position\":%s,\"target_slot\":%ld,\"login_mgr\":%s,\"fade\":%s",
                  scripts ? "true" : "false", gs.roomEntry != nullptr ? "true" : "false",
                  gs.typeSelect != nullptr ? "true" : "false", gs.playerBase != nullptr ? "true" : "false",
                  (gs.tableRowsOffset >= 0 && gs.rowSize > 0 && gs.rowSelectableOffset >= 0) ? "true" : "false",
                  gs.hudShift ? "true" : "false", hudPick ? "true" : "false",
                  (gs.playerShipWatched != nullptr && gs.watchableInObjRW >= 0 && gs.inspectInObjRW >= 0) ? "true"
                                                                                                         : "false",
                  gs.getTargetSlot, (gs.loginMgr != nullptr && gs.loginClientBase >= 0) ? "true" : "false",
                  gs.fadeAnimating != nullptr ? "true" : "false");
    WriteLogLine(msg);
}

// The HUD's pick state, the rule of HUDIsMousePickBlocked: blocked while a NeuroNet screen is up,
// the cursor is hidden (the cinematic camera modes), the local server tick is paused, a room
// transition runs, or the player is in space without a ship object (after the launch until the
// ship is created); free on a base. Unknown without the PDB symbols.
enum class HudPick { Unknown, Free, Blocked };

HudPick ReadHudPick(const char*& reason) {
    const GameStateAccess& gs = g_GameState;
    reason = "";
    if (gs.nnScreenUp == nullptr) {
        return HudPick::Unknown;
    }
    __try {
        if (*gs.nnScreenUp) {
            reason = "neuronet_screen";
        } else if (*gs.cursorDrawFlag == 0) {
            reason = "cursor_hidden";
        } else if (*gs.serverTickPauseDepth > 0) {
            reason = "server_tick_paused";
        } else if (*gs.locationInTransition) {
            reason = "location_transition";
        } else if ((*gs.playerBase & 0x3fffffffu) != 0) {
            return HudPick::Free;
        } else if (*gs.playerShipWatched == nullptr) {
            reason = "no_player_ship";
        } else {
            return HudPick::Free;
        }
        return HudPick::Blocked;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return HudPick::Unknown;
    }
}

// The player's ship position on a client, through the ship object's IObjInspect::GetPosition
// (the first virtual function; thiscall, returns a reference). False without a ship.
bool ReadClientShipPosition(float pos[3]) {
    const GameStateAccess& gs = g_GameState;
    if (gs.playerShipWatched == nullptr || gs.watchableInObjRW < 0 || gs.inspectInObjRW < 0) {
        return false;
    }
    using FnGetPosition = const float*(__fastcall*)(const void* self, void* unused);
    __try {
        const uint8_t* watched = *gs.playerShipWatched;
        if (watched == nullptr) {
            return false;
        }
        const uint8_t* inspect = watched - gs.watchableInObjRW + gs.inspectInObjRW;
        const auto getPosition = (*reinterpret_cast<FnGetPosition const* const*>(inspect))[0];
        const float* position = getPosition(inspect, nullptr);
        if (position == nullptr) {
            return false;
        }
        std::memcpy(pos, position, 3 * sizeof(float));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Whether the player's ship on a client has a target (IObjInspect::GetTarget); false without a
// ship or without the slot.
bool ReadClientShipTarget(bool& hasTarget) {
    const GameStateAccess& gs = g_GameState;
    hasTarget = false;
    if (gs.playerShipWatched == nullptr || gs.watchableInObjRW < 0 || gs.inspectInObjRW < 0 || gs.getTargetSlot < 0) {
        return false;
    }
    using FnGetTarget = int(__fastcall*)(const void* self, void* unused, void** outTarget);
    __try {
        const uint8_t* watched = *gs.playerShipWatched;
        if (watched == nullptr) {
            return false;
        }
        const uint8_t* inspect = watched - gs.watchableInObjRW + gs.inspectInObjRW;
        const auto getTarget = (*reinterpret_cast<FnGetTarget const* const*>(inspect))[gs.getTargetSlot];
        void* target = nullptr;
        getTarget(inspect, nullptr, &target);
        hasTarget = target != nullptr;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The answers to the client's host enumeration. g_LoginMgr is a static object of freelancer.exe:
// its CDPClient base creates and initializes its IDirectPlay8Client before the probe is loaded, so
// its message handler is not the probe's (HookDpnMessageHandler sees only the connection of
// RemoteServer.dll). The probe replaces OnAddHost (slot 3 of IDPMsgHandler) in the vtable of
// g_LoginMgr's CDPClient base instead; DALib's CDPClient::DispatchMsgs calls it on the game
// thread for each answer it has queued (IPv4 senders with a session name). Each call is logged
// as `dplay_message` (kind enum_hosts_response, the sender's address) and counted under
// `dplay.enum_hosts_response`.
constexpr size_t kOnAddHostSlot = 3;
using FnOnAddHost = void(__fastcall*)(void* self, void* unused, void* response);
FnOnAddHost g_RealOnAddHost = nullptr;

void __fastcall HookOnAddHost(void* self, void* unused, void* response) {
    // DPNMSG_ENUM_HOSTS_RESPONSE: dwSize, pAddressSender, ...
    void* sender = nullptr;
    if (response != nullptr) {
        ReadDwordsGuarded(static_cast<const uint8_t*>(response) + 4, reinterpret_cast<unsigned int*>(&sender), 1);
    }
    WriteLogLine("\"event\":\"dplay_message\",\"kind\":\"enum_hosts_response\",\"sender\":\"" +
                 JsonEscape(DirectPlayAddressUrl(sender)) + "\",\"frame\":" + std::to_string(g_TotalFrames));
    CountGameEvent("dplay.enum_hosts_response");
    g_RealOnAddHost(self, unused, response);
}

void InstallLoginEnumHook() {
    const GameStateAccess& gs = g_GameState;
    if (gs.loginMgr == nullptr || gs.loginClientBase < 0 || g_RealOnAddHost != nullptr) {
        return;
    }
    ReplaceVtableSlot(gs.loginMgr + gs.loginClientBase, kOnAddHostSlot, reinterpret_cast<void*>(&HookOnAddHost),
                      reinterpret_cast<void**>(&g_RealOnAddHost));
    WriteLogLine(std::string("\"event\":\"login_enum_hook\",\"ok\":") +
                 (g_RealOnAddHost != nullptr ? "true" : "false"));
}

// What plays on the client: letterboxed script sequences (and the first of them that Escape
// skips now), a room camera move, the main menu's animation, the full-screen fade.
struct AnimationState {
    bool known = false;
    int letterboxed = 0;
    const void* skippable = nullptr;
    bool cameraMoving = false;
    bool menuAnimating = false;
    bool fading = false;
};

bool ReadAnimationState(AnimationState& out) {
    const GameStateAccess& gs = g_GameState;
    out = AnimationState();
    __try {
        if (gs.scriptManager != nullptr) {
            const uint8_t* head = *reinterpret_cast<const uint8_t* const*>(gs.scriptManager + gs.sequencesOffset);
            const size_t size = *reinterpret_cast<const size_t*>(gs.scriptManager + gs.sequencesOffset + 4);
            const uint8_t* node = head != nullptr ? *reinterpret_cast<const uint8_t* const*>(head) : nullptr;
            for (size_t i = 0; i < size && i < 64 && node != nullptr && node != head; ++i) {
                const uint8_t* sequence = *reinterpret_cast<const uint8_t* const*>(node + 8);
                if (sequence != nullptr && sequence[gs.seqLetterbox] != 0 && sequence[gs.seqActive] != 0) {
                    ++out.letterboxed;
                    if (out.skippable == nullptr && sequence[gs.seqPlaying] != 0 && sequence[gs.seqSkippable] != 0) {
                        out.skippable = sequence;
                    }
                }
                node = *reinterpret_cast<const uint8_t* const*>(node);
            }
        }
        if (gs.roomEntry != nullptr && *gs.roomEntry != nullptr) {
            const uint8_t* runtime =
                *reinterpret_cast<const uint8_t* const*>(static_cast<const uint8_t*>(*gs.roomEntry) + gs.roomRuntimeOffset);
            out.cameraMoving = runtime != nullptr && runtime[gs.cameraMovingOffset] != 0;
        }
        out.menuAnimating = gs.typeSelect != nullptr && gs.typeSelect[gs.typeSelectAnimatingOffset] != 0;
        out.fading = gs.fadeAnimating != nullptr && *gs.fadeAnimating;
        out.known = gs.scriptManager != nullptr;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The entry rows of a CUIFastTable (rows below the header with Selectable set); -1 when unreadable.
int ReadTableEntryRows(const void* table) {
    const GameStateAccess& gs = g_GameState;
    if (table == nullptr || gs.tableRowsOffset < 0 || gs.rowSize == 0 || gs.rowSelectableOffset < 0) {
        return -1;
    }
    __try {
        const auto* rows = static_cast<const uint8_t*>(table) + gs.tableRowsOffset;
        const uint8_t* first = *reinterpret_cast<const uint8_t* const*>(rows);
        const uint8_t* last = *reinterpret_cast<const uint8_t* const*>(rows + 4);
        if (first == nullptr || last < first) {
            return 0;
        }
        const size_t count = (std::min)(static_cast<size_t>((last - first) / gs.rowSize), static_cast<size_t>(4096));
        int entries = 0;
        for (size_t i = 1; i < count; ++i) {
            entries += first[i * gs.rowSize + gs.rowSelectableOffset] != 0 ? 1 : 0;
        }
        return entries;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

bool ReadClientBase(unsigned int& baseId) {
    if (g_GameState.playerBase == nullptr) {
        return false;
    }
    __try {
        baseId = *g_GameState.playerBase;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool RttiHasBase(const void* object, const char* decoratedName);
std::string Win3DNameOf(const void* object);
void* Win3DParentOf(const void* object);

// The widescreen shift of a registry object in pixels, the rule of WidescreenHUDShiftPixelsFor
// (Space/HUD/WidescreenHUDShiftScope.cpp): on a surface wider than 4:3 the corner windows are
// drawn and picked half the spare width to the side: HUD_Status and the NeuroNet buttons
// (CNNMainButton) to the right, HUD_Target, HUD_ContactList and the comm window
// (CHUD_Receiver) to the left, the main menu column (CTypeSelect) to the left with its "Version"
// caption to the right; the centred children (SpecialModeText, SpecialModeTextCancel,
// ScaledBackground) keep their place. A NeuroNet button flying to an open panel loses its shift
// on the way; that is left out.
int HudShiftPixels(const void* object) {
    if (!g_GameState.hudShift || object == nullptr || g_ClientHeight <= 0 ||
        g_ClientWidth * 3 <= g_ClientHeight * 4) {
        return 0;
    }
    const void* root = object;
    bool version = false;
    for (const void* walk = object; walk != nullptr; walk = Win3DParentOf(walk)) {
        const std::string name = Win3DNameOf(walk);
        if (name == "SpecialModeText" || name == "SpecialModeTextCancel" || name == "ScaledBackground") {
            return 0;
        }
        version = version || name == "Version";
        root = walk;
    }
    const std::string rootName = Win3DNameOf(root);
    int share = 0;
    if (rootName == "HUD_Status" || RttiHasBase(root, ".?AVCNNMainButton@@")) {
        share = 1;
    } else if (rootName == "HUD_Target" || rootName == "HUD_ContactList" ||
               RttiHasBase(root, ".?AVCHUD_Receiver@@")) {
        share = -1;
    } else if (RttiHasBase(root, ".?AVCTypeSelect@@")) {
        share = version ? 1 : -1;
    }
    const double equivalent = g_ClientHeight * 4.0 / 3.0;
    const double spare = std::floor((g_ClientWidth - equivalent) * 0.5);
    return spare >= 1.0 ? share * static_cast<int>(spare) : 0;
}

// The animation state of the current frame (TickClientState).
AnimationState g_Animation;
// The last frame on which something of g_Animation played. One animation can follow another
// within a few frames (the main menu's slide starts after the boot fade-in has ended), so
// `animation = none` asks for kAnimationQuietFrames frames without one.
int g_AnimationBusyFrame = 0;
constexpr int kAnimationQuietFrames = 15;

bool AnimationBusy(const AnimationState& a) {
    return a.letterboxed > 0 || a.cameraMoving || a.menuAnimating || a.fading;
}
void InjectSingleKey(int vk, bool down);

// Escape for a skippable sequence (skip_animations): one press, released two frames later; a
// sequence still playing kSkipRepeatFrames later gets another, at most kSkipMaxPresses.
constexpr int kSkipRepeatFrames = 30;
constexpr int kSkipMaxPresses = 3;
const void* g_SkipTarget = nullptr;
int g_SkipPresses = 0;
int g_SkipPressFrame = 0;
bool g_SkipKeyDown = false;
bool g_ClientBaseKnown = false;
unsigned int g_ClientBase = 0;
bool g_ClientLaunched = false;
// The player had a ship in space since the last base change (a single-player run that starts in
// space docks without a launch before).
bool g_ClientShipSeen = false;
// The HUD's pick state of the current frame (ReadHudPick); a change is logged as `hud_pick`.
HudPick g_HudPick = HudPick::Unknown;
const char* g_HudPickReason = "";
int g_HudPickSinceFrame = 0;

// Once per frame on the client: the HUD's pick state, animation events (animation_started / animation_ended when the
// first letterboxed sequence starts and the last one ends), the skip, and in a multiplayer
// client, and in single player without trace, the player's moves from g_PlayerBaseID
// (entered_base, launched, docked).
void TickClientState() {
    if (g_ProbeRole == "server") {
        return;
    }
    ResolveGameState();
    const char* reason = "";
    const HudPick pick = ReadHudPick(reason);
    if (pick != g_HudPick || std::strcmp(reason, g_HudPickReason) != 0) {
        WriteLogLine(std::string("\"event\":\"hud_pick\",\"state\":\"") +
                     (pick == HudPick::Free ? "free" : pick == HudPick::Blocked ? "blocked" : "unknown") +
                     "\",\"reason\":\"" + reason + "\",\"frames_before\":" +
                     std::to_string(g_TotalFrames - g_HudPickSinceFrame) + ",\"frame\":" +
                     std::to_string(g_TotalFrames));
        g_HudPick = pick;
        g_HudPickReason = reason;
        g_HudPickSinceFrame = g_TotalFrames;
    }
    const AnimationState before = g_Animation;
    AnimationState now;
    if (ReadAnimationState(now)) {
        g_Animation = now;
    }
    if (AnimationBusy(g_Animation)) {
        g_AnimationBusyFrame = g_TotalFrames;
    }
    if (AnimationBusy(g_Animation) != AnimationBusy(before)) {
        WriteLogLine(std::string("\"event\":\"animation_busy\",\"busy\":") +
                     (AnimationBusy(g_Animation) ? "true" : "false") + ",\"letterboxed\":" +
                     std::to_string(g_Animation.letterboxed) + ",\"camera_moving\":" +
                     (g_Animation.cameraMoving ? "true" : "false") + ",\"menu\":" +
                     (g_Animation.menuAnimating ? "true" : "false") + ",\"fading\":" +
                     (g_Animation.fading ? "true" : "false") + ",\"frame\":" + std::to_string(g_TotalFrames));
    }
    if (g_Animation.known && (before.letterboxed > 0) != (g_Animation.letterboxed > 0)) {
        const char* name = g_Animation.letterboxed > 0 ? "animation_started" : "animation_ended";
        WriteGameEvent(std::string("\"event\":\"") + name + "\",\"frame\":" + std::to_string(g_TotalFrames));
        CountGameEvent(name);
    }
    if (g_SkipKeyDown && g_TotalFrames - g_SkipPressFrame >= 2) {
        InjectSingleKey(VK_ESCAPE, false);
        g_SkipKeyDown = false;
    }
    if (g_Config.skipAnimations && g_Animation.skippable != nullptr && !g_SkipKeyDown) {
        if (g_Animation.skippable != g_SkipTarget) {
            g_SkipTarget = g_Animation.skippable;
            g_SkipPresses = 0;
        }
        if (g_SkipPresses < kSkipMaxPresses &&
            (g_SkipPresses == 0 || g_TotalFrames - g_SkipPressFrame >= kSkipRepeatFrames)) {
            ++g_SkipPresses;
            g_SkipPressFrame = g_TotalFrames;
            g_SkipKeyDown = true;
            InjectSingleKey(VK_ESCAPE, true);
            WriteGameEvent("\"event\":\"animation_skip\",\"press\":" + std::to_string(g_SkipPresses) +
                           ",\"frame\":" + std::to_string(g_TotalFrames));
            CountGameEvent("animation_skip");
        }
    }
    // Single player with trace = true has these events from the trace (NotePlayerChange).
    if (g_ProbeRole != "client" && g_Config.trace) {
        return;
    }
    unsigned int base = 0;
    if (!ReadClientBase(base)) {
        return;
    }
    if (base == 0 && !g_ClientShipSeen) {
        float pos[3];
        g_ClientShipSeen = ReadClientShipPosition(pos);
    }
    if (g_ClientBaseKnown && base == g_ClientBase) {
        return;
    }
    const char* change = nullptr;
    if (base != 0 && (!g_ClientBaseKnown || g_ClientBase == 0)) {
        change = g_ClientLaunched || g_ClientShipSeen ? "docked" : "entered_base";
        g_ClientShipSeen = false;
    } else if (base == 0 && g_ClientBaseKnown && g_ClientBase != 0) {
        change = "launched";
        g_ClientLaunched = true;
    }
    g_ClientBaseKnown = true;
    g_ClientBase = base;
    WriteTraceLine("\"event\":\"client_base\",\"base\":" + std::to_string(base));
    if (change != nullptr) {
        WriteLogLine(std::string("\"event\":\"") + change + "\",\"base\":" + std::to_string(base) +
                     ",\"side\":\"client\",\"frame\":" + std::to_string(g_TotalFrames));
        CountGameEvent(change);
    }
}

// The MSVC x86 RTTI of a polymorphic object: vftable[-1] is the complete object locator
// (+0x0c type descriptor, +0x10 class hierarchy descriptor); a type descriptor's decorated name
// is at +8 (".?AVCNNButtonControl@@"). Copies the undecorated class name and tells whether
// requiredBase is among the bases; false on unreadable memory.
bool ReadRttiClassName(const void* object, char* out, size_t outSize, const char* requiredBase,
                       bool* hasBase) {
    out[0] = '\0';
    *hasBase = false;
    __try {
        const auto* vtable = *reinterpret_cast<const uintptr_t* const*>(object);
        const auto* locator = reinterpret_cast<const uint32_t*>(vtable[-1]);
        const char* name = reinterpret_cast<const char*>(static_cast<uintptr_t>(locator[3]) + 8);
        if (std::strncmp(name, ".?AV", 4) == 0 || std::strncmp(name, ".?AU", 4) == 0) {
            name += 4;
        }
        size_t n = 0;
        while (name[n] != '\0' && !(name[n] == '@' && name[n + 1] == '@') && n + 1 < outSize) {
            out[n] = name[n];
            ++n;
        }
        out[n] = '\0';
        const auto* hierarchy = reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(locator[4]));
        const uint32_t count = hierarchy[2];
        const auto* bases = reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(hierarchy[3]));
        for (uint32_t i = 0; i < count && i < 64; ++i) {
            const auto* descriptor = reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(bases[i]));
            const char* baseName = reinterpret_cast<const char*>(static_cast<uintptr_t>(descriptor[0]) + 8);
            if (std::strcmp(baseName, requiredBase) == 0) {
                *hasBase = true;
                break;
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out[0] = '\0';
        return false;
    }
}

// True when the object's class is `base` (an RTTI type name such as ".?AVCTextWin@@") or derives
// from it.
bool RttiHasBase(const void* object, const char* base) {
    char className[128];
    bool hasBase = false;
    return ReadRttiClassName(object, className, sizeof(className), base, &hasBase) && hasBase;
}

struct ControlInfo {
    void* object = nullptr;
    std::string name;
    std::string className;
    std::string parentName;
    std::vector<std::string> ancestors;
    bool isWinControl = false;
    long long userData = 0;
    int minX = 0, minY = 0, maxX = 0, maxY = 0;
    int hits = 0;
    bool described = false;
};

std::string Win3DNameOf(const void* object) {
    if (object == nullptr) {
        return std::string();
    }
    const char* name = static_cast<const char*>(object) + g_Win3D.nameOffset;
    size_t n = 0;
    while (n < 32 && name[n] != '\0') {
        ++n;
    }
    return std::string(name, n);
}

void* Win3DParentOf(const void* object) {
    return *reinterpret_cast<void* const*>(static_cast<const char*>(object) + g_Win3D.parentOffset);
}

void UpdateClientDimensionsFromWindow();
void SetVirtualMousePosition(int px, int py, bool triggerMoveEvent);

// One sweep of the virtual mouse: the points and what the hover was at each. With `stopObject`
// set the sweep ends at the first point whose hover is that object, with `stopAt` at the first
// point whose hover matches that step's selector; `found` is that point (the mouse stays there).
struct HoverSweep {
    std::vector<std::pair<int, int>> points;
    size_t next = 0;
    bool readPending = false;
    std::vector<ControlInfo> controls;
    std::unordered_map<void*, size_t> index;
    const ProbeStep* stopAt = nullptr;
    void* stopObject = nullptr;
    bool found = false;
    int foundX = 0;
    int foundY = 0;
    size_t foundControl = 0;
};
HoverSweep g_Sweep;

// The step's region in client pixels.
struct PixelRect {
    int x0, y0, x1, y1;
};

PixelRect StepRegionPixels(const ProbeStep& step) {
    UpdateClientDimensionsFromWindow();
    const int w = (std::max)(g_ClientWidth, 64);
    const int h = (std::max)(g_ClientHeight, 64);
    return {static_cast<int>(step.region[0] * w), static_cast<int>(step.region[1] * h),
            static_cast<int>(step.region[2] * w), static_cast<int>(step.region[3] * h)};
}

// Starts a sweep over the points of a grid with the given spacing whose first point lies half a
// spacing inside the step's region, limited to `area`. False when the hover cannot be read in
// this build.
bool StartHoverSweepGrid(const ProbeStep& step, int spacing, const PixelRect& area) {
    ResolveGameCursor();
    ResolveWin3DAccess();
    g_Sweep = HoverSweep();
    if (!g_Win3D.ok) {
        return false;
    }
    const PixelRect region = StepRegionPixels(step);
    const int x0 = (std::max)(area.x0, region.x0);
    const int y0 = (std::max)(area.y0, region.y0);
    const int x1 = (std::min)(area.x1, region.x1);
    const int y1 = (std::min)(area.y1, region.y1);
    for (int y = region.y0 + spacing / 2; y < y1; y += spacing) {
        if (y < y0) {
            continue;
        }
        for (int x = region.x0 + spacing / 2; x < x1; x += spacing) {
            if (x >= x0) {
                g_Sweep.points.emplace_back(x, y);
            }
        }
    }
    return true;
}

// Starts a sweep over the step's region (normalized; default the whole client area) at the
// step's grid spacing.
bool StartHoverSweep(const ProbeStep& step) {
    return StartHoverSweepGrid(step, step.grid, StepRegionPixels(step));
}

// Fills in name, class, user data, parent and ancestors of a hovered object (once).
void DescribeControl(ControlInfo& info) {
    if (info.described) {
        return;
    }
    info.described = true;
    info.name = Win3DNameOf(info.object);
    char className[128];
    bool isWinControl = false;
    ReadRttiClassName(info.object, className, sizeof(className), ".?AVCWinControl@@", &isWinControl);
    info.className = className;
    info.isWinControl = isWinControl;
    if (isWinControl && g_Win3D.userDataOffset >= 0) {
        info.userData =
            *reinterpret_cast<const int*>(static_cast<const char*>(info.object) + g_Win3D.userDataOffset);
    }
    void* parent = Win3DParentOf(info.object);
    info.parentName = Win3DNameOf(parent);
    for (int depth = 0; parent != nullptr && depth < 16; ++depth) {
        info.ancestors.push_back(Win3DNameOf(parent));
        parent = Win3DParentOf(parent);
    }
}

bool ControlMatches(const ControlInfo& info, const ProbeStep& step);

// One frame of the sweep: records the hover of the last point and moves to the next one.
// True when every point has been read, or when the sweep has found its object.
bool AdvanceHoverSweep() {
    if (g_Sweep.readPending) {
        const std::pair<int, int>& p = g_Sweep.points[g_Sweep.next - 1];
        void* hovered = *g_Win3D.hover;
        if (hovered != nullptr) {
            auto it = g_Sweep.index.find(hovered);
            if (it == g_Sweep.index.end()) {
                it = g_Sweep.index.emplace(hovered, g_Sweep.controls.size()).first;
                ControlInfo info;
                info.object = hovered;
                info.minX = info.maxX = p.first;
                info.minY = info.maxY = p.second;
                g_Sweep.controls.push_back(info);
            }
            ControlInfo& info = g_Sweep.controls[it->second];
            info.minX = (std::min)(info.minX, p.first);
            info.maxX = (std::max)(info.maxX, p.first);
            info.minY = (std::min)(info.minY, p.second);
            info.maxY = (std::max)(info.maxY, p.second);
            ++info.hits;
            bool found = g_Sweep.stopObject != nullptr && hovered == g_Sweep.stopObject;
            if (!found && g_Sweep.stopAt != nullptr) {
                DescribeControl(info);
                found = ControlMatches(info, *g_Sweep.stopAt);
            }
            if (found) {
                g_Sweep.found = true;
                g_Sweep.foundX = p.first;
                g_Sweep.foundY = p.second;
                g_Sweep.foundControl = it->second;
                g_Sweep.next = g_Sweep.points.size();
            }
        }
        g_Sweep.readPending = false;
    }
    if (g_Sweep.next < g_Sweep.points.size()) {
        const std::pair<int, int>& p = g_Sweep.points[g_Sweep.next++];
        SetVirtualMousePosition(p.first, p.second, true);
        g_Sweep.readPending = true;
        return false;
    }
    // The names, classes and ancestors, read while the objects still exist.
    for (ControlInfo& info : g_Sweep.controls) {
        DescribeControl(info);
    }
    return true;
}

bool ControlMatches(const ControlInfo& info, const ProbeStep& step) {
    if (!step.controlName.empty() && _stricmp(info.name.c_str(), step.controlName.c_str()) != 0) {
        return false;
    }
    if (!step.controlClass.empty() && _stricmp(info.className.c_str(), step.controlClass.c_str()) != 0) {
        return false;
    }
    if (!step.controlParent.empty()) {
        bool found = false;
        for (const std::string& ancestor : info.ancestors) {
            if (_stricmp(ancestor.c_str(), step.controlParent.c_str()) == 0) {
                found = true;
                break;
            }
        }
        if (!found) {
            return false;
        }
    }
    if (step.hasControlData && (!info.isWinControl || info.userData != step.controlData)) {
        return false;
    }
    return true;
}

std::string ControlJson(const ControlInfo& info, int x, int y) {
    char buf[640];
    std::snprintf(buf, sizeof(buf),
                  "\"name\":\"%s\",\"class\":\"%s\",\"parent\":\"%s\",\"user_data\":%lld,"
                  "\"x\":%d,\"y\":%d,\"norm\":[%.4f,%.4f],\"rect\":[%d,%d,%d,%d],\"hits\":%d",
                  JsonEscape(info.name).c_str(), JsonEscape(info.className).c_str(),
                  JsonEscape(info.parentName).c_str(), info.isWinControl ? info.userData : -1LL, x, y,
                  static_cast<double>(x) / (std::max)(g_ClientWidth, 1),
                  static_cast<double>(y) / (std::max)(g_ClientHeight, 1), info.minX, info.minY,
                  info.maxX, info.maxY, info.hits);
    return buf;
}

// The objects a dump_controls sweep hit, each with the middle of its hit extent.
void DumpSweptControls(int stepOrder) {
    const std::vector<ControlInfo>& controls = g_Sweep.controls;
    char head[200];
    std::snprintf(head, sizeof(head),
                  "\"event\":\"dump_controls\",\"step\":%d,\"source\":\"sweep\",\"ok\":%s,\"count\":%u,\"frame\":%d",
                  stepOrder, g_Win3D.ok ? "true" : "false", static_cast<unsigned>(controls.size()),
                  g_TotalFrames);
    WriteLogLine(head);
    for (const ControlInfo& info : controls) {
        WriteLogLine("\"event\":\"control\",\"step\":" + std::to_string(stepOrder) + "," +
                     ControlJson(info, (info.minX + info.maxX) / 2, (info.minY + info.maxY) / 2));
    }
}

// ---------------------------------------------------------------------------
// Direct lookup through the Win3D registry
// ---------------------------------------------------------------------------
//
// Win3D keeps every interface object in a registry list (g_Registry in Win3D.cpp: a count and a
// chain of nodes {prev +0, next +4, payload +8}, the payload being the CWin3D), which Win3DPick
// walks. The probe reads that list (data only; the addresses and member offsets come from
// freelancer.pdb), takes the objects that are active and visible with every ancestor visible
// (and pickable for a click), and projects each one's position (Placement.translation) to the
// screen with the interface camera g_Win3DSceneCamera. The cursor ray is the camera rotation
// times CSpaceCamera::ScreenToNearPlane's point, so a position p in camera axes lies under the
// screen point (ScreenCenterX + XScale * p.x / -p.z, ScreenCenterY + YScale * p.y / -p.z).

constexpr unsigned char kWin3DActive = 0x01;
constexpr unsigned char kWin3DVisible = 0x02;
constexpr unsigned char kWin3DPickable = 0x08;
constexpr long kTransformTranslation = 0x24;  // Transform: rotation (3 x 3 floats), translation
constexpr int kRegistryMaxObjects = 4096;

// The registry's objects in list order; false when the list cannot be read.
bool ReadRegistryObjects(void** out, int& count) {
    count = 0;
    __try {
        const auto* node = *reinterpret_cast<const uint8_t* const*>(g_Win3D.registry + 4);
        while (node != nullptr && count < kRegistryMaxObjects) {
            out[count++] = *reinterpret_cast<void* const*>(node + 8);
            node = *reinterpret_cast<const uint8_t* const*>(node + 4);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

struct Win3DCameraView {
    float rotation[9];
    float centerX;
    float centerY;
    float xScale;
    float yScale;
};

bool ReadWin3DCamera(Win3DCameraView& view) {
    __try {
        std::memcpy(view.rotation, g_Win3D.camera + g_Win3D.camRotationOffset, sizeof(view.rotation));
        view.centerX = *reinterpret_cast<const float*>(g_Win3D.camera + g_Win3D.camCenterXOffset);
        view.centerY = *reinterpret_cast<const float*>(g_Win3D.camera + g_Win3D.camCenterYOffset);
        view.xScale = *reinterpret_cast<const float*>(g_Win3D.camera + g_Win3D.camXScaleOffset);
        view.yScale = *reinterpret_cast<const float*>(g_Win3D.camera + g_Win3D.camYScaleOffset);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The screen point of an interface position; false behind the camera.
bool ProjectWin3DPoint(const Win3DCameraView& view, const float position[3], int& x, int& y) {
    double axes[3];
    for (int i = 0; i < 3; ++i) {
        axes[i] = static_cast<double>(view.rotation[i]) * position[0] +
                  static_cast<double>(view.rotation[3 + i]) * position[1] +
                  static_cast<double>(view.rotation[6 + i]) * position[2];
    }
    if (!(axes[2] < -1e-6)) {
        return false;
    }
    x = static_cast<int>(std::lround(view.centerX + view.xScale * axes[0] / -axes[2]));
    y = static_cast<int>(std::lround(view.centerY + view.yScale * axes[1] / -axes[2]));
    return true;
}

// A registry object: flags, shown (active, visible, every ancestor visible), screen point.
struct RegistryControl {
    ControlInfo info;
    unsigned char flags = 0;
    bool shown = false;
    bool onScreen = false;
    int x = 0;
    int y = 0;
};

// The registry's objects; false without registry access.
bool CollectRegistryControls(std::vector<RegistryControl>& out) {
    out.clear();
    if (!g_Win3D.registryOk) {
        return false;
    }
    static void* objects[kRegistryMaxObjects];
    int count = 0;
    if (!ReadRegistryObjects(objects, count)) {
        return false;
    }
    Win3DCameraView view = {};
    const bool haveView = ReadWin3DCamera(view);
    out.reserve(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) {
        if (objects[i] == nullptr) {
            continue;
        }
        RegistryControl rc;
        rc.info.object = objects[i];
        const auto* base = static_cast<const uint8_t*>(objects[i]);
        rc.flags = base[g_Win3D.flagsOffset];
        bool chainVisible = true;
        const void* walk = objects[i];
        for (int depth = 0; walk != nullptr && depth < 32; ++depth) {
            if ((static_cast<const uint8_t*>(walk)[g_Win3D.flagsOffset] & kWin3DVisible) == 0) {
                chainVisible = false;
                break;
            }
            walk = Win3DParentOf(walk);
        }
        rc.shown = (rc.flags & kWin3DActive) != 0 && chainVisible;
        if (rc.shown && haveView) {
            float position[3];
            std::memcpy(position, base + g_Win3D.placementOffset + kTransformTranslation, sizeof(position));
            DescribeControl(rc.info);
            if (g_Win3D.richRectOffset >= 0 && RttiHasBase(objects[i], ".?AVCBaseRichTextWin@@")) {
                float rect[4];
                std::memcpy(rect, base + g_Win3D.richRectOffset, sizeof(rect));
                position[0] += (rect[2] - rect[0]) / 2.0f;
                position[1] -= (rect[1] - rect[3]) / 2.0f;
            } else if (g_Win3D.nnTextWidthOffset >= 0 && g_Win3D.nnTextHeightOffset >= 0 &&
                       RttiHasBase(objects[i], ".?AVCNNTextControl@@")) {
                float offset[3];
                std::memcpy(offset, base + g_Win3D.controlOffsetOffset, sizeof(offset));
                position[0] += offset[0] + *reinterpret_cast<const float*>(base + g_Win3D.nnTextWidthOffset) / 2.0f;
                position[1] += offset[1] - *reinterpret_cast<const float*>(base + g_Win3D.nnTextHeightOffset) / 2.0f;
                position[2] += offset[2];
            } else if (g_Win3D.textWidthOffset >= 0 && g_Win3D.textHeightOffset >= 0 &&
                       RttiHasBase(objects[i], ".?AVCTextWin@@")) {
                position[0] += *reinterpret_cast<const float*>(base + g_Win3D.textWidthOffset) / 2.0f;
                position[1] -= *reinterpret_cast<const float*>(base + g_Win3D.textHeightOffset) / 2.0f;
            } else if (rc.info.isWinControl) {
                float offset[3];
                float hitOffset[3];
                std::memcpy(offset, base + g_Win3D.controlOffsetOffset, sizeof(offset));
                std::memcpy(hitOffset, base + g_Win3D.hitOffsetOffset, sizeof(hitOffset));
                for (int axis = 0; axis < 3; ++axis) {
                    position[axis] += offset[axis] + hitOffset[axis];
                }
            }
            rc.onScreen = ProjectWin3DPoint(view, position, rc.x, rc.y);
            rc.x += HudShiftPixels(objects[i]);
        }
        out.push_back(rc);
    }
    return true;
}

enum class RegistryFind { Found, Absent, Unavailable };

// The step's control in the registry: shown (and pickable for a click) and matching the selector.
// Of several, the first in registry order whose screen point lies within the step's region, else
// the first at most kRegionMargin pixels outside it, else the one nearest to the region's centre
// (a text button's point lies off its text while its width is not yet measured).
constexpr int kRegionMargin = 64;

RegistryFind FindRegistryControl(const ProbeStep& step, bool pickable, RegistryControl& found) {
    std::vector<RegistryControl> controls;
    if (!CollectRegistryControls(controls)) {
        return RegistryFind::Unavailable;
    }
    const PixelRect region = StepRegionPixels(step);
    auto within = [&region](const RegistryControl& rc, int margin) {
        return rc.onScreen && rc.x >= region.x0 - margin && rc.x < region.x1 + margin && rc.y >= region.y0 - margin &&
               rc.y < region.y1 + margin;
    };
    auto distance = [&region](const RegistryControl& rc) {
        const double dx = rc.x - (region.x0 + region.x1) / 2.0;
        const double dy = rc.y - (region.y0 + region.y1) / 2.0;
        return dx * dx + dy * dy;
    };
    const RegistryControl* best = nullptr;
    int bestRank = 3;
    for (const RegistryControl& rc : controls) {
        if (!rc.shown || (pickable && (rc.flags & kWin3DPickable) == 0) || !ControlMatches(rc.info, step)) {
            continue;
        }
        // A table counts once it holds min_rows entries (a server list filled by the enumeration).
        if (step.minRows > 0 && ReadTableEntryRows(rc.info.object) < step.minRows) {
            continue;
        }
        const int rank = within(rc, 0) ? 0 : within(rc, kRegionMargin) ? 1 : 2;
        if (rank < bestRank || (rank == 2 && bestRank == 2 && distance(rc) < distance(*best))) {
            best = &rc;
            bestRank = rank;
            if (rank == 0) {
                break;
            }
        }
    }
    if (best == nullptr) {
        return RegistryFind::Absent;
    }
    found = *best;
    return RegistryFind::Found;
}

// The point the mouse goes to for a registry object: its screen point, or, when that lies outside
// the step's region (the middle of a whole table, of which the region picks one row), the
// region's centre.
void DirectClickPoint(const ProbeStep& step, const RegistryControl& rc, int& x, int& y) {
    const PixelRect region = StepRegionPixels(step);
    x = rc.x;
    y = rc.y;
    if (rc.onScreen && x >= region.x0 && x < region.x1 && y >= region.y0 && y < region.y1) {
        return;
    }
    x = (region.x0 + region.x1) / 2;
    y = (region.y0 + region.y1) / 2;
}

// dump_controls from the registry: every shown object with its flags and screen point.
void DumpRegistryControls(int stepOrder, const std::vector<RegistryControl>& controls) {
    Win3DCameraView view = {};
    ReadWin3DCamera(view);
    int shown = 0;
    for (const RegistryControl& rc : controls) {
        shown += rc.shown ? 1 : 0;
    }
    char head[400];
    std::snprintf(head, sizeof(head),
                  "\"event\":\"dump_controls\",\"step\":%d,\"source\":\"registry\",\"ok\":true,\"count\":%d,"
                  "\"registry_objects\":%u,\"camera\":{\"center\":[%.1f,%.1f],\"scale\":[%.2f,%.2f],"
                  "\"rotation_diagonal\":[%.3f,%.3f,%.3f]},\"frame\":%d",
                  stepOrder, shown, static_cast<unsigned>(controls.size()), view.centerX, view.centerY,
                  view.xScale, view.yScale, view.rotation[0], view.rotation[4], view.rotation[8], g_TotalFrames);
    WriteLogLine(head);
    for (const RegistryControl& rc : controls) {
        ControlInfo info = rc.info;
        DescribeControl(info);
        info.minX = info.maxX = rc.x;
        info.minY = info.maxY = rc.y;
        info.hits = 0;
        WriteLogLine("\"event\":\"control\",\"step\":" + std::to_string(stepOrder) + "," +
                     ControlJson(info, rc.x, rc.y) + ",\"flags\":" + std::to_string(rc.flags) +
                     ",\"shown\":" + (rc.shown ? "true" : "false") + ",\"on_screen\":" +
                     (rc.onScreen ? "true" : "false"));
    }
}

// ---------------------------------------------------------------------------
// Open prompts
// ---------------------------------------------------------------------------
//
// The NeuroNet dialogs that wait for an answer (NN_Prompt, NN_Error, NN_Confirm,
// NN_NetworkOperation) and their texts: the texts of the shown controls below the dialog, a
// CNNTextControl's FontString text and the text nodes of a CRichTextWin's content list.
const char* const kPromptNames[] = {"NN_Prompt", "NN_Error", "NN_Confirm", "NN_NetworkOperation"};
constexpr size_t kPromptTextMaxChars = 400;

struct OpenPrompt {
    const void* object = nullptr;
    std::string name;
    std::string text;
};

// Copies at most limit characters of a wide text into buffer (terminated); false when unreadable.
bool CopyWideTextGuarded(const wchar_t* text, wchar_t* buffer, size_t limit) {
    buffer[0] = L'\0';
    __try {
        size_t i = 0;
        for (; i < limit && text != nullptr && text[i] != L'\0'; ++i) {
            buffer[i] = text[i];
        }
        buffer[i] = L'\0';
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        buffer[0] = L'\0';
        return false;
    }
}

// At most maxChars characters of a wide text, as UTF-8; "" when unreadable.
std::string ReadWideTextGuarded(const wchar_t* text, size_t maxChars) {
    wchar_t buffer[kPromptTextMaxChars + 1] = {};
    if (!CopyWideTextGuarded(text, buffer, (std::min)(maxChars, kPromptTextMaxChars))) {
        return std::string();
    }
    return WideToUtf8(buffer);
}

// The characters of a game std::wstring. The probe is built with the game's
// _ITERATOR_DEBUG_LEVEL, so its own std::wstring has the same layout: a container proxy pointer
// when the level is above 0, then 8 inline characters or a pointer, the size and the capacity.
constexpr int kWstringProxyWords = static_cast<int>((sizeof(std::wstring) - 24) / sizeof(void*));

std::string ReadStdWstring(const uint8_t* str) {
    unsigned int words[7] = {};
    if (str == nullptr || !ReadDwordsGuarded(str, words, 6 + kWstringProxyWords)) {
        return std::string();
    }
    const unsigned int* body = words + kWstringProxyWords;
    const size_t size = body[4];
    const size_t capacity = body[5];
    const wchar_t* chars = capacity >= 8 ? reinterpret_cast<const wchar_t*>(static_cast<uintptr_t>(body[0]))
                                         : reinterpret_cast<const wchar_t*>(str + kWstringProxyWords * 4);
    return ReadWideTextGuarded(chars, (std::min)(size, kPromptTextMaxChars));
}

// The text of a control: a CNNTextControl's, or the text nodes of a CRichTextWin's content.
std::string ControlText(const void* object) {
    const auto* base = static_cast<const uint8_t*>(object);
    if (g_Win3D.nnTextFontStringOffset >= 0 && RttiHasBase(object, ".?AVCNNTextControl@@")) {
        unsigned int fontString = 0;
        unsigned int text = 0;
        if (ReadDwordsGuarded(base + g_Win3D.nnTextFontStringOffset, &fontString, 1) && fontString != 0 &&
            ReadDwordsGuarded(reinterpret_cast<const void*>(static_cast<uintptr_t>(fontString)), &text, 1)) {
            return ReadWideTextGuarded(reinterpret_cast<const wchar_t*>(static_cast<uintptr_t>(text)),
                                       kPromptTextMaxChars);
        }
        return std::string();
    }
    if (g_Win3D.richContentOffset < 0 || !RttiHasBase(object, ".?AVCRichTextWin@@")) {
        return std::string();
    }
    std::string out;
    unsigned int head = 0;
    if (!ReadDwordsGuarded(base + g_Win3D.richContentOffset + 4, &head, 1) || head == 0) {
        return out;
    }
    // The cells from the sentinel's Next round to the sentinel.
    unsigned int at = 0;
    ReadDwordsGuarded(reinterpret_cast<const void*>(static_cast<uintptr_t>(head)), &at, 1);
    for (int i = 0; i < 256 && at != 0 && at != head; ++i) {
        unsigned int cell[3] = {};  // Next, Prev, Node
        if (!ReadDwordsGuarded(reinterpret_cast<const void*>(static_cast<uintptr_t>(at)), cell, 3)) {
            break;
        }
        at = cell[0];
        if (cell[2] == 0) {
            continue;
        }
        const auto* node = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(cell[2]));
        if (RttiHasBase(node, ".?AVCParagraphNode@@")) {
            out += out.empty() || out.back() == ' ' ? "" : " ";
        } else if (g_Win3D.textNodeTextOffset >= 0 && RttiHasBase(node, ".?AVCTextNode@@")) {
            out += ReadStdWstring(node + g_Win3D.textNodeTextOffset);
        } else if (g_Win3D.textPtrNodePtrOffset >= 0 && g_Win3D.textPtrNodeLenOffset >= 0 &&
                   RttiHasBase(node, ".?AVCTextPtrNode@@")) {
            unsigned int words[2] = {};
            ReadDwordsGuarded(node + g_Win3D.textPtrNodePtrOffset, &words[0], 1);
            ReadDwordsGuarded(node + g_Win3D.textPtrNodeLenOffset, &words[1], 1);
            const int len = static_cast<int>(words[1]);
            out += ReadWideTextGuarded(reinterpret_cast<const wchar_t*>(static_cast<uintptr_t>(words[0])),
                                       len < 0 ? kPromptTextMaxChars : static_cast<size_t>(len));
        }
        if (out.size() >= kPromptTextMaxChars) {
            break;
        }
    }
    return out;
}

// The shown prompts with the texts of their visible controls (" | " between controls).
std::vector<OpenPrompt> FindOpenPrompts() {
    std::vector<OpenPrompt> prompts;
    ResolveWin3DAccess();
    std::vector<RegistryControl> controls;
    if (!CollectRegistryControls(controls)) {
        return prompts;
    }
    for (const RegistryControl& rc : controls) {
        if (!rc.shown) {
            continue;
        }
        const std::string name = Win3DNameOf(rc.info.object);
        for (const char* promptName : kPromptNames) {
            if (name == promptName) {
                OpenPrompt prompt;
                prompt.object = rc.info.object;
                prompt.name = name;
                prompts.push_back(prompt);
            }
        }
    }
    for (OpenPrompt& prompt : prompts) {
        // Children that show text need not be active (a text window takes no input): visible.
        for (const RegistryControl& rc : controls) {
            if ((rc.flags & kWin3DVisible) == 0 || rc.info.object == prompt.object) {
                continue;
            }
            bool inside = false;
            int depth = 0;
            for (const void* walk = Win3DParentOf(rc.info.object); walk != nullptr && depth < 32;
                 walk = Win3DParentOf(walk), ++depth) {
                inside = inside || walk == prompt.object;
            }
            const std::string text = inside ? ControlText(rc.info.object) : std::string();
            if (!text.empty()) {
                prompt.text += (prompt.text.empty() ? "" : " | ") + text;
            }
        }
    }
    return prompts;
}

// Logs `prompt_open` (dialog name and text) for each open prompt; the number of them.
size_t LogOpenPrompts(const char* when, int stepOrder) {
    ResolveWin3DAccess();
    if (!g_Win3D.registryOk) {
        return 0;
    }
    const std::vector<OpenPrompt> prompts = FindOpenPrompts();
    for (const OpenPrompt& prompt : prompts) {
        WriteLogLine("\"event\":\"prompt_open\",\"when\":\"" + std::string(when) + "\",\"step\":" +
                     std::to_string(stepOrder) + ",\"name\":\"" + JsonEscape(prompt.name) + "\",\"text\":\"" +
                     JsonEscape(prompt.text) + "\",\"frame\":" + std::to_string(g_TotalFrames));
    }
    return prompts.size();
}

// ---------------------------------------------------------------------------
// Control lookup of mouse_click and wait_control
// ---------------------------------------------------------------------------
//
// With registry access (control_lookup = fast, the default) the probe takes the step's control
// from the registry and moves the mouse to its screen point; two frames later the game's hover
// must be that object (method "direct"). Otherwise a spiral of points around it (rings
// kSpiralSpacing apart, kSpiralRings rings) ends at the first point whose hover is the object
// ("spiral"); without it the lookup starts again from the registry (the control not taking
// clicks yet). A control that is not in the registry (not there yet, or not active) is looked
// up again every kLookupRetryFrames frames until the step's time limit; after kScanAfterSeconds
// every kScanEvery-th of these lookups also scans the region, in case registry and hover
// disagree. Without registry access a point remembered from an earlier click with the same
// selector is checked first ("remembered"), then the region is scanned. A scan moves the mouse
// over a grid of the region, first four times the step's grid spacing ("scan"), then the step's
// spacing ("scan_full"), one point per frame, and ends at the first point whose hover is a
// control matching the selector: the click goes there. control_lookup = full runs only the scan
// at the step's spacing.
enum class LookupStage { Direct, Spiral, Remembered, Coarse, Full };
constexpr int kCoarseGridFactor = 4;
constexpr int kLookupRetryFrames = 2;
constexpr int kFullSweepEvery = 4;
constexpr int kScanEvery = 16;
constexpr double kScanAfterSeconds = 5.0;
constexpr int kSpiralSpacing = 8;
constexpr int kSpiralRings = 6;
constexpr double kDefaultControlTimeout = 30.0;

struct ControlLookup {
    LookupStage stage = LookupStage::Full;
    int attempt = 0;  // 1 for the first lookup of the step
    int startFrame = 0;
    ULONGLONG startRealMs = 0;
    int x = 0;
    int y = 0;
    void* target = nullptr;      // the registry object (direct, spiral)
    bool pointChecked = false;   // a sweep has read the hover at the point
    int directRechecks = 0;      // direct points without any object under them, over the step
    ControlInfo info;            // the control found
};
ControlLookup g_Lookup;
std::map<std::string, std::pair<int, int>> g_RememberedControlPoints;

const char* LookupStageName(LookupStage stage) {
    switch (stage) {
    case LookupStage::Direct: return "direct";
    case LookupStage::Spiral: return "spiral";
    case LookupStage::Remembered: return "remembered";
    case LookupStage::Coarse: return "scan";
    case LookupStage::Full: return "scan_full";
    }
    return "?";
}

std::string ControlSelectorKey(const ProbeStep& step) {
    return ToLower(step.controlName) + "|" + ToLower(step.controlClass) + "|" + ToLower(step.controlParent) + "|" +
           (step.hasControlData ? std::to_string(step.controlData) : std::string("-"));
}

// A scan of the step's region: coarse (four times the step's spacing) or full (its spacing).
void StartScan(const ProbeStep& step, bool full) {
    g_Lookup.stage = full ? LookupStage::Full : LookupStage::Coarse;
    StartHoverSweepGrid(step, full ? step.grid : step.grid * kCoarseGridFactor, StepRegionPixels(step));
    g_Sweep.stopAt = &step;
}

// The spiral around the direct point: square rings kSpiralSpacing pixels apart.
void StartSpiralSweep() {
    g_Lookup.stage = LookupStage::Spiral;
    g_Sweep = HoverSweep();
    UpdateClientDimensionsFromWindow();
    const int cx = g_Lookup.x;
    const int cy = g_Lookup.y;
    auto add = [](int x, int y) {
        if (x >= 0 && y >= 0 && x < g_ClientWidth && y < g_ClientHeight) {
            g_Sweep.points.emplace_back(x, y);
        }
    };
    for (int ring = 1; ring <= kSpiralRings; ++ring) {
        const int r = ring * kSpiralSpacing;
        for (int i = -ring; i < ring; ++i) add(cx + i * kSpiralSpacing, cy - r);
        for (int i = -ring; i < ring; ++i) add(cx + r, cy + i * kSpiralSpacing);
        for (int i = ring; i > -ring; --i) add(cx + i * kSpiralSpacing, cy + r);
        for (int i = ring; i > -ring; --i) add(cx - r, cy + i * kSpiralSpacing);
    }
    g_Sweep.stopObject = g_Lookup.target;
}

void LogControlTarget(const ProbeStep& step) {
    ControlInfo& info = g_Lookup.info;
    DescribeControl(info);
    if (g_Lookup.stage != LookupStage::Coarse && g_Lookup.stage != LookupStage::Full) {
        info.minX = info.maxX = g_Lookup.x;
        info.minY = info.maxY = g_Lookup.y;
        info.hits = 1;
    }
    WriteLogLine("\"event\":\"control_target\",\"step\":" + std::to_string(step.order) + "," +
                 ControlJson(info, g_Lookup.x, g_Lookup.y) + ",\"method\":\"" + LookupStageName(g_Lookup.stage) +
                 "\",\"lookups\":" + std::to_string(g_Lookup.attempt) + ",\"frame\":" +
                 std::to_string(g_TotalFrames));
}

// Logs `control_not_found` for a step whose control did not appear within its time limit.
void LogControlNotFound(const ProbeStep& step, double waitedSec, int attempts) {
    char msg[700];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"control_not_found\",\"step\":%d,\"control\":\"%s\",\"control_class\":\"%s\","
                  "\"control_parent\":\"%s\",\"control_data\":%lld,\"waited_s\":%.1f,\"attempts\":%d,"
                  "\"win3d_ok\":%s,\"direct_lookup\":%s,\"frame\":%d",
                  step.order, JsonEscape(step.controlName).c_str(), JsonEscape(step.controlClass).c_str(),
                  JsonEscape(step.controlParent).c_str(), step.hasControlData ? step.controlData : -1LL,
                  waitedSec, attempts, g_Win3D.ok ? "true" : "false", g_Win3D.registryOk ? "true" : "false",
                  g_TotalFrames);
    WriteLogLine(msg);
}

enum class LookupStart { CheckPoint, Sweeping, Absent, Unsettled };

// settle = true: a control is clicked once it has come to rest: the same object at the same
// screen point, within the window, as at the lookup before (kLookupRetryFrames frames earlier; a
// sliding page or bar moves it), and no letterboxed sequence, room camera move or main menu
// animation running (the game ignores clicks then).
struct SettleState {
    const void* object = nullptr;
    int x = 0;
    int y = 0;
    int frame = -1;
};
SettleState g_Settle;
int g_UnsettledLookups = 0;

bool ControlSettled(const RegistryControl& rc) {
    const bool busy = g_Animation.letterboxed > 0 || g_Animation.cameraMoving || g_Animation.menuAnimating;
    const bool same = g_Settle.object == rc.info.object && g_Settle.x == rc.x && g_Settle.y == rc.y &&
                      g_Settle.frame >= 0 && g_TotalFrames - g_Settle.frame <= kLookupRetryFrames + 4;
    g_Settle.object = rc.info.object;
    g_Settle.x = rc.x;
    g_Settle.y = rc.y;
    g_Settle.frame = g_TotalFrames;
    if (same && !busy && rc.onScreen) {
        return true;
    }
    ++g_UnsettledLookups;
    return false;
}

// Starts a lookup of the step's control: the first of the step (`first`) or a repeated one.
// CheckPoint: the caller moves the mouse to (g_Lookup.x, g_Lookup.y) and checks the hover there
// two frames later; Sweeping: a sweep has started; Absent: the control is not in the registry.
// A control of the space HUD (an ancestor named HUD_...): the HUD ignores picks and clicks
// while HUDIsMousePickBlocked holds (ReadHudPick).
bool IsHudControl(const void* object) {
    for (const void* walk = object; walk != nullptr; walk = Win3DParentOf(walk)) {
        if (Win3DNameOf(walk).rfind("HUD_", 0) == 0) {
            return true;
        }
    }
    return false;
}

// The step that waits for the HUD's pick (hud_pick_wait, logged once), and since when.
int g_HudWaitStep = -1;
ULONGLONG g_HudWaitStartMs = 0;
int g_HudWaitStartFrame = 0;

LookupStart BeginControlLookup(const ProbeStep& step, bool first) {
    const ControlLookup previous = g_Lookup;
    g_Lookup = ControlLookup();
    g_Lookup.attempt = first ? 1 : previous.attempt + 1;
    g_Lookup.startFrame = first ? g_TotalFrames : previous.startFrame;
    g_Lookup.startRealMs = first ? GetTickCount64() : previous.startRealMs;
    g_Lookup.directRechecks = first ? 0 : previous.directRechecks;
    ResolveGameCursor();
    ResolveWin3DAccess();
    if (!g_Config.controlLookupFast) {
        StartScan(step, true);
        return LookupStart::Sweeping;
    }
    RegistryControl rc;
    const RegistryFind registry = FindRegistryControl(step, true, rc);
    if (registry == RegistryFind::Found && step.settle && !ControlSettled(rc)) {
        return LookupStart::Unsettled;
    }
    // A HUD control while the HUD's pick is blocked: looked up again until the pick is free or
    // the step's time limit is reached.
    if (registry == RegistryFind::Found && g_HudPick == HudPick::Blocked && IsHudControl(rc.info.object)) {
        if (g_HudWaitStep != step.order) {
            g_HudWaitStep = step.order;
            g_HudWaitStartMs = GetTickCount64();
            g_HudWaitStartFrame = g_TotalFrames;
            WriteLogLine("\"event\":\"hud_pick_wait\",\"step\":" + std::to_string(step.order) + ",\"reason\":\"" +
                         g_HudPickReason + "\",\"frame\":" + std::to_string(g_TotalFrames));
        }
        return LookupStart::Unsettled;
    }
    if (registry == RegistryFind::Found && g_HudWaitStep == step.order) {
        WriteLogLine("\"event\":\"hud_pick_wait_done\",\"step\":" + std::to_string(step.order) + ",\"waited_ms\":" +
                     std::to_string(GetTickCount64() - g_HudWaitStartMs) + ",\"frames\":" +
                     std::to_string(g_TotalFrames - g_HudWaitStartFrame) + ",\"frame\":" +
                     std::to_string(g_TotalFrames));
        g_HudWaitStep = -1;
    }
    if (registry == RegistryFind::Found) {
        g_Lookup.stage = LookupStage::Direct;
        g_Lookup.target = rc.info.object;
        g_Lookup.info = rc.info;
        DirectClickPoint(step, rc, g_Lookup.x, g_Lookup.y);
        return LookupStart::CheckPoint;
    }
    if (registry == RegistryFind::Absent) {
        const double waitedSec = static_cast<double>(ProbeClockMs() - g_StepStartMs) / 1000.0;
        if (waitedSec < kScanAfterSeconds || g_Lookup.attempt % kScanEvery != 0) {
            return LookupStart::Absent;
        }
        StartScan(step, false);
        return LookupStart::Sweeping;
    }
    const auto known = g_RememberedControlPoints.find(ControlSelectorKey(step));
    const PixelRect region = StepRegionPixels(step);
    if (known != g_RememberedControlPoints.end() && known->second.first >= region.x0 &&
        known->second.first < region.x1 && known->second.second >= region.y0 &&
        known->second.second < region.y1) {
        g_Lookup.stage = LookupStage::Remembered;
        g_Lookup.x = known->second.first;
        g_Lookup.y = known->second.second;
        return LookupStart::CheckPoint;
    }
    StartScan(step, false);
    return LookupStart::Sweeping;
}

enum class LookupResult { Point, Sweeping, NotFound };

// After a finished sweep: the click point (the mouse is there and the hover is the control), the
// next sweep, or the end of the lookup.
LookupResult ContinueControlLookup(const ProbeStep& step) {
    if (g_Sweep.found) {
        g_Lookup.x = g_Sweep.foundX;
        g_Lookup.y = g_Sweep.foundY;
        g_Lookup.info = g_Sweep.controls[g_Sweep.foundControl];
        g_Lookup.pointChecked = true;
        LogControlTarget(step);
        g_RememberedControlPoints[ControlSelectorKey(step)] = {g_Lookup.x, g_Lookup.y};
        return LookupResult::Point;
    }
    if (g_Lookup.stage == LookupStage::Spiral) {
        if (g_Win3D.registryOk) {
            return LookupResult::NotFound;
        }
        StartScan(step, false);
        return LookupResult::Sweeping;
    }
    if (g_Lookup.stage == LookupStage::Coarse) {
        // Without registry access a repeated lookup runs the full scan only every
        // kFullSweepEvery-th time; the coarse grid can miss small controls.
        if (!g_Win3D.registryOk && g_Lookup.attempt > 1 && g_Lookup.attempt % kFullSweepEvery != 0) {
            return LookupResult::NotFound;
        }
        StartScan(step, true);
        return LookupResult::Sweeping;
    }
    return LookupResult::NotFound;
}

// The hover check before the press: Press (the hover is the object, or a sweep has just read it
// at this point), Sweeping (the spiral or the scan has started) or Retry (no object under the
// direct point yet, as while a screen fades in, or another one, as while controls slide in: the
// lookup is repeated from the registry, at most kDirectRechecks times, before the spiral).
enum class CheckResult { Press, Sweeping, Retry };
constexpr int kDirectRechecks = 15;

CheckResult ConfirmControlLookup(const ProbeStep& step) {
    if (g_Lookup.pointChecked) {
        return CheckResult::Press;
    }
    void* const hovered = g_Win3D.ok ? *g_Win3D.hover : nullptr;
    bool matches = false;
    if (g_Lookup.stage == LookupStage::Direct) {
        matches = hovered != nullptr && hovered == g_Lookup.target;
    } else if (hovered != nullptr) {
        g_Lookup.info = ControlInfo();
        g_Lookup.info.object = hovered;
        DescribeControl(g_Lookup.info);
        matches = ControlMatches(g_Lookup.info, step);
    }
    if (matches) {
        LogControlTarget(step);
        g_RememberedControlPoints[ControlSelectorKey(step)] = {g_Lookup.x, g_Lookup.y};
        return CheckResult::Press;
    }
    const bool recheck =
        g_Lookup.stage == LookupStage::Direct && g_Lookup.directRechecks < kDirectRechecks;
    if (!recheck || g_Lookup.directRechecks == 0) {
        WriteLogLine("\"event\":\"control_check_failed\",\"step\":" + std::to_string(step.order) + ",\"method\":\"" +
                     LookupStageName(g_Lookup.stage) + "\",\"x\":" + std::to_string(g_Lookup.x) + ",\"y\":" +
                     std::to_string(g_Lookup.y) + ",\"hover\":\"" + JsonEscape(Win3DNameOf(hovered)) +
                     "\",\"rechecks\":" + std::to_string(g_Lookup.directRechecks) + ",\"lookups\":" +
                     std::to_string(g_Lookup.attempt) + ",\"frame\":" + std::to_string(g_TotalFrames));
    }
    if (recheck) {
        ++g_Lookup.directRechecks;
        return CheckResult::Retry;
    }
    if (g_Lookup.stage == LookupStage::Direct) {
        StartSpiralSweep();
    } else {
        StartScan(step, false);
    }
    return CheckResult::Sweeping;
}

// ---------------------------------------------------------------------------
// Gameplay trace (trace = true)
// ---------------------------------------------------------------------------
//
// Every frame, through Server.dll exports only (no member offsets): the player's ship, system
// and base (`player` on change), money (`money`), cargo (`cargo`), the ships of the player's
// system (`spawn` / `despawn`) and their targets (`target`). Every trace_interval game seconds
// a `state` sample with position, orientation (Euler angles in degrees, the order of a save's
// `rotate`), velocity, hull and shield of the player's ship and of every ship within
// trace_radius of it, plus the number of rand calls so far. Content.dll's traced Server.dll
// calls and the scenario steps go into the same file.

using FnPlayerGetId = int(__cdecl*)(const unsigned int& player, unsigned int& out);
using FnPlayerInspectCash = int(__cdecl*)(const unsigned int& player, int& cash);
using FnScanObjects = int(__cdecl*)(const unsigned int& system, unsigned int* buffer,
                                    unsigned int maxResults, const float* position, float radius,
                                    unsigned int typeMask, unsigned int& count);
using FnObjGetMotion = int(__cdecl*)(unsigned int obj, float* linear, float* angular);
using FnObjGetHealth = int(__cdecl*)(const unsigned int& obj, float& current, float& maximum);
using FnObjGetShieldHealth = int(__cdecl*)(const unsigned int& obj, float& current,
                                           float& maximum, bool& up);
using FnObjGetId = int(__cdecl*)(const unsigned int& obj, unsigned int& out);
using FnObjGetType = int(__cdecl*)(unsigned int obj, unsigned int& type);

// pub::CargoEnumerator (src/include/Server/Pub.h): one virtual, called per cargo entry.
struct CargoEnumeratorAbi {
    virtual void NotifyCargo(const unsigned int& goodId, int count, unsigned short id) = 0;
};
using FnPlayerEnumerateCargo = int(__cdecl*)(const unsigned int& player,
                                             CargoEnumeratorAbi& enumerator);

struct CargoCollector final : CargoEnumeratorAbi {
    std::vector<std::pair<unsigned int, int>> items;
    void NotifyCargo(const unsigned int& goodId, int count, unsigned short /*id*/) override {
        items.emplace_back(goodId, count);
    }
};

struct TraceExports {
    bool resolved = false;
    FnPlayerGetId getShip = nullptr;
    FnPlayerGetId getSystem = nullptr;
    FnPlayerGetId getBase = nullptr;
    FnPlayerInspectCash inspectCash = nullptr;
    FnPlayerEnumerateCargo enumerateCargo = nullptr;
    FnScanObjects scanObjects = nullptr;
    FnSpaceObjGetLocation getLocation = nullptr;
    FnObjGetMotion getMotion = nullptr;
    FnObjGetHealth getHealth = nullptr;
    FnObjGetShieldHealth getShieldHealth = nullptr;
    FnObjGetId getTarget = nullptr;
    FnObjGetType getType = nullptr;
};

struct TraceShipState {
    unsigned int target = 0;
    float hull = 0.0f;
};

TraceExports g_TraceFns;
bool g_TracePlayerKnown = false;
unsigned int g_TracePlayer[3] = {};  // ship, system, base
bool g_TraceMoneyKnown = false;
int g_TraceMoney = 0;
bool g_TraceCargoKnown = false;
std::vector<std::pair<unsigned int, int>> g_TraceCargo;
std::map<unsigned int, TraceShipState> g_TraceShips;
bool g_TraceStateSampled = false;
ULONGLONG g_TraceLastStateMs = 0;

bool ResolveTraceExports() {
    if (g_TraceFns.resolved) {
        return true;
    }
    HMODULE server = GetModuleHandleA("server.dll");
    if (!server) {
        return false;
    }
    TraceExports fns;
    fns.getShip = reinterpret_cast<FnPlayerGetId>(
        GetProcAddress(server, "?GetShip@Player@pub@@YAHABIAAI@Z"));
    fns.getSystem = reinterpret_cast<FnPlayerGetId>(
        GetProcAddress(server, "?GetSystem@Player@pub@@YAHABIAAI@Z"));
    fns.getBase = reinterpret_cast<FnPlayerGetId>(
        GetProcAddress(server, "?GetBase@Player@pub@@YAHABIAAI@Z"));
    fns.inspectCash = reinterpret_cast<FnPlayerInspectCash>(
        GetProcAddress(server, "?InspectCash@Player@pub@@YAHABIAAH@Z"));
    fns.enumerateCargo = reinterpret_cast<FnPlayerEnumerateCargo>(
        GetProcAddress(server, "?EnumerateCargo@Player@pub@@YAHABIAAUCCargoEnumerator@2@@Z"));
    fns.scanObjects = reinterpret_cast<FnScanObjects>(
        GetProcAddress(server, "?ScanObjects@System@pub@@YAHABIQAIIABVVector@@MIAAI@Z"));
    fns.getLocation = reinterpret_cast<FnSpaceObjGetLocation>(
        GetProcAddress(server, "?GetLocation@SpaceObj@pub@@YAHIAAVVector@@AAVMatrix@@@Z"));
    fns.getMotion = reinterpret_cast<FnObjGetMotion>(
        GetProcAddress(server, "?GetMotion@SpaceObj@pub@@YAHIAAVVector@@0@Z"));
    fns.getHealth = reinterpret_cast<FnObjGetHealth>(
        GetProcAddress(server, "?GetHealth@SpaceObj@pub@@YAHABIAAM1@Z"));
    fns.getShieldHealth = reinterpret_cast<FnObjGetShieldHealth>(
        GetProcAddress(server, "?GetShieldHealth@SpaceObj@pub@@YAHABIAAM1AA_N@Z"));
    fns.getTarget = reinterpret_cast<FnObjGetId>(
        GetProcAddress(server, "?GetTarget@SpaceObj@pub@@YAHABIAAI@Z"));
    fns.getType = reinterpret_cast<FnObjGetType>(
        GetProcAddress(server, "?GetType@SpaceObj@pub@@YAHIAAI@Z"));
    const bool complete = fns.getShip && fns.getSystem && fns.getBase && fns.inspectCash &&
                          fns.enumerateCargo && fns.scanObjects && fns.getLocation &&
                          fns.getMotion && fns.getHealth && fns.getShieldHealth &&
                          fns.getTarget && fns.getType;
    char msg[96];
    std::snprintf(msg, sizeof(msg), "\"event\":\"trace_exports\",\"ok\":%s",
                  complete ? "true" : "false");
    WriteLogLine(msg);
    fns.resolved = true;
    if (!complete) {
        g_Config.trace = false;
        return false;
    }
    g_TraceFns = fns;
    return true;
}

// Euler angles in degrees of an orientation built by EulerMatrix (Rz(roll) * Ry(yaw) *
// Rx(pitch), src/Game/Common/Physics/Csys.cpp).
void MatrixToEulerDegrees(const float* m, double* out) {
    constexpr double kRadToDeg = 57.29577951308232;
    const double sinYaw = (std::max)(-1.0, (std::min)(1.0, -static_cast<double>(m[6])));
    out[0] = std::atan2(static_cast<double>(m[7]), static_cast<double>(m[8])) * kRadToDeg;
    out[1] = std::asin(sinYaw) * kRadToDeg;
    out[2] = std::atan2(static_cast<double>(m[3]), static_cast<double>(m[0])) * kRadToDeg;
}

std::string FormatTraceObject(unsigned int id) {
    const TraceExports& fns = g_TraceFns;
    float pos[3] = {};
    float rot[9] = {};
    float vel[3] = {};
    float angular[3] = {};
    float hull = 0.0f;
    float hullMax = 0.0f;
    float shield = 0.0f;
    float shieldMax = 0.0f;
    bool shieldUp = false;
    if (fns.getLocation(id, pos, rot) != 0) {
        return "";
    }
    fns.getMotion(id, vel, angular);
    fns.getHealth(id, hull, hullMax);
    const bool haveShield = fns.getShieldHealth(id, shield, shieldMax, shieldUp) == 0;
    double euler[3] = {};
    MatrixToEulerDegrees(rot, euler);
    char item[400];
    std::snprintf(item, sizeof(item),
                  "{\"id\":%u,\"pos\":[%.2f,%.2f,%.2f],\"rot\":[%.2f,%.2f,%.2f],\"vel\":[%.2f,%.2f,%.2f],\"hull\":%.2f,\"shield\":%.2f,\"shield_up\":%s}",
                  id, pos[0], pos[1], pos[2], euler[0], euler[1], euler[2], vel[0], vel[1], vel[2],
                  hull, haveShield ? shield : -1.0f, (haveShield && shieldUp) ? "true" : "false");
    return item;
}

// Where the player was last seen: in space (a ship, no base) or in a base.
bool g_PlayerWasInSpace = false;
bool g_PlayerWasInBase = false;

// Logs and counts the player's moves between space and a base, from two samples of {ship,
// system, base}: `docked` (into a base after being in space), `launched` (into space after being
// in a base), `entered_base` and `entered_space` (the first place of the run, as after a save or
// character load). On a dock the ship id becomes 0 a few frames before the base id is set.
void NotePlayerChange(const unsigned int before[3], const unsigned int after[3]) {
    const bool inBase = after[2] != 0;
    const bool inSpace = after[0] != 0 && after[2] == 0;
    const char* change = nullptr;
    if (inBase && before[2] == 0) {
        change = g_PlayerWasInSpace ? "docked" : "entered_base";
        g_PlayerWasInBase = true;
        g_PlayerWasInSpace = false;
    } else if (inSpace && !(before[0] != 0 && before[2] == 0)) {
        change = g_PlayerWasInBase ? "launched" : "entered_space";
        g_PlayerWasInSpace = true;
        g_PlayerWasInBase = false;
    }
    if (change == nullptr) {
        return;
    }
    char msg[200];
    std::snprintf(msg, sizeof(msg), "\"event\":\"%s\",\"ship\":%u,\"system\":%u,\"base\":%u,\"frame\":%d", change,
                  after[0], after[1], after[2], g_TotalFrames);
    WriteLogLine(msg);
    CountGameEvent(change);
}

void TraceTickBody() {
    const TraceExports& fns = g_TraceFns;
    const unsigned int playerId = 1;  // the single-player client
    unsigned int player[3] = {};
    if (fns.getShip(playerId, player[0]) != 0) {
        player[0] = 0;
    }
    if (fns.getSystem(playerId, player[1]) != 0) {
        player[1] = 0;
    }
    if (fns.getBase(playerId, player[2]) != 0) {
        player[2] = 0;
    }
    if (!g_TracePlayerKnown || std::memcmp(player, g_TracePlayer, sizeof(player)) != 0) {
        const unsigned int nowhere[3] = {};
        NotePlayerChange(g_TracePlayerKnown ? g_TracePlayer : nowhere, player);
        g_TracePlayerKnown = true;
        std::memcpy(g_TracePlayer, player, sizeof(player));
        char msg[160];
        std::snprintf(msg, sizeof(msg), "\"event\":\"player\",\"ship\":%u,\"system\":%u,\"base\":%u",
                      player[0], player[1], player[2]);
        WriteTraceLine(msg);
    }

    int cash = 0;
    if (fns.inspectCash(playerId, cash) == 0 && (!g_TraceMoneyKnown || cash != g_TraceMoney)) {
        if (g_TraceMoneyKnown) {
            WriteLogLine("\"event\":\"money_changed\",\"value\":" + std::to_string(cash) + ",\"delta\":" +
                         std::to_string(cash - g_TraceMoney) + ",\"frame\":" + std::to_string(g_TotalFrames));
            CountGameEvent("money_changed");
        }
        g_TraceMoneyKnown = true;
        g_TraceMoney = cash;
        WriteTraceLine("\"event\":\"money\",\"value\":" + std::to_string(cash));
    }

    CargoCollector cargo;
    if (fns.enumerateCargo(playerId, cargo) == 0) {
        std::sort(cargo.items.begin(), cargo.items.end());
        if (!g_TraceCargoKnown || cargo.items != g_TraceCargo) {
            if (g_TraceCargoKnown) {
                WriteLogLine("\"event\":\"cargo_changed\",\"items\":" + std::to_string(cargo.items.size()) +
                             ",\"frame\":" + std::to_string(g_TotalFrames));
                CountGameEvent("cargo_changed");
            }
            g_TraceCargoKnown = true;
            g_TraceCargo = cargo.items;
            std::string body = "\"event\":\"cargo\",\"items\":[";
            for (size_t i = 0; i < cargo.items.size(); ++i) {
                body += (i ? ",[" : "[") + std::to_string(cargo.items[i].first) + "," +
                        std::to_string(cargo.items[i].second) + "]";
            }
            WriteTraceLine(body + "]");
        }
    }

    // Every ship of the player's system: OBJ_SHIP_MASK 0x7f0000; a negative radius skips the
    // distance test (CObjectList::CollectInSphere).
    std::vector<unsigned int> ids;
    if (player[1] != 0) {
        static unsigned int buffer[2048];
        unsigned int count = 0;
        const float origin[3] = {};
        if (fns.scanObjects(player[1], buffer, 2048, origin, -1.0f, 0x7f0000u, count) == 0) {
            ids.assign(buffer, buffer + (std::min)(count, 2048u));
            std::sort(ids.begin(), ids.end());
            ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
        }
    }
    for (auto it = g_TraceShips.begin(); it != g_TraceShips.end();) {
        if (std::binary_search(ids.begin(), ids.end(), it->first)) {
            ++it;
            continue;
        }
        char msg[128];
        std::snprintf(msg, sizeof(msg), "\"event\":\"despawn\",\"id\":%u,\"last_hull\":%.2f",
                      it->first, it->second.hull);
        WriteTraceLine(msg);
        WriteLogLine(std::string(msg) + ",\"frame\":" + std::to_string(g_TotalFrames));
        CountGameEvent("despawn");
        it = g_TraceShips.erase(it);
    }
    for (unsigned int id : ids) {
        TraceShipState now;
        if (fns.getTarget(id, now.target) != 0) {
            now.target = 0;
        }
        float hullMax = 0.0f;
        fns.getHealth(id, now.hull, hullMax);
        const auto found = g_TraceShips.find(id);
        if (found == g_TraceShips.end()) {
            unsigned int type = 0;
            fns.getType(id, type);
            float pos[3] = {};
            float rot[9] = {};
            fns.getLocation(id, pos, rot);
            char msg[200];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"spawn\",\"id\":%u,\"type\":\"0x%x\",\"pos\":[%.2f,%.2f,%.2f],\"hull\":%.2f,\"target\":%u",
                          id, type, pos[0], pos[1], pos[2], now.hull, now.target);
            WriteTraceLine(msg);
        } else if (found->second.target != now.target) {
            char msg[96];
            std::snprintf(msg, sizeof(msg), "\"event\":\"target\",\"id\":%u,\"target\":%u", id,
                          now.target);
            WriteTraceLine(msg);
        }
        g_TraceShips[id] = now;
    }

    const ULONGLONG nowMs = ProbeClockMs();
    if (g_TraceStateSampled &&
        nowMs - g_TraceLastStateMs < static_cast<ULONGLONG>(g_Config.traceInterval * 1000.0)) {
        return;
    }
    g_TraceStateSampled = true;
    g_TraceLastStateMs = nowMs;
    std::vector<unsigned int> sampled;
    float playerPos[3] = {};
    float playerRot[9] = {};
    const bool havePlayerPos =
        player[0] != 0 && fns.getLocation(player[0], playerPos, playerRot) == 0;
    for (unsigned int id : ids) {
        if (g_Config.traceRadius < 0.0 || id == player[0]) {
            sampled.push_back(id);
            continue;
        }
        float pos[3] = {};
        float rot[9] = {};
        if (!havePlayerPos || fns.getLocation(id, pos, rot) != 0) {
            continue;
        }
        const double dx = static_cast<double>(pos[0]) - playerPos[0];
        const double dy = static_cast<double>(pos[1]) - playerPos[1];
        const double dz = static_cast<double>(pos[2]) - playerPos[2];
        if (dx * dx + dy * dy + dz * dz <= g_Config.traceRadius * g_Config.traceRadius) {
            sampled.push_back(id);
        }
    }
    std::string body = "\"event\":\"state\",\"rand\":" +
                       std::to_string(InterlockedCompareExchange(&g_RandCalls, 0, 0)) +
                       ",\"objs\":[";
    bool first = true;
    for (unsigned int id : sampled) {
        const std::string item = FormatTraceObject(id);
        if (item.empty()) {
            continue;
        }
        body += (first ? "" : ",") + item;
        first = false;
    }
    WriteTraceLine(body + "]");
}

// Server.dll calls on objects that are being torn down can fault; a fault stops the trace.
bool TraceTickGuarded() {
    __try {
        TraceTickBody();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return true;
}

// The player's ship in single player (wait_state): position and speed; false without a ship.
bool ReadPlayerMotionGuarded(float pos[3], double& speed) {
    __try {
        const unsigned int playerId = 1;
        unsigned int ship = 0;
        if (g_TraceFns.getShip(playerId, ship) != 0 || ship == 0) {
            return false;
        }
        float rot[9] = {};
        if (g_TraceFns.getLocation(ship, pos, rot) != 0) {
            return false;
        }
        float velocity[3] = {};
        float angular[3] = {};
        g_TraceFns.getMotion(ship, velocity, angular);
        speed = std::sqrt(static_cast<double>(velocity[0]) * velocity[0] +
                          static_cast<double>(velocity[1]) * velocity[1] +
                          static_cast<double>(velocity[2]) * velocity[2]);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// A multiplayer client: the ship object's position; the speed from the distance to the position
// of an earlier frame at least kClientSpeedWindowMs before.
constexpr ULONGLONG kClientSpeedWindowMs = 100;
float g_ClientSpeedPos[3] = {};
ULONGLONG g_ClientSpeedMs = 0;
double g_ClientSpeed = 0.0;

bool ReadPlayerMotion(float pos[3], double& speed) {
    if (g_ProbeRole == "client") {
        if (!ReadClientShipPosition(pos)) {
            g_ClientSpeedMs = 0;
            return false;
        }
        const ULONGLONG nowMs = GetTickCount64();
        if (g_ClientSpeedMs == 0) {
            std::memcpy(g_ClientSpeedPos, pos, sizeof(g_ClientSpeedPos));
            g_ClientSpeedMs = nowMs;
        } else if (nowMs - g_ClientSpeedMs >= kClientSpeedWindowMs) {
            const double dx = pos[0] - g_ClientSpeedPos[0];
            const double dy = pos[1] - g_ClientSpeedPos[1];
            const double dz = pos[2] - g_ClientSpeedPos[2];
            g_ClientSpeed = std::sqrt(dx * dx + dy * dy + dz * dz) * 1000.0 / static_cast<double>(nowMs - g_ClientSpeedMs);
            std::memcpy(g_ClientSpeedPos, pos, sizeof(g_ClientSpeedPos));
            g_ClientSpeedMs = nowMs;
        }
        speed = g_ClientSpeed;
        return true;
    }
    if (!ResolveTraceExports()) {
        return false;
    }
    return ReadPlayerMotionGuarded(pos, speed);
}

// A multiplayer client has no server of its own to read; its trace holds the packets it sends.
void TraceTick() {
    if (!g_Config.trace || g_ProbeRole == "client" || !ResolveTraceExports()) {
        return;
    }
    if (!TraceTickGuarded()) {
        WriteTraceLine("\"event\":\"trace_fault\"");
        WriteLogLine("\"event\":\"trace_fault\",\"frame\":" + std::to_string(g_TotalFrames));
        g_Config.trace = false;
    }
}

// ---------------------------------------------------------------------------
// Missile guidance trace and missile test (server role)
// ---------------------------------------------------------------------------
//
// missile_trace = true or missile_test = <launches> hook three of Server.dll's Common.dll imports.
// In Server.dll only CSrvGuided::Seek calls PhySys::AddToVelocity and
// PhySys::AddToAngularVelocityOS, so each call is one steering call of the missile whose object it
// passes (CSimple::GetID gives the id). A PhySys::Update call after which the system's IVP time
// (PhySys::GetCurrentTime) has moved ran a physics step. Trace lines:
// - `missile_step`, per physics step and tracked missile: the steering calls since the missile's
//   previous step (`ang_calls`, `vel_calls`), the IVP time the step advanced (`step_dt`), the turn
//   rate in rad/s after the step (`turn`), the rate the last turn call asked for (`turn_cmd`) and
//   the length of their difference (`turn_err`), the speed after the step (`speed`), the speed at
//   the last velocity call (`speed_call`) and the speed it asked for (`speed_cmd`), the IVP time
//   since the missile's first steering call (`age`), the angle between nose and velocity (`nose_vel_deg`) and the distance to the test's crate
//   (`dist`, -1 for a missile the test did not fire).
// - `missile_frame`, per server frame while a missile is tracked: real milliseconds since the
//   previous frame (`frame_ms`), the PhySys::Update calls and the sum of their dt, the physics
//   steps and the steering calls of the frame.
// - `missile_end`, when the missile is gone: its age, steps, the nearest distance to the crate
//   and whether the crate is gone too (the explosion of a hit destroys it).
// The missile test (MissileTestTick) gives the first player's ship a missile launcher while it is
// docked (pub::Player::SetShipAndLoadout: missile_test_loadout with missile_test_launcher on
// missile_test_hardpoint and missile_test_ammo_count rounds of missile_test_ammo in the hold).
// From missile_test_delay seconds after the launch into space, every missile_test_interval
// seconds: the previous crate goes, pub::SpaceObj::CreateLoot places a crate missile_test_range
// metres from the ship, missile_test_angle degrees from its nose towards its x axis, moving at
// missile_test_target_speed along the ship's y axis; IServerImpl::SetTarget locks every gun of
// the ship on it and IServerImpl::FireWeapon fires all of them at a point straight ahead, as a
// client's fire request does (only a seeking munition leaves a launcher on a client's shot).

struct MtVec3 {
    float x;
    float y;
    float z;
};

struct MtIvpTime {
    float base;
    float offset;
};

// pub::SpaceObj::LootInfo (src/include/Server/SpaceObjInfo.h).
struct MtLootInfo {
    unsigned int systemId;
    unsigned int equipArchId;
    unsigned int nameId;
    unsigned int ownerObjId;
    float velocity[3];
    float position[3];
    float orientation[9];
    float angularVelocity[3];
    unsigned int units;
    float hitPtsScale;
    unsigned char canAiTractor;
    unsigned char mission;
    unsigned int markForPlayer;
};

// EquipDesc and EquipDescVector (src/include/Common/EquipDesc.h).
struct MtEquipDesc {
    unsigned char cached;
    unsigned short id;
    unsigned int archId;
    const char* hardpoint;  // CacheString
    unsigned char equipped;
    float health;
    int count;
    bool mission;
    unsigned int owner;
};
static_assert(sizeof(MtEquipDesc) == 0x20, "EquipDesc is 0x20 bytes");

struct MtEquipDescVector {
    unsigned int allocPad;
    MtEquipDesc* begin;
    MtEquipDesc* end;
    MtEquipDesc* cap;
};

// FireWeaponInfo and SetTargetInfo (src/include/Server/IServerTypes.h); the game's
// std::vector<unsigned short> has the original's layout (an allocator word, then first, last
// and end), of which IServerImpl::FireWeapon reads first and last.
struct MtFireWeaponInfo {
    unsigned int objectId;
    float targetPos[3];
    unsigned int allocPad;
    unsigned short* first;
    unsigned short* last;
    unsigned short* end;
};

struct MtSetTargetInfo {
    unsigned int objectId;
    unsigned short subObjId;
    unsigned short pad06;
    unsigned int targetObjectId;
    unsigned short targetSubObjId;
    unsigned short pad0e;
};

using FnPhySysUpdate = void(__cdecl*)(unsigned int systemId, float dt);
using FnPhySysAdd = void(__cdecl*)(void* object, const MtVec3& delta);
using FnPhySysGetVector = MtVec3(__cdecl*)(const void* object);
using FnPhySysGetTime = MtIvpTime(__cdecl*)(unsigned int systemId);
// Exported member functions, called through __fastcall with a dummy edx (thiscall: this in ecx,
// the callee pops the stack arguments).
using FnSimpleGetId = const unsigned int*(__fastcall*)(const void* self, void* edx);
using FnVectorMember = void(__fastcall*)(void* self, void* edx);
using FnServerRequest = void(__fastcall*)(void* self, void* edx, unsigned int player, const void* info);
using FnIdByName = int(__cdecl*)(unsigned int& out, const char* name);
using FnGetLoadout = int(__cdecl*)(MtEquipDescVector& out, const unsigned int& loadoutId);
using FnSetShipAndLoadout = int(__cdecl*)(const unsigned int& player, unsigned int shipArch,
                                          const MtEquipDescVector& loadout);
using FnCreateLoot = int(__cdecl*)(unsigned int& outId, const MtLootInfo& info);
using FnDestroyObject = int(__cdecl*)(unsigned int id, int destroyType);

struct MissileExports {
    FnPhySysUpdate realUpdate = nullptr;
    FnPhySysAdd realAddToVelocity = nullptr;
    FnPhySysAdd realAddToAngularVelocityOS = nullptr;
    FnPhySysGetVector getVelocity = nullptr;
    FnPhySysGetVector getAngularVelocityOS = nullptr;
    FnPhySysGetTime getCurrentTime = nullptr;
    FnSimpleGetId getId = nullptr;
};

struct TrackedMissile {
    ULONGLONG startMs = 0;
    unsigned int target = 0;  // the test's crate; 0 for a missile the test did not fire
    int angCalls = 0;         // steering calls since the missile's previous physics step
    int velCalls = 0;
    double turnCmd[3] = {};   // world-space turn rate the last turn call asked for
    double speedCall = 0.0;   // speed at the last velocity call
    double speedCmd = 0.0;    // speed the last velocity call asked for
    double age = 0.0;         // IVP time of the steps since the first steering call
    int steps = 0;
    double minDist = -1.0;
};

struct MissileFrame {
    LONGLONG lastQpc = 0;
    int updates = 0;
    double updateDt = 0.0;
    int steps = 0;
    int angCalls = 0;
    int velCalls = 0;
};

MissileExports g_Missile;
std::map<unsigned int, TrackedMissile> g_TrackedMissiles;
MissileFrame g_MissileFrame;
unsigned int g_MissileTestTarget = 0;  // the crate of the latest launch
ULONGLONG g_MissileTestLaunchMs = 0;    // when the latest launch was

double Length3(const double v[3]) {
    return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

// World = rotation * object space; the rotation is pub::SpaceObj::GetLocation's row-major matrix.
void RotateToWorld(const float rot[9], const double local[3], double out[3]) {
    for (int row = 0; row < 3; ++row) {
        out[row] = rot[row * 3 + 0] * local[0] + rot[row * 3 + 1] * local[1] + rot[row * 3 + 2] * local[2];
    }
}

TrackedMissile* TrackedMissileOf(const void* object) {
    const unsigned int id = *g_Missile.getId(object, nullptr);
    auto found = g_TrackedMissiles.find(id);
    if (found == g_TrackedMissiles.end()) {
        TrackedMissile missile;
        missile.startMs = GetTickCount64();
        // A missile that steers within 2 s of the test's launch is the test's.
        missile.target = missile.startMs - g_MissileTestLaunchMs < 2000 ? g_MissileTestTarget : 0;
        found = g_TrackedMissiles.emplace(id, missile).first;
        char msg[160];
        std::snprintf(msg, sizeof(msg), "\"event\":\"missile_tracked\",\"id\":%u,\"target\":%u", id,
                      missile.target);
        WriteTraceLine(msg);
        WriteLogLine(std::string(msg) + ",\"frame\":" + std::to_string(g_TotalFrames));
        CountGameEvent("missile_tracked");
    }
    return &found->second;
}

void __cdecl HookAddToAngularVelocityOS(void* object, const MtVec3& delta) {
    TrackedMissile* const missile = TrackedMissileOf(object);
    const MtVec3 current = g_Missile.getAngularVelocityOS(object);
    const double wanted[3] = {static_cast<double>(current.x) + delta.x,
                              static_cast<double>(current.y) + delta.y,
                              static_cast<double>(current.z) + delta.z};
    float pos[3] = {};
    float rot[9] = {};
    const unsigned int id = *g_Missile.getId(object, nullptr);
    if (g_TraceFns.getLocation(id, pos, rot) == 0) {
        RotateToWorld(rot, wanted, missile->turnCmd);
    }
    ++missile->angCalls;
    ++g_MissileFrame.angCalls;
    g_Missile.realAddToAngularVelocityOS(object, delta);
}

void __cdecl HookAddToVelocity(void* object, const MtVec3& delta) {
    TrackedMissile* const missile = TrackedMissileOf(object);
    const MtVec3 current = g_Missile.getVelocity(object);
    const double now[3] = {current.x, current.y, current.z};
    const double wanted[3] = {now[0] + delta.x, now[1] + delta.y, now[2] + delta.z};
    missile->speedCall = Length3(now);
    missile->speedCmd = Length3(wanted);
    ++missile->velCalls;
    ++g_MissileFrame.velCalls;
    g_Missile.realAddToVelocity(object, delta);
}

// One physics step done: a `missile_step` line per tracked missile that still exists.
void TraceMissileSteps(double stepDt) {
    for (auto& entry : g_TrackedMissiles) {
        const unsigned int id = entry.first;
        TrackedMissile& missile = entry.second;
        float pos[3] = {};
        float rot[9] = {};
        float vel[3] = {};
        float ang[3] = {};
        if (g_TraceFns.getLocation(id, pos, rot) != 0 || g_TraceFns.getMotion(id, vel, ang) != 0) {
            continue;
        }
        ++missile.steps;
        missile.age += stepDt;
        const double turn[3] = {ang[0], ang[1], ang[2]};
        const double velocity[3] = {vel[0], vel[1], vel[2]};
        const double speed = Length3(velocity);
        const double turnRate = Length3(turn);
        const double turnErr[3] = {turn[0] - missile.turnCmd[0], turn[1] - missile.turnCmd[1],
                                   turn[2] - missile.turnCmd[2]};
        const double nose[3] = {-rot[2], -rot[5], -rot[8]};
        double noseVelDeg = 0.0;
        if (speed > 0.0) {
            const double cosine = (nose[0] * velocity[0] + nose[1] * velocity[1] + nose[2] * velocity[2]) /
                                  (Length3(nose) * speed);
            noseVelDeg = std::acos((std::max)(-1.0, (std::min)(1.0, cosine))) * 57.29577951308232;
        }
        double dist = -1.0;
        float targetPos[3] = {};
        float targetRot[9] = {};
        if (missile.target != 0 && g_TraceFns.getLocation(missile.target, targetPos, targetRot) == 0) {
            const double offset[3] = {static_cast<double>(targetPos[0]) - pos[0],
                                      static_cast<double>(targetPos[1]) - pos[1],
                                      static_cast<double>(targetPos[2]) - pos[2]};
            dist = Length3(offset);
            if (missile.minDist < 0.0 || dist < missile.minDist) {
                missile.minDist = dist;
            }
        }
        char msg[640];
        std::snprintf(msg, sizeof(msg),
                      "\"event\":\"missile_step\",\"id\":%u,\"ang_calls\":%d,\"vel_calls\":%d,\"step_dt\":%.5f,"
                      "\"turn\":%.5f,\"turn_cmd\":%.5f,\"turn_err\":%.5f,\"speed\":%.4f,\"speed_call\":%.4f,"
                      "\"speed_cmd\":%.4f,\"age\":%.4f,\"nose_vel_deg\":%.4f,\"dist\":%.2f",
                      id, missile.angCalls, missile.velCalls, stepDt, turnRate,
                      missile.angCalls > 0 ? Length3(missile.turnCmd) : -1.0,
                      missile.angCalls > 0 ? Length3(turnErr) : -1.0, speed,
                      missile.velCalls > 0 ? missile.speedCall : -1.0,
                      missile.velCalls > 0 ? missile.speedCmd : -1.0, missile.age, noseVelDeg,
                      dist);
        WriteTraceLine(msg);
        missile.angCalls = 0;
        missile.velCalls = 0;
    }
}

void __cdecl HookPhySysUpdate(unsigned int systemId, float dt) {
    const MtIvpTime before = g_Missile.getCurrentTime(systemId);
    g_Missile.realUpdate(systemId, dt);
    const MtIvpTime after = g_Missile.getCurrentTime(systemId);
    ++g_MissileFrame.updates;
    g_MissileFrame.updateDt += dt;
    const double stepDt = (static_cast<double>(after.base) - before.base) +
                          (static_cast<double>(after.offset) - before.offset);
    if (after.base == before.base && after.offset == before.offset) {
        return;
    }
    ++g_MissileFrame.steps;
    TraceMissileSteps(stepDt);
}

// Server.dll's imports, once its module is patched (PatchMultiplayerImports).
void InstallMissileHooks(HMODULE serverDll) {
    HMODULE common = GetModuleHandleA("common.dll");
    if (common == nullptr) {
        return;
    }
    g_Missile.getVelocity = reinterpret_cast<FnPhySysGetVector>(
        GetProcAddress(common, "?GetVelocity@PhySys@@YA?AVVector@@PBUCObject@@@Z"));
    g_Missile.getAngularVelocityOS = reinterpret_cast<FnPhySysGetVector>(
        GetProcAddress(common, "?GetAngularVelocityOS@PhySys@@YA?AVVector@@PBUCObject@@@Z"));
    g_Missile.getCurrentTime = reinterpret_cast<FnPhySysGetTime>(
        GetProcAddress(common, "?GetCurrentTime@PhySys@@YA?AVIVP_Time@@I@Z"));
    g_Missile.getId = reinterpret_cast<FnSimpleGetId>(GetProcAddress(common, "?GetID@CSimple@@QBEABIXZ"));
    const bool resolved = ResolveTraceExports() && g_Missile.getVelocity && g_Missile.getAngularVelocityOS &&
                          g_Missile.getCurrentTime && g_Missile.getId;
    bool update = false;
    bool velocity = false;
    bool angular = false;
    if (resolved) {
        update = PatchModuleIat(serverDll, "Common.dll", "?Update@PhySys@@YAXIM@Z",
                                reinterpret_cast<void*>(&HookPhySysUpdate),
                                reinterpret_cast<void**>(&g_Missile.realUpdate));
        velocity = PatchModuleIat(serverDll, "Common.dll", "?AddToVelocity@PhySys@@YAXPAUCObject@@ABVVector@@@Z",
                                  reinterpret_cast<void*>(&HookAddToVelocity),
                                  reinterpret_cast<void**>(&g_Missile.realAddToVelocity));
        angular = PatchModuleIat(serverDll, "Common.dll",
                                 "?AddToAngularVelocityOS@PhySys@@YAXPAUCObject@@ABVVector@@@Z",
                                 reinterpret_cast<void*>(&HookAddToAngularVelocityOS),
                                 reinterpret_cast<void**>(&g_Missile.realAddToAngularVelocityOS));
    }
    char msg[200];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"missile_hooks\",\"exports\":%s,\"update\":%s,\"add_velocity\":%s,\"add_angular\":%s",
                  resolved ? "true" : "false", update ? "true" : "false", velocity ? "true" : "false",
                  angular ? "true" : "false");
    WriteLogLine(msg);
}

// The frame's `missile_frame` line and the `missile_end` of every missile that is gone.
void TraceMissileFrame() {
    LARGE_INTEGER now = {};
    QueryPerformanceCounter(&now);
    const double frameMs = g_MissileFrame.lastQpc != 0
                               ? static_cast<double>(now.QuadPart - g_MissileFrame.lastQpc) * 1000.0 / g_QpcFrequency
                               : 0.0;
    g_MissileFrame.lastQpc = now.QuadPart;
    if (!g_TrackedMissiles.empty()) {
        char msg[300];
        std::snprintf(msg, sizeof(msg),
                      "\"event\":\"missile_frame\",\"frame_ms\":%.3f,\"updates\":%d,\"update_dt\":%.5f,\"steps\":%d,"
                      "\"ang_calls\":%d,\"vel_calls\":%d,\"missiles\":%u",
                      frameMs, g_MissileFrame.updates, g_MissileFrame.updateDt, g_MissileFrame.steps,
                      g_MissileFrame.angCalls, g_MissileFrame.velCalls,
                      static_cast<unsigned int>(g_TrackedMissiles.size()));
        WriteTraceLine(msg);
    }
    g_MissileFrame.updates = 0;
    g_MissileFrame.updateDt = 0.0;
    g_MissileFrame.steps = 0;
    g_MissileFrame.angCalls = 0;
    g_MissileFrame.velCalls = 0;

    for (auto it = g_TrackedMissiles.begin(); it != g_TrackedMissiles.end();) {
        float pos[3] = {};
        float rot[9] = {};
        if (g_TraceFns.getLocation(it->first, pos, rot) == 0) {
            ++it;
            continue;
        }
        const TrackedMissile& missile = it->second;
        const bool targetGone = missile.target != 0 && g_TraceFns.getLocation(missile.target, pos, rot) != 0;
        char msg[300];
        std::snprintf(msg, sizeof(msg),
                      "\"event\":\"missile_end\",\"id\":%u,\"age_s\":%.3f,\"steps\":%d,\"min_dist\":%.2f,\"target\":%u,"
                      "\"target_gone\":%s",
                      it->first, static_cast<double>(GetTickCount64() - missile.startMs) / 1000.0, missile.steps,
                      missile.minDist, missile.target, targetGone ? "true" : "false");
        WriteTraceLine(msg);
        WriteLogLine(std::string(msg) + ",\"frame\":" + std::to_string(g_TotalFrames));
        CountGameEvent("missile_end");
        if (targetGone) {
            CountGameEvent("missile_hit");
        }
        it = g_TrackedMissiles.erase(it);
    }
}

enum class MissileTestState { WaitDocked, WaitSpace, Firing, Done };

struct MissileTest {
    MissileTestState state = MissileTestState::WaitDocked;
    ULONGLONG nextMs = 0;
    int launches = 0;
    unsigned int launcherArch = 0;
    unsigned int ammoArch = 0;
};

MissileTest g_MissileTest;

// Gives the docked player's ship the test loadout; false when something is missing.
bool EquipMissileTestShip(unsigned int playerId) {
    HMODULE server = GetModuleHandleA("server.dll");
    HMODULE common = GetModuleHandleA("common.dll");
    const auto getLoadoutId = reinterpret_cast<FnIdByName>(GetProcAddress(server, "?GetLoadoutID@pub@@YAHAAIPBD@Z"));
    const auto getEquipmentId = reinterpret_cast<FnIdByName>(GetProcAddress(server, "?GetEquipmentID@pub@@YAHAAIPBD@Z"));
    const auto getLoadout = reinterpret_cast<FnGetLoadout>(
        GetProcAddress(server, "?GetLoadout@pub@@YAHAAUEquipDescVector@@ABI@Z"));
    const auto getShipArch = reinterpret_cast<FnPlayerGetId>(GetProcAddress(server, "?GetShipID@Player@pub@@YAHABIAAI@Z"));
    const auto setShipAndLoadout = reinterpret_cast<FnSetShipAndLoadout>(
        GetProcAddress(server, "?SetShipAndLoadout@Player@pub@@YAHABIIABUEquipDescVector@@@Z"));
    const auto destroyVector = reinterpret_cast<FnVectorMember>(GetProcAddress(common, "??1EquipDescVector@@QAE@XZ"));
    const auto cargoBay = reinterpret_cast<const char* const*>(
        GetProcAddress(common, "?CARGO_BAY_HP_NAME@EquipDesc@@2UCacheString@@B"));
    if (!getLoadoutId || !getEquipmentId || !getLoadout || !getShipArch || !setShipAndLoadout ||
        !destroyVector || !cargoBay) {
        WriteLogLine("\"event\":\"missile_test_setup\",\"ok\":false,\"detail\":\"exports\"");
        return false;
    }
    unsigned int loadoutId = 0;
    unsigned int shipArch = 0;
    const int loadoutResult = getLoadoutId(loadoutId, g_Config.missileTestLoadout.c_str());
    const int launcherResult = getEquipmentId(g_MissileTest.launcherArch, g_Config.missileTestLauncher.c_str());
    const int ammoResult = getEquipmentId(g_MissileTest.ammoArch, g_Config.missileTestAmmo.c_str());
    const int shipResult = getShipArch(playerId, shipArch);
    MtEquipDescVector loadout = {};
    const int getResult = loadoutResult == 0 ? getLoadout(loadout, loadoutId) : -1;
    std::vector<MtEquipDesc> items;
    if (loadout.begin != nullptr) {
        items.assign(loadout.begin, loadout.end);
    }
    destroyVector(&loadout, nullptr);
    bool mounted = false;
    for (MtEquipDesc& item : items) {
        if (item.hardpoint != nullptr && _stricmp(item.hardpoint, g_Config.missileTestHardpoint.c_str()) == 0) {
            item.archId = g_MissileTest.launcherArch;
            mounted = true;
        }
    }
    MtEquipDesc ammo = {};
    ammo.archId = g_MissileTest.ammoArch;
    ammo.hardpoint = *cargoBay;
    ammo.health = 1.0f;
    ammo.count = g_Config.missileTestAmmoCount;
    items.push_back(ammo);
    MtEquipDescVector changed = {};
    changed.begin = items.data();
    changed.end = items.data() + items.size();
    changed.cap = changed.end;
    const bool ready = loadoutResult == 0 && launcherResult == 0 && ammoResult == 0 && shipResult == 0 &&
                       getResult == 0 && mounted;
    const int setResult = ready ? setShipAndLoadout(playerId, shipArch, changed) : -1;
    char msg[400];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"missile_test_setup\",\"ok\":%s,\"loadout\":%d,\"launcher\":%d,\"ammo\":%d,\"ship\":%d,"
                  "\"get_loadout\":%d,\"mounted\":%s,\"items\":%u,\"set\":%d",
                  (ready && setResult == 0) ? "true" : "false", loadoutResult, launcherResult, ammoResult,
                  shipResult, getResult, mounted ? "true" : "false", static_cast<unsigned int>(items.size()),
                  setResult);
    WriteLogLine(msg);
    WriteTraceLine(msg);
    return ready && setResult == 0;
}

// One launch from the player's ship (see the section comment).
void LaunchTestMissile(unsigned int playerId, unsigned int ship, unsigned int system) {
    HMODULE server = GetModuleHandleA("server.dll");
    const auto createLoot = reinterpret_cast<FnCreateLoot>(
        GetProcAddress(server, "?CreateLoot@SpaceObj@pub@@YAHAAIABULootInfo@12@@Z"));
    const auto destroyObject = reinterpret_cast<FnDestroyObject>(
        GetProcAddress(server, "?Destroy@SpaceObj@pub@@YAHIW4DestroyType@@@Z"));
    const auto setTarget = reinterpret_cast<FnServerRequest>(
        GetProcAddress(server, "?SetTarget@IServerImpl@@UAEXIABUSetTargetInfo@@@Z"));
    const auto fireWeapon = reinterpret_cast<FnServerRequest>(
        GetProcAddress(server, "?FireWeapon@IServerImpl@@UAEXIABUFireWeaponInfo@@@Z"));
    void* const serverImpl = reinterpret_cast<void*>(GetProcAddress(server, "g_Server"));
    if (!createLoot || !destroyObject || !setTarget || !fireWeapon || !serverImpl) {
        WriteLogLine("\"event\":\"missile_launch\",\"ok\":false,\"detail\":\"exports\"");
        return;
    }
    if (g_MissileTestTarget != 0) {
        destroyObject(g_MissileTestTarget, 0);  // DESTROY_VANISH
        g_MissileTestTarget = 0;
    }
    float shipPos[3] = {};
    float rot[9] = {};
    if (g_TraceFns.getLocation(ship, shipPos, rot) != 0) {
        return;
    }
    const double nose[3] = {-rot[2], -rot[5], -rot[8]};
    const double side[3] = {rot[0], rot[3], rot[6]};
    const double up[3] = {rot[1], rot[4], rot[7]};
    const double angle = g_Config.missileTestAngle * 0.017453292519943295;
    MtLootInfo crate = {};
    crate.systemId = system;
    crate.equipArchId = g_MissileTest.ammoArch;
    crate.units = 1;
    crate.hitPtsScale = 1.0f;
    crate.orientation[0] = crate.orientation[4] = crate.orientation[8] = 1.0f;
    for (int axis = 0; axis < 3; ++axis) {
        const double direction = std::cos(angle) * nose[axis] + std::sin(angle) * side[axis];
        crate.position[axis] = static_cast<float>(shipPos[axis] + g_Config.missileTestRange * direction);
        crate.velocity[axis] = static_cast<float>(g_Config.missileTestTargetSpeed * up[axis]);
    }
    unsigned int crateId = 0;
    const int lootResult = createLoot(crateId, crate);
    g_MissileTestTarget = lootResult == 0 ? crateId : 0;

    // Every equipment id up to 255 locks on the crate and fires; of the fired ones only a missile
    // launcher launches anything (a gun fires nothing on a client's shot).
    std::vector<unsigned short> ids;
    for (unsigned short id = 2; id < 256; ++id) {
        ids.push_back(id);
    }
    for (unsigned short id : ids) {
        MtSetTargetInfo lock = {};
        lock.objectId = ship;
        lock.subObjId = id;
        lock.targetObjectId = crateId;
        lock.targetSubObjId = 1;  // SUBOBJ_ID_ROOT
        setTarget(serverImpl, nullptr, playerId, &lock);
    }
    MtFireWeaponInfo fire = {};
    fire.objectId = ship;
    for (int axis = 0; axis < 3; ++axis) {
        fire.targetPos[axis] = static_cast<float>(shipPos[axis] + 10000.0 * nose[axis]);
    }
    fire.first = ids.data();
    fire.last = ids.data() + ids.size();
    fire.end = fire.last;
    // The ship's own rounds before and after the shot.
    const auto enumerateShipCargo = reinterpret_cast<FnPlayerEnumerateCargo>(
        GetProcAddress(server, "?EnumerateCargo@SpaceObj@pub@@YAHABIAAUCCargoEnumerator@2@@Z"));
    auto shipRounds = [&]() {
        CargoCollector shipCargo;
        if (enumerateShipCargo == nullptr || enumerateShipCargo(ship, shipCargo) != 0) {
            return -2;
        }
        for (const auto& item : shipCargo.items) {
            if (item.first == g_MissileTest.ammoArch) {
                return item.second;
            }
        }
        return -1;
    };
    const int shipRoundsBefore = shipRounds();
    g_MissileTestLaunchMs = GetTickCount64();
    fireWeapon(serverImpl, nullptr, playerId, &fire);
    const int shipRoundsAfter = shipRounds();
    ++g_MissileTest.launches;
    char msg[512];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"missile_launch\",\"n\":%d,\"ship\":%u,\"ship_pos\":[%.2f,%.2f,%.2f],\"target\":%u,"
                  "\"target_pos\":[%.2f,%.2f,%.2f],\"loot\":%d,\"range\":%.1f,\"angle\":%.1f,\"target_speed\":%.1f,"
                  "\"rounds_before\":%d,\"rounds_after\":%d",
                  g_MissileTest.launches, ship, shipPos[0], shipPos[1], shipPos[2], crateId, crate.position[0],
                  crate.position[1], crate.position[2], lootResult, g_Config.missileTestRange,
                  g_Config.missileTestAngle, g_Config.missileTestTargetSpeed, shipRoundsBefore, shipRoundsAfter);
    WriteTraceLine(msg);
    WriteLogLine(std::string(msg) + ",\"frame\":" + std::to_string(g_TotalFrames));
    CountGameEvent("missile_launch");
}

void MissileTestTick() {
    if (g_Config.missileTestLaunches <= 0 || g_MissileTest.state == MissileTestState::Done ||
        !ResolveTraceExports()) {
        return;
    }
    const unsigned int playerId = 1;
    unsigned int ship = 0;
    unsigned int system = 0;
    unsigned int base = 0;
    if (g_TraceFns.getShip(playerId, ship) != 0) {
        ship = 0;
    }
    if (g_TraceFns.getSystem(playerId, system) != 0) {
        system = 0;
    }
    if (g_TraceFns.getBase(playerId, base) != 0) {
        base = 0;
    }
    const ULONGLONG nowMs = GetTickCount64();
    switch (g_MissileTest.state) {
    case MissileTestState::WaitDocked:
        if (base != 0) {
            g_MissileTest.state = EquipMissileTestShip(playerId) ? MissileTestState::WaitSpace : MissileTestState::Done;
        }
        break;
    case MissileTestState::WaitSpace:
        if (ship != 0 && base == 0) {
            g_MissileTest.state = MissileTestState::Firing;
            g_MissileTest.nextMs = nowMs + static_cast<ULONGLONG>(g_Config.missileTestDelay * 1000.0);
        }
        break;
    case MissileTestState::Firing:
        if (ship == 0 || base != 0 || nowMs < g_MissileTest.nextMs) {
            break;
        }
        if (g_MissileTest.launches >= g_Config.missileTestLaunches) {
            g_MissileTest.state = MissileTestState::Done;
            WriteLogLine("\"event\":\"missile_test_done\",\"launches\":" + std::to_string(g_MissileTest.launches) +
                         ",\"frame\":" + std::to_string(g_TotalFrames));
            CountGameEvent("missile_test_done");
            break;
        }
        LaunchTestMissile(playerId, ship, system);
        g_MissileTest.nextMs = nowMs + static_cast<ULONGLONG>(g_Config.missileTestInterval * 1000.0);
        break;
    case MissileTestState::Done:
        break;
    }
}

void MissileTick() {
    if (g_Missile.realUpdate == nullptr) {
        return;
    }
    TraceMissileFrame();
    MissileTestTick();
}

// ---------------------------------------------------------------------------
// In-process virtual mouse, keyboard, focus, and DirectInput8 hooks
// ---------------------------------------------------------------------------

CRITICAL_SECTION g_InputLock;
bool g_InputLockInitialized = false;
bool g_InputHooksInstalled = false;


WNDPROC g_OrigWndProc = nullptr;
bool g_WndProcHooked = false;
bool g_InitialFocusPumped = false;

int g_VirtMouseX = 800;
int g_VirtMouseY = 450;
bool g_VirtMouseButtons[8] = {};
bool g_VirtKeys[256] = {};
int g_VirtShowCursorCount = 0;
LONG g_VirtNudgeX = 0;
LONG g_VirtNudgeY = 0;
DWORD g_DiSeqCounter = 1;
std::deque<DIDEVICEOBJECTDATA> g_DiBuffer;

using FnGetForegroundWindow = HWND(WINAPI*)();
using FnGetFocus = HWND(WINAPI*)();
using FnGetActiveWindow = HWND(WINAPI*)();
using FnGetCursorPos = BOOL(WINAPI*)(LPPOINT);
using FnSetCursorPos = BOOL(WINAPI*)(int, int);
using FnShowCursor = int(WINAPI*)(BOOL);
using FnGetKeyState = SHORT(WINAPI*)(int);
using FnGetAsyncKeyState = SHORT(WINAPI*)(int);
using FnDirectInput8Create = HRESULT(WINAPI*)(HINSTANCE, DWORD, REFIID, LPVOID*, LPUNKNOWN);

FnGetForegroundWindow g_RealGetForegroundWindow = nullptr;
FnGetFocus g_RealGetFocus = nullptr;
FnGetActiveWindow g_RealGetActiveWindow = nullptr;
FnGetCursorPos g_RealGetCursorPos = nullptr;
FnSetCursorPos g_RealSetCursorPos = nullptr;
FnShowCursor g_RealShowCursor = nullptr;
FnGetKeyState g_RealGetKeyState = nullptr;
FnGetAsyncKeyState g_RealGetAsyncKeyState = nullptr;
FnDirectInput8Create g_RealDirectInput8Create = nullptr;

class ProbeDirectInputDevice8 final : public IDirectInputDevice8A {
public:
    HRESULT __stdcall QueryInterface(REFIID riid, LPVOID* ppvObj) override {
        if (!ppvObj) return E_POINTER;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IDirectInputDevice8A)) {
            AddRef();
            *ppvObj = static_cast<IDirectInputDevice8A*>(this);
            return S_OK;
        }
        *ppvObj = nullptr;
        return E_NOINTERFACE;
    }

    ULONG __stdcall AddRef() override {
        return static_cast<ULONG>(InterlockedIncrement(&m_refCount));
    }

    ULONG __stdcall Release() override {
        return static_cast<ULONG>(InterlockedDecrement(&m_refCount));
    }

    HRESULT __stdcall GetCapabilities(LPDIDEVCAPS lpDIDevCaps) override {
        if (lpDIDevCaps && lpDIDevCaps->dwSize >= sizeof(DIDEVCAPS)) {
            std::memset(lpDIDevCaps, 0, sizeof(DIDEVCAPS));
            lpDIDevCaps->dwSize = sizeof(DIDEVCAPS);
            lpDIDevCaps->dwFlags = DIDC_ATTACHED;
            lpDIDevCaps->dwDevType = DI8DEVTYPE_MOUSE | (DI8DEVTYPEMOUSE_TRADITIONAL << 8);
            lpDIDevCaps->dwAxes = 3;
            lpDIDevCaps->dwButtons = 8;
        }
        return DI_OK;
    }

    HRESULT __stdcall EnumObjects(LPDIENUMDEVICEOBJECTSCALLBACKA cb, LPVOID ref, DWORD fl) override {
        (void)cb;
        (void)ref;
        (void)fl;
        return DI_OK;
    }

    HRESULT __stdcall GetProperty(REFGUID rguidProp, LPDIPROPHEADER pdiph) override {
        (void)rguidProp;
        (void)pdiph;
        return DI_OK;
    }

    HRESULT __stdcall SetProperty(REFGUID rguidProp, LPCDIPROPHEADER pdiph) override {
        (void)rguidProp;
        (void)pdiph;
        return DI_OK;
    }

    HRESULT __stdcall Acquire() override {
        m_acquired = true;
        return DI_OK;
    }

    HRESULT __stdcall Unacquire() override {
        m_acquired = false;
        return DI_OK;
    }

    HRESULT __stdcall GetDeviceState(DWORD cbData, LPVOID lpvData) override {
        if (!lpvData || cbData < sizeof(DIMOUSESTATE)) {
            return DIERR_INVALIDPARAM;
        }
        std::memset(lpvData, 0, cbData);
        auto* state = static_cast<DIMOUSESTATE2*>(lpvData);
        EnterCriticalSection(&g_InputLock);
        state->lX = g_VirtNudgeX;
        state->lY = g_VirtNudgeY;
        state->lZ = 0;
        g_VirtNudgeX = 0;
        g_VirtNudgeY = 0;
        const size_t btnCap = (cbData >= sizeof(DIMOUSESTATE2)) ? 8 : 4;
        for (size_t i = 0; i < btnCap; ++i) {
            state->rgbButtons[i] = g_VirtMouseButtons[i] ? 0x80 : 0x00;
        }
        LeaveCriticalSection(&g_InputLock);
        return DI_OK;
    }

    HRESULT __stdcall GetDeviceData(DWORD cbObjectData, LPDIDEVICEOBJECTDATA rgdod,
                                    LPDWORD pdwInOut, DWORD dwFlags) override {
        if (!pdwInOut || cbObjectData != sizeof(DIDEVICEOBJECTDATA)) {
            return DIERR_INVALIDPARAM;
        }
        const DWORD maxCount = *pdwInOut;
        EnterCriticalSection(&g_InputLock);
        DWORD copied = 0;
        if (maxCount == 0 && rgdod == nullptr) {
            copied = static_cast<DWORD>(g_DiBuffer.size());
        } else {
            const DWORD avail = static_cast<DWORD>(g_DiBuffer.size());
            copied = (std::min)(maxCount, avail);
            if (rgdod) {
                for (DWORD i = 0; i < copied; ++i) {
                    rgdod[i] = g_DiBuffer[i];
                }
            }
            if ((dwFlags & DIGDD_PEEK) == 0) {
                for (DWORD i = 0; i < copied; ++i) {
                    g_DiBuffer.pop_front();
                }
            }
        }
        *pdwInOut = copied;
        LeaveCriticalSection(&g_InputLock);
        return DI_OK;
    }

    HRESULT __stdcall SetDataFormat(LPCDIDATAFORMAT lpdf) override {
        (void)lpdf;
        return DI_OK;
    }

    HRESULT __stdcall SetEventNotification(HANDLE hEvent) override {
        (void)hEvent;
        return DI_OK;
    }

    HRESULT __stdcall SetCooperativeLevel(HWND hwnd, DWORD dwFlags) override {
        (void)hwnd;
        (void)dwFlags;
        return DI_OK;
    }

    HRESULT __stdcall GetObjectInfo(LPDIDEVICEOBJECTINSTANCEA pdidoi, DWORD dwObj,
                                    DWORD dwHow) override {
        (void)pdidoi;
        (void)dwObj;
        (void)dwHow;
        return DI_OK;
    }

    HRESULT __stdcall GetDeviceInfo(LPDIDEVICEINSTANCEA pdidi) override {
        (void)pdidi;
        return DI_OK;
    }

    HRESULT __stdcall RunControlPanel(HWND hwndOwner, DWORD dwFlags) override {
        (void)hwndOwner;
        (void)dwFlags;
        return DI_OK;
    }

    HRESULT __stdcall Initialize(HINSTANCE hinst, DWORD dwVersion, REFGUID rguid) override {
        (void)hinst;
        (void)dwVersion;
        (void)rguid;
        return DI_OK;
    }

    HRESULT __stdcall CreateEffect(REFGUID rguid, LPCDIEFFECT lpeff, LPDIRECTINPUTEFFECT* ppdeff,
                                   LPUNKNOWN punkOuter) override {
        (void)rguid;
        (void)lpeff;
        (void)ppdeff;
        (void)punkOuter;
        return DIERR_UNSUPPORTED;
    }

    HRESULT __stdcall EnumEffects(LPDIENUMEFFECTSCALLBACKA cb, LPVOID ref, DWORD effType) override {
        (void)cb;
        (void)ref;
        (void)effType;
        return DI_OK;
    }

    HRESULT __stdcall GetEffectInfo(LPDIEFFECTINFOA pdei, REFGUID rguid) override {
        (void)pdei;
        (void)rguid;
        return DIERR_UNSUPPORTED;
    }

    HRESULT __stdcall GetForceFeedbackState(LPDWORD pdwOut) override {
        if (pdwOut) *pdwOut = 0;
        return DI_OK;
    }

    HRESULT __stdcall SendForceFeedbackCommand(DWORD dwFlags) override {
        (void)dwFlags;
        return DI_OK;
    }

    HRESULT __stdcall EnumCreatedEffectObjects(LPDIENUMCREATEDEFFECTOBJECTSCALLBACK cb, LPVOID ref,
                                               DWORD fl) override {
        (void)cb;
        (void)ref;
        (void)fl;
        return DI_OK;
    }

    HRESULT __stdcall Escape(LPDIEFFESCAPE pesc) override {
        (void)pesc;
        return DI_OK;
    }

    HRESULT __stdcall Poll() override {
        return DI_OK;
    }

    HRESULT __stdcall SendDeviceData(DWORD cbObjectData, LPCDIDEVICEOBJECTDATA rgdod,
                                     LPDWORD pdwInOut, DWORD fl) override {
        (void)cbObjectData;
        (void)rgdod;
        (void)pdwInOut;
        (void)fl;
        return DI_OK;
    }

    HRESULT __stdcall EnumEffectsInFile(LPCSTR lpszFileName, LPDIENUMEFFECTSINFILECALLBACK pec,
                                        LPVOID pvRef, DWORD dwFlags) override {
        (void)lpszFileName;
        (void)pec;
        (void)pvRef;
        (void)dwFlags;
        return DI_OK;
    }

    HRESULT __stdcall WriteEffectToFile(LPCSTR lpszFileName, DWORD dwEntries,
                                        LPDIFILEEFFECT rgDiFileEft, DWORD dwFlags) override {
        (void)lpszFileName;
        (void)dwEntries;
        (void)rgDiFileEft;
        (void)dwFlags;
        return DI_OK;
    }

    HRESULT __stdcall BuildActionMap(LPDIACTIONFORMATA lpdiaf, LPCSTR lpszUserName,
                                     DWORD dwFlags) override {
        (void)lpdiaf;
        (void)lpszUserName;
        (void)dwFlags;
        return DI_OK;
    }

    HRESULT __stdcall SetActionMap(LPDIACTIONFORMATA lpdiActionFormat, LPCSTR lptszUserName,
                                   DWORD dwFlags) override {
        (void)lpdiActionFormat;
        (void)lptszUserName;
        (void)dwFlags;
        return DI_OK;
    }

    HRESULT __stdcall GetImageInfo(LPDIDEVICEIMAGEINFOHEADERA lpdiDevImageInfoHeader) override {
        (void)lpdiDevImageInfoHeader;
        return DI_OK;
    }

private:
    volatile LONG m_refCount = 1;
    bool m_acquired = false;
};

ProbeDirectInputDevice8 g_VirtMouseDevice;

class ProbeDirectInput8 final : public IDirectInput8A {
public:
    HRESULT __stdcall QueryInterface(REFIID riid, LPVOID* ppvObj) override {
        if (!ppvObj) return E_POINTER;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IDirectInput8A)) {
            AddRef();
            *ppvObj = static_cast<IDirectInput8A*>(this);
            return S_OK;
        }
        *ppvObj = nullptr;
        return E_NOINTERFACE;
    }

    ULONG __stdcall AddRef() override {
        return static_cast<ULONG>(InterlockedIncrement(&m_refCount));
    }

    ULONG __stdcall Release() override {
        return static_cast<ULONG>(InterlockedDecrement(&m_refCount));
    }

    HRESULT __stdcall CreateDevice(REFGUID rguid, LPDIRECTINPUTDEVICE8A* lplpDirectInputDevice,
                                   LPUNKNOWN pUnkOuter) override {
        (void)pUnkOuter;
        if (!lplpDirectInputDevice) {
            return E_POINTER;
        }
        if (IsEqualGUID(rguid, GUID_SysMouse)) {
            g_VirtMouseDevice.AddRef();
            *lplpDirectInputDevice = &g_VirtMouseDevice;
            WriteLogLine("\"event\":\"virtual_dinput_mouse_created\"");
            return DI_OK;
        }
        *lplpDirectInputDevice = nullptr;
        return REGDB_E_CLASSNOTREG;
    }

    HRESULT __stdcall EnumDevices(DWORD dwDevType, LPDIENUMDEVICESCALLBACKA lpCallback, LPVOID pvRef,
                                  DWORD dwFlags) override {
        (void)dwDevType;
        (void)lpCallback;
        (void)pvRef;
        (void)dwFlags;
        return DI_OK;
    }

    HRESULT __stdcall GetDeviceStatus(REFGUID rguidInstance) override {
        (void)rguidInstance;
        return DI_OK;
    }

    HRESULT __stdcall RunControlPanel(HWND hwndOwner, DWORD dwFlags) override {
        (void)hwndOwner;
        (void)dwFlags;
        return DI_OK;
    }

    HRESULT __stdcall Initialize(HINSTANCE hinst, DWORD dwVersion) override {
        (void)hinst;
        (void)dwVersion;
        return DI_OK;
    }

    HRESULT __stdcall FindDevice(REFGUID rguidClass, LPCSTR ptszName, LPGUID pguidInstance) override {
        (void)rguidClass;
        (void)ptszName;
        (void)pguidInstance;
        return REGDB_E_CLASSNOTREG;
    }

    HRESULT __stdcall EnumDevicesBySemantics(LPCSTR ptszUserName, LPDIACTIONFORMATA lpdiActionFormat,
                                             LPDIENUMDEVICESBYSEMANTICSCBA lpCallback, LPVOID pvRef,
                                             DWORD dwFlags) override {
        (void)ptszUserName;
        (void)lpdiActionFormat;
        (void)lpCallback;
        (void)pvRef;
        (void)dwFlags;
        return DI_OK;
    }

    HRESULT __stdcall ConfigureDevices(LPDICONFIGUREDEVICESCALLBACK lpdiCallback,
                                       LPDICONFIGUREDEVICESPARAMSA lpdiCDParams, DWORD dwFlags,
                                       LPVOID pvRefData) override {
        (void)lpdiCallback;
        (void)lpdiCDParams;
        (void)dwFlags;
        (void)pvRefData;
        return DI_OK;
    }

private:
    volatile LONG m_refCount = 1;
};

ProbeDirectInput8 g_VirtDirectInput8;

HWND WINAPI HookGetForegroundWindow() {
    if (g_VirtualInputActive && g_Hwnd && IsWindow(g_Hwnd)) {
        return g_Hwnd;
    }
    return g_RealGetForegroundWindow ? g_RealGetForegroundWindow() : GetForegroundWindow();
}

HWND WINAPI HookGetFocus() {
    if (g_VirtualInputActive && g_Hwnd && IsWindow(g_Hwnd)) {
        return g_Hwnd;
    }
    return g_RealGetFocus ? g_RealGetFocus() : GetFocus();
}

HWND WINAPI HookGetActiveWindow() {
    if (g_VirtualInputActive && g_Hwnd && IsWindow(g_Hwnd)) {
        return g_Hwnd;
    }
    return g_RealGetActiveWindow ? g_RealGetActiveWindow() : GetActiveWindow();
}

BOOL WINAPI HookGetCursorPos(LPPOINT lpPoint) {
    if (g_VirtualInputActive && lpPoint && g_Hwnd && IsWindow(g_Hwnd)) {
        EnterCriticalSection(&g_InputLock);
        POINT pt{g_VirtMouseX, g_VirtMouseY};
        LeaveCriticalSection(&g_InputLock);
        if (ClientToScreen(g_Hwnd, &pt)) {
            *lpPoint = pt;
            return TRUE;
        }
    }
    return g_RealGetCursorPos ? g_RealGetCursorPos(lpPoint) : GetCursorPos(lpPoint);
}

BOOL WINAPI HookSetCursorPos(int x, int y) {
    if (g_VirtualInputActive) {
        return TRUE;
    }
    return g_RealSetCursorPos ? g_RealSetCursorPos(x, y) : SetCursorPos(x, y);
}

int WINAPI HookShowCursor(BOOL bShow) {
    if (g_VirtualInputActive) {
        return bShow ? (++g_VirtShowCursorCount) : (--g_VirtShowCursorCount);
    }
    return g_RealShowCursor ? g_RealShowCursor(bShow) : ShowCursor(bShow);
}

SHORT QueryVirtualKeyState(int nVirtKey) {
    if (nVirtKey < 0 || nVirtKey >= 256) {
        return 0;
    }
    EnterCriticalSection(&g_InputLock);
    bool down = g_VirtKeys[nVirtKey];
    if (!down) {
        if (nVirtKey == VK_SHIFT) {
            down = g_VirtKeys[VK_LSHIFT] || g_VirtKeys[VK_RSHIFT];
        } else if (nVirtKey == VK_CONTROL) {
            down = g_VirtKeys[VK_LCONTROL] || g_VirtKeys[VK_RCONTROL];
        } else if (nVirtKey == VK_MENU) {
            down = g_VirtKeys[VK_LMENU] || g_VirtKeys[VK_RMENU];
        }
    }
    LeaveCriticalSection(&g_InputLock);
    return down ? static_cast<SHORT>(0x8001) : 0;
}

SHORT WINAPI HookGetKeyState(int nVirtKey) {
    if (g_VirtualInputActive) {
        return QueryVirtualKeyState(nVirtKey);
    }
    return g_RealGetKeyState ? g_RealGetKeyState(nVirtKey) : GetKeyState(nVirtKey);
}

SHORT WINAPI HookGetAsyncKeyState(int nVirtKey) {
    if (g_VirtualInputActive) {
        return QueryVirtualKeyState(nVirtKey);
    }
    return g_RealGetAsyncKeyState ? g_RealGetAsyncKeyState(nVirtKey) : GetAsyncKeyState(nVirtKey);
}

HRESULT WINAPI HookDirectInput8Create(HINSTANCE hinst, DWORD dwVersion, REFIID riidltf,
                                        LPVOID* ppvOut, LPUNKNOWN punkOuter) {
    if (g_VirtualInputActive && ppvOut && IsEqualIID(riidltf, IID_IDirectInput8A)) {
        (void)hinst;
        (void)dwVersion;
        (void)punkOuter;
        g_VirtDirectInput8.AddRef();
        *ppvOut = static_cast<IDirectInput8A*>(&g_VirtDirectInput8);
        return DI_OK;
    }
    return g_RealDirectInput8Create
               ? g_RealDirectInput8Create(hinst, dwVersion, riidltf, ppvOut, punkOuter)
               : E_FAIL;
}

// ---------------------------------------------------------------------------
// Input isolation (input_isolation = true)
// ---------------------------------------------------------------------------
//
// The game reads the keyboard from window messages (its pump, MessagePump.cpp, peeks with
// PM_NOREMOVE, takes the message with GetMessage and hands key messages to
// KeyMapRouteInputMessage before TranslateMessage / DispatchMessage), held keys with GetKeyState,
// the mouse through DirectInput (Mouse.cpp) and the cursor with GetCursorPos. Key state, cursor
// and DirectInput are virtual (above). Every message an input message of the probe would be
// (keys, characters, mouse, raw input, IME, pointer) is posted under kProbeInputMessage with the
// real message kept in a ring; the GetMessageA / PeekMessageA hooks of the game modules turn it
// back into that message and drop every other input message (real input, or input posted by
// another program). Input messages a game module posts itself (imeui.dll) take the probe's
// channel too. A character a probe key press makes through TranslateMessage is let through in
// the same frame. Input messages sent to the window from another thread are dropped in the
// window procedure.
//
// The window is shown and placed without activation (ShowWindow, SetWindowPos with
// SWP_NOACTIVATE, at the bottom of the z-order; SetForegroundWindow, SetActiveWindow, SetFocus
// and BringWindowToTop do nothing) and refuses activation by a click (WM_MOUSEACTIVATE). The game
// still counts itself active: it starts active (Window.cpp), WM_ACTIVATEAPP(FALSE) and
// WM_KILLFOCUS are swallowed, and GetForegroundWindow / GetFocus / GetActiveWindow return its
// window.
bool g_InputIsolation = false;
constexpr UINT kProbeInputMessage = WM_APP + 0x3F21;
constexpr LPARAM kProbeInputMarker = 0x46504C42;
struct QueuedInput {
    UINT message;
    WPARAM wParam;
    LPARAM lParam;
};
QueuedInput g_ProbeInputRing[256] = {};
unsigned int g_ProbeInputNext = 0;
volatile LONG g_TranslatedChars = 0;
volatile LONG g_ProbeInputsPosted = 0;
volatile LONG g_RealInputsDropped = 0;
std::map<UINT, int> g_DroppedByMessage;
int g_DroppedLogged = 0;

// The hooks below call the real functions through the probe's own imports, which are not
// patched.

bool IsInputMessage(UINT message) {
    return (message >= WM_KEYFIRST && message <= WM_KEYLAST) ||
           (message >= WM_MOUSEFIRST && message <= WM_MOUSELAST) ||
           (message >= WM_NCMOUSEMOVE && message <= WM_NCXBUTTONDBLCLK) || message == WM_INPUT ||
           (message >= WM_IME_STARTCOMPOSITION && message <= WM_IME_KEYLAST) ||
           message == WM_IME_CHAR || message == WM_IME_KEYDOWN || message == WM_IME_KEYUP ||
           (message >= 0x0240 && message <= 0x0251) ||  // WM_TOUCH, WM_POINTER*
           (message >= WM_NCMOUSEHOVER && message <= WM_MOUSELEAVE) || message == WM_APPCOMMAND;
}

bool IsCharacterMessage(UINT message) {
    return message == WM_CHAR || message == WM_DEADCHAR || message == WM_SYSCHAR ||
           message == WM_SYSDEADCHAR || message == WM_UNICHAR;
}

// Posts an input message of the probe (or of a game module) to the game window: under isolation
// through the probe's channel, which the message hooks turn back into the message.
void PostGameInput(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (!g_InputIsolation) {
        PostMessageA(hwnd, message, wParam, lParam);
        return;
    }
    EnterCriticalSection(&g_InputLock);
    const unsigned int slot = g_ProbeInputNext++ & 255u;
    g_ProbeInputRing[slot] = {message, wParam, lParam};
    LeaveCriticalSection(&g_InputLock);
    InterlockedIncrement(&g_ProbeInputsPosted);
    PostMessageA(hwnd, kProbeInputMessage, slot, kProbeInputMarker);
}

void NoteDroppedInput(UINT message) {
    InterlockedIncrement(&g_RealInputsDropped);
    EnterCriticalSection(&g_InputLock);
    ++g_DroppedByMessage[message];
    const bool log = g_DroppedLogged < 5;
    g_DroppedLogged += log ? 1 : 0;
    LeaveCriticalSection(&g_InputLock);
    if (log) {
        char msg[128];
        std::snprintf(msg, sizeof(msg), "\"event\":\"input_dropped\",\"message\":\"0x%04X\",\"frame\":%d", message,
                      g_TotalFrames);
        WriteLogLine(msg);
    }
}

// A message just taken from the queue: true when it goes on to the game (a probe message turned
// back into its input message), false when it is a real input message to drop.
bool AcceptQueuedMessage(MSG* msg, bool removing) {
    if (msg->message == kProbeInputMessage && msg->lParam == kProbeInputMarker) {
        EnterCriticalSection(&g_InputLock);
        const QueuedInput queued = g_ProbeInputRing[msg->wParam & 255u];
        LeaveCriticalSection(&g_InputLock);
        msg->message = queued.message;
        msg->wParam = queued.wParam;
        msg->lParam = queued.lParam;
        return true;
    }
    if (!g_InputIsolation || !IsInputMessage(msg->message)) {
        return true;
    }
    if (IsCharacterMessage(msg->message) && InterlockedCompareExchange(&g_TranslatedChars, 0, 0) > 0) {
        if (removing) {
            InterlockedDecrement(&g_TranslatedChars);
        }
        return true;
    }
    if (removing) {
        NoteDroppedInput(msg->message);
    }
    return false;
}

BOOL WINAPI HookGetMessageA(LPMSG msg, HWND hwnd, UINT first, UINT last) {
    for (;;) {
        const BOOL result = GetMessageA(msg, hwnd, first, last);
        if (result == 0 || result == -1 || AcceptQueuedMessage(msg, true)) {
            return result;
        }
    }
}

BOOL WINAPI HookPeekMessageA(LPMSG msg, HWND hwnd, UINT first, UINT last, UINT flags) {
    for (;;) {
        const BOOL result = PeekMessageA(msg, hwnd, first, last, flags);
        const bool removing = (flags & PM_REMOVE) != 0;
        if (!result || AcceptQueuedMessage(msg, removing)) {
            return result;
        }
        if (!removing) {
            // Takes the dropped message itself out of the queue: the first of its kind for its
            // window.
            MSG dropped = {};
            if (PeekMessageA(&dropped, msg->hwnd, msg->message, msg->message, PM_REMOVE | PM_NOYIELD)) {
                NoteDroppedInput(dropped.message);
            }
        }
    }
}

// TranslateMessage posts the character of a key press at once; under isolation only probe key
// messages reach it, so a character that follows in the same frame is let through.
BOOL WINAPI HookTranslateMessage(const MSG* msg) {
    const BOOL result = TranslateMessage(msg);
    if (result && g_InputIsolation && msg != nullptr &&
        (msg->message == WM_KEYDOWN || msg->message == WM_SYSKEYDOWN)) {
        InterlockedIncrement(&g_TranslatedChars);
    }
    return result;
}

BOOL WINAPI HookPostMessageA(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (g_InputIsolation && IsInputMessage(message)) {
        PostGameInput(hwnd, message, wParam, lParam);
        return TRUE;
    }
    return PostMessageA(hwnd, message, wParam, lParam);
}

int NonActivatingShowCommand(int command) {
    switch (command) {
    case SW_SHOWNORMAL:
    case SW_SHOWDEFAULT:
    case SW_RESTORE:
        return SW_SHOWNOACTIVATE;
    case SW_SHOW:
        return SW_SHOWNA;
    case SW_SHOWMINIMIZED:
    case SW_MINIMIZE:
        return SW_SHOWMINNOACTIVE;
    default:
        return command;
    }
}

BOOL WINAPI HookShowWindow(HWND hwnd, int command) {
    if (!g_InputIsolation) {
        return ShowWindow(hwnd, command);
    }
    const BOOL result = ShowWindow(hwnd, NonActivatingShowCommand(command));
    if (command != SW_HIDE && GetParent(hwnd) == nullptr) {
        SetWindowPos(hwnd, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    return result;
}

BOOL WINAPI HookSetWindowPos(HWND hwnd, HWND after, int x, int y, int cx, int cy, UINT flags) {
    if (g_InputIsolation) {
        flags |= SWP_NOACTIVATE;
        if (GetParent(hwnd) == nullptr && (flags & SWP_NOZORDER) == 0) {
            after = HWND_BOTTOM;
        }
    }
    return SetWindowPos(hwnd, after, x, y, cx, cy, flags);
}

HWND WINAPI HookSetFocus(HWND hwnd) {
    return g_InputIsolation ? g_Hwnd : SetFocus(hwnd);
}

HWND WINAPI HookSetActiveWindow(HWND hwnd) {
    return g_InputIsolation ? g_Hwnd : SetActiveWindow(hwnd);
}

BOOL WINAPI HookSetForegroundWindow(HWND hwnd) {
    return g_InputIsolation ? TRUE : SetForegroundWindow(hwnd);
}

BOOL WINAPI HookBringWindowToTop(HWND hwnd) {
    return g_InputIsolation ? TRUE : BringWindowToTop(hwnd);
}

// input_isolation summary: the probe's input messages and the real ones dropped, by message.
void LogInputIsolationSummary() {
    if (!g_InputIsolation) {
        return;
    }
    std::string body = "\"event\":\"input_isolation\",\"probe_posted\":" +
                       std::to_string(InterlockedCompareExchange(&g_ProbeInputsPosted, 0, 0)) +
                       ",\"dropped\":" + std::to_string(InterlockedCompareExchange(&g_RealInputsDropped, 0, 0)) +
                       ",\"by_message\":{";
    EnterCriticalSection(&g_InputLock);
    bool first = true;
    for (const auto& entry : g_DroppedByMessage) {
        char item[48];
        std::snprintf(item, sizeof(item), "%s\"0x%04X\":%d", first ? "" : ",", entry.first, entry.second);
        body += item;
        first = false;
    }
    LeaveCriticalSection(&g_InputLock);
    WriteLogLine(body + "}");
}

LRESULT CALLBACK HookWndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    if (g_VirtualInputActive) {
        if (msg == WM_ACTIVATEAPP && wparam == FALSE) {
            return 0;
        }
        if (msg == WM_KILLFOCUS) {
            return 0;
        }
    }
    if (g_InputIsolation) {
        if (msg == WM_MOUSEACTIVATE) {
            return MA_NOACTIVATE;
        }
        if (IsInputMessage(msg) && InSendMessage()) {
            NoteDroppedInput(msg);
            return 0;
        }
    }
    return g_OrigWndProc ? CallWindowProcA(g_OrigWndProc, hwnd, msg, wparam, lparam)
                         : DefWindowProcA(hwnd, msg, wparam, lparam);
}

void PatchIsolationIatOnModule(HMODULE mod) {
    if (!mod || !g_InputIsolation) {
        return;
    }
    PatchModuleIat(mod, "USER32.dll", "GetMessageA", reinterpret_cast<void*>(&HookGetMessageA));
    PatchModuleIat(mod, "USER32.dll", "PeekMessageA", reinterpret_cast<void*>(&HookPeekMessageA));
    PatchModuleIat(mod, "USER32.dll", "TranslateMessage", reinterpret_cast<void*>(&HookTranslateMessage));
    PatchModuleIat(mod, "USER32.dll", "PostMessageA", reinterpret_cast<void*>(&HookPostMessageA));
    PatchModuleIat(mod, "USER32.dll", "ShowWindow", reinterpret_cast<void*>(&HookShowWindow));
    PatchModuleIat(mod, "USER32.dll", "SetWindowPos", reinterpret_cast<void*>(&HookSetWindowPos));
    PatchModuleIat(mod, "USER32.dll", "SetFocus", reinterpret_cast<void*>(&HookSetFocus));
    PatchModuleIat(mod, "USER32.dll", "SetActiveWindow", reinterpret_cast<void*>(&HookSetActiveWindow));
    PatchModuleIat(mod, "USER32.dll", "SetForegroundWindow", reinterpret_cast<void*>(&HookSetForegroundWindow));
    PatchModuleIat(mod, "USER32.dll", "BringWindowToTop", reinterpret_cast<void*>(&HookBringWindowToTop));
}

void PatchInputIatOnModule(HMODULE mod) {
    if (!mod) {
        return;
    }
    PatchIsolationIatOnModule(mod);
    PatchModuleIat(mod, "USER32.dll", "GetForegroundWindow",
                   reinterpret_cast<void*>(&HookGetForegroundWindow),
                   reinterpret_cast<void**>(&g_RealGetForegroundWindow));
    PatchModuleIat(mod, "USER32.dll", "GetFocus", reinterpret_cast<void*>(&HookGetFocus),
                   reinterpret_cast<void**>(&g_RealGetFocus));
    PatchModuleIat(mod, "USER32.dll", "GetActiveWindow",
                   reinterpret_cast<void*>(&HookGetActiveWindow),
                   reinterpret_cast<void**>(&g_RealGetActiveWindow));
    PatchModuleIat(mod, "USER32.dll", "GetCursorPos",
                   reinterpret_cast<void*>(&HookGetCursorPos),
                   reinterpret_cast<void**>(&g_RealGetCursorPos));
    PatchModuleIat(mod, "USER32.dll", "SetCursorPos",
                   reinterpret_cast<void*>(&HookSetCursorPos),
                   reinterpret_cast<void**>(&g_RealSetCursorPos));
    PatchModuleIat(mod, "USER32.dll", "ShowCursor", reinterpret_cast<void*>(&HookShowCursor),
                   reinterpret_cast<void**>(&g_RealShowCursor));
    PatchModuleIat(mod, "USER32.dll", "GetKeyState", reinterpret_cast<void*>(&HookGetKeyState),
                   reinterpret_cast<void**>(&g_RealGetKeyState));
    PatchModuleIat(mod, "USER32.dll", "GetAsyncKeyState",
                   reinterpret_cast<void*>(&HookGetAsyncKeyState),
                   reinterpret_cast<void**>(&g_RealGetAsyncKeyState));
    PatchModuleIat(mod, "DINPUT8.dll", "DirectInput8Create",
                   reinterpret_cast<void*>(&HookDirectInput8Create),
                   reinterpret_cast<void**>(&g_RealDirectInput8Create));
}

void InstallVirtualInputHooks() {
    if (!g_VirtualInputActive) {
        return;
    }
    PatchInputIatOnModule(GetModuleHandleA(nullptr));
    PatchInputIatOnModule(GetModuleHandleA("imeui.dll"));
    PatchInputIatOnModule(GetModuleHandleA("Common.dll"));
    if (!g_InputHooksInstalled) {
        g_InputHooksInstalled = true;
        WriteLogLine("\"event\":\"virtual_input_hooks_installed\"");
    }
}

// ---------------------------------------------------------------------------
// Modal dialog answers
// ---------------------------------------------------------------------------
//
// A message box or the low-machine warning dialog blocks the game thread until someone clicks
// it. In a disconnected session DirectSound has no device, and DALib's sound start-up calls the
// client's critical warning ("continue without sound?", MB_YESNO). The probe answers every game
// message box itself and logs a `message_box` event with caption, text and answer.

using FnMessageBoxA = int(WINAPI*)(HWND, LPCSTR, LPCSTR, UINT);
using FnMessageBoxW = int(WINAPI*)(HWND, LPCWSTR, LPCWSTR, UINT);
using FnDialogBoxParamA = INT_PTR(WINAPI*)(HINSTANCE, LPCSTR, HWND, DLGPROC, LPARAM);

FnMessageBoxA g_RealMessageBoxA = nullptr;
FnMessageBoxW g_RealMessageBoxW = nullptr;
FnDialogBoxParamA g_RealDialogBoxParamA = nullptr;

// Template id of the client's low-machine warning (EngineInit.cpp); 1 continues the start-up.
constexpr uintptr_t kLowMachineWarningDialog = 0x82;

std::string WideToUtf8(const wchar_t* text) {
    if (!text) {
        return std::string();
    }
    const int len = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (len <= 1) {
        return std::string();
    }
    std::string out(static_cast<size_t>(len - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, &out[0], len, nullptr, nullptr);
    return out;
}

// The button that keeps the game running: Yes, Ignore, OK; Cancel for Retry/Cancel.
int AutoAnswerMessageBox(UINT type) {
    switch (type & MB_TYPEMASK) {
    case MB_YESNO:
    case MB_YESNOCANCEL:
        return IDYES;
    case MB_ABORTRETRYIGNORE:
        return IDIGNORE;
    case MB_RETRYCANCEL:
    case MB_CANCELTRYCONTINUE:
        return IDCANCEL;
    default:
        return IDOK;
    }
}

const char* MessageBoxAnswerName(int answer) {
    switch (answer) {
    case IDYES:
        return "yes";
    case IDIGNORE:
        return "ignore";
    case IDCANCEL:
        return "cancel";
    default:
        return "ok";
    }
}

int LogAndAnswerMessageBox(const std::string& caption, const std::string& text, UINT type) {
    const int answer = AutoAnswerMessageBox(type);
    std::string msg = "\"event\":\"message_box\",\"caption\":\"" + JsonEscape(caption) +
                      "\",\"text\":\"" + JsonEscape(text) + "\",\"type\":" +
                      std::to_string(type) + ",\"answer\":\"" + MessageBoxAnswerName(answer) + "\"";
    WriteLogLine(msg);
    return answer;
}

int WINAPI HookMessageBoxA(HWND owner, LPCSTR text, LPCSTR caption, UINT type) {
    (void)owner;
    return LogAndAnswerMessageBox(caption ? caption : "", text ? text : "", type);
}

int WINAPI HookMessageBoxW(HWND owner, LPCWSTR text, LPCWSTR caption, UINT type) {
    (void)owner;
    return LogAndAnswerMessageBox(WideToUtf8(caption), WideToUtf8(text), type);
}

INT_PTR WINAPI HookDialogBoxParamA(HINSTANCE instance, LPCSTR templateName, HWND owner,
                                   DLGPROC dialogProc, LPARAM initParam) {
    const uintptr_t templateId = reinterpret_cast<uintptr_t>(templateName);
    if (IS_INTRESOURCE(templateName) && templateId == kLowMachineWarningDialog) {
        std::string msg = "\"event\":\"message_box\",\"caption\":\"low machine warning\",\"text\":\"";
        if (initParam) {
            msg += JsonEscape(WideToUtf8(*reinterpret_cast<const wchar_t* const*>(initParam)));
        }
        msg += "\",\"type\":0,\"answer\":\"yes\"";
        WriteLogLine(msg);
        return 1;
    }
    return g_RealDialogBoxParamA
               ? g_RealDialogBoxParamA(instance, templateName, owner, dialogProc, initParam)
               : -1;
}

void InstallModalDialogHooks() {
    const char* const modules[] = {nullptr, "Common.dll", "dacom.dll"};
    for (const char* name : modules) {
        HMODULE mod = GetModuleHandleA(name);
        PatchModuleIat(mod, "USER32.dll", "MessageBoxA", reinterpret_cast<void*>(&HookMessageBoxA),
                       reinterpret_cast<void**>(&g_RealMessageBoxA));
        PatchModuleIat(mod, "USER32.dll", "MessageBoxW", reinterpret_cast<void*>(&HookMessageBoxW),
                       reinterpret_cast<void**>(&g_RealMessageBoxW));
    }
    PatchModuleIat(GetModuleHandleA(nullptr), "USER32.dll", "DialogBoxParamA",
                   reinterpret_cast<void*>(&HookDialogBoxParamA),
                   reinterpret_cast<void**>(&g_RealDialogBoxParamA));
}

// ---------------------------------------------------------------------------
// Startup movies
// ---------------------------------------------------------------------------
//
// freelancer.exe plays the [Startup] movie_file entries through movie.dll's MediaPlayer before
// the menu (the runner comments them out unless intro_movies = true). Each PlayMovie logs and
// counts `movie_play` (file name, result, time since the probe loaded); each StopMovie logs and
// counts `movie_stop` with the seconds since its PlayMovie.

using PlayMovieFn = long(__cdecl*)(HWND, bool, const char*);
using StopMovieFn = void(__cdecl*)();
PlayMovieFn g_RealPlayMovie = nullptr;
StopMovieFn g_RealStopMovie = nullptr;
ULONGLONG g_MovieStartMs = 0;

long __cdecl HookPlayMovie(HWND hwnd, bool fullscreen, const char* path) {
    const long result = g_RealPlayMovie(hwnd, fullscreen, path);
    const char* name = path != nullptr ? path : "";
    for (const char* c = name; *c != '\0'; ++c) {
        if (*c == '\\' || *c == '/') {
            name = c + 1;
        }
    }
    g_MovieStartMs = GetTickCount64();
    WriteLogLine("\"event\":\"movie_play\",\"file\":\"" + JsonEscape(name) + "\",\"result\":" +
                 std::to_string(result) + ",\"fullscreen\":" + (fullscreen ? "true" : "false"));
    CountGameEvent("movie_play");
    return result;
}

void __cdecl HookStopMovie() {
    g_RealStopMovie();
    char msg[96];
    std::snprintf(msg, sizeof(msg), "\"event\":\"movie_stop\",\"played_s\":%.2f",
                  static_cast<double>(GetTickCount64() - g_MovieStartMs) / 1000.0);
    WriteLogLine(msg);
    CountGameEvent("movie_stop");
}

void InstallMovieHooks() {
    HMODULE exe = GetModuleHandleA(nullptr);
    const bool play = PatchModuleIat(exe, "movie.dll", "?PlayMovie@MediaPlayer@@YAJPAUHWND__@@_NPBD@Z",
                                     reinterpret_cast<void*>(&HookPlayMovie),
                                     reinterpret_cast<void**>(&g_RealPlayMovie));
    const bool stop = PatchModuleIat(exe, "movie.dll", "?StopMovie@MediaPlayer@@YAXXZ",
                                     reinterpret_cast<void*>(&HookStopMovie),
                                     reinterpret_cast<void**>(&g_RealStopMovie));
    WriteLogLine(std::string("\"event\":\"movie_hooks\",\"ok\":") + (play && stop ? "true" : "false"));
}

// Logs `foreground` when a window of this process becomes or stops being the real foreground
// window (the probe's own import, not the virtual one the game sees). While it is in front, real
// keyboard and mouse input reach the game unless virtual input replaces them.
void NoteForegroundChange() {
    static int lastState = -1;
    const HWND foreground = GetForegroundWindow();
    DWORD processId = 0;
    if (foreground != nullptr) {
        GetWindowThreadProcessId(foreground, &processId);
    }
    const int state = processId == GetCurrentProcessId() ? 1 : 0;
    g_GameInForeground = state != 0;
    if (state == lastState) {
        return;
    }
    lastState = state;
    char msg[128];
    std::snprintf(msg, sizeof(msg), "\"event\":\"foreground\",\"frame\":%d,\"value\":%s",
                  g_TotalFrames, state != 0 ? "true" : "false");
    WriteLogLine(msg);
}

void EnsureWindowSubclassAndFocus(bool pumpFocus) {
    if (!g_VirtualInputActive || !g_Hwnd || !IsWindow(g_Hwnd)) {
        return;
    }
    if (!g_WndProcHooked) {
        g_OrigWndProc = reinterpret_cast<WNDPROC>(
            SetWindowLongA(g_Hwnd, GWL_WNDPROC, reinterpret_cast<LONG>(&HookWndProc)));
        g_WndProcHooked = (g_OrigWndProc != nullptr);
    }
    RECT rc{};
    if (GetClientRect(g_Hwnd, &rc) && (rc.right - rc.left) > 0 && (rc.bottom - rc.top) > 0) {
        g_ClientWidth = rc.right - rc.left;
        g_ClientHeight = rc.bottom - rc.top;
    }
    if (pumpFocus && !g_InitialFocusPumped) {
        g_InitialFocusPumped = true;
        if (g_OrigWndProc) {
            CallWindowProcA(g_OrigWndProc, g_Hwnd, WM_ACTIVATEAPP, TRUE, 0);
            CallWindowProcA(g_OrigWndProc, g_Hwnd, WM_SETFOCUS, 0, 0);
        } else {
            PostMessageA(g_Hwnd, WM_ACTIVATEAPP, TRUE, 0);
            PostMessageA(g_Hwnd, WM_SETFOCUS, 0, 0);
        }
    }
}

void UpdateClientDimensionsFromWindow() {
    if (!g_Hwnd || !IsWindow(g_Hwnd)) {
        return;
    }
    RECT rc{};
    if (GetClientRect(g_Hwnd, &rc) && (rc.right - rc.left) > 0 && (rc.bottom - rc.top) > 0) {
        g_ClientWidth = rc.right - rc.left;
        g_ClientHeight = rc.bottom - rc.top;
    }
}

bool IsExtendedKey(int vk) {
    switch (vk) {
    case VK_INSERT:
    case VK_DELETE:
    case VK_HOME:
    case VK_END:
    case VK_PRIOR:
    case VK_NEXT:
    case VK_LEFT:
    case VK_RIGHT:
    case VK_UP:
    case VK_DOWN:
    case VK_RCONTROL:
    case VK_RMENU:
        return true;
    default:
        return false;
    }
}

LPARAM BuildKeyLParam(int vk, bool isUp) {
    const UINT scan = MapVirtualKeyA(static_cast<UINT>(vk), MAPVK_VK_TO_VSC) & 0xFF;
    DWORD lp = 1u | (scan << 16);
    if (IsExtendedKey(vk)) {
        lp |= (1u << 24);
    }
    if (isUp) {
        lp |= 0xC0000000u;
    }
    return static_cast<LPARAM>(lp);
}

void InjectSingleKey(int vk, bool down) {
    if (vk <= 0 || vk >= 256) {
        return;
    }
    EnterCriticalSection(&g_InputLock);
    g_VirtKeys[vk] = down;
    LeaveCriticalSection(&g_InputLock);
    if (g_Hwnd && IsWindow(g_Hwnd)) {
        PostGameInput(g_Hwnd, down ? WM_KEYDOWN : WM_KEYUP, static_cast<WPARAM>(vk),
                     BuildKeyLParam(vk, !down));
    }
}

// Posts the WM_CHAR message TranslateMessage would make for a typed character: repeat count 1
// and the scan code of the character's key in lParam.
void PostTypedCharacter(unsigned char ch) {
    if (!g_Hwnd || !IsWindow(g_Hwnd)) {
        return;
    }
    const SHORT vkAndShift = VkKeyScanA(static_cast<CHAR>(ch));
    const UINT vk = (vkAndShift == -1) ? 0u : static_cast<UINT>(vkAndShift & 0xFF);
    const UINT scan = vk != 0 ? (MapVirtualKeyA(vk, MAPVK_VK_TO_VSC) & 0xFF) : 0u;
    PostGameInput(g_Hwnd, WM_CHAR, static_cast<WPARAM>(ch), static_cast<LPARAM>(1u | (scan << 16)));
}

void ApplyKeyComboList(const std::vector<KeyCombo>& combos, bool down) {
    if (down) {
        for (const KeyCombo& c : combos) {
            if (c.modifiers & 1) InjectSingleKey(VK_SHIFT, true);
            if (c.modifiers & 2) InjectSingleKey(VK_CONTROL, true);
            if (c.modifiers & 4) InjectSingleKey(VK_MENU, true);
            InjectSingleKey(c.vk, true);
        }
    } else {
        for (const KeyCombo& c : combos) {
            InjectSingleKey(c.vk, false);
            if (c.modifiers & 4) InjectSingleKey(VK_MENU, false);
            if (c.modifiers & 2) InjectSingleKey(VK_CONTROL, false);
            if (c.modifiers & 1) InjectSingleKey(VK_SHIFT, false);
        }
    }
}

WPARAM CurrentMouseMkFlags() {
    WPARAM mk = 0;
    EnterCriticalSection(&g_InputLock);
    if (g_VirtMouseButtons[0]) mk |= MK_LBUTTON;
    if (g_VirtMouseButtons[1]) mk |= MK_RBUTTON;
    if (g_VirtMouseButtons[2]) mk |= MK_MBUTTON;
    if (g_VirtKeys[VK_SHIFT]) mk |= MK_SHIFT;
    if (g_VirtKeys[VK_CONTROL]) mk |= MK_CONTROL;
    LeaveCriticalSection(&g_InputLock);
    return mk;
}

void ResolveStepPoint(double rawX, double rawY, CoordMode mode, int& outX, int& outY) {
    UpdateClientDimensionsFromWindow();
    const int w = (std::max)(g_ClientWidth, 64);
    const int h = (std::max)(g_ClientHeight, 64);
    bool useNorm = false;
    if (mode == CoordMode::Normalized) {
        useNorm = true;
    } else if (mode == CoordMode::Auto) {
        useNorm = (rawX >= 0.0 && rawX <= 1.0 && rawY >= 0.0 && rawY <= 1.0);
    }
    int px = useNorm ? static_cast<int>(std::lround(rawX * static_cast<double>(w - 1)))
                     : static_cast<int>(std::lround(rawX));
    int py = useNorm ? static_cast<int>(std::lround(rawY * static_cast<double>(h - 1)))
                     : static_cast<int>(std::lround(rawY));
    px = (std::max)(2, (std::min)(w - 3, px));
    py = (std::max)(2, (std::min)(h - 3, py));
    outX = px;
    outY = py;
}

void SetVirtualMousePosition(int px, int py, bool triggerMoveEvent) {
    UpdateClientDimensionsFromWindow();
    const int w = (std::max)(g_ClientWidth, 64);
    const int h = (std::max)(g_ClientHeight, 64);
    px = (std::max)(2, (std::min)(w - 3, px));
    py = (std::max)(2, (std::min)(h - 3, py));

    EnterCriticalSection(&g_InputLock);
    g_VirtMouseX = px;
    g_VirtMouseY = py;
    if (triggerMoveEvent) {
        g_VirtNudgeX = (px < w - 24) ? 1 : -1;
        g_VirtNudgeY = 0;
    } else {
        g_VirtNudgeX = 0;
        g_VirtNudgeY = 0;
    }
    LeaveCriticalSection(&g_InputLock);

    // Called from the step machine on the game thread: the game's cursor is placed directly.
    ResolveGameCursor();
    if (g_GameCursorX != nullptr) {
        *g_GameCursorX = px;
        *g_GameCursorY = py;
    }

    if (g_Hwnd && IsWindow(g_Hwnd)) {
        PostGameInput(g_Hwnd, WM_MOUSEMOVE, CurrentMouseMkFlags(), MAKELPARAM(px, py));
    }
}

void SetVirtualMouseButton(int buttonIndex, bool down) {
    if (buttonIndex < 0 || buttonIndex >= 8) {
        return;
    }
    EnterCriticalSection(&g_InputLock);
    g_VirtMouseButtons[buttonIndex] = down;
    DIDEVICEOBJECTDATA ev = {};
    ev.dwOfs = DIMOFS_BUTTON0 + static_cast<DWORD>(buttonIndex * 1);
    ev.dwData = down ? 0x80u : 0x00u;
    ev.dwTimeStamp = g_VirtualClock ? VirtualTickCount() : GetTickCount();
    ev.dwSequence = g_DiSeqCounter++;
    g_DiBuffer.push_back(ev);
    LeaveCriticalSection(&g_InputLock);
}

void ClearAllVirtualInputs() {
    if (!g_InputLockInitialized) {
        return;
    }
    EnterCriticalSection(&g_InputLock);
    for (bool& b : g_VirtMouseButtons) {
        b = false;
    }
    for (bool& k : g_VirtKeys) {
        k = false;
    }
    g_VirtNudgeX = 0;
    g_VirtNudgeY = 0;
    g_DiBuffer.clear();
    LeaveCriticalSection(&g_InputLock);
}

// ---------------------------------------------------------------------------
// Window discovery & clean shutdown helpers
// ---------------------------------------------------------------------------

struct FindWindowCtx {
    DWORD pid;
    HWND hwnd;
};

BOOL CALLBACK EnumWindowsProc(HWND hwnd, LPARAM lparam) {
    auto* ctx = reinterpret_cast<FindWindowCtx*>(lparam);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != ctx->pid) {
        return TRUE;
    }
    char cls[64] = {};
    GetClassNameA(hwnd, cls, sizeof(cls));
    if (std::strcmp(cls, "Freelancer") == 0 || IsWindowVisible(hwnd)) {
        ctx->hwnd = hwnd;
        if (std::strcmp(cls, "Freelancer") == 0) {
            return FALSE;
        }
    }
    return TRUE;
}

HWND ResolveMainWindow() {
    if (g_Hwnd && IsWindow(g_Hwnd)) {
        return g_Hwnd;
    }
    FindWindowCtx ctx{GetCurrentProcessId(), nullptr};
    EnumWindows(EnumWindowsProc, reinterpret_cast<LPARAM>(&ctx));
    if (ctx.hwnd) {
        g_Hwnd = ctx.hwnd;
    }
    return g_Hwnd;
}

// Forward declaration so watchdog / shutdown can finalize active MP4 cleanly.
void StopVideoCaptureIfActive(const char* reason, int stepOrder);

bool ValidateProcessHeaps(const char* where);
void EnsureWatchdogStarted();

void RequestCleanQuit(const char* reason) {
    if (g_QuitPosted) {
        return;
    }
    g_QuitPosted = true;
    if (g_Config.heapCheckFrames > 0) {
        const bool heapOk = ValidateProcessHeaps("quit");
        char heapMsg[128];
        std::snprintf(heapMsg, sizeof(heapMsg),
                      "\"event\":\"heap_check_quit\",\"ok\":%s,\"frame\":%d", heapOk ? "true" : "false",
                      g_TotalFrames);
        WriteLogLine(heapMsg);
    }
    InterlockedExchange(&g_ShutdownRequested, 1);

    ClearAllVirtualInputs();
    StopVideoCaptureIfActive(reason, -1);
    // A prompt still open at the end (the run fails with its text); not from the watchdog
    // thread, which must not walk the interface while the game thread changes it.
    if (g_ProbeRole != "server" && std::strcmp(reason, "watchdog_timeout") != 0) {
        LogOpenPrompts("quit", g_StepIndex < g_Config.steps.size() ? g_Config.steps[g_StepIndex].order : -1);
    }

    HWND target = ResolveMainWindow();
    char msg[256];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"quit_requested\",\"reason\":\"%s\",\"hwnd\":\"0x%p\",\"frames\":%d,\"scene_frames\":%d",
                  reason, static_cast<void*>(target), g_TotalFrames, g_SceneFrames);
    WriteLogLine(msg);

    LogInputIsolationSummary();
    LogFrameRate();
    g_QuitFrame = g_TotalFrames;
    InterlockedExchange64(&g_QuitRequestedMs, static_cast<LONGLONG>(GetTickCount64()));
    EnsureWatchdogStarted();
    if (target && IsWindow(target)) {
        PostMessageA(target, WM_CLOSE, 0, 0);
    } else {
        PostQuitMessage(0);
    }
}

void LogNetGuardSummary();

// The end of a run whose game has not exited quit_grace seconds after the quit: a modal loop
// (NN_Prompt, NN_Error, the connect handshake) takes the WM_QUIT of the closed window and the
// game goes on without a window. The logs are complete (every line is flushed); the summary
// lines are written and the process ends with the given exit code.
void EndProcessAfterQuit(UINT exitCode, const char* reason) {
    char msg[256];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"quit_forced\",\"reason\":\"%s\",\"after_ms\":%llu,\"quit_frame\":%d,\"frames\":%d,"
                  "\"exit_code\":%u",
                  reason, GetTickCount64() - static_cast<ULONGLONG>(g_QuitRequestedMs), g_QuitFrame,
                  g_TotalFrames, exitCode);
    WriteLogLine(msg);
    LogNetGuardSummary();
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"dll_detach\",\"frames\":%d,\"scene_frames\":%d,\"forced\":true,\"quit_to_exit_ms\":%llu",
                  g_TotalFrames, g_SceneFrames, GetTickCount64() - static_cast<ULONGLONG>(g_QuitRequestedMs));
    WriteLogLine(msg);
    EnterCriticalSection(&g_Lock);
    if (g_LogFile) {
        std::fclose(g_LogFile);
        g_LogFile = nullptr;
    }
    if (g_TraceFile) {
        std::fclose(g_TraceFile);
        g_TraceFile = nullptr;
    }
    TerminateProcess(GetCurrentProcess(), exitCode);
}

// Watches the run in real time: at max_seconds the quit (watchdog_timeout); after the quit a
// WM_QUIT for the game thread every kQuitRepostMs from kQuitRepostAfterMs on (a modal loop that
// took the first one returns and the main loop gets the next), and at quit_grace the end of the
// process.
constexpr ULONGLONG kQuitRepostAfterMs = 500;
constexpr ULONGLONG kQuitRepostMs = 250;

DWORD WINAPI WatchdogThreadProc(LPVOID) {
    const ULONGLONG deadlineMs = g_AttachTickMs + static_cast<ULONGLONG>(g_Config.maxSeconds * 1000.0);
    const ULONGLONG graceMs = static_cast<ULONGLONG>(g_Config.quitGraceSec * 1000.0);
    bool timedOut = false;
    ULONGLONG lastRepost = 0;
    for (;;) {
        if (InterlockedCompareExchange(&g_ProbeDetaching, 0, 0) != 0) {
            return 0;
        }
        const ULONGLONG now = GetTickCount64();
        const ULONGLONG quitAt = static_cast<ULONGLONG>(
            InterlockedCompareExchange64(&g_QuitRequestedMs, 0, 0));
        if (quitAt != 0) {
            if (now - quitAt >= graceMs) {
                EndProcessAfterQuit(timedOut ? 2u : 0u, timedOut ? "watchdog_timeout" : "quit_grace");
                return 0;
            }
            if (now - quitAt >= kQuitRepostAfterMs && now - lastRepost >= kQuitRepostMs && g_GameThreadId != 0) {
                lastRepost = now;
                PostThreadMessageA(g_GameThreadId, WM_QUIT, 0, 0);
            }
        } else if (now >= deadlineMs) {
            char msg[256];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"watchdog_timeout\",\"max_seconds\":%.2f,\"frames\":%d,\"scene_frames\":%d,\"step\":%u",
                          g_Config.maxSeconds, g_TotalFrames, g_SceneFrames,
                          static_cast<unsigned int>(g_StepIndex));
            WriteLogLine(msg);
            timedOut = true;
            RequestCleanQuit("watchdog_timeout");
        }
        Sleep(100);
    }
}

void EnsureWatchdogStarted() {
    if (!g_WatchdogThread && g_Config.valid && g_Config.maxSeconds > 0.0) {
        g_WatchdogThread = CreateThread(nullptr, 0, WatchdogThreadProc, nullptr, 0, nullptr);
    }
}

void InstallContentHooks();
void InstallMissileHooks(HMODULE serverDll);
void MissileTick();
bool g_MissileHooksTried = false;

// One server frame (server role): the frame count, Content.dll's trace hooks once Server.dll
// has loaded it, the trace sample, the missile trace and test, and the watchdog from the first
// frame on.
void ServerTick() {
    ++g_TotalFrames;
    if (g_TotalFrames == 1) {
        EnsureWatchdogStarted();
        WriteLogLine("\"event\":\"server_first_frame\"");
    }
    InstallContentHooks();
    NoteForegroundChange();
    TraceTick();
    if (!g_MissileHooksTried && (g_Config.missileTrace || g_Config.missileTestLaunches > 0)) {
        HMODULE serverDll = GetModuleHandleA("server.dll");
        if (serverDll != nullptr) {
            g_MissileHooksTried = true;
            InstallMissileHooks(serverDll);
        }
    }
    MissileTick();
    if (g_Config.serverBusyMs > 0.0 && (g_TotalFrames % 2) == 0) {
        LARGE_INTEGER start = {};
        LARGE_INTEGER now = {};
        QueryPerformanceCounter(&start);
        const LONGLONG busyTicks = static_cast<LONGLONG>(g_Config.serverBusyMs * g_QpcFrequency / 1000.0);
        do {
            QueryPerformanceCounter(&now);
        } while (now.QuadPart - start.QuadPart < busyTicks);
    }
}

// ---------------------------------------------------------------------------
// Back-buffer BGRA conversion, WIC PNG capture, & Media Foundation MP4 capture
// ---------------------------------------------------------------------------

template <typename T>
struct ComPtr {
    T* ptr = nullptr;
    ~ComPtr() {
        if (ptr) {
            ptr->Release();
        }
    }
    T** operator&() { return &ptr; }
    T* operator->() { return ptr; }
    operator bool() const { return ptr != nullptr; }
};

struct CaptureStats {
    bool ok = false;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t pfId = 0;
    uint64_t totalPixels = 0;
    uint64_t nonBlackPixels = 0;
    double meanLuma = 0.0;
    long lockResult = 0;
    long wicHr = 0;
};

bool CopyLockDataToBgra(const RpLockData& lock, std::vector<uint8_t>& bgra, bool computeStats,
                        CaptureStats* outStats) {
    if (!lock.bits || lock.width == 0 || lock.height == 0) {
        return false;
    }
    const uint32_t w = lock.width;
    const uint32_t h = lock.height;
    bgra.resize(static_cast<size_t>(w) * static_cast<size_t>(h) * 4);

    uint64_t nonBlack = 0;
    uint64_t lumaSum = 0;

    for (uint32_t y = 0; y < h; ++y) {
        const uint8_t* srcRow = lock.bits + static_cast<size_t>(y) * lock.pitch;
        uint8_t* dstRow = bgra.data() + static_cast<size_t>(y) * w * 4;

        if (lock.pfId == 7 || lock.pfId == 8) {
            if (!computeStats) {
                std::memcpy(dstRow, srcRow, static_cast<size_t>(w) * 4);
                for (uint32_t x = 0; x < w; ++x) {
                    dstRow[x * 4 + 3] = 0xFF;
                }
            } else {
                for (uint32_t x = 0; x < w; ++x) {
                    const uint8_t b = srcRow[x * 4 + 0];
                    const uint8_t g = srcRow[x * 4 + 1];
                    const uint8_t r = srcRow[x * 4 + 2];
                    dstRow[x * 4 + 0] = b;
                    dstRow[x * 4 + 1] = g;
                    dstRow[x * 4 + 2] = r;
                    dstRow[x * 4 + 3] = 0xFF;
                    if (r > 4 || g > 4 || b > 4) {
                        ++nonBlack;
                    }
                    lumaSum += (static_cast<uint64_t>(r) * 77 + static_cast<uint64_t>(g) * 150 +
                                static_cast<uint64_t>(b) * 29) >>
                               8;
                }
            }
        } else if (lock.pfId == 2) {
            for (uint32_t x = 0; x < w; ++x) {
                const uint8_t b = srcRow[x * 3 + 0];
                const uint8_t g = srcRow[x * 3 + 1];
                const uint8_t r = srcRow[x * 3 + 2];
                dstRow[x * 4 + 0] = b;
                dstRow[x * 4 + 1] = g;
                dstRow[x * 4 + 2] = r;
                dstRow[x * 4 + 3] = 0xFF;
                if (computeStats) {
                    if (r > 4 || g > 4 || b > 4) ++nonBlack;
                    lumaSum += (static_cast<uint64_t>(r) * 77 + static_cast<uint64_t>(g) * 150 +
                                static_cast<uint64_t>(b) * 29) >>
                               8;
                }
            }
        } else if (lock.pfId == 3) {
            const auto* px = reinterpret_cast<const uint16_t*>(srcRow);
            for (uint32_t x = 0; x < w; ++x) {
                const uint16_t v = px[x];
                const uint8_t r = static_cast<uint8_t>(((v >> 11) & 0x1F) * 255 / 31);
                const uint8_t g = static_cast<uint8_t>(((v >> 5) & 0x3F) * 255 / 63);
                const uint8_t b = static_cast<uint8_t>((v & 0x1F) * 255 / 31);
                dstRow[x * 4 + 0] = b;
                dstRow[x * 4 + 1] = g;
                dstRow[x * 4 + 2] = r;
                dstRow[x * 4 + 3] = 0xFF;
                if (computeStats) {
                    if (r > 4 || g > 4 || b > 4) ++nonBlack;
                    lumaSum += (static_cast<uint64_t>(r) * 77 + static_cast<uint64_t>(g) * 150 +
                                static_cast<uint64_t>(b) * 29) >>
                               8;
                }
            }
        } else if (lock.pfId == 4 || lock.pfId == 6) {
            const auto* px = reinterpret_cast<const uint16_t*>(srcRow);
            for (uint32_t x = 0; x < w; ++x) {
                const uint16_t v = px[x];
                const uint8_t r = static_cast<uint8_t>(((v >> 10) & 0x1F) * 255 / 31);
                const uint8_t g = static_cast<uint8_t>(((v >> 5) & 0x1F) * 255 / 31);
                const uint8_t b = static_cast<uint8_t>((v & 0x1F) * 255 / 31);
                dstRow[x * 4 + 0] = b;
                dstRow[x * 4 + 1] = g;
                dstRow[x * 4 + 2] = r;
                dstRow[x * 4 + 3] = 0xFF;
                if (computeStats) {
                    if (r > 4 || g > 4 || b > 4) ++nonBlack;
                    lumaSum += (static_cast<uint64_t>(r) * 77 + static_cast<uint64_t>(g) * 150 +
                                static_cast<uint64_t>(b) * 29) >>
                               8;
                }
            }
        } else {
            return false;
        }
    }

    if (outStats) {
        outStats->width = w;
        outStats->height = h;
        outStats->pfId = lock.pfId;
        outStats->totalPixels = static_cast<uint64_t>(w) * static_cast<uint64_t>(h);
        if (computeStats) {
            outStats->nonBlackPixels = nonBlack;
            outStats->meanLuma = outStats->totalPixels > 0
                                     ? static_cast<double>(lumaSum) /
                                           static_cast<double>(outStats->totalPixels)
                                     : 0.0;
        }
    }
    return true;
}

std::wstring ToWide(const std::string& s) {
    if (s.empty()) {
        return std::wstring();
    }
    const int wlen = MultiByteToWideChar(CP_ACP, 0, s.c_str(), -1, nullptr, 0);
    if (wlen <= 0) {
        return std::wstring();
    }
    std::wstring out(static_cast<size_t>(wlen), L'\0');
    MultiByteToWideChar(CP_ACP, 0, s.c_str(), -1, &out[0], wlen);
    if (!out.empty() && out.back() == L'\0') {
        out.pop_back();
    }
    return out;
}

HRESULT SaveBgraPngWic(const std::string& outPath, uint32_t width, uint32_t height, uint8_t* bgraData) {
    EnsureParentDirectories(outPath);
    const std::wstring wpath = ToWide(outPath);
    if (wpath.empty()) {
        return E_FAIL;
    }

    ComPtr<IWICImagingFactory> factory;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&factory));
    if (FAILED(hr)) return hr;

    ComPtr<IWICStream> stream;
    hr = factory->CreateStream(&stream);
    if (FAILED(hr)) return hr;

    hr = stream->InitializeFromFilename(wpath.c_str(), GENERIC_WRITE);
    if (FAILED(hr)) return hr;

    ComPtr<IWICBitmapEncoder> encoder;
    hr = factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder);
    if (FAILED(hr)) return hr;

    hr = encoder->Initialize(stream.ptr, WICBitmapEncoderNoCache);
    if (FAILED(hr)) return hr;

    ComPtr<IWICBitmapFrameEncode> frame;
    hr = encoder->CreateNewFrame(&frame, nullptr);
    if (FAILED(hr)) return hr;

    hr = frame->Initialize(nullptr);
    if (FAILED(hr)) return hr;

    hr = frame->SetSize(width, height);
    if (FAILED(hr)) return hr;

    WICPixelFormatGUID pixFmt = GUID_WICPixelFormat32bppBGRA;
    hr = frame->SetPixelFormat(&pixFmt);
    if (FAILED(hr)) return hr;

    const UINT stride = width * 4;
    const UINT bufSize = stride * height;
    hr = frame->WritePixels(height, stride, bufSize, bgraData);
    if (FAILED(hr)) return hr;

    hr = frame->Commit();
    if (FAILED(hr)) return hr;

    return encoder->Commit();
}

CaptureStats CaptureScreenshot(void* pipeline, const std::string& resolvedPath) {
    CaptureStats stats;
    if (!g_OrigLockBuffer || !g_OrigUnlockBuffer) {
        stats.lockResult = -1;
        return stats;
    }

    RpLockData lock = {};
    const Genresult lr = g_OrigLockBuffer(pipeline, &lock);
    stats.lockResult = lr;
    if (lr != kGrOk) {
        return stats;
    }

    std::vector<uint8_t> bgra;
    const bool converted = CopyLockDataToBgra(lock, bgra, true, &stats);
    g_OrigUnlockBuffer(pipeline);

    if (!converted) {
        stats.wicHr = E_INVALIDARG;
        return stats;
    }

    stats.wicHr = SaveBgraPngWic(resolvedPath, stats.width, stats.height, bgra.data());
    stats.ok = SUCCEEDED(stats.wicHr);
    return stats;
}

std::string ResolveOutputPath(const std::string& rawPath) {
    if (IsAbsolutePath(rawPath)) {
        return rawPath;
    }
    if (!g_OutDir.empty()) {
        return JoinPath(g_OutDir, rawPath);
    }
    return JoinPath(GetExeDir(), rawPath);
}

// Media Foundation H.264 MP4 recording state
CRITICAL_SECTION g_VideoLock;
bool g_VideoLockInitialized = false;
bool g_MfStarted = false;
bool g_ComInitializedByProbe = false;
bool g_VideoRecording = false;
IMFSinkWriter* g_VideoWriter = nullptr;
DWORD g_VideoStreamIndex = 0;
std::string g_VideoPath;
uint32_t g_VideoWidth = 960;
uint32_t g_VideoHeight = 540;
uint32_t g_VideoFps = 30;
uint32_t g_VideoBitrate = 2500000;
int g_VideoFramesWritten = 0;
LARGE_INTEGER g_QpcFreq = {};
LARGE_INTEGER g_VideoStartQpc = {};
LONGLONG g_VideoNextTarget100ns = 0;
LONGLONG g_VideoLastSampleTime100ns = -1;
std::vector<uint8_t> g_VideoSrcBgra;
std::vector<uint8_t> g_VideoDstBgra;

void DownscaleBgraBilinear(const uint8_t* src, uint32_t sw, uint32_t sh, uint8_t* dst, uint32_t dw,
                            uint32_t dh) {
    if (sw == dw && sh == dh) {
        std::memcpy(dst, src, static_cast<size_t>(dw) * dh * 4);
        return;
    }

    std::vector<uint32_t> x0Arr(dw);
    std::vector<uint32_t> x1Arr(dw);
    std::vector<uint32_t> wxArr(dw);
    for (uint32_t x = 0; x < dw; ++x) {
        const double sx = ((static_cast<double>(x) + 0.5) * static_cast<double>(sw) /
                           static_cast<double>(dw)) -
                          0.5;
        const double clamped = (std::max)(0.0, (std::min)(static_cast<double>(sw - 1), sx));
        const uint32_t x0 = static_cast<uint32_t>(clamped);
        const uint32_t x1 = (std::min)(x0 + 1, sw - 1);
        x0Arr[x] = x0;
        x1Arr[x] = x1;
        wxArr[x] = static_cast<uint32_t>((clamped - static_cast<double>(x0)) * 256.0 + 0.5);
    }

    for (uint32_t y = 0; y < dh; ++y) {
        const double sy = ((static_cast<double>(y) + 0.5) * static_cast<double>(sh) /
                           static_cast<double>(dh)) -
                          0.5;
        const double clamped = (std::max)(0.0, (std::min)(static_cast<double>(sh - 1), sy));
        const uint32_t y0 = static_cast<uint32_t>(clamped);
        const uint32_t y1 = (std::min)(y0 + 1, sh - 1);
        const uint32_t wy = static_cast<uint32_t>((clamped - static_cast<double>(y0)) * 256.0 + 0.5);
        const uint32_t iwy = 256u - wy;

        const uint8_t* row0 = src + static_cast<size_t>(y0) * sw * 4;
        const uint8_t* row1 = src + static_cast<size_t>(y1) * sw * 4;
        uint8_t* outRow = dst + static_cast<size_t>(y) * dw * 4;

        for (uint32_t x = 0; x < dw; ++x) {
            const uint32_t x0 = x0Arr[x] * 4;
            const uint32_t x1 = x1Arr[x] * 4;
            const uint32_t wx = wxArr[x];
            const uint32_t iwx = 256u - wx;

            const uint32_t w00 = iwx * iwy;
            const uint32_t w10 = wx * iwy;
            const uint32_t w01 = iwx * wy;
            const uint32_t w11 = wx * wy;

            const uint32_t b = (row0[x0 + 0] * w00 + row0[x1 + 0] * w10 + row1[x0 + 0] * w01 +
                                row1[x1 + 0] * w11 + 32768u) >>
                               16;
            const uint32_t g = (row0[x0 + 1] * w00 + row0[x1 + 1] * w10 + row1[x0 + 1] * w01 +
                                row1[x1 + 1] * w11 + 32768u) >>
                               16;
            const uint32_t r = (row0[x0 + 2] * w00 + row0[x1 + 2] * w10 + row1[x0 + 2] * w01 +
                                row1[x1 + 2] * w11 + 32768u) >>
                               16;

            outRow[x * 4 + 0] = static_cast<uint8_t>(b);
            outRow[x * 4 + 1] = static_cast<uint8_t>(g);
            outRow[x * 4 + 2] = static_cast<uint8_t>(r);
            outRow[x * 4 + 3] = 0xFF;
        }
    }
}

bool StartVideoCapture(const std::string& resolvedPath, uint32_t width, uint32_t height,
                       uint32_t fps, uint32_t bitrate, int stepOrder) {
    StopVideoCaptureIfActive("restarted", stepOrder);

    EnterCriticalSection(&g_VideoLock);
    EnsureParentDirectories(resolvedPath);
    const std::wstring wpath = ToWide(resolvedPath);
    if (wpath.empty()) {
        LeaveCriticalSection(&g_VideoLock);
        return false;
    }

    // H.264 requires even dimensions.
    width = (std::max)(64u, width & ~1u);
    height = (std::max)(64u, height & ~1u);
    fps = (std::max)(1u, (std::min)(120u, fps));
    bitrate = (std::max)(100000u, bitrate);

    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (comHr == S_OK) {
        g_ComInitializedByProbe = true;
    }

    HRESULT hr = S_OK;
    if (!g_MfStarted) {
        hr = MFStartup(MF_VERSION);
        if (FAILED(hr)) {
            char err[192];
            std::snprintf(err, sizeof(err), "\"event\":\"video_start\",\"step\":%d,\"ok\":false,\"hr\":%ld",
                          stepOrder, static_cast<long>(hr));
            WriteLogLine(err);
            LeaveCriticalSection(&g_VideoLock);
            return false;
        }
        g_MfStarted = true;
    }

    IMFAttributes* attr = nullptr;
    MFCreateAttributes(&attr, 2);
    if (attr) {
        attr->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
    }

    IMFSinkWriter* writer = nullptr;
    hr = MFCreateSinkWriterFromURL(wpath.c_str(), nullptr, attr, &writer);
    if (attr) {
        attr->Release();
    }
    if (FAILED(hr) || !writer) {
        char err[256];
        std::snprintf(err, sizeof(err), "\"event\":\"video_start\",\"step\":%d,\"ok\":false,\"stage\":\"sink\",\"hr\":%ld",
                      stepOrder, static_cast<long>(hr));
        WriteLogLine(err);
        LeaveCriticalSection(&g_VideoLock);
        return false;
    }

    IMFMediaType* outType = nullptr;
    hr = MFCreateMediaType(&outType);
    if (SUCCEEDED(hr)) {
        outType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        outType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
        outType->SetUINT32(MF_MT_AVG_BITRATE, bitrate);
        outType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        MFSetAttributeSize(outType, MF_MT_FRAME_SIZE, width, height);
        MFSetAttributeRatio(outType, MF_MT_FRAME_RATE, fps, 1);
        MFSetAttributeRatio(outType, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
        hr = writer->AddStream(outType, &g_VideoStreamIndex);
        outType->Release();
    }

    if (SUCCEEDED(hr)) {
        IMFMediaType* inType = nullptr;
        hr = MFCreateMediaType(&inType);
        if (SUCCEEDED(hr)) {
            inType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
            inType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
            inType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
            MFSetAttributeSize(inType, MF_MT_FRAME_SIZE, width, height);
            MFSetAttributeRatio(inType, MF_MT_FRAME_RATE, fps, 1);
            MFSetAttributeRatio(inType, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
            // Explicit positive stride encodes top-down BGRA orientation.
            inType->SetUINT32(MF_MT_DEFAULT_STRIDE, width * 4);
            hr = writer->SetInputMediaType(g_VideoStreamIndex, inType, nullptr);
            inType->Release();
        }
    }

    if (SUCCEEDED(hr)) {
        hr = writer->BeginWriting();
    }

    if (FAILED(hr)) {
        writer->Release();
        char err[256];
        std::snprintf(err, sizeof(err),
                      "\"event\":\"video_start\",\"step\":%d,\"ok\":false,\"stage\":\"config\",\"hr\":%ld",
                      stepOrder, static_cast<long>(hr));
        WriteLogLine(err);
        LeaveCriticalSection(&g_VideoLock);
        return false;
    }

    QueryPerformanceFrequency(&g_QpcFreq);
    QueryPerformanceCounter(&g_VideoStartQpc);
    g_VideoWriter = writer;
    g_VideoPath = resolvedPath;
    g_VideoWidth = width;
    g_VideoHeight = height;
    g_VideoFps = fps;
    g_VideoBitrate = bitrate;
    g_VideoFramesWritten = 0;
    g_VideoNextTarget100ns = 0;
    g_VideoLastSampleTime100ns = -1;
    g_VideoDstBgra.resize(static_cast<size_t>(width) * height * 4);
    g_VideoRecording = true;

    char msg[1024];
    std::snprintf(
        msg, sizeof(msg),
        "\"event\":\"video_start\",\"step\":%d,\"path\":\"%s\",\"ok\":true,\"width\":%u,\"height\":%u,\"fps\":%u,\"bitrate\":%u",
        stepOrder, JsonEscape(resolvedPath).c_str(), width, height, fps, bitrate);
    WriteLogLine(msg);
    LeaveCriticalSection(&g_VideoLock);
    return true;
}

void StopVideoCaptureIfActive(const char* reason, int stepOrder) {
    if (!g_VideoLockInitialized) {
        return;
    }
    EnterCriticalSection(&g_VideoLock);
    if (!g_VideoRecording || !g_VideoWriter) {
        LeaveCriticalSection(&g_VideoLock);
        return;
    }

    LARGE_INTEGER nowQpc{};
    QueryPerformanceCounter(&nowQpc);
    const double durationS =
        (g_QpcFreq.QuadPart > 0)
            ? static_cast<double>(nowQpc.QuadPart - g_VideoStartQpc.QuadPart) /
                  static_cast<double>(g_QpcFreq.QuadPart)
            : 0.0;

    const HRESULT hr = g_VideoWriter->Finalize();
    g_VideoWriter->Release();
    g_VideoWriter = nullptr;
    g_VideoRecording = false;

    uint64_t fileBytes = 0;
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (GetFileAttributesExA(g_VideoPath.c_str(), GetFileExInfoStandard, &fad)) {
        fileBytes = (static_cast<uint64_t>(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;
    }

    char msg[1024];
    std::snprintf(
        msg, sizeof(msg),
        "\"event\":\"video_stop\",\"step\":%d,\"reason\":\"%s\",\"path\":\"%s\",\"ok\":%s,\"frames_written\":%d,\"duration_s\":%.3f,\"bytes\":%llu,\"hr\":%ld",
        stepOrder, reason ? reason : "step", JsonEscape(g_VideoPath).c_str(),
        SUCCEEDED(hr) ? "true" : "false", g_VideoFramesWritten, durationS,
        static_cast<unsigned long long>(fileBytes), static_cast<long>(hr));
    WriteLogLine(msg);
    LeaveCriticalSection(&g_VideoLock);
}

void MaybeCaptureVideoFrame(void* pipeline) {
    if (!g_VideoRecording || !g_VideoWriter || !g_OrigLockBuffer || !g_OrigUnlockBuffer) {
        return;
    }

    EnterCriticalSection(&g_VideoLock);
    if (!g_VideoRecording || !g_VideoWriter) {
        LeaveCriticalSection(&g_VideoLock);
        return;
    }

    LARGE_INTEGER nowQpc{};
    QueryPerformanceCounter(&nowQpc);
    const LONGLONG elapsed100ns =
        (g_QpcFreq.QuadPart > 0)
            ? static_cast<LONGLONG>(
                  (static_cast<double>(nowQpc.QuadPart - g_VideoStartQpc.QuadPart) * 10000000.0) /
                  static_cast<double>(g_QpcFreq.QuadPart))
            : 0;

    const LONGLONG frameDur100ns = 10000000LL / static_cast<LONGLONG>(g_VideoFps);
    if (g_VideoFramesWritten > 0 && elapsed100ns < g_VideoNextTarget100ns) {
        LeaveCriticalSection(&g_VideoLock);
        return;
    }

    RpLockData lock = {};
    if (g_OrigLockBuffer(pipeline, &lock) != kGrOk) {
        LeaveCriticalSection(&g_VideoLock);
        return;
    }

    CaptureStats dummy{};
    const bool converted = CopyLockDataToBgra(lock, g_VideoSrcBgra, false, &dummy);
    g_OrigUnlockBuffer(pipeline);
    if (!converted || lock.width == 0 || lock.height == 0) {
        LeaveCriticalSection(&g_VideoLock);
        return;
    }

    g_VideoDstBgra.resize(static_cast<size_t>(g_VideoWidth) * g_VideoHeight * 4);
    DownscaleBgraBilinear(g_VideoSrcBgra.data(), lock.width, lock.height, g_VideoDstBgra.data(),
                          g_VideoWidth, g_VideoHeight);

    const DWORD dstStride = g_VideoWidth * 4;
    const DWORD dstBytes = dstStride * g_VideoHeight;
    IMFMediaBuffer* buf = nullptr;
    HRESULT hr = MFCreateMemoryBuffer(dstBytes, &buf);
    if (SUCCEEDED(hr) && buf) {
        BYTE* dstPtr = nullptr;
        hr = buf->Lock(&dstPtr, nullptr, nullptr);
        if (SUCCEEDED(hr) && dstPtr) {
            MFCopyImage(dstPtr, static_cast<LONG>(dstStride), g_VideoDstBgra.data(),
                        static_cast<LONG>(dstStride), dstStride, g_VideoHeight);
            buf->Unlock();
            buf->SetCurrentLength(dstBytes);
        }
        IMFSample* sample = nullptr;
        if (SUCCEEDED(hr)) {
            hr = MFCreateSample(&sample);
        }
        if (SUCCEEDED(hr) && sample) {
            const LONGLONG sampleTime =
                (g_VideoFramesWritten == 0)
                    ? 0LL
                    : (std::max)(g_VideoLastSampleTime100ns + 10000LL, elapsed100ns);
            sample->AddBuffer(buf);
            sample->SetSampleTime(sampleTime);
            sample->SetSampleDuration(frameDur100ns);
            hr = g_VideoWriter->WriteSample(g_VideoStreamIndex, sample);
            if (SUCCEEDED(hr)) {
                g_VideoLastSampleTime100ns = sampleTime;
                ++g_VideoFramesWritten;
                while (g_VideoNextTarget100ns <= elapsed100ns) {
                    g_VideoNextTarget100ns += frameDur100ns;
                }
            }
            sample->Release();
        }
        buf->Release();
    }
    LeaveCriticalSection(&g_VideoLock);
}

// ---------------------------------------------------------------------------
// Single-frame draw-call dissection (frame_dissect)
// ---------------------------------------------------------------------------

struct DissectResolvedSymbol {
    std::string module;
    std::string function;
    std::string file;
    int line = 0;
    bool hasFunction = false;
    bool hasLine = false;
};

struct DissectTextureEntry {
    int stage = 0;
    void* handle = nullptr;
    unsigned int width = 0;
    unsigned int height = 0;
    std::string format;
};

struct DissectTransformIdx {
    int world = -1;
    int view = -1;
    int projection = -1;
};

struct DissectViewport {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
    float minZ = 0.0f;
    float maxZ = 1.0f;

    bool operator==(const DissectViewport& o) const {
        return x == o.x && y == o.y && w == o.w && h == o.h && minZ == o.minZ && maxZ == o.maxZ;
    }
    bool operator!=(const DissectViewport& o) const { return !(*this == o); }
};

struct DissectDrawRecord {
    int n = 0;
    std::string stageId;
    std::string api;
    std::string primName;
    unsigned long prim = 0;
    unsigned int primCount = 0;
    bool hasVertexCount = false;
    unsigned int vertexCount = 0;
    bool hasIndexCount = false;
    unsigned int indexCount = 0;
    bool hasFvf = false;
    unsigned int fvf = 0;

    // 10 key render states at draw time
    int rsZEnable = 1;
    int rsZWriteEnable = 1;
    int rsAlphaBlendEnable = 0;
    int rsSrcBlend = 2;
    int rsDestBlend = 1;
    int rsCullMode = 1;
    int rsFillMode = 3;
    int rsLighting = 0;
    int rsFogEnable = 0;
    int rsAlphaTestEnable = 0;

    // State changes relative to previous draw (or BeginScene for draw 1)
    std::vector<std::pair<std::string, std::string>> stateDeltaJson;

    std::vector<DissectTextureEntry> textures;
    DissectTransformIdx transforms;
    DissectViewport viewport;
    void* renderTarget = nullptr;

    std::vector<uintptr_t> stackAddrs;
    std::string thumbRel;
    std::string maskRel;
    uint64_t changedPixels = 0;
    bool hasBbox = false;
    double bbox[4] = {0.0, 0.0, 0.0, 0.0};
};

struct DissectEventRecord {
    int afterDraw = 0;
    std::string type;  // "clear", "viewport", "render_target"
    std::string flagsStr;
    std::string colorHex;
    float z = 1.0f;
    DissectViewport viewport;
    std::string renderTargetStr;
    std::vector<uintptr_t> stackAddrs;
};

struct DissectStageRecord {
    std::string id;
    int index = 0;
    std::string label;
    std::string kind;
    std::string reason;
    int firstDraw = 0;
    int lastDraw = 0;
    std::string imageRel;
    std::vector<std::string> dominantCallers;
};

struct DissectTexMeta {
    unsigned int width = 0;
    unsigned int height = 0;
    std::string format;
    bool valid = false;
};

struct DissectStateShadow {
    std::map<unsigned int, int> renderStates;
    bool tssValid[8][32] = {};
    int tssValues[8][32] = {};
    void* boundTextures[8] = {};
};

bool g_DissectArmed = false;
bool g_DissectActive = false;
bool g_DissectCompletedThisStep = false;
int g_DissectStepOrder = -1;
std::string g_DissectBundleDir;
std::string g_DissectTmpDir;
uint32_t g_DissectThumbW = 384;
uint32_t g_DissectThumbH = 216;
int g_DissectThumbQuality = 60;
constexpr int kDissectStageJpegQuality = 88;
bool g_DissectAssemblyVideo = true;
uint32_t g_DissectVideoW = 960;
uint32_t g_DissectVideoH = 540;
uint32_t g_DissectVideoFps = 30;
uint32_t g_DissectVideoBitrate = 1000000;
int g_DissectFrameIndex = 0;

uint32_t g_DissectWidth = 0;
uint32_t g_DissectHeight = 0;
uint32_t g_DissectPfId = 0;
std::vector<uint8_t> g_DissectPrevBgra;
std::vector<uint8_t> g_DissectCurrBgra;
std::vector<uint8_t> g_DissectThumbBgra;
std::vector<uint8_t> g_DissectBgrScratch;
std::vector<uint8_t> g_DissectMaskGray;
std::vector<uint8_t> g_DissectDiffBits;
std::vector<bool> g_DissectTmpSaved;
int g_DissectLastEventCountAtDraw = 0;

DissectStateShadow g_DissectBeginState;
DissectStateShadow g_DissectCurState;
DissectStateShadow g_DissectPrevDrawState;
bool g_DissectHasPrevDrawState = false;
DissectViewport g_DissectCurViewport;
void* g_DissectCurRenderTarget = nullptr;
std::array<float, 16> g_DissectWorldMat = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
std::array<float, 16> g_DissectViewMat = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
std::array<float, 16> g_DissectProjMat = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

std::vector<std::array<float, 16>> g_DissectMatrices;
std::vector<DissectDrawRecord> g_DissectDraws;
std::vector<DissectEventRecord> g_DissectEvents;
std::unordered_map<void*, DissectTexMeta> g_DissectTexCache;
std::unordered_map<uintptr_t, DissectResolvedSymbol> g_DissectSymCache;
IWICImagingFactory* g_DissectWicFactory = nullptr;

// Standard D3D8/9 render-state IDs seeded at BeginScene (matches RP9 g_RenderStateProperties).
constexpr unsigned int kTrackedRenderStateIds[] = {
    7,   8,   9,   10,  14,  15,  16,  19,  20,  22,  23,  24,  25,  26,  27,  28,
    29,  30,  34,  35,  36,  37,  38,  40,  47,  48,  52,  53,  54,  55,  56,  57,
    58,  59,  60,  128, 129, 130, 131, 132, 133, 134, 135, 136, 137, 139, 140, 141,
    142, 143, 145, 146, 147, 148, 151, 152, 153, 154, 155, 156, 157, 158, 159, 160,
    161, 162, 163, 164, 165, 166, 167, 168, 170, 171, 172, 173};

constexpr int kTrackedTssIds[] = {1,  2,  3,  4,  5,  6,  7,  8,  9,  10, 11, 13, 14,
                                  15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28};

std::string NormalizeSlashes(std::string s) {
    for (char& c : s) {
        if (c == '\\') c = '/';
    }
    return s;
}

std::string ExtractModuleRange(HMODULE mod, uintptr_t& outBase, uintptr_t& outEnd) {
    outBase = 0;
    outEnd = 0;
    if (!mod) return "";
    auto* base = reinterpret_cast<const uint8_t*>(mod);
    auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return "";
    auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return "";
    outBase = reinterpret_cast<uintptr_t>(mod);
    outEnd = outBase + static_cast<uintptr_t>(nt->OptionalHeader.SizeOfImage);
    char path[MAX_PATH] = {};
    DWORD len = GetModuleFileNameA(mod, path, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) return "";
    std::string full(path, len);
    const size_t slash = full.find_last_of("\\/");
    return (slash == std::string::npos) ? full : full.substr(slash + 1);
}

void RefreshIgnoredModuleRanges() {
    if (g_SelfBase == 0 && g_SelfModule) {
        ExtractModuleRange(g_SelfModule, g_SelfBase, g_SelfEnd);
    }
    if (g_Rp9Base == 0) {
        HMODULE rp9 = GetModuleHandleA("RP9.dll");
        if (rp9) {
            ExtractModuleRange(rp9, g_Rp9Base, g_Rp9End);
        }
    }
}

bool IsIgnoredStackAddr(uintptr_t addr) {
    RefreshIgnoredModuleRanges();
    if (g_SelfBase != 0 && addr >= g_SelfBase && addr < g_SelfEnd) return true;
    if (g_Rp9Base != 0 && addr >= g_Rp9Base && addr < g_Rp9End) return true;
    return false;
}

void CaptureFilteredStack(std::vector<uintptr_t>& outFrames) {
    outFrames.clear();
    void* raw[32] = {};
    const USHORT count = CaptureStackBackTrace(0, 32, raw, nullptr);
    for (USHORT i = 0; i < count; ++i) {
        const uintptr_t addr = reinterpret_cast<uintptr_t>(raw[i]);
        if (addr == 0) break;
        if (IsIgnoredStackAddr(addr)) continue;
        outFrames.push_back(addr);
        if (outFrames.size() >= 8) break;
    }
}

std::string NormalizeScenarioRelPath(const std::string& raw) {
    const std::string norm = NormalizeSlashes(raw);
    const std::string low = ToLower(norm);
    size_t pos = low.find("/tools/");
    if (pos != std::string::npos) {
        return norm.substr(pos + 1);
    }
    if (low.rfind("tools/", 0) == 0) {
        return norm;
    }
    const size_t slash = norm.find_last_of('/');
    return (slash == std::string::npos) ? norm : norm.substr(slash + 1);
}

std::string NormalizeRepoSourcePath(const char* rawFile) {
    if (!rawFile || rawFile[0] == '\0') return "";
    const std::string norm = NormalizeSlashes(rawFile);
    const std::string low = ToLower(norm);
    static const char* const kKnownRoots[] = {
        "engine/", "freelancer/", "game/", "include/", "flserver/", "listserver/", "network/",
        "thirdparty/"};
    size_t searchPos = 0;
    while (searchPos < low.size()) {
        size_t pos = std::string::npos;
        if (searchPos == 0 && low.rfind("src/", 0) == 0) {
            pos = 0;
        } else {
            const size_t found = low.find("/src/", searchPos);
            if (found != std::string::npos) {
                pos = found + 1;
            }
        }
        if (pos == std::string::npos) break;
        const size_t afterSrc = pos + 4;
        for (const char* root : kKnownRoots) {
            const size_t rootLen = std::strlen(root);
            if (low.compare(afterSrc, rootLen, root) == 0) {
                return std::string("src/") + norm.substr(afterSrc);
            }
        }
        searchPos = afterSrc;
    }
    return "";
}

const char* PrimTypeName(unsigned long prim) {
    switch (prim) {
    case 1: return "POINTLIST";
    case 2: return "LINELIST";
    case 3: return "LINESTRIP";
    case 4: return "TRIANGLELIST";
    case 5: return "TRIANGLESTRIP";
    case 6: return "TRIANGLEFAN";
    default: return nullptr;
    }
}

const char* PixelFormatName(int pfId) {
    switch (pfId) {
    case 1: return "P8";
    case 2: return "R8G8B8";
    case 3: return "R5G6B5";
    case 4: return "X1R5G5B5";
    case 5: return "A4R4G4B4";
    case 6: return "A1R5G5B5";
    case 7: return "A8R8G8B8";
    case 8: return "X8R8G8B8";
    case 10: return "DXT1";
    case 11: return "DXT2";
    case 12: return "DXT3";
    case 13: return "DXT4";
    case 14: return "DXT5";
    default: return nullptr;
    }
}

const char* RenderStateName(unsigned int rs) {
    switch (rs) {
    case 7: return "ZENABLE";
    case 8: return "FILLMODE";
    case 9: return "SHADEMODE";
    case 10: return "LINEPATTERN";
    case 14: return "ZWRITEENABLE";
    case 15: return "ALPHATESTENABLE";
    case 16: return "LASTPIXEL";
    case 19: return "SRCBLEND";
    case 20: return "DESTBLEND";
    case 22: return "CULLMODE";
    case 23: return "ZFUNC";
    case 24: return "ALPHAREF";
    case 25: return "ALPHAFUNC";
    case 26: return "DITHERENABLE";
    case 27: return "ALPHABLENDENABLE";
    case 28: return "FOGENABLE";
    case 29: return "SPECULARENABLE";
    case 30: return "ZVISIBLE";
    case 34: return "FOGCOLOR";
    case 35: return "FOGTABLEMODE";
    case 36: return "FOGSTART";
    case 37: return "FOGEND";
    case 38: return "FOGDENSITY";
    case 40: return "EDGEANTIALIAS";
    case 47: return "ZBIAS";
    case 48: return "RANGEFOGENABLE";
    case 52: return "STENCILENABLE";
    case 53: return "STENCILFAIL";
    case 54: return "STENCILZFAIL";
    case 55: return "STENCILPASS";
    case 56: return "STENCILFUNC";
    case 57: return "STENCILREF";
    case 58: return "STENCILMASK";
    case 59: return "STENCILWRITEMASK";
    case 60: return "TEXTUREFACTOR";
    case 128: return "WRAP0";
    case 129: return "WRAP1";
    case 130: return "WRAP2";
    case 131: return "WRAP3";
    case 132: return "WRAP4";
    case 133: return "WRAP5";
    case 134: return "WRAP6";
    case 135: return "WRAP7";
    case 136: return "CLIPPING";
    case 137: return "LIGHTING";
    case 139: return "AMBIENT";
    case 140: return "FOGVERTEXMODE";
    case 141: return "COLORVERTEX";
    case 142: return "LOCALVIEWER";
    case 143: return "NORMALIZENORMALS";
    case 145: return "DIFFUSEMATERIALSOURCE";
    case 146: return "SPECULARMATERIALSOURCE";
    case 147: return "AMBIENTMATERIALSOURCE";
    case 148: return "EMISSIVEMATERIALSOURCE";
    case 151: return "VERTEXBLEND";
    case 152: return "CLIPPLANEENABLE";
    case 153: return "SOFTWAREVERTEXPROCESSING";
    case 154: return "POINTSIZE";
    case 155: return "POINTSIZE_MIN";
    case 156: return "POINTSPRITEENABLE";
    case 157: return "POINTSCALEENABLE";
    case 158: return "POINTSCALE_A";
    case 159: return "POINTSCALE_B";
    case 160: return "POINTSCALE_C";
    case 161: return "MULTISAMPLEANTIALIAS";
    case 162: return "MULTISAMPLEMASK";
    case 163: return "PATCHEDGESTYLE";
    case 164: return "PATCHSEGMENTS";
    case 165: return "DEBUGMONITORTOKEN";
    case 166: return "POINTSIZE_MAX";
    case 167: return "INDEXEDVERTEXBLENDENABLE";
    case 168: return "COLORWRITEENABLE";
    case 170: return "TWEENFACTOR";
    case 171: return "BLENDOP";
    case 172: return "POSITIONORDER";
    case 173: return "NORMALORDER";
    default: return nullptr;
    }
}

std::string TextureStageKeyName(int stage, int type) {
    char buf[64];
    switch (type) {
    case 1: std::snprintf(buf, sizeof(buf), "TSS%d.COLOROP", stage); return buf;
    case 2: std::snprintf(buf, sizeof(buf), "TSS%d.COLORARG1", stage); return buf;
    case 3: std::snprintf(buf, sizeof(buf), "TSS%d.COLORARG2", stage); return buf;
    case 4: std::snprintf(buf, sizeof(buf), "TSS%d.ALPHAOP", stage); return buf;
    case 5: std::snprintf(buf, sizeof(buf), "TSS%d.ALPHAARG1", stage); return buf;
    case 6: std::snprintf(buf, sizeof(buf), "TSS%d.ALPHAARG2", stage); return buf;
    case 7: std::snprintf(buf, sizeof(buf), "TSS%d.BUMPENVMAT00", stage); return buf;
    case 8: std::snprintf(buf, sizeof(buf), "TSS%d.BUMPENVMAT01", stage); return buf;
    case 9: std::snprintf(buf, sizeof(buf), "TSS%d.BUMPENVMAT10", stage); return buf;
    case 10: std::snprintf(buf, sizeof(buf), "TSS%d.BUMPENVMAT11", stage); return buf;
    case 11: std::snprintf(buf, sizeof(buf), "TSS%d.TEXCOORDINDEX", stage); return buf;
    case 13: std::snprintf(buf, sizeof(buf), "SAMP%d.ADDRESSU", stage); return buf;
    case 14: std::snprintf(buf, sizeof(buf), "SAMP%d.ADDRESSV", stage); return buf;
    case 15: std::snprintf(buf, sizeof(buf), "SAMP%d.BORDERCOLOR", stage); return buf;
    case 16: std::snprintf(buf, sizeof(buf), "SAMP%d.MAGFILTER", stage); return buf;
    case 17: std::snprintf(buf, sizeof(buf), "SAMP%d.MINFILTER", stage); return buf;
    case 18: std::snprintf(buf, sizeof(buf), "SAMP%d.MIPFILTER", stage); return buf;
    case 19: std::snprintf(buf, sizeof(buf), "SAMP%d.MIPMAPLODBIAS", stage); return buf;
    case 20: std::snprintf(buf, sizeof(buf), "SAMP%d.MAXMIPLEVEL", stage); return buf;
    case 21: std::snprintf(buf, sizeof(buf), "SAMP%d.MAXANISOTROPY", stage); return buf;
    case 22: std::snprintf(buf, sizeof(buf), "TSS%d.BUMPENVLSCALE", stage); return buf;
    case 23: std::snprintf(buf, sizeof(buf), "TSS%d.BUMPENVLOFFSET", stage); return buf;
    case 24: std::snprintf(buf, sizeof(buf), "TSS%d.TEXTURETRANSFORMFLAGS", stage); return buf;
    case 25: std::snprintf(buf, sizeof(buf), "SAMP%d.ADDRESSW", stage); return buf;
    case 26: std::snprintf(buf, sizeof(buf), "TSS%d.COLORARG0", stage); return buf;
    case 27: std::snprintf(buf, sizeof(buf), "TSS%d.ALPHAARG0", stage); return buf;
    case 28: std::snprintf(buf, sizeof(buf), "TSS%d.RESULTARG", stage); return buf;
    default: std::snprintf(buf, sizeof(buf), "TSS%d.%d", stage, type); return buf;
    }
}

const char* BlendName(int v) {
    switch (v) {
    case 1: return "ZERO";
    case 2: return "ONE";
    case 3: return "SRCCOLOR";
    case 4: return "INVSRCCOLOR";
    case 5: return "SRCALPHA";
    case 6: return "INVSRCALPHA";
    case 7: return "DESTALPHA";
    case 8: return "INVDESTALPHA";
    case 9: return "DESTCOLOR";
    case 10: return "INVDESTCOLOR";
    case 11: return "SRCALPHASAT";
    case 12: return "BOTHSRCALPHA";
    case 13: return "BOTHINVSRCALPHA";
    default: return nullptr;
    }
}

const char* CullName(int v) {
    switch (v) {
    case 1: return "NONE";
    case 2: return "CW";
    case 3: return "CCW";
    default: return nullptr;
    }
}

const char* FillName(int v) {
    switch (v) {
    case 1: return "POINT";
    case 2: return "WIREFRAME";
    case 3: return "SOLID";
    default: return nullptr;
    }
}

const char* CmpName(int v) {
    switch (v) {
    case 1: return "NEVER";
    case 2: return "LESS";
    case 3: return "EQUAL";
    case 4: return "LESSEQUAL";
    case 5: return "GREATER";
    case 6: return "NOTEQUAL";
    case 7: return "GREATEREQUAL";
    case 8: return "ALWAYS";
    default: return nullptr;
    }
}

const char* TextureOpName(int v) {
    switch (v) {
    case 1: return "DISABLE";
    case 2: return "SELECTARG1";
    case 3: return "SELECTARG2";
    case 4: return "MODULATE";
    case 5: return "MODULATE2X";
    case 6: return "MODULATE4X";
    case 7: return "ADD";
    case 8: return "ADDSIGNED";
    case 9: return "ADDSIGNED2X";
    case 10: return "SUBTRACT";
    case 11: return "ADDSMOOTH";
    case 12: return "BLENDDIFFUSEALPHA";
    case 13: return "BLENDTEXTUREALPHA";
    case 14: return "BLENDFACTORALPHA";
    case 15: return "BLENDTEXTUREALPHAPM";
    case 16: return "BLENDCURRENTALPHA";
    case 17: return "PREMODULATE";
    case 18: return "MODULATEALPHA_ADDCOLOR";
    case 19: return "MODULATECOLOR_ADDALPHA";
    case 20: return "MODULATEINVALPHA_ADDCOLOR";
    case 21: return "MODULATEINVCOLOR_ADDALPHA";
    case 22: return "BUMPENVMAP";
    case 23: return "BUMPENVMAPLUMINANCE";
    case 24: return "DOTPRODUCT3";
    case 25: return "MULTIPLYADD";
    case 26: return "LERP";
    default: return nullptr;
    }
}

const char* TextureFilterName(int v) {
    switch (v) {
    case 0: return "NONE";
    case 1: return "POINT";
    case 2: return "LINEAR";
    case 3: return "ANISOTROPIC";
    case 4: return "FLATCUBIC";
    case 5: return "GAUSSIANCUBIC";
    default: return nullptr;
    }
}

const char* TextureAddressName(int v) {
    switch (v) {
    case 1: return "WRAP";
    case 2: return "MIRROR";
    case 3: return "CLAMP";
    case 4: return "BORDER";
    case 5: return "MIRRORONCE";
    default: return nullptr;
    }
}

std::string FormatRenderStateJsonValue(unsigned int rs, int v) {
    const char* s = nullptr;
    if (rs == 19 || rs == 20) s = BlendName(v);
    else if (rs == 22) s = CullName(v);
    else if (rs == 8) s = FillName(v);
    else if (rs == 23 || rs == 25 || rs == 56) s = CmpName(v);
    else if (rs == 171) {
        switch (v) {
        case 1: s = "ADD"; break;
        case 2: s = "SUBTRACT"; break;
        case 3: s = "REVSUBTRACT"; break;
        case 4: s = "MIN"; break;
        case 5: s = "MAX"; break;
        default: break;
        }
    } else if (rs == 9) {
        switch (v) {
        case 1: s = "FLAT"; break;
        case 2: s = "GOURAUD"; break;
        case 3: s = "PHONG"; break;
        default: break;
        }
    }
    if (s) {
        return std::string("\"") + s + "\"";
    }
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%d", v);
    return buf;
}

std::string FormatTssJsonValue(int type, int v) {
    const char* s = nullptr;
    if (type == 1 || type == 4) s = TextureOpName(v);
    else if (type == 16 || type == 17 || type == 18) s = TextureFilterName(v);
    else if (type == 13 || type == 14 || type == 25) s = TextureAddressName(v);
    if (s) {
        return std::string("\"") + s + "\"";
    }
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%d", v);
    return buf;
}

unsigned int PrimCountFromVerts(unsigned long prim, unsigned int count) {
    switch (prim) {
    case 1: return count;
    case 2: return static_cast<unsigned int>(static_cast<int>(count) / 2);
    case 3: return (count > 0) ? (count - 1) : 0;
    case 4: return static_cast<unsigned int>(static_cast<int>(count) / 3);
    case 5:
    case 6: return (count >= 2) ? (count - 2) : 0;
    default: return 0;
    }
}

std::array<float, 16> TransformToMat16(const RpTransform12& t) {
    auto clean = [](float v) -> float {
        if (!std::isfinite(v)) return 0.0f;
        return (v == 0.0f) ? 0.0f : v;
    };
    return {
        clean(t.e[0][0]), clean(t.e[0][1]), clean(t.e[0][2]), clean(t.tx),
        clean(t.e[1][0]), clean(t.e[1][1]), clean(t.e[1][2]), clean(t.ty),
        clean(t.e[2][0]), clean(t.e[2][1]), clean(t.e[2][2]), clean(t.tz),
        0.0f,             0.0f,             0.0f,             1.0f};
}

int InternDissectMatrix(const std::array<float, 16>& rawMat) {
    std::array<float, 16> m = rawMat;
    for (float& v : m) {
        if (!std::isfinite(v)) v = 0.0f;
        else if (v == 0.0f) v = 0.0f;
    }
    for (size_t i = 0; i < g_DissectMatrices.size(); ++i) {
        if (std::memcmp(g_DissectMatrices[i].data(), m.data(), sizeof(float) * 16) == 0) {
            return static_cast<int>(i);
        }
    }
    g_DissectMatrices.push_back(m);
    return static_cast<int>(g_DissectMatrices.size() - 1);
}

void RefreshDissectTransforms(void* pipeline) {
    if (g_OrigGetWorld) {
        RpTransform12 w{};
        if (g_OrigGetWorld(pipeline, &w) >= 0) {
            g_DissectWorldMat = TransformToMat16(w);
        }
    }
    if (g_OrigGetView) {
        RpTransform12 v{};
        if (g_OrigGetView(pipeline, &v) >= 0) {
            g_DissectViewMat = TransformToMat16(v);
        }
    }
    if (g_OrigGetProjection) {
        float p[16] = {};
        if (g_OrigGetProjection(pipeline, p) >= 0) {
            for (int i = 0; i < 16; ++i) {
                g_DissectProjMat[i] = (!std::isfinite(p[i]) || p[i] == 0.0f) ? 0.0f : p[i];
            }
        }
    }
}

void ReadShadowFromPipeline(void* pipeline, DissectStateShadow& out) {
    out.renderStates.clear();
    if (g_OrigGetRenderState) {
        for (unsigned int rs : kTrackedRenderStateIds) {
            int val = 0;
            if (g_OrigGetRenderState(pipeline, rs, &val) >= 0) {
                out.renderStates[rs] = val;
            }
        }
    }
    std::memset(out.tssValid, 0, sizeof(out.tssValid));
    std::memset(out.tssValues, 0, sizeof(out.tssValues));
    if (g_OrigGetTextureStageState) {
        for (int s = 0; s < 8; ++s) {
            for (int t : kTrackedTssIds) {
                int val = 0;
                if (g_OrigGetTextureStageState(pipeline, s, t, &val) >= 0) {
                    out.tssValid[s][t] = true;
                    out.tssValues[s][t] = val;
                }
            }
        }
    }
    std::memset(out.boundTextures, 0, sizeof(out.boundTextures));
    if (g_OrigGetTextureStageTexture) {
        for (int s = 0; s < 8; ++s) {
            void* h = nullptr;
            if (g_OrigGetTextureStageTexture(pipeline, s, &h) >= 0) {
                out.boundTextures[s] = h;
            }
        }
    }
}

DissectViewport ReadViewportFromPipeline(void* pipeline) {
    DissectViewport vp;
    if (g_OrigGetViewportRect) {
        g_OrigGetViewportRect(pipeline, &vp.x, &vp.y, &vp.w, &vp.h);
    }
    if (g_OrigGetDepthRange) {
        g_OrigGetDepthRange(pipeline, &vp.minZ, &vp.maxZ);
    }
    return vp;
}

IWICImagingFactory* EnsureDissectWicFactory() {
    if (!g_DissectWicFactory) {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                         IID_PPV_ARGS(&g_DissectWicFactory));
    }
    return g_DissectWicFactory;
}

HRESULT SaveBgraPngWicFast(IWICImagingFactory* factory, const std::string& outPath, uint32_t width,
                           uint32_t height, uint8_t* bgraData, bool adaptiveFilter) {
    if (!factory) return E_POINTER;
    EnsureParentDirectories(outPath);
    const std::wstring wpath = ToWide(outPath);
    if (wpath.empty()) return E_FAIL;

    ComPtr<IWICStream> stream;
    HRESULT hr = factory->CreateStream(&stream);
    if (FAILED(hr)) return hr;
    hr = stream->InitializeFromFilename(wpath.c_str(), GENERIC_WRITE);
    if (FAILED(hr)) return hr;

    ComPtr<IWICBitmapEncoder> encoder;
    hr = factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder);
    if (FAILED(hr)) return hr;
    hr = encoder->Initialize(stream.ptr, WICBitmapEncoderNoCache);
    if (FAILED(hr)) return hr;

    ComPtr<IWICBitmapFrameEncode> frame;
    ComPtr<IPropertyBag2> propBag;
    hr = encoder->CreateNewFrame(&frame, &propBag);
    if (FAILED(hr)) return hr;

    if (adaptiveFilter && propBag) {
        PROPBAG2 opt = {};
        opt.pstrName = const_cast<LPOLESTR>(L"FilterOption");
        VARIANT var = {};
        var.vt = VT_UI1;
        var.bVal = WICPngFilterAdaptive;
        propBag->Write(1, &opt, &var);
    }
    hr = frame->Initialize(propBag.ptr);
    if (FAILED(hr)) return hr;
    hr = frame->SetSize(width, height);
    if (FAILED(hr)) return hr;

    WICPixelFormatGUID pixFmt = GUID_WICPixelFormat32bppBGRA;
    hr = frame->SetPixelFormat(&pixFmt);
    if (FAILED(hr)) return hr;

    const UINT stride = width * 4;
    hr = frame->WritePixels(height, stride, stride * height, bgraData);
    if (FAILED(hr)) return hr;
    hr = frame->Commit();
    if (FAILED(hr)) return hr;
    return encoder->Commit();
}

HRESULT SaveGray8PngWicFast(IWICImagingFactory* factory, const std::string& outPath, uint32_t width,
                            uint32_t height, uint8_t* grayData) {
    if (!factory) return E_POINTER;
    EnsureParentDirectories(outPath);
    const std::wstring wpath = ToWide(outPath);
    if (wpath.empty()) return E_FAIL;

    ComPtr<IWICStream> stream;
    HRESULT hr = factory->CreateStream(&stream);
    if (FAILED(hr)) return hr;
    hr = stream->InitializeFromFilename(wpath.c_str(), GENERIC_WRITE);
    if (FAILED(hr)) return hr;

    ComPtr<IWICBitmapEncoder> encoder;
    hr = factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder);
    if (FAILED(hr)) return hr;
    hr = encoder->Initialize(stream.ptr, WICBitmapEncoderNoCache);
    if (FAILED(hr)) return hr;

    ComPtr<IWICBitmapFrameEncode> frame;
    hr = encoder->CreateNewFrame(&frame, nullptr);
    if (FAILED(hr)) return hr;
    hr = frame->Initialize(nullptr);
    if (FAILED(hr)) return hr;
    hr = frame->SetSize(width, height);
    if (FAILED(hr)) return hr;

    WICPixelFormatGUID pixFmt = GUID_WICPixelFormat8bppGray;
    hr = frame->SetPixelFormat(&pixFmt);
    if (FAILED(hr)) return hr;

    hr = frame->WritePixels(height, width, width * height, grayData);
    if (FAILED(hr)) return hr;
    hr = frame->Commit();
    if (FAILED(hr)) return hr;
    return encoder->Commit();
}

HRESULT SaveBgraJpegWicFast(IWICImagingFactory* factory, const std::string& outPath, uint32_t width,
                            uint32_t height, const uint8_t* bgraData, std::vector<uint8_t>& bgrScratch,
                            int qualityPct) {
    if (!factory) return E_POINTER;
    EnsureParentDirectories(outPath);
    const std::wstring wpath = ToWide(outPath);
    if (wpath.empty()) return E_FAIL;

    const size_t pxCount = static_cast<size_t>(width) * static_cast<size_t>(height);
    bgrScratch.resize(pxCount * 3);
    for (size_t i = 0; i < pxCount; ++i) {
        bgrScratch[i * 3 + 0] = bgraData[i * 4 + 0];
        bgrScratch[i * 3 + 1] = bgraData[i * 4 + 1];
        bgrScratch[i * 3 + 2] = bgraData[i * 4 + 2];
    }

    ComPtr<IWICStream> stream;
    HRESULT hr = factory->CreateStream(&stream);
    if (FAILED(hr)) return hr;
    hr = stream->InitializeFromFilename(wpath.c_str(), GENERIC_WRITE);
    if (FAILED(hr)) return hr;

    ComPtr<IWICBitmapEncoder> encoder;
    hr = factory->CreateEncoder(GUID_ContainerFormatJpeg, nullptr, &encoder);
    if (FAILED(hr)) return hr;
    hr = encoder->Initialize(stream.ptr, WICBitmapEncoderNoCache);
    if (FAILED(hr)) return hr;

    ComPtr<IWICBitmapFrameEncode> frame;
    ComPtr<IPropertyBag2> propBag;
    hr = encoder->CreateNewFrame(&frame, &propBag);
    if (FAILED(hr)) return hr;

    if (propBag) {
        PROPBAG2 opt = {};
        opt.pstrName = const_cast<LPOLESTR>(L"ImageQuality");
        VARIANT var = {};
        var.vt = VT_R4;
        var.fltVal = static_cast<float>((std::max)(10, (std::min)(100, qualityPct))) / 100.0f;
        propBag->Write(1, &opt, &var);
    }
    hr = frame->Initialize(propBag.ptr);
    if (FAILED(hr)) return hr;
    hr = frame->SetSize(width, height);
    if (FAILED(hr)) return hr;

    WICPixelFormatGUID pixFmt = GUID_WICPixelFormat24bppBGR;
    hr = frame->SetPixelFormat(&pixFmt);
    if (FAILED(hr)) return hr;

    const UINT stride = width * 3;
    hr = frame->WritePixels(height, stride, stride * height, bgrScratch.data());
    if (FAILED(hr)) return hr;
    hr = frame->Commit();
    if (FAILED(hr)) return hr;
    return encoder->Commit();
}

bool LoadImageToBgraWic(IWICImagingFactory* factory, const std::string& path, uint32_t& outW,
                        uint32_t& outH, std::vector<uint8_t>& outBgra) {
    if (!factory) return false;
    const std::wstring wpath = ToWide(path);
    if (wpath.empty()) return false;

    ComPtr<IWICBitmapDecoder> decoder;
    HRESULT hr = factory->CreateDecoderFromFilename(wpath.c_str(), nullptr, GENERIC_READ,
                                                    WICDecodeMetadataCacheOnLoad, &decoder);
    if (FAILED(hr) || !decoder) return false;

    ComPtr<IWICBitmapFrameDecode> frame;
    hr = decoder->GetFrame(0, &frame);
    if (FAILED(hr) || !frame) return false;

    ComPtr<IWICFormatConverter> conv;
    hr = factory->CreateFormatConverter(&conv);
    if (FAILED(hr) || !conv) return false;

    hr = conv->Initialize(frame.ptr, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr,
                          0.0, WICBitmapPaletteTypeCustom);
    if (FAILED(hr)) return false;

    UINT w = 0, h = 0;
    hr = conv->GetSize(&w, &h);
    if (FAILED(hr) || w == 0 || h == 0) return false;

    outW = w;
    outH = h;
    outBgra.resize(static_cast<size_t>(w) * h * 4);
    hr = conv->CopyPixels(nullptr, w * 4, static_cast<UINT>(outBgra.size()), outBgra.data());
    if (FAILED(hr)) return false;
    for (size_t i = 0; i < static_cast<size_t>(w) * h; ++i) {
        outBgra[i * 4 + 3] = 0xFF;
    }
    return true;
}

bool LockBackBufferToBgra(void* pipeline, uint32_t& outW, uint32_t& outH, uint32_t& outPfId,
                          std::vector<uint8_t>& outBgra, Genresult* outGr = nullptr) {
    if (!g_OrigLockBuffer || !g_OrigUnlockBuffer) {
        if (outGr) *outGr = -1;
        return false;
    }
    RpLockData lock = {};
    const Genresult gr = g_OrigLockBuffer(pipeline, &lock);
    if (outGr) *outGr = gr;
    if (gr != kGrOk) {
        return false;
    }
    CaptureStats dummy{};
    const bool ok = CopyLockDataToBgra(lock, outBgra, false, &dummy);
    g_OrigUnlockBuffer(pipeline);
    if (!ok || lock.width == 0 || lock.height == 0) {
        return false;
    }
    outW = lock.width;
    outH = lock.height;
    outPfId = lock.pfId;
    return true;
}

void ComputeDiffAndMask(const uint8_t* prevBgra, const uint8_t* currBgra, uint32_t w, uint32_t h,
                        uint32_t tw, uint32_t th, uint64_t& outChanged, bool& outHasBbox,
                        double outBbox[4], std::vector<uint8_t>& diffBits,
                        std::vector<uint8_t>& maskGray) {
    const size_t total = static_cast<size_t>(w) * static_cast<size_t>(h);
    diffBits.resize(total);
    uint64_t changed = 0;
    uint32_t minX = w, minY = h, maxX = 0, maxY = 0;

    for (uint32_t y = 0; y < h; ++y) {
        const size_t rowBase = static_cast<size_t>(y) * w;
        const uint8_t* p0 = prevBgra + rowBase * 4;
        const uint8_t* p1 = currBgra + rowBase * 4;
        uint8_t* db = diffBits.data() + rowBase;
        for (uint32_t x = 0; x < w; ++x) {
            const bool diff = (p0[x * 4 + 0] != p1[x * 4 + 0]) ||
                              (p0[x * 4 + 1] != p1[x * 4 + 1]) ||
                              (p0[x * 4 + 2] != p1[x * 4 + 2]);
            if (diff) {
                db[x] = 1;
                ++changed;
                if (x < minX) minX = x;
                if (x > maxX) maxX = x;
                if (y < minY) minY = y;
                if (y > maxY) maxY = y;
            } else {
                db[x] = 0;
            }
        }
    }

    outChanged = changed;
    if (changed > 0) {
        outHasBbox = true;
        outBbox[0] = static_cast<double>(minX) / static_cast<double>(w);
        outBbox[1] = static_cast<double>(minY) / static_cast<double>(h);
        outBbox[2] = static_cast<double>(maxX + 1) / static_cast<double>(w);
        outBbox[3] = static_cast<double>(maxY + 1) / static_cast<double>(h);
    } else {
        outHasBbox = false;
        outBbox[0] = outBbox[1] = outBbox[2] = outBbox[3] = 0.0;
    }

    maskGray.resize(static_cast<size_t>(tw) * static_cast<size_t>(th));
    for (uint32_t ty = 0; ty < th; ++ty) {
        const uint32_t y0 = (ty * h) / th;
        const uint32_t y1 = (std::max)(y0 + 1, ((ty + 1) * h) / th);
        for (uint32_t tx = 0; tx < tw; ++tx) {
            const uint32_t x0 = (tx * w) / tw;
            const uint32_t x1 = (std::max)(x0 + 1, ((tx + 1) * w) / tw);
            uint32_t cellChanged = 0;
            uint32_t cellTotal = 0;
            for (uint32_t y = y0; y < y1; ++y) {
                const uint8_t* db = diffBits.data() + static_cast<size_t>(y) * w;
                for (uint32_t x = x0; x < x1; ++x) {
                    cellChanged += db[x];
                    ++cellTotal;
                }
            }
            uint8_t val = 0;
            if (cellChanged > 0 && cellTotal > 0) {
                const uint32_t scaled = (cellChanged * 255u + cellTotal / 2u) / cellTotal;
                val = static_cast<uint8_t>((std::min)(255u, (std::max)(96u, scaled)));
            }
            maskGray[static_cast<size_t>(ty) * tw + tx] = val;
        }
    }
}

void SaveCandidateStageJpgIfNeeded(int drawNumber1Based) {
    if (drawNumber1Based <= 0) return;
    const size_t idx = static_cast<size_t>(drawNumber1Based - 1);
    if (idx >= g_DissectTmpSaved.size()) {
        g_DissectTmpSaved.resize(idx + 1, false);
    }
    if (g_DissectTmpSaved[idx]) return;
    if (g_DissectPrevBgra.empty() || g_DissectWidth == 0 || g_DissectHeight == 0) return;

    char rel[64];
    std::snprintf(rel, sizeof(rel), "d%04d.jpg", drawNumber1Based);
    const std::string fullPath = JoinPath(g_DissectTmpDir, rel);
    IWICImagingFactory* factory = EnsureDissectWicFactory();
    if (SUCCEEDED(SaveBgraJpegWicFast(factory, fullPath, g_DissectWidth, g_DissectHeight,
                                      g_DissectPrevBgra.data(), g_DissectBgrScratch,
                                      kDissectStageJpegQuality))) {
        g_DissectTmpSaved[idx] = true;
    }
}

bool ShouldSavePrevCandidate(const DissectDrawRecord& prev, const DissectDrawRecord& cur,
                             int eventsBetween) {
    if (eventsBetween > 0) return true;
    if (prev.transforms.projection != cur.transforms.projection) return true;
    if (prev.rsZEnable != cur.rsZEnable || prev.rsZWriteEnable != cur.rsZWriteEnable) return true;
    if (prev.rsAlphaBlendEnable != cur.rsAlphaBlendEnable) return true;
    if (prev.renderTarget != cur.renderTarget) return true;
    if (prev.viewport != cur.viewport) return true;
    if (prev.stackAddrs != cur.stackAddrs) return true;
    return false;
}

void RecordDissectDraw(void* pipeline, const char* apiName, unsigned long prim, unsigned int fvf,
                       bool hasFvf, bool hasVertCount, unsigned int vertCount, bool hasIdxCount,
                       unsigned int idxCount, unsigned int primCount) {
    DissectDrawRecord rec;
    rec.n = static_cast<int>(g_DissectDraws.size()) + 1;
    rec.api = apiName;
    rec.prim = prim;
    const char* pName = PrimTypeName(prim);
    if (pName) {
        rec.primName = pName;
    } else {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%lu", prim);
        rec.primName = buf;
    }
    rec.primCount = primCount;
    rec.hasVertexCount = hasVertCount;
    rec.vertexCount = vertCount;
    rec.hasIndexCount = hasIdxCount;
    rec.indexCount = idxCount;
    rec.hasFvf = hasFvf;
    rec.fvf = fvf;

    auto readRs = [&](unsigned int id, int fallback) -> int {
        auto it = g_DissectCurState.renderStates.find(id);
        return (it != g_DissectCurState.renderStates.end()) ? it->second : fallback;
    };
    rec.rsZEnable = readRs(7, 1);
    rec.rsZWriteEnable = readRs(14, 1);
    rec.rsAlphaBlendEnable = readRs(27, 0);
    rec.rsSrcBlend = readRs(19, 2);
    rec.rsDestBlend = readRs(20, 1);
    rec.rsCullMode = readRs(22, 1);
    rec.rsFillMode = readRs(8, 3);
    rec.rsLighting = readRs(137, 0);
    rec.rsFogEnable = readRs(28, 0);
    rec.rsAlphaTestEnable = readRs(15, 0);

    const DissectStateShadow& cmpState =
        g_DissectHasPrevDrawState ? g_DissectPrevDrawState : g_DissectBeginState;
    for (const auto& kv : g_DissectCurState.renderStates) {
        auto itOld = cmpState.renderStates.find(kv.first);
        if (itOld == cmpState.renderStates.end() || itOld->second != kv.second) {
            const char* rsName = RenderStateName(kv.first);
            std::string key;
            if (rsName) {
                key = rsName;
            } else {
                char buf[32];
                std::snprintf(buf, sizeof(buf), "RS_%u", kv.first);
                key = buf;
            }
            rec.stateDeltaJson.emplace_back(key, FormatRenderStateJsonValue(kv.first, kv.second));
        }
    }
    for (int s = 0; s < 8; ++s) {
        for (int t : kTrackedTssIds) {
            if (!g_DissectCurState.tssValid[s][t]) continue;
            const int curVal = g_DissectCurState.tssValues[s][t];
            if (!cmpState.tssValid[s][t] || cmpState.tssValues[s][t] != curVal) {
                rec.stateDeltaJson.emplace_back(TextureStageKeyName(s, t),
                                                FormatTssJsonValue(t, curVal));
            }
        }
    }
    g_DissectPrevDrawState = g_DissectCurState;
    g_DissectHasPrevDrawState = true;

    for (int s = 0; s < 8; ++s) {
        void* tex = g_DissectCurState.boundTextures[s];
        if (!tex) continue;
        auto it = g_DissectTexCache.find(tex);
        if (it == g_DissectTexCache.end()) {
            DissectTexMeta meta;
            int levels = 0;
            int pf = 0;
            if (g_OrigGetTextureDim &&
                g_OrigGetTextureDim(pipeline, tex, &meta.width, &meta.height, &levels) >= 0) {
                if (g_OrigGetTextureFormat && g_OrigGetTextureFormat(pipeline, tex, &pf) >= 0) {
                    const char* pfName = PixelFormatName(pf);
                    if (pfName) {
                        meta.format = pfName;
                    } else {
                        char fbuf[32];
                        std::snprintf(fbuf, sizeof(fbuf), "PF_%d", pf);
                        meta.format = fbuf;
                    }
                } else {
                    meta.format = "UNKNOWN";
                }
                meta.valid = true;
            }
            it = g_DissectTexCache.emplace(tex, meta).first;
        }
        DissectTextureEntry te;
        te.stage = s;
        te.handle = tex;
        te.width = it->second.width;
        te.height = it->second.height;
        te.format = it->second.valid ? it->second.format : "UNKNOWN";
        rec.textures.push_back(te);
    }

    RefreshDissectTransforms(pipeline);
    rec.transforms.world = g_EverSetWorld ? InternDissectMatrix(g_DissectWorldMat) : -1;
    rec.transforms.view = g_EverSetView ? InternDissectMatrix(g_DissectViewMat) : -1;
    rec.transforms.projection = g_EverSetProjection ? InternDissectMatrix(g_DissectProjMat) : -1;
    rec.viewport = g_DissectCurViewport;
    rec.renderTarget = g_DissectCurRenderTarget;

    CaptureFilteredStack(rec.stackAddrs);

    const int eventsSinceLast = static_cast<int>(g_DissectEvents.size()) - g_DissectLastEventCountAtDraw;
    g_DissectLastEventCountAtDraw = static_cast<int>(g_DissectEvents.size());
    if (!g_DissectDraws.empty()) {
        if (ShouldSavePrevCandidate(g_DissectDraws.back(), rec, eventsSinceLast)) {
            SaveCandidateStageJpgIfNeeded(g_DissectDraws.back().n);
        }
    }

    char thumbRel[64];
    char maskRel[64];
    std::snprintf(thumbRel, sizeof(thumbRel), "thumbs/d%04d.jpg", rec.n);
    std::snprintf(maskRel, sizeof(maskRel), "masks/d%04d.png", rec.n);
    rec.thumbRel = thumbRel;
    rec.maskRel = maskRel;

    if (g_DissectCurRenderTarget == nullptr) {
        uint32_t w = 0, h = 0, pfId = 0;
        Genresult lgr = 0;
        if (LockBackBufferToBgra(pipeline, w, h, pfId, g_DissectCurrBgra, &lgr) &&
            w == g_DissectWidth && h == g_DissectHeight) {
            ComputeDiffAndMask(g_DissectPrevBgra.data(), g_DissectCurrBgra.data(), w, h,
                               g_DissectThumbW, g_DissectThumbH, rec.changedPixels, rec.hasBbox,
                               rec.bbox, g_DissectDiffBits, g_DissectMaskGray);
            g_DissectThumbBgra.resize(static_cast<size_t>(g_DissectThumbW) * g_DissectThumbH * 4);
            DownscaleBgraBilinear(g_DissectCurrBgra.data(), w, h, g_DissectThumbBgra.data(),
                                  g_DissectThumbW, g_DissectThumbH);

            IWICImagingFactory* factory = EnsureDissectWicFactory();
            SaveBgraJpegWicFast(factory, JoinPath(g_DissectBundleDir, rec.thumbRel),
                                g_DissectThumbW, g_DissectThumbH, g_DissectThumbBgra.data(),
                                g_DissectBgrScratch, g_DissectThumbQuality);
            SaveGray8PngWicFast(factory, JoinPath(g_DissectBundleDir, rec.maskRel), g_DissectThumbW,
                                g_DissectThumbH, g_DissectMaskGray.data());

            g_DissectPrevBgra.swap(g_DissectCurrBgra);
        } else {
            char msg[160];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"frame_dissect_lock_error\",\"draw\":%d,\"gr\":%ld",
                          rec.n, lgr);
            WriteLogLine(msg);
        }
    }

    g_DissectDraws.push_back(std::move(rec));
}

void ResolveAllDissectSymbols() {
    std::vector<uintptr_t> uniqueAddrs;
    for (const DissectDrawRecord& d : g_DissectDraws) {
        for (uintptr_t a : d.stackAddrs) {
            if (g_DissectSymCache.find(a) == g_DissectSymCache.end()) {
                g_DissectSymCache.emplace(a, DissectResolvedSymbol{});
                uniqueAddrs.push_back(a);
            }
        }
    }
    for (const DissectEventRecord& ev : g_DissectEvents) {
        for (uintptr_t a : ev.stackAddrs) {
            if (g_DissectSymCache.find(a) == g_DissectSymCache.end()) {
                g_DissectSymCache.emplace(a, DissectResolvedSymbol{});
                uniqueAddrs.push_back(a);
            }
        }
    }

    const HANDLE proc = GetCurrentProcess();
    const std::string symSearchPath = GetExeDir();
    SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
    const BOOL symOk = SymInitialize(proc, symSearchPath.c_str(), TRUE);

    uint8_t symBuf[sizeof(SYMBOL_INFO) + MAX_SYM_NAME] = {};
    for (uintptr_t addr : uniqueAddrs) {
        DissectResolvedSymbol res;
        HMODULE mod = nullptr;
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                   GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               reinterpret_cast<LPCSTR>(addr), &mod) &&
            mod) {
            uintptr_t b = 0, e = 0;
            res.module = ExtractModuleRange(mod, b, e);
        }
        if (symOk) {
            auto* sym = reinterpret_cast<SYMBOL_INFO*>(symBuf);
            std::memset(symBuf, 0, sizeof(symBuf));
            sym->SizeOfStruct = sizeof(SYMBOL_INFO);
            sym->MaxNameLen = MAX_SYM_NAME;
            DWORD64 disp64 = 0;
            if (SymFromAddr(proc, static_cast<DWORD64>(addr), &disp64, sym) && sym->Name[0] != '\0') {
                res.function = sym->Name;
                res.hasFunction = true;
            }
            IMAGEHLP_LINE64 lineInfo{};
            lineInfo.SizeOfStruct = sizeof(IMAGEHLP_LINE64);
            DWORD disp32 = 0;
            if (SymGetLineFromAddr64(proc, static_cast<DWORD64>(addr), &disp32, &lineInfo) &&
                lineInfo.FileName) {
                res.file = NormalizeRepoSourcePath(lineInfo.FileName);
                if (!res.file.empty() && lineInfo.LineNumber > 0) {
                    res.line = static_cast<int>(lineInfo.LineNumber);
                    res.hasLine = true;
                }
            }
        }
        g_DissectSymCache[addr] = std::move(res);
    }
    if (symOk) {
        SymCleanup(proc);
    }
}

bool ContainsCaseInsensitive(const std::string& hay, const char* needle) {
    return ToLower(hay).find(ToLower(needle)) != std::string::npos;
}

bool IsOrthoProjection(int projIdx) {
    if (projIdx < 0 || static_cast<size_t>(projIdx) >= g_DissectMatrices.size()) return false;
    const auto& m = g_DissectMatrices[static_cast<size_t>(projIdx)];
    return (std::fabs(m[14]) < 1e-4f && std::fabs(m[15] - 1.0f) < 1e-4f);
}

bool HasExplicitHudCaller(const DissectDrawRecord& d) {
    for (uintptr_t addr : d.stackAddrs) {
        auto it = g_DissectSymCache.find(addr);
        if (it == g_DissectSymCache.end()) continue;
        const std::string& fn = it->second.function;
        if (ContainsCaseInsensitive(fn, "CHUD_Core") ||
            ContainsCaseInsensitive(fn, "Win3DDrawAll") ||
            ContainsCaseInsensitive(fn, "Win3DImmed") ||
            ContainsCaseInsensitive(fn, "UIOverlay") ||
            ContainsCaseInsensitive(fn, "NNMontage") ||
            ContainsCaseInsensitive(fn, "DrawFade") ||
            ContainsCaseInsensitive(fn, "DrawWidescreen") ||
            ContainsCaseInsensitive(fn, "CNNTextControl") ||
            ContainsCaseInsensitive(fn, "CWinControl") ||
            ContainsCaseInsensitive(fn, "MouseFrameUpdate")) {
            return true;
        }
        // CHUDCamera::DrawSceneAndHUD wraps the entire 3D space scene too; only match inner HUD methods.
        if (ContainsCaseInsensitive(fn, "CHUDCamera::") &&
            !ContainsCaseInsensitive(fn, "CHUDCamera::DrawSceneAndHUD")) {
            return true;
        }
    }
    return false;
}

std::string InferSubsystemBucket(const DissectDrawRecord& d, bool afterHudClear) {
    if (afterHudClear || HasExplicitHudCaller(d)) {
        return "hud";
    }
    for (uintptr_t addr : d.stackAddrs) {
        auto it = g_DissectSymCache.find(addr);
        if (it == g_DissectSymCache.end()) continue;
        const std::string& fn = it->second.function;
        const std::string& mod = it->second.module;
        if (ContainsCaseInsensitive(fn, "StarSphere") ||
            ContainsCaseInsensitive(fn, "CBackdropMaterial") ||
            ContainsCaseInsensitive(fn, "TexturePanel")) {
            return "background_backdrop";
        }
        if (ContainsCaseInsensitive(fn, "AsteroidBand") ||
            ContainsCaseInsensitive(fn, "CliAsteroid") ||
            ContainsCaseInsensitive(fn, "CNebulaEffect")) {
            return "background_far";
        }
        if (ToLower(mod) == "alchemy.dll" ||
            ContainsCaseInsensitive(fn, "SpaceEffects") ||
            ContainsCaseInsensitive(fn, "EffectVertexBatch") ||
            ContainsCaseInsensitive(fn, "CFXEffectObject") ||
            ContainsCaseInsensitive(fn, "ScreenQuadBatchNode") ||
            ContainsCaseInsensitive(fn, "Fx")) {
            return "effects";
        }
    }
    if (d.rsZEnable == 0 && d.rsZWriteEnable == 0) {
        return "background_backdrop";
    }
    if (IsOrthoProjection(d.transforms.projection) && afterHudClear) {
        return "hud";
    }
    return "scene";
}

void ClassifyAndLabelStage(DissectStageRecord& st, int firstHudClearDraw) {
    const int first = st.firstDraw;
    const int last = st.lastDraw;
    int count = 0;
    int alphaOn = 0;
    int zWriteOn = 0;
    int zEnableOn = 0;
    int additive = 0;
    int bgVotes = 0;
    int farBgVotes = 0;
    int fxVotes = 0;
    int hudVotes = 0;
    int orthoVotes = 0;
    int customVpVotes = 0;
    bool anyAfterHudClear = false;
    std::map<std::string, int> callerCounts;
    bool hasStarSphere = false;
    bool hasBackdrop = false;
    bool hasFarField = false;
    bool hasPlanetOrSolar = false;
    bool hasShipOrMesh = false;
    bool hasBeamOrThruster = false;

    for (int dIdx = first; dIdx <= last; ++dIdx) {
        const DissectDrawRecord& d = g_DissectDraws[static_cast<size_t>(dIdx - 1)];
        ++count;
        if (d.rsAlphaBlendEnable != 0) ++alphaOn;
        if (d.rsZWriteEnable != 0) ++zWriteOn;
        if (d.rsZEnable != 0) ++zEnableOn;
        if (d.rsAlphaBlendEnable != 0 && d.rsDestBlend == 2) ++additive;
        if (IsOrthoProjection(d.transforms.projection)) ++orthoVotes;
        if (d.viewport.w > 0 && d.viewport.h > 0 &&
            (d.viewport.x != 0 || d.viewport.y != 0 ||
             d.viewport.w != static_cast<int>(g_DissectWidth) ||
             d.viewport.h != static_cast<int>(g_DissectHeight))) {
            ++customVpVotes;
        }

        const bool afterHudClear = (firstHudClearDraw > 0 && dIdx > firstHudClearDraw);
        if (afterHudClear) anyAfterHudClear = true;
        const std::string bucket = InferSubsystemBucket(d, afterHudClear);
        if (bucket == "background_backdrop") ++bgVotes;
        else if (bucket == "background_far") {
            ++bgVotes;
            ++farBgVotes;
        } else if (bucket == "effects") ++fxVotes;
        else if (bucket == "hud") ++hudVotes;

        std::vector<std::string> seenInDraw;
        for (size_t k = 0; k < d.stackAddrs.size(); ++k) {
            auto it = g_DissectSymCache.find(d.stackAddrs[k]);
            if (it == g_DissectSymCache.end()) continue;
            const DissectResolvedSymbol& sym = it->second;
            const std::string& labelName =
                sym.hasFunction ? sym.function : (sym.module.empty() ? std::string("unknown") : sym.module);
            if (ContainsCaseInsensitive(labelName, "StarSphere")) hasStarSphere = true;
            if (ContainsCaseInsensitive(labelName, "CBackdropMaterial") ||
                ContainsCaseInsensitive(labelName, "TexturePanel")) hasBackdrop = true;
            if (ContainsCaseInsensitive(labelName, "AsteroidBand") ||
                ContainsCaseInsensitive(labelName, "CliAsteroid") ||
                ContainsCaseInsensitive(labelName, "CNebulaEffect")) hasFarField = true;
            if (ContainsCaseInsensitive(labelName, "Solar") ||
                ContainsCaseInsensitive(labelName, "Planet") ||
                ContainsCaseInsensitive(labelName, "CSphereAnim")) hasPlanetOrSolar = true;
            if (ContainsCaseInsensitive(labelName, "Ship") ||
                ContainsCaseInsensitive(labelName, "FVMesh") ||
                ContainsCaseInsensitive(labelName, "MaterialBatcher")) hasShipOrMesh = true;
            if (ContainsCaseInsensitive(labelName, "Beam") ||
                ContainsCaseInsensitive(labelName, "Alchemy") ||
                ContainsCaseInsensitive(labelName, "Effect") ||
                ToLower(sym.module) == "alchemy.dll") hasBeamOrThruster = true;

            if (k < 3) {
                if (std::find(seenInDraw.begin(), seenInDraw.end(), labelName) == seenInDraw.end()) {
                    seenInDraw.push_back(labelName);
                    callerCounts[labelName] += (k == 0) ? 3 : ((k == 1) ? 2 : 1);
                }
            }
        }
    }

    std::vector<std::pair<int, std::string>> ranked;
    for (const auto& kv : callerCounts) {
        ranked.emplace_back(-kv.second, kv.first);
    }
    std::sort(ranked.begin(), ranked.end());
    for (size_t i = 0; i < ranked.size() && i < 3; ++i) {
        st.dominantCallers.push_back(ranked[i].second);
    }

    if (hudVotes * 2 >= count || (anyAfterHudClear && orthoVotes * 2 >= count)) {
        st.kind = "hud";
        if (customVpVotes * 2 >= count && orthoVotes * 2 < count) {
            st.label = "HUD 3D target/comm portrait inset";
        } else if (orthoVotes * 2 >= count) {
            st.label = "2D HUD overlays, text, and reticle";
        } else {
            st.label = "3D HUD frames, brackets, and gauges";
        }
    } else if (bgVotes * 2 >= count || (st.index == 0 && zEnableOn == 0 && zWriteOn == 0)) {
        st.kind = "background";
        if (farBgVotes * 2 >= count || (hasFarField && !hasStarSphere && !hasBackdrop)) {
            st.label = "Far asteroid bands and nebula fog shells";
        } else if (hasStarSphere || hasBackdrop) {
            st.label = "Star sphere and nebula backdrop";
        } else {
            st.label = "Star sphere, nebula, and space dust background";
        }
    } else if (fxVotes * 2 >= count || hasBeamOrThruster ||
               (zEnableOn > 0 && zWriteOn == 0 && additive * 2 >= count)) {
        st.kind = "effects";
        st.label = (additive * 2 >= count) ? "Additive thruster plumes, weapon bolts, and particle effects"
                                           : "Particle, beam, and thruster effects";
    } else if (zWriteOn == 0 && alphaOn * 2 > count) {
        st.kind = "scene_alpha";
        st.label = "Translucent scene geometry and planetary atmosphere";
    } else if (zEnableOn > 0) {
        st.kind = "scene_opaque";
        if (hasPlanetOrSolar && !hasShipOrMesh) {
            st.label = "Opaque planets and large solars";
        } else {
            st.label = "Opaque scene geometry (docking ring, ships, station)";
        }
    } else {
        st.kind = "other";
        st.label = "Other draw pass";
    }
}

std::vector<DissectStageRecord> BuildDissectStages() {
    std::vector<DissectStageRecord> stages;
    if (g_DissectDraws.empty()) return stages;

    int firstHudClearDraw = 0;
    for (const DissectEventRecord& ev : g_DissectEvents) {
        if (ev.afterDraw > 0 && ev.type == "clear") {
            firstHudClearDraw = ev.afterDraw;
            break;
        }
    }

    auto hadClearBetween = [&](int prevDrawN, int curDrawN) -> bool {
        for (const DissectEventRecord& ev : g_DissectEvents) {
            if (ev.afterDraw >= prevDrawN && ev.afterDraw < curDrawN && ev.type == "clear") {
                return true;
            }
        }
        return false;
    };

    struct RawGroup {
        int firstDraw = 1;
        int lastDraw = 1;
        std::string reason;
        std::string bucket;
        int projIdx = -1;
        int zEnable = 1;
        int zWrite = 1;
        int alpha = 0;
        void* rt = nullptr;
        DissectViewport vp;
    };

    std::vector<RawGroup> groups;
    for (size_t i = 0; i < g_DissectDraws.size(); ++i) {
        const DissectDrawRecord& d = g_DissectDraws[i];
        const bool afterHudClear = (firstHudClearDraw > 0 && d.n > firstHudClearDraw);
        const std::string bucket = InferSubsystemBucket(d, afterHudClear);
        if (i == 0) {
            RawGroup g;
            g.firstDraw = d.n;
            g.lastDraw = d.n;
            g.reason = "first draw";
            g.bucket = bucket;
            g.projIdx = d.transforms.projection;
            g.zEnable = d.rsZEnable;
            g.zWrite = d.rsZWriteEnable;
            g.alpha = d.rsAlphaBlendEnable;
            g.rt = d.renderTarget;
            g.vp = d.viewport;
            groups.push_back(g);
            continue;
        }

        RawGroup& prev = groups.back();
        std::string reason;
        if (d.renderTarget != prev.rt) {
            reason = "render target change";
        } else if (hadClearBetween(prev.lastDraw, d.n)) {
            reason = "z-state change";
        } else if (d.viewport != prev.vp ||
                   IsOrthoProjection(d.transforms.projection) != IsOrthoProjection(prev.projIdx)) {
            reason = "projection change";
        } else if (d.rsZEnable != prev.zEnable || d.rsZWriteEnable != prev.zWrite) {
            reason = "z-state change";
        } else if (bucket != prev.bucket) {
            reason = "caller change";
        }

        if (reason.empty()) {
            prev.lastDraw = d.n;
        } else {
            RawGroup g;
            g.firstDraw = d.n;
            g.lastDraw = d.n;
            g.reason = reason;
            g.bucket = bucket;
            g.projIdx = d.transforms.projection;
            g.zEnable = d.rsZEnable;
            g.zWrite = d.rsZWriteEnable;
            g.alpha = d.rsAlphaBlendEnable;
            g.rt = d.renderTarget;
            g.vp = d.viewport;
            groups.push_back(g);
        }
    }

    // Merge tiny transient toggles (<= 2 draws sandwiched by matching Z/bucket neighbors without clear).
    bool changed = true;
    while (changed && groups.size() > 1) {
        changed = false;
        for (size_t i = 1; i + 1 < groups.size(); ++i) {
            const int len = groups[i].lastDraw - groups[i].firstDraw + 1;
            if (len <= 2 && groups[i - 1].bucket == groups[i + 1].bucket &&
                groups[i - 1].rt == groups[i + 1].rt &&
                groups[i - 1].vp == groups[i + 1].vp &&
                groups[i - 1].zEnable == groups[i + 1].zEnable &&
                groups[i - 1].zWrite == groups[i + 1].zWrite &&
                IsOrthoProjection(groups[i - 1].projIdx) == IsOrthoProjection(groups[i + 1].projIdx) &&
                !hadClearBetween(groups[i - 1].lastDraw, groups[i + 1].firstDraw)) {
                groups[i - 1].lastDraw = groups[i + 1].lastDraw;
                groups.erase(groups.begin() + static_cast<ptrdiff_t>(i),
                             groups.begin() + static_cast<ptrdiff_t>(i + 2));
                changed = true;
                break;
            }
        }
    }

    // Merge adjacent HUD groups that share the same viewport and ortho/persp mode.
    changed = true;
    while (changed && groups.size() > 1) {
        changed = false;
        for (size_t i = 0; i + 1 < groups.size(); ++i) {
            if (groups[i].bucket == "hud" && groups[i + 1].bucket == "hud" &&
                groups[i].rt == groups[i + 1].rt && groups[i].vp == groups[i + 1].vp &&
                IsOrthoProjection(groups[i].projIdx) == IsOrthoProjection(groups[i + 1].projIdx) &&
                !hadClearBetween(groups[i].lastDraw, groups[i + 1].firstDraw)) {
                groups[i].lastDraw = groups[i + 1].lastDraw;
                groups.erase(groups.begin() + static_cast<ptrdiff_t>(i + 1));
                changed = true;
                break;
            }
        }
    }

    stages.reserve(groups.size());
    for (size_t i = 0; i < groups.size(); ++i) {
        DissectStageRecord st;
        char idBuf[16];
        char imgBuf[64];
        std::snprintf(idBuf, sizeof(idBuf), "s%02u", static_cast<unsigned int>(i + 1));
        std::snprintf(imgBuf, sizeof(imgBuf), "stages/s%02u.jpg", static_cast<unsigned int>(i + 1));
        st.id = idBuf;
        st.index = static_cast<int>(i);
        st.reason = groups[i].reason;
        st.firstDraw = groups[i].firstDraw;
        st.lastDraw = groups[i].lastDraw;
        st.imageRel = imgBuf;
        ClassifyAndLabelStage(st, firstHudClearDraw);
        stages.push_back(std::move(st));
    }

    for (const DissectStageRecord& st : stages) {
        for (int d = st.firstDraw; d <= st.lastDraw; ++d) {
            g_DissectDraws[static_cast<size_t>(d - 1)].stageId = st.id;
        }
    }
    return stages;
}

uint64_t GetFileSizeBytes(const std::string& path) {
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &fad)) {
        return 0;
    }
    return (static_cast<uint64_t>(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;
}

void RemoveDirectoryTree(const std::string& dirPath) {
    WIN32_FIND_DATAA fd{};
    HANDLE h = FindFirstFileA(JoinPath(dirPath, "*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (std::strcmp(fd.cFileName, ".") == 0 || std::strcmp(fd.cFileName, "..") == 0) {
                continue;
            }
            const std::string child = JoinPath(dirPath, fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                RemoveDirectoryTree(child);
            } else {
                DeleteFileA(child.c_str());
            }
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryA(dirPath.c_str());
}

bool GenerateAssemblyMp4(const std::string& outPath, const std::vector<DissectStageRecord>& stages,
                         uint32_t vw, uint32_t vh, uint32_t fps, uint32_t bitrate) {
    if (g_DissectDraws.empty()) return false;
    IWICImagingFactory* factory = EnsureDissectWicFactory();
    if (!factory) return false;

    vw = (std::max)(64u, vw & ~1u);
    vh = (std::max)(64u, vh & ~1u);
    fps = (std::max)(1u, (std::min)(60u, fps));

    struct FramePlanItem {
        std::string filePath;
        int holdFrames = 1;
    };
    std::vector<FramePlanItem> plan;

    const int nDraws = static_cast<int>(g_DissectDraws.size());
    std::vector<bool> mustInclude(static_cast<size_t>(nDraws), false);
    std::map<int, std::string> stageEndImage;
    for (const DissectStageRecord& st : stages) {
        if (st.firstDraw >= 1 && st.firstDraw <= nDraws) {
            mustInclude[static_cast<size_t>(st.firstDraw - 1)] = true;
        }
        if (st.lastDraw >= 1 && st.lastDraw <= nDraws) {
            mustInclude[static_cast<size_t>(st.lastDraw - 1)] = true;
            stageEndImage[st.lastDraw] = JoinPath(g_DissectBundleDir, st.imageRel);
        }
    }

    const int targetDrawSlots = 200;
    const double step =
        (nDraws > targetDrawSlots) ? static_cast<double>(nDraws) / targetDrawSlots : 1.0;
    double nextPick = 1.0;
    const int perDrawHold = (nDraws < 90) ? 2 : 1;

    for (int d = 1; d <= nDraws; ++d) {
        const auto itEnd = stageEndImage.find(d);
        if (itEnd != stageEndImage.end()) {
            plan.push_back({itEnd->second, 10});
            while (nextPick <= static_cast<double>(d)) {
                nextPick += step;
            }
            continue;
        }
        bool pick = mustInclude[static_cast<size_t>(d - 1)];
        if (static_cast<double>(d) >= nextPick - 1e-6) {
            pick = true;
            while (nextPick <= static_cast<double>(d)) {
                nextPick += step;
            }
        }
        if (pick) {
            plan.push_back(
                {JoinPath(g_DissectBundleDir, g_DissectDraws[static_cast<size_t>(d - 1)].thumbRel),
                 perDrawHold});
        }
    }
    plan.push_back({JoinPath(g_DissectBundleDir, "final.png"), 24});

    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (comHr == S_OK) {
        g_ComInitializedByProbe = true;
    }
    if (!g_MfStarted) {
        if (FAILED(MFStartup(MF_VERSION))) {
            return false;
        }
        g_MfStarted = true;
    }

    EnsureParentDirectories(outPath);
    const std::wstring wpath = ToWide(outPath);
    if (wpath.empty()) return false;

    IMFAttributes* attr = nullptr;
    MFCreateAttributes(&attr, 2);
    if (attr) {
        attr->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
    }

    IMFSinkWriter* writer = nullptr;
    HRESULT hr = MFCreateSinkWriterFromURL(wpath.c_str(), nullptr, attr, &writer);
    if (attr) attr->Release();
    if (FAILED(hr) || !writer) return false;

    DWORD streamIdx = 0;
    IMFMediaType* outType = nullptr;
    hr = MFCreateMediaType(&outType);
    if (SUCCEEDED(hr) && outType) {
        outType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        outType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
        outType->SetUINT32(MF_MT_AVG_BITRATE, bitrate);
        outType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        MFSetAttributeSize(outType, MF_MT_FRAME_SIZE, vw, vh);
        MFSetAttributeRatio(outType, MF_MT_FRAME_RATE, fps, 1);
        MFSetAttributeRatio(outType, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
        hr = writer->AddStream(outType, &streamIdx);
        outType->Release();
    }
    if (SUCCEEDED(hr)) {
        IMFMediaType* inType = nullptr;
        hr = MFCreateMediaType(&inType);
        if (SUCCEEDED(hr) && inType) {
            inType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
            inType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
            inType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
            MFSetAttributeSize(inType, MF_MT_FRAME_SIZE, vw, vh);
            MFSetAttributeRatio(inType, MF_MT_FRAME_RATE, fps, 1);
            MFSetAttributeRatio(inType, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
            inType->SetUINT32(MF_MT_DEFAULT_STRIDE, vw * 4);
            hr = writer->SetInputMediaType(streamIdx, inType, nullptr);
            inType->Release();
        }
    }
    if (SUCCEEDED(hr)) {
        hr = writer->BeginWriting();
    }
    if (FAILED(hr)) {
        writer->Release();
        return false;
    }

    const LONGLONG frameDur100ns = 10000000LL / static_cast<LONGLONG>(fps);
    LONGLONG curTime100ns = 0;
    std::vector<uint8_t> loadedBgra;
    std::vector<uint8_t> scaledBgra(static_cast<size_t>(vw) * vh * 4);
    const DWORD dstStride = vw * 4;
    const DWORD dstBytes = dstStride * vh;

    for (const FramePlanItem& item : plan) {
        uint32_t iw = 0, ih = 0;
        if (!LoadImageToBgraWic(factory, item.filePath, iw, ih, loadedBgra)) {
            continue;
        }
        DownscaleBgraBilinear(loadedBgra.data(), iw, ih, scaledBgra.data(), vw, vh);
        for (int rep = 0; rep < item.holdFrames; ++rep) {
            IMFMediaBuffer* buf = nullptr;
            hr = MFCreateMemoryBuffer(dstBytes, &buf);
            if (FAILED(hr) || !buf) break;
            BYTE* dstPtr = nullptr;
            hr = buf->Lock(&dstPtr, nullptr, nullptr);
            if (SUCCEEDED(hr) && dstPtr) {
                MFCopyImage(dstPtr, static_cast<LONG>(dstStride), scaledBgra.data(),
                            static_cast<LONG>(dstStride), dstStride, vh);
                buf->Unlock();
                buf->SetCurrentLength(dstBytes);
            }
            IMFSample* sample = nullptr;
            if (SUCCEEDED(hr)) {
                hr = MFCreateSample(&sample);
            }
            if (SUCCEEDED(hr) && sample) {
                sample->AddBuffer(buf);
                sample->SetSampleTime(curTime100ns);
                sample->SetSampleDuration(frameDur100ns);
                writer->WriteSample(streamIdx, sample);
                sample->Release();
                curTime100ns += frameDur100ns;
            }
            buf->Release();
        }
    }

    hr = writer->Finalize();
    writer->Release();
    return SUCCEEDED(hr);
}

void WriteDissectFrameJson(const std::string& jsonPath, const std::vector<DissectStageRecord>& stages,
                           bool hasAssemblyVideo) {
    EnsureParentDirectories(jsonPath);
    FILE* f = std::fopen(jsonPath.c_str(), "wb");
    if (!f) return;

    auto writeFloat = [&](float v) {
        if (!std::isfinite(v) || v == 0.0f) v = 0.0f;
        std::fprintf(f, "%.7g", static_cast<double>(v));
    };

    const char* bbFmt = PixelFormatName(static_cast<int>(g_DissectPfId));
    if (!bbFmt) bbFmt = "X8R8G8B8";

    std::fprintf(f, "{\n");
    std::fprintf(f, "  \"schemaVersion\": 1,\n");
    std::fprintf(f, "  \"kind\": \"fl-frame-capture\",\n");
    std::fprintf(f, "  \"capture\": {\n");
    std::fprintf(f, "    \"scenario\": \"%s\",\n", JsonEscape(g_ScenarioRelPath).c_str());
    std::fprintf(f, "    \"frameIndex\": %d,\n", g_DissectFrameIndex);
    std::fprintf(f, "    \"width\": %u,\n", g_DissectWidth);
    std::fprintf(f, "    \"height\": %u,\n", g_DissectHeight);
    std::fprintf(f, "    \"thumbWidth\": %u,\n", g_DissectThumbW);
    std::fprintf(f, "    \"thumbHeight\": %u,\n", g_DissectThumbH);
    std::fprintf(f, "    \"pixelFormat\": \"%s\",\n", bbFmt);
    std::fprintf(f, "    \"final\": \"final.png\",\n");
    if (hasAssemblyVideo) {
        std::fprintf(f, "    \"assemblyVideo\": \"assembly.mp4\",\n");
    } else {
        std::fprintf(f, "    \"assemblyVideo\": null,\n");
    }
    std::fprintf(f, "    \"drawCount\": %u,\n", static_cast<unsigned int>(g_DissectDraws.size()));
    std::fprintf(f, "    \"stageCount\": %u\n", static_cast<unsigned int>(stages.size()));
    std::fprintf(f, "  },\n");

    std::fprintf(f, "  \"stages\": [\n");
    for (size_t i = 0; i < stages.size(); ++i) {
        const DissectStageRecord& st = stages[i];
        std::fprintf(f, "    {\n");
        std::fprintf(f, "      \"id\": \"%s\",\n", JsonEscape(st.id).c_str());
        std::fprintf(f, "      \"index\": %d,\n", st.index);
        std::fprintf(f, "      \"label\": \"%s\",\n", JsonEscape(st.label).c_str());
        std::fprintf(f, "      \"kind\": \"%s\",\n", JsonEscape(st.kind).c_str());
        std::fprintf(f, "      \"reason\": \"%s\",\n", JsonEscape(st.reason).c_str());
        std::fprintf(f, "      \"firstDraw\": %d,\n", st.firstDraw);
        std::fprintf(f, "      \"lastDraw\": %d,\n", st.lastDraw);
        std::fprintf(f, "      \"image\": \"%s\",\n", JsonEscape(st.imageRel).c_str());
        std::fprintf(f, "      \"dominantCallers\": [");
        for (size_t c = 0; c < st.dominantCallers.size(); ++c) {
            std::fprintf(f, "%s\"%s\"", (c > 0) ? ", " : "",
                         JsonEscape(st.dominantCallers[c]).c_str());
        }
        std::fprintf(f, "]\n");
        std::fprintf(f, "    }%s\n", (i + 1 < stages.size()) ? "," : "");
    }
    std::fprintf(f, "  ],\n");

    auto writeStackArray = [&](const std::vector<uintptr_t>& addrs, const char* indent) {
        std::fprintf(f, "[\n");
        for (size_t k = 0; k < addrs.size(); ++k) {
            const DissectResolvedSymbol& sym = g_DissectSymCache[addrs[k]];
            std::fprintf(f, "%s  { \"module\": \"%s\", \"function\": ", indent,
                         JsonEscape(sym.module.empty() ? "unknown" : sym.module).c_str());
            if (sym.hasFunction) {
                std::fprintf(f, "\"%s\"", JsonEscape(sym.function).c_str());
            } else {
                std::fprintf(f, "null");
            }
            std::fprintf(f, ", \"file\": ");
            if (sym.hasLine && !sym.file.empty()) {
                std::fprintf(f, "\"%s\", \"line\": %d", JsonEscape(sym.file).c_str(), sym.line);
            } else {
                std::fprintf(f, "null, \"line\": null");
            }
            std::fprintf(f, ", \"symbolId\": null }%s\n", (k + 1 < addrs.size()) ? "," : "");
        }
        std::fprintf(f, "%s]", indent);
    };

    std::fprintf(f, "  \"draws\": [\n");
    for (size_t i = 0; i < g_DissectDraws.size(); ++i) {
        const DissectDrawRecord& d = g_DissectDraws[i];
        std::fprintf(f, "    {\n");
        std::fprintf(f, "      \"n\": %d,\n", d.n);
        std::fprintf(f, "      \"stage\": \"%s\",\n", JsonEscape(d.stageId).c_str());
        std::fprintf(f, "      \"api\": \"%s\",\n", JsonEscape(d.api).c_str());
        std::fprintf(f, "      \"prim\": \"%s\",\n", JsonEscape(d.primName).c_str());
        std::fprintf(f, "      \"primCount\": %u,\n", d.primCount);
        if (d.hasVertexCount) {
            std::fprintf(f, "      \"vertexCount\": %u,\n", d.vertexCount);
        } else {
            std::fprintf(f, "      \"vertexCount\": null,\n");
        }
        if (d.hasIndexCount) {
            std::fprintf(f, "      \"indexCount\": %u,\n", d.indexCount);
        } else {
            std::fprintf(f, "      \"indexCount\": null,\n");
        }
        if (d.hasFvf) {
            std::fprintf(f, "      \"fvf\": \"0x%08x\",\n", d.fvf);
        } else {
            std::fprintf(f, "      \"fvf\": null,\n");
        }

        const std::string srcBlendStr = FormatRenderStateJsonValue(19, d.rsSrcBlend);
        const std::string dstBlendStr = FormatRenderStateJsonValue(20, d.rsDestBlend);
        const std::string cullStr = FormatRenderStateJsonValue(22, d.rsCullMode);
        const std::string fillStr = FormatRenderStateJsonValue(8, d.rsFillMode);
        std::fprintf(
            f,
            "      \"state\": { \"ZENABLE\": %d, \"ZWRITEENABLE\": %d, \"ALPHABLENDENABLE\": %d, \"SRCBLEND\": %s, \"DESTBLEND\": %s, \"CULLMODE\": %s, \"FILLMODE\": %s, \"LIGHTING\": %d, \"FOGENABLE\": %d, \"ALPHATESTENABLE\": %d },\n",
            d.rsZEnable, d.rsZWriteEnable, d.rsAlphaBlendEnable, srcBlendStr.c_str(),
            dstBlendStr.c_str(), cullStr.c_str(), fillStr.c_str(), d.rsLighting, d.rsFogEnable,
            d.rsAlphaTestEnable);

        std::fprintf(f, "      \"stateDelta\": {");
        for (size_t j = 0; j < d.stateDeltaJson.size(); ++j) {
            std::fprintf(f, "%s \"%s\": %s", (j > 0) ? "," : "",
                         JsonEscape(d.stateDeltaJson[j].first).c_str(),
                         d.stateDeltaJson[j].second.c_str());
        }
        std::fprintf(f, " },\n");

        std::fprintf(f, "      \"textures\": [");
        for (size_t t = 0; t < d.textures.size(); ++t) {
            const DissectTextureEntry& te = d.textures[t];
            std::fprintf(
                f,
                "%s { \"stage\": %d, \"handle\": \"0x%08x\", \"width\": %u, \"height\": %u, \"format\": \"%s\", \"name\": null }",
                (t > 0) ? "," : "", te.stage,
                static_cast<unsigned int>(reinterpret_cast<uintptr_t>(te.handle)), te.width,
                te.height, JsonEscape(te.format).c_str());
        }
        std::fprintf(f, " ],\n");

        std::fprintf(f, "      \"transforms\": { \"world\": ");
        if (d.transforms.world >= 0) std::fprintf(f, "%d", d.transforms.world);
        else std::fprintf(f, "null");
        std::fprintf(f, ", \"view\": ");
        if (d.transforms.view >= 0) std::fprintf(f, "%d", d.transforms.view);
        else std::fprintf(f, "null");
        std::fprintf(f, ", \"projection\": ");
        if (d.transforms.projection >= 0) std::fprintf(f, "%d", d.transforms.projection);
        else std::fprintf(f, "null");
        std::fprintf(f, " },\n");

        std::fprintf(f, "      \"viewport\": [%d, %d, %d, %d, ", d.viewport.x, d.viewport.y,
                     d.viewport.w, d.viewport.h);
        writeFloat(d.viewport.minZ);
        std::fprintf(f, ", ");
        writeFloat(d.viewport.maxZ);
        std::fprintf(f, "],\n");

        std::fprintf(f, "      \"stack\": ");
        writeStackArray(d.stackAddrs, "      ");
        std::fprintf(f, ",\n");

        std::fprintf(f, "      \"thumb\": \"%s\",\n", JsonEscape(d.thumbRel).c_str());
        std::fprintf(f, "      \"mask\": \"%s\",\n", JsonEscape(d.maskRel).c_str());
        std::fprintf(f, "      \"changedPixels\": %llu,\n",
                     static_cast<unsigned long long>(d.changedPixels));
        if (d.hasBbox) {
            std::fprintf(f, "      \"bbox\": [%.4f, %.4f, %.4f, %.4f]\n", d.bbox[0], d.bbox[1],
                         d.bbox[2], d.bbox[3]);
        } else {
            std::fprintf(f, "      \"bbox\": null\n");
        }
        std::fprintf(f, "    }%s\n", (i + 1 < g_DissectDraws.size()) ? "," : "");
    }
    std::fprintf(f, "  ],\n");

    std::fprintf(f, "  \"events\": [\n");
    for (size_t i = 0; i < g_DissectEvents.size(); ++i) {
        const DissectEventRecord& ev = g_DissectEvents[i];
        std::fprintf(f, "    { \"afterDraw\": %d, \"type\": \"%s\"", ev.afterDraw,
                     JsonEscape(ev.type).c_str());
        if (ev.type == "clear") {
            std::fprintf(f, ", \"flags\": \"%s\", \"color\": \"%s\", \"z\": ",
                         JsonEscape(ev.flagsStr).c_str(), JsonEscape(ev.colorHex).c_str());
            writeFloat(ev.z);
            std::fprintf(f, ", \"stack\": ");
            writeStackArray(ev.stackAddrs, "    ");
        } else if (ev.type == "viewport") {
            std::fprintf(f, ", \"value\": [%d, %d, %d, %d, ", ev.viewport.x, ev.viewport.y,
                         ev.viewport.w, ev.viewport.h);
            writeFloat(ev.viewport.minZ);
            std::fprintf(f, ", ");
            writeFloat(ev.viewport.maxZ);
            std::fprintf(f, "]");
        } else if (ev.type == "render_target") {
            std::fprintf(f, ", \"value\": \"%s\"", JsonEscape(ev.renderTargetStr).c_str());
        }
        std::fprintf(f, " }%s\n", (i + 1 < g_DissectEvents.size()) ? "," : "");
    }
    std::fprintf(f, "  ],\n");

    std::fprintf(f, "  \"matrices\": [\n");
    for (size_t i = 0; i < g_DissectMatrices.size(); ++i) {
        std::fprintf(f, "    [");
        for (int k = 0; k < 16; ++k) {
            if (k > 0) std::fprintf(f, ",");
            writeFloat(g_DissectMatrices[i][k]);
        }
        std::fprintf(f, "]%s\n", (i + 1 < g_DissectMatrices.size()) ? "," : "");
    }
    std::fprintf(f, "  ]\n");
    std::fprintf(f, "}\n");
    std::fclose(f);
}

void FinalizeFrameDissect() {
    const ULONGLONG tStart = GetTickCount64();
    const int nDraws = static_cast<int>(g_DissectDraws.size());

    // Save final.png and ensure last draw has a candidate JPEG.
    IWICImagingFactory* factory = EnsureDissectWicFactory();
    const std::string finalPngPath = JoinPath(g_DissectBundleDir, "final.png");
    SaveBgraPngWicFast(factory, finalPngPath, g_DissectWidth, g_DissectHeight,
                       g_DissectPrevBgra.data(), true);
    SaveCandidateStageJpgIfNeeded(nDraws);

    ResolveAllDissectSymbols();
    const std::vector<DissectStageRecord> stages = BuildDissectStages();

    // Promote each stage's lastDraw temp JPEG to stages/sNN.jpg.
    EnsureParentDirectories(JoinPath(g_DissectBundleDir, "stages\\placeholder"));
    uint64_t stagesBytes = 0;
    for (const DissectStageRecord& st : stages) {
        char tmpLeaf[64];
        std::snprintf(tmpLeaf, sizeof(tmpLeaf), "d%04d.jpg", st.lastDraw);
        const std::string srcTmp = JoinPath(g_DissectTmpDir, tmpLeaf);
        const std::string dstStage = JoinPath(g_DissectBundleDir, st.imageRel);
        if (!CopyFileA(srcTmp.c_str(), dstStage.c_str(), FALSE)) {
            SaveBgraJpegWicFast(factory, dstStage, g_DissectWidth, g_DissectHeight,
                                g_DissectPrevBgra.data(), g_DissectBgrScratch,
                                kDissectStageJpegQuality);
        }
        stagesBytes += GetFileSizeBytes(dstStage);
    }
    RemoveDirectoryTree(g_DissectTmpDir);

    uint64_t thumbsBytes = 0;
    uint64_t masksBytes = 0;
    for (const DissectDrawRecord& d : g_DissectDraws) {
        thumbsBytes += GetFileSizeBytes(JoinPath(g_DissectBundleDir, d.thumbRel));
        masksBytes += GetFileSizeBytes(JoinPath(g_DissectBundleDir, d.maskRel));
    }
    const uint64_t finalBytes = GetFileSizeBytes(finalPngPath);

    const std::string jsonPath = JoinPath(g_DissectBundleDir, "frame.json");
    WriteDissectFrameJson(jsonPath, stages, false);
    const uint64_t jsonBytesEst = GetFileSizeBytes(jsonPath);

    bool hasVideo = false;
    uint64_t videoBytes = 0;
    if (g_DissectAssemblyVideo) {
        const uint64_t nonVideoBytes = finalBytes + stagesBytes + thumbsBytes + masksBytes + jsonBytesEst;
        const uint64_t targetTotal = 5500000ULL;
        const uint64_t availForVideo =
            (nonVideoBytes + 450000ULL < targetTotal) ? (targetTotal - nonVideoBytes) : 650000ULL;
        uint32_t dynBitrate = static_cast<uint32_t>((availForVideo * 8ULL) / 10ULL);
        dynBitrate = (std::max)(400000u, (std::min)(g_DissectVideoBitrate, dynBitrate));

        const std::string videoPath = JoinPath(g_DissectBundleDir, "assembly.mp4");
        hasVideo = GenerateAssemblyMp4(videoPath, stages, g_DissectVideoW, g_DissectVideoH,
                                       g_DissectVideoFps, dynBitrate);
        if (hasVideo) {
            videoBytes = GetFileSizeBytes(videoPath);
            WriteDissectFrameJson(jsonPath, stages, true);
        }
    }
    const uint64_t jsonBytes = GetFileSizeBytes(jsonPath);
    const uint64_t totalBytes =
        finalBytes + stagesBytes + thumbsBytes + masksBytes + videoBytes + jsonBytes;

    size_t totalFrames = 0;
    size_t resolvedFuncs = 0;
    size_t resolvedLines = 0;
    for (const DissectDrawRecord& d : g_DissectDraws) {
        for (uintptr_t a : d.stackAddrs) {
            ++totalFrames;
            const auto it = g_DissectSymCache.find(a);
            if (it != g_DissectSymCache.end()) {
                if (it->second.hasFunction) ++resolvedFuncs;
                if (it->second.hasLine) ++resolvedLines;
            }
        }
    }

    const ULONGLONG elapsedMs = GetTickCount64() - tStart;
    char logMsg[768];
    std::snprintf(
        logMsg, sizeof(logMsg),
        "\"event\":\"frame_dissect\",\"step\":%d,\"ok\":true,\"frame\":%d,\"width\":%u,\"height\":%u,\"thumb_width\":%u,\"thumb_height\":%u,\"draw_count\":%u,\"stage_count\":%u,\"event_count\":%u,\"matrix_count\":%u,\"stack_frames\":%u,\"resolved_funcs\":%u,\"resolved_lines\":%u,\"unique_addrs\":%u,\"final_bytes\":%llu,\"stages_bytes\":%llu,\"thumbs_bytes\":%llu,\"masks_bytes\":%llu,\"video_bytes\":%llu,\"json_bytes\":%llu,\"total_bytes\":%llu,\"elapsed_ms\":%llu",
        g_DissectStepOrder, g_DissectFrameIndex, g_DissectWidth, g_DissectHeight, g_DissectThumbW,
        g_DissectThumbH, static_cast<unsigned int>(g_DissectDraws.size()),
        static_cast<unsigned int>(stages.size()),
        static_cast<unsigned int>(g_DissectEvents.size()),
        static_cast<unsigned int>(g_DissectMatrices.size()),
        static_cast<unsigned int>(totalFrames), static_cast<unsigned int>(resolvedFuncs),
        static_cast<unsigned int>(resolvedLines),
        static_cast<unsigned int>(g_DissectSymCache.size()),
        static_cast<unsigned long long>(finalBytes),
        static_cast<unsigned long long>(stagesBytes),
        static_cast<unsigned long long>(thumbsBytes),
        static_cast<unsigned long long>(masksBytes),
        static_cast<unsigned long long>(videoBytes),
        static_cast<unsigned long long>(jsonBytes),
        static_cast<unsigned long long>(totalBytes),
        static_cast<unsigned long long>(elapsedMs));
    WriteLogLine(logMsg);
}

void ResetDissectFrameState() {
    g_DissectDraws.clear();
    g_DissectEvents.clear();
    g_DissectMatrices.clear();
    g_DissectSymCache.clear();
    g_DissectTmpSaved.clear();
    g_DissectHasPrevDrawState = false;
    g_DissectLastEventCountAtDraw = 0;
}

// ---------------------------------------------------------------------------
// Scenario step runner
// ---------------------------------------------------------------------------

const char* StepActionName(StepAction action) {
    switch (action) {
    case StepAction::Wait: return "wait";
    case StepAction::FillMode: return "fill_mode";
    case StepAction::Screenshot: return "screenshot";
    case StepAction::FrameDissect: return "frame_dissect";
    case StepAction::VideoStart: return "video_start";
    case StepAction::VideoStop: return "video_stop";
    case StepAction::KeyDown: return "key_down";
    case StepAction::KeyUp: return "key_up";
    case StepAction::KeyTap: return "key_tap";
    case StepAction::MouseDown: return "mouse_down";
    case StepAction::MouseUp: return "mouse_up";
    case StepAction::MouseClick: return "mouse_click";
    case StepAction::MouseMove: return "mouse_move";
    case StepAction::WaitEvent: return "wait_event";
    case StepAction::DumpControls: return "dump_controls";
    case StepAction::WaitControl: return "wait_control";
    case StepAction::TypeText: return "type_text";
    case StepAction::WaitState: return "wait_state";
    case StepAction::Quit: return "quit";
    }
    return "unknown";
}

// Ends the scenario at a failed step (on_failure = quit): logs `scenario_stopped` with the step
// and the reason, skips the remaining steps and closes the game.
void StopScenarioOnFailure(const ProbeStep& step, const char* reason) {
    char msg[640];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"scenario_stopped\",\"step\":%d,\"action\":\"%s\",\"reason\":\"%s\","
                  "\"control\":\"%s\",\"control_parent\":\"%s\",\"wait_for\":\"%s\",\"frame\":%d",
                  step.order, StepActionName(step.action), reason,
                  JsonEscape(step.controlName).c_str(), JsonEscape(step.controlParent).c_str(),
                  JsonEscape(step.eventName).c_str(), g_TotalFrames);
    WriteLogLine(msg);
    g_StepIndex = g_Config.steps.size();
    RequestCleanQuit("scenario_stopped");
}

// The holders of the key focus at a key step: `"command_focus"` (g_HUDCmdMode1Filter) and
// `"key_focus"` (g_KeyFocus) as class names, "" when not set, "?" when unknown.
std::string KeyFocusJson() {
    auto describe = [](void* const* global) -> std::string {
        if (global == nullptr) {
            return "?";
        }
        void* holder = nullptr;
        if (!ReadDwordsGuarded(global, reinterpret_cast<unsigned int*>(&holder), 1)) {
            return "?";
        }
        if (holder == nullptr) {
            return "";
        }
        char name[128];
        bool unused = false;
        return ReadRttiClassName(holder, name, sizeof(name), "", &unused) ? std::string(name) : std::string("?");
    };
    return ",\"command_focus\":\"" + JsonEscape(describe(g_GameState.commandFocus)) + "\",\"key_focus\":\"" +
           JsonEscape(describe(g_GameState.keyFocus)) + "\"";
}

// The time limit of a control lookup (mouse_click with a selector, wait_control) in seconds.
double ControlTimeout(const ProbeStep& step) {
    return step.hasTimeout ? step.timeout : kDefaultControlTimeout;
}

// Starts a lookup of the step's control: sub-phase 0 checks the hover at the direct or
// remembered point (after the move), sub-phase 10 runs the sweeps, sub-phase 12 handles a
// control that is not there.
void StartLookupAttempt(const ProbeStep& step, bool first) {
    const LookupStart start = BeginControlLookup(step, first);
    if (start == LookupStart::CheckPoint) {
        // The game picks the hover object on a mouse move only, so a repeated check at the point
        // the mouse is already at goes one pixel aside.
        if (g_Lookup.x == g_VirtMouseX && g_Lookup.y == g_VirtMouseY) {
            g_Lookup.x += g_Lookup.x + 1 < g_ClientWidth ? 1 : -1;
        }
        SetVirtualMousePosition(g_Lookup.x, g_Lookup.y, true);
        g_StepSubPhase = 0;
    } else {
        g_StepSubPhase = start == LookupStart::Sweeping ? 10 : 12;
    }
    g_StepFrames = 0;
}

// Times a step of order `order` was entered again through wait_control's retry_from.
std::map<int, int> g_StepRetryCounts;

// wait_state moved: the player's position when the step started.
bool g_StepHasStartPos = false;
float g_StepStartPos[3] = {};

// Resets the per-step state and marks the step that starts now in the trace.
void BeginCurrentStep() {
    g_StepTimerStarted = false;
    g_StepStartMs = 0;
    g_StepFrames = 0;
    g_StepSceneFrames = 0;
    g_StepPhaseInitialized = false;
    g_StepSubPhase = 0;
    if (g_StepIndex < g_Config.steps.size()) {
        const ProbeStep& step = g_Config.steps[g_StepIndex];
        WriteTraceLine("\"event\":\"step\",\"step\":" + std::to_string(step.order) +
                       ",\"action\":\"" + StepActionName(step.action) + "\"");
    }
}

// A prompt the scenario does not answer stops the run (`prompt_open` with the dialog's text,
// then scenario_stopped with reason prompt_open) once it has been open for kPromptHoldMs real
// milliseconds while a step runs that neither clicks nor waits for a control inside it. A step
// with retry_from is left alone: its retries answer prompts that come again.
constexpr ULONGLONG kPromptHoldMs = 5000;
constexpr int kPromptCheckFrames = 10;
ULONGLONG g_PromptSinceMs = 0;
int g_PromptCheckFrame = -kPromptCheckFrames;

bool StepTargetsPrompt(const ProbeStep& step, const std::vector<OpenPrompt>& prompts) {
    if (!step.hasSelector) {
        return false;
    }
    for (const char* promptName : kPromptNames) {
        if (step.controlParent == promptName || step.controlName == promptName) {
            return true;
        }
    }
    RegistryControl rc;
    if (FindRegistryControl(step, false, rc) != RegistryFind::Found) {
        return false;
    }
    for (const OpenPrompt& prompt : prompts) {
        int depth = 0;
        for (const void* walk = rc.info.object; walk != nullptr && depth < 32; walk = Win3DParentOf(walk), ++depth) {
            if (walk == prompt.object) {
                return true;
            }
        }
    }
    return false;
}

bool CheckPromptHold(const ProbeStep& step) {
    if (g_QuitPosted || g_ProbeRole == "server" || step.retryFrom >= 0 || step.action == StepAction::Quit) {
        g_PromptSinceMs = 0;
        return false;
    }
    if (g_TotalFrames - g_PromptCheckFrame < kPromptCheckFrames) {
        return false;
    }
    g_PromptCheckFrame = g_TotalFrames;
    ResolveWin3DAccess();
    const std::vector<OpenPrompt> prompts = g_Win3D.registryOk ? FindOpenPrompts() : std::vector<OpenPrompt>();
    if (prompts.empty() || StepTargetsPrompt(step, prompts)) {
        g_PromptSinceMs = 0;
        return false;
    }
    const ULONGLONG nowMs = GetTickCount64();
    if (g_PromptSinceMs == 0) {
        g_PromptSinceMs = nowMs;
        return false;
    }
    if (nowMs - g_PromptSinceMs < kPromptHoldMs) {
        return false;
    }
    StopScenarioOnFailure(step, "prompt_open");
    return true;
}

void AdvanceScenarioPreSwap(void* pipeline) {
    if (!g_Config.valid) {
        return;
    }

    const ULONGLONG now = ProbeClockMs();
    if (g_StepIndex < g_Config.steps.size() && CheckPromptHold(g_Config.steps[g_StepIndex])) {
        return;
    }

    while (g_StepIndex < g_Config.steps.size()) {
        const ProbeStep& step = g_Config.steps[g_StepIndex];

        if (step.action == StepAction::Wait) {
            if (g_SceneFrames < step.minSceneFrames) {
                return;
            }
            if (!g_StepTimerStarted) {
                g_StepTimerStarted = true;
                g_StepStartMs = now;
                g_StepFrames = 0;
                g_StepSceneFrames = 0;
                char msg[256];
                std::snprintf(msg, sizeof(msg),
                              "\"event\":\"wait_started\",\"step\":%d,\"frames\":%d,\"scene_frames\":%d",
                              step.order, g_TotalFrames, g_SceneFrames);
                WriteLogLine(msg);
            }
            const double waitedSec = static_cast<double>(now - g_StepStartMs) / 1000.0;
            if (waitedSec < step.seconds || g_StepFrames < step.frames ||
                g_StepSceneFrames < step.sceneFrames) {
                return;
            }
            char msg[256];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"wait_done\",\"step\":%d,\"waited_s\":%.3f,\"step_frames\":%d,\"step_scene_frames\":%d",
                          step.order, waitedSec, g_StepFrames, g_StepSceneFrames);
            WriteLogLine(msg);
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (g_NullRenderDevice &&
            (step.action == StepAction::Screenshot || step.action == StepAction::FrameDissect ||
             step.action == StepAction::VideoStart)) {
            const char* eventName = step.action == StepAction::Screenshot     ? "screenshot"
                                    : step.action == StepAction::FrameDissect ? "frame_dissect"
                                                                               : "video_start";
            const std::string msg =
                std::string("\"event\":\"") + eventName + "\",\"step\":" + std::to_string(step.order) +
                ",\"path\":\"" + JsonEscape(ResolveOutputPath(step.path)) +
                "\",\"ok\":false,\"error\":\"no_display_adapter\",\"detail\":\"" +
                kNoDisplayAdapterDetail + "\",\"frame\":" + std::to_string(g_TotalFrames);
            WriteLogLine(msg);
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::Screenshot) {
            const std::string resolved = ResolveOutputPath(step.path);
            const CaptureStats stats = CaptureScreenshot(pipeline, resolved);
            char msg[1024];
            std::snprintf(
                msg, sizeof(msg),
                "\"event\":\"screenshot\",\"step\":%d,\"path\":\"%s\",\"ok\":%s,\"width\":%u,\"height\":%u,\"pf_id\":%u,\"fill_mode\":\"%s\",\"frame\":%d,\"scene_frame\":%d,\"non_black_pixels\":%llu,\"total_pixels\":%llu,\"mean_luma\":%.2f,\"lock_gr\":%ld,\"wic_hr\":%ld",
                step.order, JsonEscape(resolved).c_str(), stats.ok ? "true" : "false", stats.width,
                stats.height, stats.pfId,
                g_CurrentFillMode == kD3dFillWireframe ? "wireframe" : "solid", g_TotalFrames,
                g_SceneFrames, static_cast<unsigned long long>(stats.nonBlackPixels),
                static_cast<unsigned long long>(stats.totalPixels), stats.meanLuma, stats.lockResult,
                stats.wicHr);
            WriteLogLine(msg);
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::FrameDissect) {
            if (g_DissectCompletedThisStep) {
                g_DissectCompletedThisStep = false;
                ++g_StepIndex;
                BeginCurrentStep();
                continue;
            }
            if (!g_DissectArmed) {
                const std::string bundleDir =
                    (step.path.empty() || step.path == ".")
                        ? ResolveOutputPath("")
                        : ResolveOutputPath(step.path);
                g_DissectBundleDir = bundleDir;
                while (!g_DissectBundleDir.empty() &&
                       (g_DissectBundleDir.back() == '\\' || g_DissectBundleDir.back() == '/')) {
                    g_DissectBundleDir.pop_back();
                }
                g_DissectTmpDir = JoinPath(g_DissectBundleDir, "_tmp_stages");
                // Clean any stale capture subdirectories/files so orphan files never linger across runs.
                RemoveDirectoryTree(JoinPath(g_DissectBundleDir, "stages"));
                RemoveDirectoryTree(JoinPath(g_DissectBundleDir, "thumbs"));
                RemoveDirectoryTree(JoinPath(g_DissectBundleDir, "masks"));
                RemoveDirectoryTree(g_DissectTmpDir);
                DeleteFileA(JoinPath(g_DissectBundleDir, "final.png").c_str());
                DeleteFileA(JoinPath(g_DissectBundleDir, "assembly.mp4").c_str());
                DeleteFileA(JoinPath(g_DissectBundleDir, "frame.json").c_str());

                g_DissectStepOrder = step.order;
                g_DissectThumbW = (step.thumbWidth > 0) ? step.thumbWidth : 384;
                g_DissectThumbH = (step.thumbHeight > 0) ? step.thumbHeight : 216;
                if (g_ClientWidth > 0 && g_ClientHeight > 0 && step.thumbWidth == 384 &&
                    step.thumbHeight == 216) {
                    const uint32_t aspectH =
                        static_cast<uint32_t>(std::lround(384.0 * g_ClientHeight / g_ClientWidth));
                    g_DissectThumbH = (std::max)(64u, aspectH & ~1u);
                }
                g_DissectThumbQuality = step.thumbQuality;
                g_DissectAssemblyVideo = step.assemblyVideo;
                g_DissectVideoW = step.videoWidth ? step.videoWidth : g_Config.videoWidth;
                g_DissectVideoH = step.videoHeight ? step.videoHeight : g_Config.videoHeight;
                g_DissectVideoFps = step.videoFps ? step.videoFps : g_Config.videoFps;
                g_DissectVideoBitrate =
                    step.videoBitrate ? step.videoBitrate : 1000000u;
                g_DissectArmed = true;
                WriteLogLine("\"event\":\"frame_dissect_armed\"");
            }
            return;
        }

        if (step.action == StepAction::FillMode) {
            g_CurrentFillMode = step.fillMode;
            if (g_OrigSetRenderState) {
                g_OrigSetRenderState(pipeline, kD3dRsFillMode, g_CurrentFillMode);
            }
            char msg[256];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"fill_mode\",\"step\":%d,\"mode\":\"%s\",\"frame\":%d,\"scene_frame\":%d",
                          step.order, step.fillModeName.c_str(), g_TotalFrames, g_SceneFrames);
            WriteLogLine(msg);
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::VideoStart) {
            const std::string resolved = ResolveOutputPath(step.path);
            const uint32_t vw = step.videoWidth ? step.videoWidth : g_Config.videoWidth;
            const uint32_t vh = step.videoHeight ? step.videoHeight : g_Config.videoHeight;
            const uint32_t vfps = step.videoFps ? step.videoFps : g_Config.videoFps;
            const uint32_t vbr = step.videoBitrate ? step.videoBitrate : g_Config.videoBitrate;
            StartVideoCapture(resolved, vw, vh, vfps, vbr, step.order);
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::VideoStop) {
            StopVideoCaptureIfActive("step", step.order);
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::KeyDown) {
            ApplyKeyComboList(step.keys, true);
            char msg[320];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"key_down\",\"step\":%d,\"key\":\"%s\",\"count\":%u,\"frame\":%d",
                          step.order, JsonEscape(step.keySpec).c_str(),
                          static_cast<unsigned int>(step.keys.size()), g_TotalFrames);
            WriteLogLine(msg + KeyFocusJson());
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::KeyUp) {
            ApplyKeyComboList(step.keys, false);
            char msg[320];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"key_up\",\"step\":%d,\"key\":\"%s\",\"count\":%u,\"frame\":%d",
                          step.order, JsonEscape(step.keySpec).c_str(),
                          static_cast<unsigned int>(step.keys.size()), g_TotalFrames);
            WriteLogLine(msg + KeyFocusJson());
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::KeyTap) {
            if (!g_StepTimerStarted) {
                g_StepTimerStarted = true;
                g_StepStartMs = now;
                g_StepFrames = 0;
                g_StepSceneFrames = 0;
                ApplyKeyComboList(step.keys, true);
            }
            const int needFrames = (step.frames > 0) ? step.frames : 2;
            const double waitedSec = static_cast<double>(now - g_StepStartMs) / 1000.0;
            if (g_StepFrames < needFrames || waitedSec < step.seconds) {
                return;
            }
            ApplyKeyComboList(step.keys, false);
            char msg[320];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"key_tap\",\"step\":%d,\"key\":\"%s\",\"frames\":%d,\"frame\":%d",
                          step.order, JsonEscape(step.keySpec).c_str(), g_StepFrames, g_TotalFrames);
            WriteLogLine(msg + KeyFocusJson());
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        // type_text posts one WM_CHAR per character to the game window, as TranslateMessage does
        // for a key press; the game's message pump hands it to the focused control as a
        // character event. The sub-phase counts the characters posted, one every char_frames
        // frames; the step ends two frames after the last one.
        if (step.action == StepAction::TypeText) {
            if (!g_StepTimerStarted) {
                g_StepTimerStarted = true;
                g_StepStartMs = now;
                g_StepFrames = 0;
                g_StepSceneFrames = 0;
            }
            const int posted = g_StepSubPhase;
            if (posted < static_cast<int>(step.text.size())) {
                if (g_StepFrames >= posted * step.charFrames) {
                    PostTypedCharacter(static_cast<unsigned char>(step.text[static_cast<size_t>(posted)]));
                    ++g_StepSubPhase;
                }
                return;
            }
            if (g_StepFrames < posted * step.charFrames + 2) {
                return;
            }
            char msg[320];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"type_text\",\"step\":%d,\"text\":\"%s\",\"chars\":%d,\"frame\":%d",
                          step.order, JsonEscape(step.text).c_str(), posted, g_TotalFrames);
            WriteLogLine(msg);
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::MouseDown) {
            if (step.hasTo) {
                int px = g_VirtMouseX;
                int py = g_VirtMouseY;
                ResolveStepPoint(step.toX, step.toY, step.coordMode, px, py);
                SetVirtualMousePosition(px, py, true);
            }
            SetVirtualMouseButton(step.mouseButton, true);
            char msg[256];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"mouse_down\",\"step\":%d,\"button\":%d,\"x\":%d,\"y\":%d,\"frame\":%d",
                          step.order, step.mouseButton, g_VirtMouseX, g_VirtMouseY, g_TotalFrames);
            WriteLogLine(msg);
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::MouseUp) {
            SetVirtualMouseButton(step.mouseButton, false);
            char msg[256];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"mouse_up\",\"step\":%d,\"button\":%d,\"frame\":%d",
                          step.order, step.mouseButton, g_TotalFrames);
            WriteLogLine(msg);
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::MouseClick) {
            if (!g_StepPhaseInitialized) {
                g_StepPhaseInitialized = true;
                g_StepTimerStarted = true;
                g_StepStartMs = now;
                g_StepFrames = 0;
                g_Lookup.startFrame = g_TotalFrames;
                g_Lookup.startRealMs = GetTickCount64();
                if (step.hasSelector) {
                    // The control's point comes from the registry or a remembered click (hover
                    // checked in sub-phase 0) or from sweeps (sub-phase 10); a lookup without a
                    // match is repeated after a pause (sub-phases 12 and 11) until the step's
                    // time limit.
                    StartLookupAttempt(step, true);
                } else if (step.hasTo) {
                    int px = g_VirtMouseX;
                    int py = g_VirtMouseY;
                    ResolveStepPoint(step.toX, step.toY, step.coordMode, px, py);
                    SetVirtualMousePosition(px, py, true);
                    g_StepSubPhase = 0;  // wait 2 frames so hover/ray updates before press
                } else {
                    SetVirtualMouseButton(step.mouseButton, true);
                    g_StepSubPhase = 1;
                    g_StepFrames = 0;
                }
            }
            // Sub-phase 11: the pause before the next lookup of a control not found.
            if (g_StepSubPhase == 11) {
                if (g_StepFrames < kLookupRetryFrames) {
                    return;
                }
                StartLookupAttempt(step, false);
                if (g_StepSubPhase != 12) {
                    return;
                }
            }
            if (g_StepSubPhase == 10) {
                if (!AdvanceHoverSweep()) {
                    return;
                }
                const LookupResult found = ContinueControlLookup(step);
                if (found == LookupResult::Sweeping) {
                    return;
                }
                if (found == LookupResult::Point) {
                    // A sweep ends with the mouse on the point and the hover read there: the
                    // press follows at once.
                    g_StepSubPhase = 0;
                    g_StepFrames = 2;
                } else {
                    g_StepSubPhase = 12;
                }
            }
            // Sub-phase 12: nothing found. The lookup is repeated until the time limit; then
            // control_not_found fails the run, and with on_failure = quit the scenario ends here,
            // otherwise the click is skipped.
            if (g_StepSubPhase == 12) {
                const double waitedSec = static_cast<double>(now - g_StepStartMs) / 1000.0;
                if (waitedSec < ControlTimeout(step)) {
                    g_StepSubPhase = 11;
                    g_StepFrames = 0;
                    return;
                }
                LogControlNotFound(step, waitedSec, g_Lookup.attempt);
                if (g_Config.quitOnFailure) {
                    StopScenarioOnFailure(step, "control_not_found");
                    return;
                }
                ++g_StepIndex;
                BeginCurrentStep();
                continue;
            }
            if (g_StepSubPhase == 0) {
                if (g_StepFrames < 2) {
                    return;
                }
                const CheckResult check = step.hasSelector ? ConfirmControlLookup(step) : CheckResult::Press;
                if (check != CheckResult::Press) {
                    g_StepSubPhase = check == CheckResult::Sweeping ? 10 : 11;
                    g_StepFrames = 0;
                    return;
                }
                SetVirtualMousePosition(g_VirtMouseX, g_VirtMouseY, false);
                SetVirtualMouseButton(step.mouseButton, true);
                g_StepSubPhase = 1;
                g_StepFrames = 0;
                return;
            }
            const int holdFrames = (step.frames > 0) ? step.frames : 2;
            if (g_StepFrames < holdFrames) {
                return;
            }
            SetVirtualMouseButton(step.mouseButton, false);
            char msg[320];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"mouse_click\",\"step\":%d,\"button\":%d,\"x\":%d,\"y\":%d,\"frame\":%d,"
                          "\"step_frames\":%d,\"step_ms\":%llu,\"lookups\":%d",
                          step.order, step.mouseButton, g_VirtMouseX, g_VirtMouseY, g_TotalFrames,
                          g_TotalFrames - g_Lookup.startFrame, GetTickCount64() - g_Lookup.startRealMs,
                          step.hasSelector ? g_Lookup.attempt : 0);
            WriteLogLine(msg);
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::MouseMove) {
            int tx = g_VirtMouseX;
            int ty = g_VirtMouseY;
            ResolveStepPoint(step.toX, step.toY, step.coordMode, tx, ty);

            if (!g_StepPhaseInitialized) {
                g_StepPhaseInitialized = true;
                g_StepTimerStarted = true;
                g_StepStartMs = now;
                g_StepFrames = 0;
                g_StepSceneFrames = 0;
                if (step.hasFrom) {
                    ResolveStepPoint(step.fromX, step.fromY, step.coordMode, g_StepStartMouseX,
                                     g_StepStartMouseY);
                    SetVirtualMousePosition(g_StepStartMouseX, g_StepStartMouseY, true);
                } else {
                    g_StepStartMouseX = g_VirtMouseX;
                    g_StepStartMouseY = g_VirtMouseY;
                }
                char msg[256];
                std::snprintf(msg, sizeof(msg),
                              "\"event\":\"mouse_move_start\",\"step\":%d,\"from\":[%d,%d],\"to\":[%d,%d],\"seconds\":%.2f,\"frames\":%d",
                              step.order, g_StepStartMouseX, g_StepStartMouseY, tx, ty,
                              step.seconds, step.frames);
                WriteLogLine(msg);
            }

            const int minFrames = (step.frames > 0) ? step.frames : 1;
            const double waitedSec = static_cast<double>(now - g_StepStartMs) / 1000.0;
            double t = 1.0;
            if (step.seconds > 0.0) {
                const double timeFrac = waitedSec / step.seconds;
                const double frameFrac =
                    (step.frames > 0) ? static_cast<double>(g_StepFrames) / minFrames : 1.0;
                t = (std::min)(timeFrac, frameFrac);
            } else if (minFrames > 0) {
                t = static_cast<double>(g_StepFrames) / static_cast<double>(minFrames);
            }
            t = (std::max)(0.0, (std::min)(1.0, t));
            const double u =
                (step.curve == MoveCurve::Smoothstep) ? (t * t * (3.0 - 2.0 * t)) : t;

            const int curX = static_cast<int>(
                std::lround(g_StepStartMouseX + (tx - g_StepStartMouseX) * u));
            const int curY = static_cast<int>(
                std::lround(g_StepStartMouseY + (ty - g_StepStartMouseY) * u));
            const bool done = (waitedSec >= step.seconds) && (g_StepFrames >= minFrames);
            SetVirtualMousePosition(curX, curY, done);

            if (!done) {
                return;
            }
            char msg[256];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"mouse_move_done\",\"step\":%d,\"x\":%d,\"y\":%d,\"waited_s\":%.3f,\"step_frames\":%d",
                          step.order, g_VirtMouseX, g_VirtMouseY, waitedSec, g_StepFrames);
            WriteLogLine(msg);
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::WaitEvent) {
            if (!g_StepTimerStarted) {
                g_StepTimerStarted = true;
                g_StepStartMs = now;
                g_StepFrames = 0;
                g_StepSceneFrames = 0;
                char msg[320];
                std::snprintf(msg, sizeof(msg),
                              "\"event\":\"wait_event_started\",\"step\":%d,\"wait_for\":\"%s\",\"count\":%d,\"timeout\":%.1f,\"seen\":%d",
                              step.order, JsonEscape(step.eventName).c_str(), step.eventCount,
                              step.timeout, GetGameEventCount(step.eventName));
                WriteLogLine(msg);
            }
            const double waitedSec = static_cast<double>(now - g_StepStartMs) / 1000.0;
            const int seen = GetGameEventCount(step.eventName);
            const bool reached = seen >= step.eventCount;
            if (!reached && waitedSec < step.timeout) {
                return;
            }
            // A timeout fails the run (wait_event_timeout); with on_failure = quit the scenario
            // ends here, otherwise the remaining steps still run. With on_timeout = continue it
            // ends the step (wait_event_elapsed).
            char msg[320];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"%s\",\"step\":%d,\"wait_for\":\"%s\",\"count\":%d,\"seen\":%d,\"waited_s\":%.3f,\"frame\":%d",
                          reached ? "wait_event_done" : step.timeoutContinues ? "wait_event_elapsed" : "wait_event_timeout",
                          step.order,
                          JsonEscape(step.eventName).c_str(), step.eventCount, seen, waitedSec,
                          g_TotalFrames);
            WriteLogLine(msg);
            if (!reached && !step.timeoutContinues && g_Config.quitOnFailure) {
                StopScenarioOnFailure(step, "wait_event_timeout");
                return;
            }
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        // wait_state: until every condition of the step holds (animation = none, the player's
        // speed, position, distance flown), checked every frame; a timeout fails the run as
        // wait_event_timeout does.
        if (step.action == StepAction::WaitState) {
            float pos[3] = {};
            double speed = 0.0;
            const bool needShip = step.speedBelow >= 0.0 || step.speedAbove >= 0.0 || step.hasNear || step.moved >= 0.0;
            const bool haveShip = needShip && ReadPlayerMotion(pos, speed);
            if (!g_StepTimerStarted) {
                g_StepTimerStarted = true;
                g_StepStartMs = now;
                g_StepFrames = 0;
                g_StepHasStartPos = haveShip;
                std::memcpy(g_StepStartPos, pos, sizeof(pos));
                WriteLogLine("\"event\":\"wait_state_started\",\"step\":" + std::to_string(step.order) +
                             ",\"timeout\":" + std::to_string(step.timeout) + ",\"frame\":" + std::to_string(g_TotalFrames));
            }
            if (needShip && haveShip && !g_StepHasStartPos) {
                g_StepHasStartPos = true;
                std::memcpy(g_StepStartPos, pos, sizeof(pos));
            }
            double distance = -1.0;
            double moved = -1.0;
            if (haveShip && step.hasNear) {
                const double dx = pos[0] - step.nearPoint[0];
                const double dy = pos[1] - step.nearPoint[1];
                const double dz = pos[2] - step.nearPoint[2];
                distance = std::sqrt(dx * dx + dy * dy + dz * dz);
            }
            if (haveShip && g_StepHasStartPos) {
                const double dx = pos[0] - g_StepStartPos[0];
                const double dy = pos[1] - g_StepStartPos[1];
                const double dz = pos[2] - g_StepStartPos[2];
                moved = std::sqrt(dx * dx + dy * dy + dz * dz);
            }
            const bool animationOk = !step.waitNoAnimation ||
                                     (!AnimationBusy(g_Animation) &&
                                      g_TotalFrames - g_AnimationBusyFrame >= kAnimationQuietFrames);
            bool npcMuted = false;
            const bool npcKnown = step.waitNpcUnmuted && ReadNpcCommMuted(npcMuted);
            const bool npcOk = !step.waitNpcUnmuted || (npcKnown && !npcMuted);
            const bool shipOk = !needShip ||
                                (haveShip && (step.speedBelow < 0.0 || speed < step.speedBelow) &&
                                 (step.speedAbove < 0.0 || speed > step.speedAbove) &&
                                 (!step.hasNear || distance <= step.nearPoint[3]) &&
                                 (step.moved < 0.0 || moved >= step.moved));
            const bool hudOk = !step.waitHudPickFree || g_HudPick != HudPick::Blocked;
            bool hasTarget = false;
            const bool targetKnown = step.waitTarget >= 0 && ReadClientShipTarget(hasTarget);
            const bool targetOk = step.waitTarget < 0 || (targetKnown && hasTarget == (step.waitTarget == 1));
            const bool reached = animationOk && shipOk && hudOk && targetOk && npcOk;
            const double waitedSec = static_cast<double>(now - g_StepStartMs) / 1000.0;
            if (!reached && waitedSec < step.timeout) {
                return;
            }
            char msg[512];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"%s\",\"step\":%d,\"waited_s\":%.3f,\"speed\":%.1f,\"distance\":%.0f,\"moved\":%.0f,"
                          "\"letterboxed\":%d,\"camera_moving\":%s,\"fading\":%s,\"ship\":%s,\"hud_pick\":\"%s\",\"target\":\"%s\","
                          "\"npc_comm\":\"%s\",\"frame\":%d",
                          reached ? "wait_state_done" : step.timeoutContinues ? "wait_state_elapsed" : "wait_state_timeout",
                          step.order, waitedSec, speed, distance,
                          moved, g_Animation.letterboxed, g_Animation.cameraMoving ? "true" : "false",
                          g_Animation.fading ? "true" : "false",
                          haveShip ? "true" : "false",
                          g_HudPick == HudPick::Free ? "free" : g_HudPick == HudPick::Blocked ? "blocked" : "unknown",
                          !targetKnown ? "-" : hasTarget ? "set" : "none",
                          !npcKnown ? "-" : npcMuted ? "muted" : "unmuted", g_TotalFrames);
            WriteLogLine(msg);
            if (!reached && !step.timeoutContinues && g_Config.quitOnFailure) {
                StopScenarioOnFailure(step, "wait_state_timeout");
                return;
            }
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        // wait_control: until the selected control is there (state = present: in the registry,
        // active and visible with every ancestor visible) or not (absent), the registry read
        // every frame. Without registry access lookups as mouse_click's (without the press)
        // decide, one after the other. After the time limit the step goes back to step
        // retry_from, at most `retries` times; then wait_control_timeout fails the run as
        // wait_event_timeout does.
        if (step.action == StepAction::WaitControl) {
            if (!g_StepPhaseInitialized) {
                g_StepPhaseInitialized = true;
                g_StepTimerStarted = true;
                g_StepStartMs = now;
                g_Lookup = ControlLookup();
                ResolveGameCursor();
                ResolveWin3DAccess();
                g_StepSubPhase = g_Win3D.registryOk ? 20 : 0;
                if (!g_Win3D.registryOk) {
                    StartLookupAttempt(step, true);
                }
            }
            bool present = false;
            if (g_StepSubPhase == 20) {
                RegistryControl rc;
                present = FindRegistryControl(step, false, rc) == RegistryFind::Found;
                ++g_Lookup.attempt;
            } else if (g_StepSubPhase == 11) {
                if (g_StepFrames >= kLookupRetryFrames) {
                    StartLookupAttempt(step, false);
                }
                return;
            } else if (g_StepSubPhase == 12) {
                present = false;
            } else if (g_StepSubPhase == 0) {
                if (g_StepFrames < 2) {
                    return;
                }
                const CheckResult check = ConfirmControlLookup(step);
                if (check != CheckResult::Press) {
                    g_StepSubPhase = check == CheckResult::Sweeping ? 10 : 11;
                    g_StepFrames = 0;
                    return;
                }
                present = true;
            } else {
                if (!AdvanceHoverSweep()) {
                    return;
                }
                const LookupResult found = ContinueControlLookup(step);
                if (found == LookupResult::Sweeping) {
                    return;
                }
                present = found == LookupResult::Point;
            }
            const double waitedSec = static_cast<double>(now - g_StepStartMs) / 1000.0;
            const bool done = present != step.expectAbsent;
            if (!done && waitedSec < ControlTimeout(step)) {
                // The registry is read again on the next frame; a lookup follows after a pause.
                if (g_StepSubPhase != 20) {
                    g_StepSubPhase = 11;
                    g_StepFrames = 0;
                }
                return;
            }
            // A miss that goes back to retry_from is logged as wait_control_missed.
            const bool retrying =
                !done && step.retryFrom >= 0 && g_StepRetryCounts[step.order] < step.retries;
            if (retrying) {
                ++g_StepRetryCounts[step.order];
            }
            char msg[480];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"%s\",\"step\":%d,\"state\":\"%s\",\"control\":\"%s\",\"control_parent\":\"%s\","
                          "\"waited_s\":%.3f,\"lookups\":%d,\"retries\":%d,\"frame\":%d",
                          done ? "wait_control_done" : (retrying ? "wait_control_missed" : "wait_control_timeout"),
                          step.order, step.expectAbsent ? "absent" : "present",
                          JsonEscape(step.controlName).c_str(), JsonEscape(step.controlParent).c_str(), waitedSec,
                          g_Lookup.attempt, g_StepRetryCounts[step.order], g_TotalFrames);
            WriteLogLine(msg);
            if (retrying) {
                for (size_t i = 0; i < g_Config.steps.size(); ++i) {
                    if (g_Config.steps[i].order == step.retryFrom) {
                        g_StepIndex = i;
                    }
                }
                BeginCurrentStep();
                continue;
            }
            if (!done && g_Config.quitOnFailure) {
                StopScenarioOnFailure(step, "wait_control_timeout");
                return;
            }
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        // dump_controls: the registry's shown objects; without registry access a sweep.
        if (step.action == StepAction::DumpControls) {
            if (!g_StepPhaseInitialized) {
                g_StepPhaseInitialized = true;
                ResolveGameCursor();
                ResolveWin3DAccess();
                std::vector<RegistryControl> controls;
                if (CollectRegistryControls(controls)) {
                    DumpRegistryControls(step.order, controls);
                    ++g_StepIndex;
                    BeginCurrentStep();
                    continue;
                }
                StartHoverSweep(step);
            }
            if (!AdvanceHoverSweep()) {
                return;
            }
            DumpSweptControls(step.order);
            ++g_StepIndex;
            BeginCurrentStep();
            continue;
        }

        if (step.action == StepAction::Quit) {
            RequestCleanQuit("scenario_complete");
            ++g_StepIndex;
            return;
        }
    }
}

// ---------------------------------------------------------------------------
// IRenderPipeline, IRPDraw, and IRPVertexBuffer vtable hooks
// ---------------------------------------------------------------------------

void InstallSubInterfaceVtableHooks(void* pipelineInstance);

Genresult __stdcall HookCreateBuffers(void* self, HWND hwnd, const RenderModeBlob* mode,
                                      RenderModeBlob* outMode) {
    g_PipelineSelf = self;
    if (hwnd) {
        g_Hwnd = hwnd;
    }
    const RenderModeBlob* preMode = mode ? mode : outMode;
    if (preMode && preMode->width > 0 && preMode->height > 0) {
        g_ClientWidth = preMode->width;
        g_ClientHeight = preMode->height;
    }
    EnterCriticalSection(&g_InputLock);
    g_VirtMouseX = g_ClientWidth / 2;
    g_VirtMouseY = g_ClientHeight / 2;
    LeaveCriticalSection(&g_InputLock);

    InstallVirtualInputHooks();
    EnsureWindowSubclassAndFocus(false);
    EnsureWatchdogStarted();

    const Genresult gr = g_OrigCreateBuffers(self, hwnd, mode, outMode);
    if (gr >= 0) {
        InstallSubInterfaceVtableHooks(self);
    }
    g_SelectedVb = nullptr;
    g_SelectedVbFvf = 0;
    g_EverSetWorld = false;
    g_EverSetView = false;
    g_EverSetProjection = false;
    g_DissectTexCache.clear();

    const RenderModeBlob* active = outMode ? outMode : mode;
    if (active && active->width > 0 && active->height > 0) {
        g_ClientWidth = active->width;
        g_ClientHeight = active->height;
        EnterCriticalSection(&g_InputLock);
        g_VirtMouseX = g_ClientWidth / 2;
        g_VirtMouseY = g_ClientHeight / 2;
        LeaveCriticalSection(&g_InputLock);
    }

    char msg[256];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"create_buffers\",\"gr\":%ld,\"width\":%d,\"height\":%d,\"bpp\":%d,\"fullscreen\":%d",
                  gr, active ? active->width : 0, active ? active->height : 0,
                  active ? active->colorBpp : 0, active ? static_cast<int>(active->fullscreen) : 0);
    WriteLogLine(msg);
    return gr;
}

Genresult __stdcall HookDestroyGpuResources(void* self) {
    g_SelectedVb = nullptr;
    g_SelectedVbFvf = 0;
    g_DissectTexCache.clear();
    return g_OrigDestroyGpuResources(self);
}

Genresult __stdcall HookClearBuffers(void* self, unsigned long flags, const void* rects) {
    const Genresult gr = g_OrigClearBuffers(self, flags, rects);
    if (!g_DissectActive || gr < 0) {
        return gr;
    }

    DissectEventRecord ev;
    ev.afterDraw = static_cast<int>(g_DissectDraws.size());
    ev.type = "clear";
    std::string fstr;
    if (flags & 1ul) fstr += "TARGET";
    if (flags & 2ul) {
        if (!fstr.empty()) fstr += "|";
        fstr += "ZBUFFER";
    }
    if (flags & 4ul) {
        if (!fstr.empty()) fstr += "|";
        fstr += "STENCIL";
    }
    ev.flagsStr = fstr.empty() ? "NONE" : fstr;

    int rawColor = 0;
    int rawZBits = 0x3F800000;
    if (g_OrigGetPipelineState) {
        g_OrigGetPipelineState(self, 8, &rawColor);
        g_OrigGetPipelineState(self, 9, &rawZBits);
    }
    const unsigned int uc = static_cast<unsigned int>(rawColor);
    char cbuf[16];
    std::snprintf(cbuf, sizeof(cbuf), "#%02x%02x%02x", (uc >> 16) & 0xFFu, (uc >> 8) & 0xFFu,
                  uc & 0xFFu);
    ev.colorHex = cbuf;
    std::memcpy(&ev.z, &rawZBits, sizeof(float));
    CaptureFilteredStack(ev.stackAddrs);
    g_DissectEvents.push_back(std::move(ev));

    if ((flags & 1ul) != 0 && g_DissectCurRenderTarget == nullptr) {
        uint32_t w = 0, h = 0, pfId = 0;
        std::vector<uint8_t> clearedBgra;
        if (LockBackBufferToBgra(self, w, h, pfId, clearedBgra) &&
            w == g_DissectWidth && h == g_DissectHeight) {
            g_DissectPrevBgra.swap(clearedBgra);
        }
    }
    return gr;
}

Genresult __stdcall HookSetViewportRect(void* self, int x, int y, int w, int h) {
    const Genresult gr = g_OrigSetViewportRect(self, x, y, w, h);
    if (!g_DissectActive || gr < 0) {
        return gr;
    }
    const DissectViewport newVp = ReadViewportFromPipeline(self);
    if (newVp != g_DissectCurViewport) {
        g_DissectCurViewport = newVp;
        DissectEventRecord ev;
        ev.afterDraw = static_cast<int>(g_DissectDraws.size());
        ev.type = "viewport";
        ev.viewport = newVp;
        g_DissectEvents.push_back(std::move(ev));
    }
    return gr;
}

Genresult __stdcall HookSetDepthRange(void* self, float minZ, float maxZ) {
    const Genresult gr = g_OrigSetDepthRange(self, minZ, maxZ);
    if (!g_DissectActive || gr < 0) {
        return gr;
    }
    const DissectViewport newVp = ReadViewportFromPipeline(self);
    if (newVp != g_DissectCurViewport) {
        g_DissectCurViewport = newVp;
        DissectEventRecord ev;
        ev.afterDraw = static_cast<int>(g_DissectDraws.size());
        ev.type = "viewport";
        ev.viewport = newVp;
        g_DissectEvents.push_back(std::move(ev));
    }
    return gr;
}

Genresult __stdcall HookSetWorld(void* self, const RpTransform12* m12) {
    g_EverSetWorld = true;
    return g_OrigSetWorld(self, m12);
}

Genresult __stdcall HookSetView(void* self, const RpTransform12* m12) {
    g_EverSetView = true;
    return g_OrigSetView(self, m12);
}

Genresult __stdcall HookSetModelview(void* self, const RpTransform12* m12) {
    g_EverSetWorld = true;
    g_EverSetView = true;
    return g_OrigSetModelview(self, m12);
}

Genresult __stdcall HookSetProjection(void* self, const float* m16) {
    g_EverSetProjection = true;
    return g_OrigSetProjection(self, m16);
}

Genresult __stdcall HookSetLookat(void* self, float eyeX, float eyeY, float eyeZ, float atX,
                                  float atY, float atZ, float upX, float upY, float upZ) {
    g_EverSetWorld = true;
    g_EverSetView = true;
    return g_OrigSetLookat(self, eyeX, eyeY, eyeZ, atX, atY, atZ, upX, upY, upZ);
}

Genresult __stdcall HookSetOrtho(void* self, float left, float right, float bottom, float top,
                                 float nearPlane, float farPlane) {
    g_EverSetProjection = true;
    return g_OrigSetOrtho(self, left, right, bottom, top, nearPlane, farPlane);
}

Genresult __stdcall HookSetPerspective(void* self, float fovDeg, float aspect, float nearPlane,
                                       float farPlane) {
    g_EverSetProjection = true;
    if (g_InScene) {
        g_DrewPerspectiveThisFrame = true;
    }
    return g_OrigSetPerspective(self, fovDeg, aspect, nearPlane, farPlane);
}

Genresult __stdcall HookDestroyTexture(void* self, void* handle) {
    if (handle) {
        g_DissectTexCache.erase(handle);
        if (g_DissectActive) {
            for (int s = 0; s < 8; ++s) {
                if (g_DissectCurState.boundTextures[s] == handle) {
                    g_DissectCurState.boundTextures[s] = nullptr;
                }
            }
        }
    }
    return g_OrigDestroyTexture(self, handle);
}

Genresult __stdcall HookSetRenderTarget(void* self, void* handle, void* unusedA, void* unusedB) {
    const Genresult gr = g_OrigSetRenderTarget(self, handle, unusedA, unusedB);
    if (!g_DissectActive || gr < 0) {
        return gr;
    }
    if (handle != g_DissectCurRenderTarget) {
        g_DissectCurRenderTarget = handle;
        DissectEventRecord ev;
        ev.afterDraw = static_cast<int>(g_DissectDraws.size());
        ev.type = "render_target";
        if (handle == nullptr) {
            ev.renderTargetStr = "back_buffer";
        } else {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "0x%08x",
                          static_cast<unsigned int>(reinterpret_cast<uintptr_t>(handle)));
            ev.renderTargetStr = buf;
        }
        g_DissectEvents.push_back(std::move(ev));
    }
    return gr;
}

Genresult __stdcall HookBeginScene(void* self) {
    g_PipelineSelf = self;
    const Genresult gr = g_OrigBeginScene(self);
    if (gr >= 0) {
        g_InScene = true;
        g_DrewPerspectiveThisFrame = false;
        if (g_CurrentFillMode == kD3dFillWireframe && g_OrigSetRenderState) {
            g_OrigSetRenderState(self, kD3dRsFillMode, kD3dFillWireframe);
        }
        if (g_DissectArmed && !g_DissectActive && !g_DissectCompletedThisStep) {
            ResetDissectFrameState();
            g_DissectFrameIndex = g_TotalFrames + 1;
            g_DissectCurRenderTarget = nullptr;
            g_DissectCurViewport = ReadViewportFromPipeline(self);
            RefreshDissectTransforms(self);
            ReadShadowFromPipeline(self, g_DissectBeginState);
            g_DissectCurState = g_DissectBeginState;
            uint32_t w = 0, h = 0, pfId = 0;
            Genresult lgr = 0;
            if (LockBackBufferToBgra(self, w, h, pfId, g_DissectPrevBgra, &lgr)) {
                g_DissectWidth = w;
                g_DissectHeight = h;
                g_DissectPfId = pfId;
                g_DissectActive = true;
            } else {
                char msg[160];
                std::snprintf(msg, sizeof(msg),
                              "\"event\":\"frame_dissect_begin_lock_error\",\"gr\":%ld", lgr);
                WriteLogLine(msg);
            }
        }
    }
    return gr;
}

Genresult __stdcall HookEndScene(void* self) {
    g_InScene = false;
    return g_OrigEndScene(self);
}

Genresult __stdcall HookResetRenderStates(void* self) {
    const Genresult gr = g_OrigResetRenderStates(self);
    if (g_CurrentFillMode == kD3dFillWireframe && g_OrigSetRenderState) {
        g_OrigSetRenderState(self, kD3dRsFillMode, kD3dFillWireframe);
    }
    if (g_DissectActive && gr >= 0) {
        DissectStateShadow refreshed;
        ReadShadowFromPipeline(self, refreshed);
        for (const auto& kv : refreshed.renderStates) {
            g_DissectCurState.renderStates[kv.first] = kv.second;
        }
        for (int s = 0; s < 8; ++s) {
            g_DissectCurState.boundTextures[s] = refreshed.boundTextures[s];
            for (int t = 0; t < 32; ++t) {
                if (refreshed.tssValid[s][t]) {
                    g_DissectCurState.tssValid[s][t] = true;
                    g_DissectCurState.tssValues[s][t] = refreshed.tssValues[s][t];
                }
            }
        }
    }
    return gr;
}

Genresult __stdcall HookSetRenderState(void* self, unsigned int state, int value) {
    if (state == kD3dRsFillMode && g_CurrentFillMode == kD3dFillWireframe) {
        value = kD3dFillWireframe;
    }
    const Genresult gr = g_OrigSetRenderState(self, state, value);
    if (g_DissectActive && gr >= 0) {
        g_DissectCurState.renderStates[state] = value;
    }
    return gr;
}

Genresult __stdcall HookSetTextureStageState(void* self, int stage, int type, int value) {
    const Genresult gr = g_OrigSetTextureStageState(self, stage, type, value);
    if (g_DissectActive && gr >= 0 && stage >= 0 && stage < 8 && type >= 0 && type < 32) {
        g_DissectCurState.tssValid[stage][type] = true;
        g_DissectCurState.tssValues[stage][type] = value;
    }
    return gr;
}

Genresult __stdcall HookSetTextureStageTexture(void* self, int stage, void* handle) {
    const Genresult gr = g_OrigSetTextureStageTexture(self, stage, handle);
    if (g_DissectActive && gr >= 0 && stage >= 0 && stage < 8) {
        int texEnabled = 1;
        if (g_OrigGetPipelineState) {
            g_OrigGetPipelineState(self, 0, &texEnabled);
        }
        if (texEnabled != 0) {
            g_DissectCurState.boundTextures[stage] = handle;
        }
    }
    return gr;
}

Genresult __stdcall HookDrawPrimitive(void* self, unsigned long prim, unsigned int fvf,
                                      const void* verts, unsigned int count, void* unused) {
    const Genresult gr = g_OrigDrawPrimitive(self, prim, fvf, verts, count, unused);
    g_SelectedVb = nullptr;
    g_SelectedVbFvf = 0;
    if (g_DissectActive && gr >= 0) {
        const unsigned int primCount = PrimCountFromVerts(prim, count);
        if (primCount > 0) {
            RecordDissectDraw(self, "DrawPrimitive", prim, fvf, true, true, count, false, 0,
                              primCount);
        }
    }
    return gr;
}

Genresult __stdcall HookDrawIndexedPrimitiveUp(void* self, unsigned long prim, unsigned int fvf,
                                               const void* verts, unsigned int vertCount,
                                               const void* indices, unsigned int indexCount,
                                               unsigned long unused) {
    const Genresult gr =
        g_OrigDrawIndexedPrimitiveUp(self, prim, fvf, verts, vertCount, indices, indexCount, unused);
    g_SelectedVb = nullptr;
    g_SelectedVbFvf = 0;
    if (g_DissectActive && gr >= 0) {
        const unsigned int primCount = PrimCountFromVerts(prim, indexCount);
        if (primCount > 0) {
            RecordDissectDraw(self, "DrawIndexedPrimitiveUp", prim, fvf, true, true, vertCount,
                              true, indexCount, primCount);
        }
    }
    return gr;
}

Genresult __stdcall HookDrawPrimitiveVB(void* self, unsigned long prim, void* vb,
                                        unsigned int startVertex, unsigned int count,
                                        void* unused) {
    const Genresult gr = g_OrigDrawPrimitiveVB(self, prim, vb, startVertex, count, unused);
    if (vb && vb != reinterpret_cast<void*>(static_cast<intptr_t>(-1))) {
        g_SelectedVb = vb;
        if (g_OrigRpVb_GetVBInfo) {
            void* vbSelf = reinterpret_cast<void*>(reinterpret_cast<uintptr_t>(self) +
                                                   static_cast<uintptr_t>(g_RpVbOffset));
            unsigned int fvf = 0;
            if (g_OrigRpVb_GetVBInfo(vbSelf, vb, &fvf, nullptr) >= 0) {
                g_SelectedVbFvf = fvf;
            }
        }
    }
    if (g_DissectActive && gr >= 0) {
        const unsigned int primCount = PrimCountFromVerts(prim, count);
        if (primCount > 0) {
            RecordDissectDraw(self, "DrawPrimitiveVB", prim, g_SelectedVbFvf,
                              g_SelectedVbFvf != 0, true, count, false, 0, primCount);
        }
    }
    return gr;
}

Genresult __stdcall HookDrawIndexedPrimitiveVB(void* self, unsigned long prim, void* vb,
                                               unsigned int baseVertex, unsigned int numVerts,
                                               const void* indices, unsigned int indexCount,
                                               unsigned long unused) {
    const Genresult gr = g_OrigDrawIndexedPrimitiveVB(self, prim, vb, baseVertex, numVerts,
                                                      indices, indexCount, unused);
    if (vb && vb != reinterpret_cast<void*>(static_cast<intptr_t>(-1))) {
        g_SelectedVb = vb;
        if (g_OrigRpVb_GetVBInfo) {
            void* vbSelf = reinterpret_cast<void*>(reinterpret_cast<uintptr_t>(self) +
                                                   static_cast<uintptr_t>(g_RpVbOffset));
            unsigned int fvf = 0;
            if (g_OrigRpVb_GetVBInfo(vbSelf, vb, &fvf, nullptr) >= 0) {
                g_SelectedVbFvf = fvf;
            }
        }
    }
    if (g_DissectActive && gr >= 0) {
        const unsigned int primCount = PrimCountFromVerts(prim, indexCount);
        if (primCount > 0) {
            RecordDissectDraw(self, "DrawIndexedPrimitiveVB", prim, g_SelectedVbFvf,
                              g_SelectedVbFvf != 0, true, numVerts, true, indexCount, primCount);
        }
    }
    return gr;
}

Genresult __stdcall HookSetWorldN(void* self, int worldIndex, const RpTransform12* m12) {
    return g_OrigSetWorldN(self, worldIndex, m12);
}

Genresult __stdcall HookRpDraw_DrawIndexedPrimitive(void* rpDrawSelf, unsigned long prim,
                                                    unsigned int minIndex,
                                                    unsigned int numVertices,
                                                    unsigned int startIndex, unsigned int count) {
    const Genresult gr =
        g_OrigRpDraw_DrawIndexedPrimitive(rpDrawSelf, prim, minIndex, numVertices, startIndex, count);
    if (g_DissectActive && gr >= 0) {
        const unsigned int primCount = PrimCountFromVerts(prim, count);
        if (primCount > 0) {
            void* pipeline = g_PipelineSelf;
            if (g_RpDrawOffset != 0) {
                pipeline = reinterpret_cast<void*>(reinterpret_cast<uintptr_t>(rpDrawSelf) -
                                                 static_cast<uintptr_t>(g_RpDrawOffset));
            }
            RecordDissectDraw(pipeline, "DrawIndexedPrimitive", prim, g_SelectedVbFvf,
                              g_SelectedVbFvf != 0, true, numVertices, true, count, primCount);
        }
    }
    return gr;
}

Genresult __stdcall HookRpVb_CreateVB(void* vbSelf, unsigned int fvf, unsigned int count,
                                      unsigned int** out, unsigned int flags) {
    const Genresult gr = g_OrigRpVb_CreateVB(vbSelf, fvf, count, out, flags);
    if (gr >= 0 && (flags & 1u) != 0 && out && *out) {
        g_SelectedVb = *out;
        g_SelectedVbFvf = fvf;
    }
    return gr;
}

Genresult __stdcall HookRpVb_DestroyVB(void* vbSelf, void** handle) {
    void* old = handle ? *handle : nullptr;
    const Genresult gr = g_OrigRpVb_DestroyVB(vbSelf, handle);
    if (old && old == g_SelectedVb) {
        g_SelectedVb = nullptr;
        g_SelectedVbFvf = 0;
    }
    return gr;
}

Genresult __stdcall HookRpVb_CopyVertices(void* vbSelf, void* handle, unsigned int* outOffset,
                                          const void* srcData, unsigned int startVertex,
                                          unsigned int count) {
    const Genresult gr =
        g_OrigRpVb_CopyVertices(vbSelf, handle, outOffset, srcData, startVertex, count);
    if (gr >= 0 && handle == reinterpret_cast<void*>(static_cast<intptr_t>(-1)) && srcData) {
        // RpVertexSrcDesc::SrcFvf is at +0x68 (src/include/Render/IRenderPipeline.h).
        const unsigned int srcFvf =
            *reinterpret_cast<const unsigned int*>(static_cast<const uint8_t*>(srcData) + 0x68);
        g_SelectedVb = handle;
        g_SelectedVbFvf = srcFvf;
    }
    return gr;
}

Genresult __stdcall HookRpVb_SelectVB(void* vbSelf, void* handle) {
    const Genresult gr = g_OrigRpVb_SelectVB(vbSelf, handle);
    if (handle == nullptr) {
        g_SelectedVb = nullptr;
        g_SelectedVbFvf = 0;
    } else if (gr >= 0 && handle != reinterpret_cast<void*>(static_cast<intptr_t>(-1))) {
        g_SelectedVb = handle;
        unsigned int fvf = 0;
        if (g_OrigRpVb_GetVBInfo && g_OrigRpVb_GetVBInfo(vbSelf, handle, &fvf, nullptr) >= 0) {
            g_SelectedVbFvf = fvf;
        }
    }
    return gr;
}

void MaybeCheckHeaps();

Genresult __stdcall HookSwapBuffers(void* self) {
    ++g_TotalFrames;
    MaybeCheckHeaps();
    StepVirtualClock();
    EnsureWindowSubclassAndFocus(true);
    if (g_StepTimerStarted) {
        ++g_StepFrames;
    }
    if (g_DrewPerspectiveThisFrame) {
        ++g_SceneFrames;
        if (g_StepTimerStarted) {
            ++g_StepSceneFrames;
        }
        if (g_SceneFrames == 1) {
            char msg[160];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"first_3d_scene_frame\",\"frame\":%d", g_TotalFrames);
            WriteGameEvent(msg);
        }
    }

    if (g_DissectActive) {
        g_DissectActive = false;
        if (g_DrewPerspectiveThisFrame && !g_DissectDraws.empty()) {
            g_DissectArmed = false;
            FinalizeFrameDissect();
            g_DissectCompletedThisStep = true;
        } else {
            RemoveDirectoryTree(g_DissectTmpDir);
            ResetDissectFrameState();
        }
    }

    NoteForegroundChange();
    // A character TranslateMessage made of a probe key press is taken within the frame.
    InterlockedExchange(&g_TranslatedChars, 0);
    PatchGameModules();
    InstallContentHooks();
    MaybeTracePositions();
    TraceTick();
    TickClientState();
    AdvanceScenarioPreSwap(self);
    MaybeCaptureVideoFrame(self);

    const Genresult gr = g_OrigSwapBuffers(self);
    g_DrewPerspectiveThisFrame = false;
    // Present results other than GR_OK (occluded, device lost) are logged when they change.
    static Genresult lastSwapResult = kGrOk;
    if (gr != lastSwapResult) {
        lastSwapResult = gr;
        char swapMsg[128];
        std::snprintf(swapMsg, sizeof(swapMsg),
                      "\"event\":\"swap_result\",\"frame\":%d,\"gr\":%ld,\"gr_hex\":\"0x%08lX\"",
                      g_TotalFrames, gr, static_cast<unsigned long>(gr));
        WriteLogLine(swapMsg);
    }
    // RenderMgr tests `SwapBuffers() == 0` strictly; S_PRESENT_OCCLUDED (>0) is a
    // success code on non-interactive desktops and must not trigger device-loss reset.
    return (gr > 0) ? kGrOk : gr;
}

void InstallSubInterfaceVtableHooks(void* pipelineInstance) {
    if (g_SubVtablesHooked || !pipelineInstance) {
        return;
    }
    auto* comp = static_cast<IDAComponent*>(pipelineInstance);
    void* rpDraw = nullptr;
    if (comp->QueryInterface("1.11_IRPDraw", &rpDraw) == kGrOk && rpDraw) {
        const ptrdiff_t diff = static_cast<ptrdiff_t>(
            reinterpret_cast<uintptr_t>(rpDraw) - reinterpret_cast<uintptr_t>(pipelineInstance));
        if (diff >= 0 && diff < 4096) {
            g_RpDrawOffset = diff;
        }
        void** vtbl = *reinterpret_cast<void***>(rpDraw);
        if (vtbl && vtbl[kRpDrawSlotDrawIndexedPrimitive] !=
                        reinterpret_cast<void*>(&HookRpDraw_DrawIndexedPrimitive)) {
            g_OrigRpDraw_DrawIndexedPrimitive = reinterpret_cast<FnRpDraw_DrawIndexedPrimitive>(
                vtbl[kRpDrawSlotDrawIndexedPrimitive]);
            DWORD oldProt = 0;
            const size_t patchBytes = (kRpDrawSlotDrawIndexedPrimitive + 1) * sizeof(void*);
            if (VirtualProtect(vtbl, patchBytes, PAGE_READWRITE, &oldProt)) {
                vtbl[kRpDrawSlotDrawIndexedPrimitive] =
                    reinterpret_cast<void*>(&HookRpDraw_DrawIndexedPrimitive);
                DWORD dummy = 0;
                VirtualProtect(vtbl, patchBytes, oldProt, &dummy);
            }
        }
        static_cast<IDAComponent*>(rpDraw)->Release();
    }

    void* rpVb = nullptr;
    if (comp->QueryInterface("1.11_IRPVertexBuffer", &rpVb) == kGrOk && rpVb) {
        const ptrdiff_t diff = static_cast<ptrdiff_t>(
            reinterpret_cast<uintptr_t>(rpVb) - reinterpret_cast<uintptr_t>(pipelineInstance));
        if (diff >= 0 && diff < 4096) {
            g_RpVbOffset = diff;
        }
        void** vtbl = *reinterpret_cast<void***>(rpVb);
        if (vtbl && vtbl[kRpVbSlotSelectVB] != reinterpret_cast<void*>(&HookRpVb_SelectVB)) {
            g_OrigRpVb_CreateVB = reinterpret_cast<FnRpVb_CreateVB>(vtbl[kRpVbSlotCreateVB]);
            g_OrigRpVb_DestroyVB = reinterpret_cast<FnRpVb_DestroyVB>(vtbl[kRpVbSlotDestroyVB]);
            g_OrigRpVb_CopyVertices =
                reinterpret_cast<FnRpVb_CopyVertices>(vtbl[kRpVbSlotCopyVertices]);
            g_OrigRpVb_SelectVB = reinterpret_cast<FnRpVb_SelectVB>(vtbl[kRpVbSlotSelectVB]);
            g_OrigRpVb_GetVBInfo = reinterpret_cast<FnRpVb_GetVBInfo>(vtbl[kRpVbSlotGetVBInfo]);
            DWORD oldProt = 0;
            const size_t patchBytes = (kRpVbSlotGetVBInfo + 1) * sizeof(void*);
            if (VirtualProtect(vtbl, patchBytes, PAGE_READWRITE, &oldProt)) {
                vtbl[kRpVbSlotCreateVB] = reinterpret_cast<void*>(&HookRpVb_CreateVB);
                vtbl[kRpVbSlotDestroyVB] = reinterpret_cast<void*>(&HookRpVb_DestroyVB);
                vtbl[kRpVbSlotCopyVertices] = reinterpret_cast<void*>(&HookRpVb_CopyVertices);
                vtbl[kRpVbSlotSelectVB] = reinterpret_cast<void*>(&HookRpVb_SelectVB);
                DWORD dummy = 0;
                VirtualProtect(vtbl, patchBytes, oldProt, &dummy);
            }
        }
        static_cast<IDAComponent*>(rpVb)->Release();
    }
    g_SubVtablesHooked = true;
}

bool InstallPipelineVtableHooks(void* pipelineInstance) {
    if (g_VtableHooked || !pipelineInstance) {
        return g_VtableHooked;
    }
    g_PipelineSelf = pipelineInstance;
    void** vtbl = *reinterpret_cast<void***>(pipelineInstance);
    if (!vtbl) {
        return false;
    }

    g_HookedVtable = vtbl;
    g_OrigGetPipelineState = reinterpret_cast<FnGetPipelineState>(vtbl[kSlotGetPipelineState]);
    g_OrigCreateBuffers = reinterpret_cast<FnCreateBuffers>(vtbl[kSlotCreateBuffers]);
    g_OrigDestroyGpuResources =
        reinterpret_cast<FnDestroyGpuResources>(vtbl[kSlotDestroyGpuResources]);
    g_OrigClearBuffers = reinterpret_cast<FnClearBuffers>(vtbl[kSlotClearBuffers]);
    g_OrigSwapBuffers = reinterpret_cast<FnSwapBuffers>(vtbl[kSlotSwapBuffers]);
    g_OrigLockBuffer = reinterpret_cast<FnLockBuffer>(vtbl[kSlotLockBuffer]);
    g_OrigUnlockBuffer = reinterpret_cast<FnUnlockBuffer>(vtbl[kSlotUnlockBuffer]);
    g_OrigSetViewportRect = reinterpret_cast<FnSetViewportRect>(vtbl[kSlotSetViewportRect]);
    g_OrigGetViewportRect = reinterpret_cast<FnGetViewportRect>(vtbl[kSlotGetViewportRect]);
    g_OrigSetDepthRange = reinterpret_cast<FnSetDepthRange>(vtbl[kSlotSetDepthRange]);
    g_OrigGetDepthRange = reinterpret_cast<FnGetDepthRange>(vtbl[kSlotGetDepthRange]);
    g_OrigSetWorld = reinterpret_cast<FnSetWorld>(vtbl[kSlotSetWorld]);
    g_OrigGetWorld = reinterpret_cast<FnGetWorld>(vtbl[kSlotGetWorld]);
    g_OrigSetView = reinterpret_cast<FnSetView>(vtbl[kSlotSetView]);
    g_OrigGetView = reinterpret_cast<FnGetView>(vtbl[kSlotGetView]);
    g_OrigSetModelview = reinterpret_cast<FnSetModelview>(vtbl[kSlotSetModelview]);
    g_OrigSetProjection = reinterpret_cast<FnSetProjection>(vtbl[kSlotSetProjection]);
    g_OrigGetProjection = reinterpret_cast<FnGetProjection>(vtbl[kSlotGetProjection]);
    g_OrigSetLookat = reinterpret_cast<FnSetLookat>(vtbl[kSlotSetLookat]);
    g_OrigSetOrtho = reinterpret_cast<FnSetOrtho>(vtbl[kSlotSetOrtho]);
    g_OrigSetPerspective = reinterpret_cast<FnSetPerspective>(vtbl[kSlotSetPerspective]);
    g_OrigDestroyTexture = reinterpret_cast<FnDestroyTexture>(vtbl[kSlotDestroyTexture]);
    g_OrigGetTextureFormat = reinterpret_cast<FnGetTextureFormat>(vtbl[kSlotGetTextureFormat]);
    g_OrigGetTextureDim = reinterpret_cast<FnGetTextureDim>(vtbl[kSlotGetTextureDim]);
    g_OrigSetRenderTarget = reinterpret_cast<FnSetRenderTarget>(vtbl[kSlotSetRenderTarget]);
    g_OrigBeginScene = reinterpret_cast<FnBeginScene>(vtbl[kSlotBeginScene]);
    g_OrigEndScene = reinterpret_cast<FnEndScene>(vtbl[kSlotEndScene]);
    g_OrigResetRenderStates = reinterpret_cast<FnResetRenderStates>(vtbl[kSlotResetRenderStates]);
    g_OrigSetRenderState = reinterpret_cast<FnSetRenderState>(vtbl[kSlotSetRenderState]);
    g_OrigGetRenderState = reinterpret_cast<FnGetRenderState>(vtbl[kSlotGetRenderState]);
    g_OrigSetTextureStageState =
        reinterpret_cast<FnSetTextureStageState>(vtbl[kSlotSetTextureStageState]);
    g_OrigGetTextureStageState =
        reinterpret_cast<FnGetTextureStageState>(vtbl[kSlotGetTextureStageState]);
    g_OrigSetTextureStageTexture =
        reinterpret_cast<FnSetTextureStageTexture>(vtbl[kSlotSetTextureStageTexture]);
    g_OrigGetTextureStageTexture =
        reinterpret_cast<FnGetTextureStageTexture>(vtbl[kSlotGetTextureStageTexture]);
    g_OrigDrawPrimitive = reinterpret_cast<FnDrawPrimitive>(vtbl[kSlotDrawPrimitive]);
    g_OrigDrawIndexedPrimitiveUp =
        reinterpret_cast<FnDrawIndexedPrimitiveUp>(vtbl[kSlotDrawIndexedPrimitiveUp]);
    g_OrigDrawPrimitiveVB = reinterpret_cast<FnDrawPrimitiveVB>(vtbl[kSlotDrawPrimitiveVB]);
    g_OrigDrawIndexedPrimitiveVB =
        reinterpret_cast<FnDrawIndexedPrimitiveVB>(vtbl[kSlotDrawIndexedPrimitiveVB]);
    g_OrigSetWorldN = reinterpret_cast<FnSetWorldN>(vtbl[kSlotSetWorldN]);

    DWORD oldProtect = 0;
    const size_t patchBytes = (kSlotSetWorldN + 1) * sizeof(void*);
    if (!VirtualProtect(vtbl, patchBytes, PAGE_READWRITE, &oldProtect)) {
        return false;
    }

    vtbl[kSlotCreateBuffers] = reinterpret_cast<void*>(&HookCreateBuffers);
    vtbl[kSlotDestroyGpuResources] = reinterpret_cast<void*>(&HookDestroyGpuResources);
    vtbl[kSlotClearBuffers] = reinterpret_cast<void*>(&HookClearBuffers);
    vtbl[kSlotSwapBuffers] = reinterpret_cast<void*>(&HookSwapBuffers);
    vtbl[kSlotSetViewportRect] = reinterpret_cast<void*>(&HookSetViewportRect);
    vtbl[kSlotSetDepthRange] = reinterpret_cast<void*>(&HookSetDepthRange);
    vtbl[kSlotSetWorld] = reinterpret_cast<void*>(&HookSetWorld);
    vtbl[kSlotSetView] = reinterpret_cast<void*>(&HookSetView);
    vtbl[kSlotSetModelview] = reinterpret_cast<void*>(&HookSetModelview);
    vtbl[kSlotSetProjection] = reinterpret_cast<void*>(&HookSetProjection);
    vtbl[kSlotSetLookat] = reinterpret_cast<void*>(&HookSetLookat);
    vtbl[kSlotSetOrtho] = reinterpret_cast<void*>(&HookSetOrtho);
    vtbl[kSlotSetPerspective] = reinterpret_cast<void*>(&HookSetPerspective);
    vtbl[kSlotDestroyTexture] = reinterpret_cast<void*>(&HookDestroyTexture);
    vtbl[kSlotSetRenderTarget] = reinterpret_cast<void*>(&HookSetRenderTarget);
    vtbl[kSlotBeginScene] = reinterpret_cast<void*>(&HookBeginScene);
    vtbl[kSlotEndScene] = reinterpret_cast<void*>(&HookEndScene);
    vtbl[kSlotResetRenderStates] = reinterpret_cast<void*>(&HookResetRenderStates);
    vtbl[kSlotSetRenderState] = reinterpret_cast<void*>(&HookSetRenderState);
    vtbl[kSlotSetTextureStageState] = reinterpret_cast<void*>(&HookSetTextureStageState);
    vtbl[kSlotSetTextureStageTexture] = reinterpret_cast<void*>(&HookSetTextureStageTexture);
    vtbl[kSlotDrawPrimitive] = reinterpret_cast<void*>(&HookDrawPrimitive);
    vtbl[kSlotDrawIndexedPrimitiveUp] = reinterpret_cast<void*>(&HookDrawIndexedPrimitiveUp);
    vtbl[kSlotDrawPrimitiveVB] = reinterpret_cast<void*>(&HookDrawPrimitiveVB);
    vtbl[kSlotDrawIndexedPrimitiveVB] = reinterpret_cast<void*>(&HookDrawIndexedPrimitiveVB);
    vtbl[kSlotSetWorldN] = reinterpret_cast<void*>(&HookSetWorldN);

    DWORD dummy = 0;
    VirtualProtect(vtbl, patchBytes, oldProtect, &dummy);
    g_VtableHooked = true;
    WriteLogLine(
        "\"event\":\"vtable_hooked\",\"slots\":[12,14,15,16,21,23,27,29,31,33,35,36,37,46,55,57,58,59,60,62,66,69,70,71,72,76]");
    return true;
}

// ---------------------------------------------------------------------------
// Render device selection: legacy D3D9, the D3D9Ex fallback for desktops where legacy D3D9
// has no HAL device, or the null device of null_d3d9.h for sessions without a D3D9 adapter.
// ---------------------------------------------------------------------------

using FnDirect3DCreate9 = IDirect3D9*(WINAPI*)(UINT sdkVersion);
using FnDirect3DCreate9Ex = HRESULT(WINAPI*)(UINT sdkVersion, IDirect3D9Ex** out);
using FnD3d9CreateDevice = HRESULT(__stdcall*)(IDirect3D9* self, UINT adapter, D3DDEVTYPE devType,
                                               HWND focusWnd, DWORD behaviorFlags,
                                               D3DPRESENT_PARAMETERS* pp,
                                               IDirect3DDevice9** outDev);
using FnD3d9CreateTexture = HRESULT(__stdcall*)(IDirect3DDevice9* self, UINT w, UINT h, UINT levels,
                                                DWORD usage, D3DFORMAT fmt, D3DPOOL pool,
                                                IDirect3DTexture9** outTex, HANDLE* shared);
using FnD3d9CreateCubeTexture = HRESULT(__stdcall*)(IDirect3DDevice9* self, UINT edge, UINT levels,
                                                    DWORD usage, D3DFORMAT fmt, D3DPOOL pool,
                                                    IDirect3DCubeTexture9** outCube,
                                                    HANDLE* shared);

FnDirect3DCreate9Ex g_PfnDirect3DCreate9Ex = nullptr;
FnD3d9CreateDevice g_OrigD3d9CreateDevice = nullptr;
FnD3d9CreateTexture g_OrigD3d9CreateTexture = nullptr;
FnD3d9CreateCubeTexture g_OrigD3d9CreateCubeTexture = nullptr;

HRESULT __stdcall HookD3d9CreateTexture(IDirect3DDevice9* self, UINT w, UINT h, UINT levels,
                                        DWORD usage, D3DFORMAT fmt, D3DPOOL pool,
                                        IDirect3DTexture9** outTex, HANDLE* shared) {
    if (pool == D3DPOOL_MANAGED) {
        usage |= D3DUSAGE_DYNAMIC;
        pool = D3DPOOL_DEFAULT;
    }
    return g_OrigD3d9CreateTexture(self, w, h, levels, usage, fmt, pool, outTex, shared);
}

HRESULT __stdcall HookD3d9CreateCubeTexture(IDirect3DDevice9* self, UINT edge, UINT levels,
                                            DWORD usage, D3DFORMAT fmt, D3DPOOL pool,
                                            IDirect3DCubeTexture9** outCube, HANDLE* shared) {
    if (pool == D3DPOOL_MANAGED) {
        usage |= D3DUSAGE_DYNAMIC;
        pool = D3DPOOL_DEFAULT;
    }
    return g_OrigD3d9CreateCubeTexture(self, edge, levels, usage, fmt, pool, outCube, shared);
}

void PatchDeviceVtableFor9Ex(IDirect3DDevice9* dev) {
    if (!dev) {
        return;
    }
    void** vtbl = *reinterpret_cast<void***>(dev);
    if (!vtbl || vtbl[23] == reinterpret_cast<void*>(&HookD3d9CreateTexture)) {
        return;
    }
    g_OrigD3d9CreateTexture = reinterpret_cast<FnD3d9CreateTexture>(vtbl[23]);
    g_OrigD3d9CreateCubeTexture = reinterpret_cast<FnD3d9CreateCubeTexture>(vtbl[25]);
    DWORD oldProt = 0;
    if (VirtualProtect(&vtbl[23], 3 * sizeof(void*), PAGE_READWRITE, &oldProt)) {
        vtbl[23] = reinterpret_cast<void*>(&HookD3d9CreateTexture);
        vtbl[25] = reinterpret_cast<void*>(&HookD3d9CreateCubeTexture);
        DWORD dummy = 0;
        VirtualProtect(&vtbl[23], 3 * sizeof(void*), oldProt, &dummy);
    }
}

HRESULT __stdcall HookD3d9CreateDevice(IDirect3D9* self, UINT adapter, D3DDEVTYPE devType,
                                       HWND focusWnd, DWORD behaviorFlags,
                                       D3DPRESENT_PARAMETERS* pp, IDirect3DDevice9** outDev) {
    if (pp != nullptr && g_VirtualClock && !g_Config.virtualClockPaced) {
        pp->PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    }
    const HRESULT hr =
        g_OrigD3d9CreateDevice(self, adapter, devType, focusWnd, behaviorFlags, pp, outDev);
    if (SUCCEEDED(hr) && outDev && *outDev) {
        PatchDeviceVtableFor9Ex(*outDev);
    }
    char msg[320];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"d3d9ex_create_device\",\"hr\":\"0x%08lX\",\"adapter\":%u,\"dev_type\":%d,"
                  "\"behavior\":\"0x%08lX\",\"windowed\":%d,\"width\":%u,\"height\":%u,\"format\":%d,"
                  "\"swap_effect\":%d",
                  static_cast<unsigned long>(hr), adapter, static_cast<int>(devType),
                  static_cast<unsigned long>(behaviorFlags), pp ? pp->Windowed : -1,
                  pp ? pp->BackBufferWidth : 0u, pp ? pp->BackBufferHeight : 0u,
                  pp ? static_cast<int>(pp->BackBufferFormat) : 0,
                  pp ? static_cast<int>(pp->SwapEffect) : 0);
    WriteLogLine(msg);
    return hr;
}

IDirect3D9* WINAPI HookDirect3DCreate9(UINT sdkVersion) {
    if (!g_PfnDirect3DCreate9Ex) {
        return nullptr;
    }
    IDirect3D9Ex* ex = nullptr;
    const HRESULT hr = g_PfnDirect3DCreate9Ex(sdkVersion, &ex);
    if (FAILED(hr) || !ex) {
        return nullptr;
    }
    IDirect3D9* base = static_cast<IDirect3D9*>(ex);
    void** vtbl = *reinterpret_cast<void***>(base);
    if (vtbl && vtbl[16] != reinterpret_cast<void*>(&HookD3d9CreateDevice)) {
        g_OrigD3d9CreateDevice = reinterpret_cast<FnD3d9CreateDevice>(vtbl[16]);
        DWORD oldProt = 0;
        if (VirtualProtect(&vtbl[16], sizeof(void*), PAGE_READWRITE, &oldProt)) {
            vtbl[16] = reinterpret_cast<void*>(&HookD3d9CreateDevice);
            DWORD dummy = 0;
            VirtualProtect(&vtbl[16], sizeof(void*), oldProt, &dummy);
        }
    }
    return base;
}

IDirect3D9* WINAPI HookDirect3DCreate9Null(UINT /*sdkVersion*/) {
    return new nulld3d9::NullDirect3D9();
}

// virtual_clock_pace = none on a D3D9 display: the device presents at once instead of on the
// vertical blank, so frames are not held to the display's refresh rate.
using FnD3d9Reset = HRESULT(__stdcall*)(IDirect3DDevice9* self, D3DPRESENT_PARAMETERS* pp);
constexpr size_t kD3d9CreateDeviceSlot = 16;
constexpr size_t kD3d9DeviceResetSlot = 16;
FnDirect3DCreate9 g_PfnDirect3DCreate9 = nullptr;
FnD3d9CreateDevice g_OrigImmediateCreateDevice = nullptr;
FnD3d9Reset g_OrigImmediateReset = nullptr;

void ReplaceVtableSlot(void* object, size_t slot, void* replacement, void** original) {
    void** vtbl = *static_cast<void***>(object);
    if (vtbl == nullptr || vtbl[slot] == replacement) {
        return;
    }
    DWORD oldProt = 0;
    if (VirtualProtect(&vtbl[slot], sizeof(void*), PAGE_READWRITE, &oldProt)) {
        *original = vtbl[slot];
        vtbl[slot] = replacement;
        DWORD dummy = 0;
        VirtualProtect(&vtbl[slot], sizeof(void*), oldProt, &dummy);
    }
}

HRESULT __stdcall HookD3d9ResetImmediate(IDirect3DDevice9* self, D3DPRESENT_PARAMETERS* pp) {
    if (pp != nullptr) {
        pp->PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    }
    return g_OrigImmediateReset(self, pp);
}

HRESULT __stdcall HookD3d9CreateDeviceImmediate(IDirect3D9* self, UINT adapter, D3DDEVTYPE devType,
                                                HWND focusWnd, DWORD behaviorFlags,
                                                D3DPRESENT_PARAMETERS* pp, IDirect3DDevice9** outDev) {
    if (pp != nullptr) {
        pp->PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    }
    const HRESULT hr =
        g_OrigImmediateCreateDevice(self, adapter, devType, focusWnd, behaviorFlags, pp, outDev);
    if (SUCCEEDED(hr) && outDev != nullptr && *outDev != nullptr) {
        ReplaceVtableSlot(*outDev, kD3d9DeviceResetSlot, reinterpret_cast<void*>(&HookD3d9ResetImmediate),
                          reinterpret_cast<void**>(&g_OrigImmediateReset));
    }
    return hr;
}

IDirect3D9* WINAPI HookDirect3DCreate9Immediate(UINT sdkVersion) {
    IDirect3D9* d3d = g_PfnDirect3DCreate9(sdkVersion);
    if (d3d != nullptr) {
        ReplaceVtableSlot(d3d, kD3d9CreateDeviceSlot, reinterpret_cast<void*>(&HookD3d9CreateDeviceImmediate),
                          reinterpret_cast<void**>(&g_OrigImmediateCreateDevice));
    }
    return d3d;
}

// Picks what RP9.dll's Direct3DCreate9 returns, before RP9.dll calls it:
// - "d3d9": legacy Direct3DCreate9 has a HAL adapter (an interactive desktop); left untouched.
// - "d3d9ex": legacy D3D9 reports no HAL device but Direct3DCreate9Ex has an adapter;
//   Direct3DCreate9 returns the D3D9Ex object (HookDirect3DCreate9).
// - "null": no D3D9 adapter at all (a disconnected session has no display output, so both
//   report none); Direct3DCreate9 returns nulld3d9::NullDirect3D9 and nothing is drawn.
void SelectRenderDevice() {
    static bool checked = false;
    if (checked) {
        return;
    }
    checked = true;
    HMODULE d3d9 = GetModuleHandleA("d3d9.dll");
    if (!d3d9) {
        d3d9 = LoadLibraryA("d3d9.dll");
    }
    HMODULE rp9 = GetModuleHandleA("RP9.dll");
    if (!d3d9 || !rp9) {
        return;
    }
    auto pfnCreate9 = reinterpret_cast<FnDirect3DCreate9>(GetProcAddress(d3d9, "Direct3DCreate9"));
    auto pfnCreate9Ex =
        reinterpret_cast<FnDirect3DCreate9Ex>(GetProcAddress(d3d9, "Direct3DCreate9Ex"));
    if (!pfnCreate9) {
        return;
    }
    IDirect3D9* legacy = pfnCreate9(D3D_SDK_VERSION);
    UINT legacyAdapters = 0;
    HRESULT capsHr = E_FAIL;
    if (legacy) {
        legacyAdapters = legacy->GetAdapterCount();
        D3DCAPS9 caps = {};
        capsHr = legacy->GetDeviceCaps(0, D3DDEVTYPE_HAL, &caps);
        legacy->Release();
    }

    HRESULT exHr = E_NOTIMPL;
    UINT exAdapters = 0;
    const char* mode = "d3d9";
    bool presentImmediately = false;
    if (g_Config.forceNullDevice) {
        // render_device = null: the null device whatever the session offers.
        if (PatchModuleIat(rp9, "d3d9.dll", "Direct3DCreate9", reinterpret_cast<void*>(&HookDirect3DCreate9Null))) {
            g_NullRenderDevice = true;
            mode = "null";
        }
    } else if (SUCCEEDED(capsHr) && g_VirtualClock && !g_Config.virtualClockPaced) {
        g_PfnDirect3DCreate9 = pfnCreate9;
        presentImmediately = PatchModuleIat(rp9, "d3d9.dll", "Direct3DCreate9",
                                            reinterpret_cast<void*>(&HookDirect3DCreate9Immediate));
    }
    if (FAILED(capsHr) && !g_NullRenderDevice) {
        IDirect3D9Ex* ex = nullptr;
        if (pfnCreate9Ex) {
            exHr = pfnCreate9Ex(D3D_SDK_VERSION, &ex);
        }
        if (SUCCEEDED(exHr) && ex) {
            exAdapters = ex->GetAdapterCount();
            ex->Release();
        }
        if (exAdapters > 0) {
            g_PfnDirect3DCreate9Ex = pfnCreate9Ex;
            mode = PatchModuleIat(rp9, "d3d9.dll", "Direct3DCreate9",
                                  reinterpret_cast<void*>(&HookDirect3DCreate9))
                       ? "d3d9ex"
                       : "d3d9";
        } else if (PatchModuleIat(rp9, "d3d9.dll", "Direct3DCreate9",
                                  reinterpret_cast<void*>(&HookDirect3DCreate9Null))) {
            g_NullRenderDevice = true;
            mode = "null";
        }
    }
    char msg[320];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"render_device\",\"mode\":\"%s\",\"legacy_adapters\":%u,"
                  "\"legacy_caps_hr\":\"0x%08lX\",\"d3d9ex_hr\":\"0x%08lX\",\"d3d9ex_adapters\":%u,"
                  "\"present_immediately\":%s",
                  mode, legacyAdapters, static_cast<unsigned long>(capsHr),
                  static_cast<unsigned long>(exHr), exAdapters, presentImmediately ? "true" : "false");
    WriteLogLine(msg);
}

// ---------------------------------------------------------------------------
// DACOM DirectX9 wrapper factory
// ---------------------------------------------------------------------------

class ProbeDirectX9Factory final : public IComponentFactory {
public:
    Genresult __stdcall QueryInterface(const char* iid, void** out) override {
        if (!out) {
            return kGrInterfaceUnsupported;
        }
        if (iid && std::strcmp(iid, "1.11_IComponentFactory") == 0) {
            AddRef();
            *out = static_cast<IComponentFactory*>(this);
            return kGrOk;
        }
        *out = nullptr;
        return kGrInterfaceUnsupported;
    }

    unsigned long __stdcall AddRef() override {
        return static_cast<unsigned long>(InterlockedIncrement(&m_RefCount));
    }

    unsigned long __stdcall Release() override {
        return static_cast<unsigned long>(InterlockedDecrement(&m_RefCount));
    }

    Genresult __stdcall CreateInstance(Aggdesc* desc, void** instance) override {
        if (!g_OrigDirectX9Factory) {
            if (instance) {
                *instance = nullptr;
            }
            return kGrInterfaceUnsupported;
        }
        SelectRenderDevice();
        const Genresult gr = g_OrigDirectX9Factory->CreateInstance(desc, instance);
        if (gr == kGrOk && instance && *instance) {
            InstallPipelineVtableHooks(*instance);
        }
        return gr;
    }

private:
    volatile LONG m_RefCount = 1;
};

ProbeDirectX9Factory g_ProbeFactory;

int __cdecl FindOriginalDirectX9Cb(IDAComponent* factory, const char* /*name*/, void* /*priority*/,
                                   void* /*context*/) {
    if (factory && factory != static_cast<IDAComponent*>(&g_ProbeFactory)) {
        factory->QueryInterface("1.11_IComponentFactory",
                                reinterpret_cast<void**>(&g_OrigDirectX9Factory));
        if (g_OrigDirectX9Factory) {
            return 0;  // stop walk
        }
    }
    return 1;
}

// ---------------------------------------------------------------------------
// Fault log (fault_log) and heap checks (heap_check)
// ---------------------------------------------------------------------------
//
// The fault handler can run while the heap is already damaged, so it formats into stack
// buffers and writes the exception and a stack scan before it asks DbgHelp (which allocates)
// for the symbolised stack.

PVOID g_FaultHandler = nullptr;
volatile LONG g_FaultCount = 0;
volatile LONG g_FaultLogClosed = 0;
HANDLE g_FaultProcess = nullptr;
bool g_FaultSymbolsLoaded = false;
char g_FaultExeDir[MAX_PATH] = {};
bool g_HeapCorruptLogged = false;
int g_HeapLastGoodFrame = -1;

void WriteLogLineRaw(const char* body) {
    if (InterlockedCompareExchange(&g_FaultLogClosed, 0, 0) != 0) {
        return;
    }
    EnterCriticalSection(&g_Lock);
    if (g_LogFile) {
        std::fprintf(g_LogFile, "{\"t_s\":%.3f,%s}\n", ElapsedSec(), body);
        std::fflush(g_LogFile);
    }
    LeaveCriticalSection(&g_Lock);
}

// "<module>+0x<offset>" without heap use; false when the address lies in no module.
bool DescribeCodeAddress(uintptr_t address, char* out, size_t outSize) {
    HMODULE mod = nullptr;
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCSTR>(address), &mod) ||
        mod == nullptr) {
        std::snprintf(out, outSize, "0x%08lx", static_cast<unsigned long>(address));
        return false;
    }
    char path[MAX_PATH] = {};
    GetModuleFileNameA(mod, path, MAX_PATH);
    const char* name = std::strrchr(path, '\\');
    name = name != nullptr ? name + 1 : path;
    std::snprintf(out, outSize, "%s+0x%lx", name,
                  static_cast<unsigned long>(address - reinterpret_cast<uintptr_t>(mod)));
    return true;
}

// A stack value that points just behind a call instruction in a module of the game folder.
bool LooksLikeGameReturnAddress(uintptr_t value) {
    HMODULE mod = nullptr;
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCSTR>(value), &mod) ||
        mod == nullptr || mod == g_SelfModule) {
        return false;
    }
    char path[MAX_PATH] = {};
    GetModuleFileNameA(mod, path, MAX_PATH);
    if (_strnicmp(path, g_FaultExeDir, std::strlen(g_FaultExeDir)) != 0) {
        return false;
    }
    MEMORY_BASIC_INFORMATION mbi = {};
    if (VirtualQuery(reinterpret_cast<void*>(value - 6), &mbi, sizeof(mbi)) == 0 ||
        (mbi.Protect & (PAGE_EXECUTE_READ | PAGE_EXECUTE | PAGE_EXECUTE_READWRITE)) == 0) {
        return false;
    }
    const auto* code = reinterpret_cast<const unsigned char*>(value);
    if (code[-5] == 0xE8) {
        return true;  // call rel32
    }
    if (code[-6] == 0xFF && (code[-5] & 0x38) == 0x10) {
        return true;  // call [disp32] / [reg+disp32]
    }
    if (code[-3] == 0xFF && (code[-2] & 0x38) == 0x10) {
        return true;  // call [reg+disp8]
    }
    return code[-2] == 0xFF && (code[-1] & 0x38) == 0x10;  // call reg / [reg]
}

void LogFaultSymbols(LONG faultIndex, const CONTEXT& context) {
    if (!g_FaultSymbolsLoaded) {
        SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
        g_FaultSymbolsLoaded = SymInitialize(g_FaultProcess, g_FaultExeDir, TRUE) != FALSE;
    } else {
        SymRefreshModuleList(g_FaultProcess);
    }
    if (!g_FaultSymbolsLoaded) {
        WriteLogLineRaw("\"event\":\"fault_symbols\",\"ok\":false");
        return;
    }
    CONTEXT ctx = context;
    STACKFRAME64 frame = {};
    frame.AddrPC.Offset = ctx.Eip;
    frame.AddrPC.Mode = AddrModeFlat;
    frame.AddrFrame.Offset = ctx.Ebp;
    frame.AddrFrame.Mode = AddrModeFlat;
    frame.AddrStack.Offset = ctx.Esp;
    frame.AddrStack.Mode = AddrModeFlat;
    alignas(SYMBOL_INFO) unsigned char symBuffer[sizeof(SYMBOL_INFO) + 256] = {};
    auto* sym = reinterpret_cast<SYMBOL_INFO*>(symBuffer);
    for (int depth = 0; depth < 40; ++depth) {
        if (!StackWalk64(IMAGE_FILE_MACHINE_I386, g_FaultProcess, GetCurrentThread(), &frame, &ctx,
                         nullptr, SymFunctionTableAccess64, SymGetModuleBase64, nullptr) ||
            frame.AddrPC.Offset == 0) {
            break;
        }
        const uintptr_t pc = static_cast<uintptr_t>(frame.AddrPC.Offset);
        char where[160];
        DescribeCodeAddress(pc, where, sizeof(where));
        char function[200] = "?";
        std::memset(symBuffer, 0, sizeof(symBuffer));
        sym->SizeOfStruct = sizeof(SYMBOL_INFO);
        sym->MaxNameLen = 255;
        DWORD64 displacement = 0;
        if (SymFromAddr(g_FaultProcess, frame.AddrPC.Offset, &displacement, sym)) {
            std::snprintf(function, sizeof(function), "%s+0x%llx", sym->Name,
                          static_cast<unsigned long long>(displacement));
        }
        char file[200] = "";
        IMAGEHLP_LINE64 line = {};
        line.SizeOfStruct = sizeof(line);
        DWORD lineDisplacement = 0;
        if (SymGetLineFromAddr64(g_FaultProcess, frame.AddrPC.Offset, &lineDisplacement, &line) &&
            line.FileName != nullptr) {
            const char* src = std::strstr(line.FileName, "\\src\\");
            std::snprintf(file, sizeof(file), "%s:%lu", src != nullptr ? src + 1 : line.FileName,
                          static_cast<unsigned long>(line.LineNumber));
        }
        for (char* p = file; *p != '\0'; ++p) {
            if (*p == '\\') *p = '/';
        }
        char msg[700];
        std::snprintf(msg, sizeof(msg),
                      "\"event\":\"fault_frame\",\"fault\":%ld,\"depth\":%d,\"address\":\"%s\","
                      "\"function\":\"%s\",\"source\":\"%s\"",
                      faultIndex, depth, where, function, file);
        WriteLogLineRaw(msg);
    }
}

bool IsFatalExceptionCode(DWORD code) {
    switch (code) {
    case 0xC0000374:  // STATUS_HEAP_CORRUPTION
    case 0xC0000409:  // STATUS_STACK_BUFFER_OVERRUN
    case EXCEPTION_ACCESS_VIOLATION:
    case EXCEPTION_ILLEGAL_INSTRUCTION:
    case EXCEPTION_PRIV_INSTRUCTION:
    case EXCEPTION_INT_DIVIDE_BY_ZERO:
    case EXCEPTION_STACK_OVERFLOW:
        return true;
    default:
        return false;
    }
}

LONG CALLBACK FaultHandler(EXCEPTION_POINTERS* info) {
    const DWORD code = info->ExceptionRecord->ExceptionCode;
    if (!IsFatalExceptionCode(code)) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    const LONG index = InterlockedIncrement(&g_FaultCount);
    if (index > 4) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    const uintptr_t address = reinterpret_cast<uintptr_t>(info->ExceptionRecord->ExceptionAddress);
    char where[160];
    DescribeCodeAddress(address, where, sizeof(where));
    char access[96] = "";
    if (code == EXCEPTION_ACCESS_VIOLATION && info->ExceptionRecord->NumberParameters >= 2) {
        std::snprintf(access, sizeof(access), ",\"access\":%lu,\"target\":\"0x%08lx\"",
                      static_cast<unsigned long>(info->ExceptionRecord->ExceptionInformation[0]),
                      static_cast<unsigned long>(info->ExceptionRecord->ExceptionInformation[1]));
    }
    char msg[512];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"fault\",\"fault\":%ld,\"frame\":%d,\"code\":\"0x%08lX\","
                  "\"address\":\"%s\",\"thread\":%lu,\"quit_posted\":%s%s",
                  index, g_TotalFrames, static_cast<unsigned long>(code), where,
                  static_cast<unsigned long>(GetCurrentThreadId()), g_QuitPosted ? "true" : "false",
                  access);
    WriteLogLineRaw(msg);

    // Stack scan: return addresses into game modules between ESP and ESP + 8 KB.
    const CONTEXT& ctx = *info->ContextRecord;
    char scan[1800];
    size_t used = static_cast<size_t>(
        std::snprintf(scan, sizeof(scan), "\"event\":\"fault_stack_scan\",\"fault\":%ld,\"addresses\":[",
                      index));
    int found = 0;
    const auto* stack = reinterpret_cast<const uintptr_t*>(static_cast<uintptr_t>(ctx.Esp));
    for (int i = 0; i < 2048 && found < 32; ++i) {
        MEMORY_BASIC_INFORMATION mbi = {};
        if (VirtualQuery(stack + i, &mbi, sizeof(mbi)) == 0 || mbi.State != MEM_COMMIT) {
            break;
        }
        const uintptr_t value = stack[i];
        if (!LooksLikeGameReturnAddress(value)) {
            continue;
        }
        char entry[160];
        DescribeCodeAddress(value, entry, sizeof(entry));
        const int n = std::snprintf(scan + used, sizeof(scan) - used, "%s\"%s\"", found ? "," : "", entry);
        if (n < 0 || used + static_cast<size_t>(n) + 4 >= sizeof(scan)) {
            break;
        }
        used += static_cast<size_t>(n);
        ++found;
    }
    std::snprintf(scan + used, sizeof(scan) - used, "]");
    WriteLogLineRaw(scan);

    LogFaultSymbols(index, ctx);
    return EXCEPTION_CONTINUE_SEARCH;
}

void InstallFaultHandler() {
    GetModuleFileNameA(nullptr, g_FaultExeDir, MAX_PATH);
    char* slash = std::strrchr(g_FaultExeDir, '\\');
    if (slash != nullptr) {
        slash[1] = '\0';
    }
    // A handle of its own gives DbgHelp a session apart from the frame dissection's.
    DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(), &g_FaultProcess, 0,
                    FALSE, DUPLICATE_SAME_ACCESS);
    g_FaultHandler = AddVectoredExceptionHandler(1, FaultHandler);
    char msg[128];
    std::snprintf(msg, sizeof(msg), "\"event\":\"fault_log\",\"installed\":%s",
                  g_FaultHandler != nullptr ? "true" : "false");
    WriteLogLine(msg);
}

// HeapValidate on every heap of the process. Logs the first failure (with the last frame that
// passed) once; `where` names the check point.
bool ValidateProcessHeaps(const char* where) {
    HANDLE heaps[64];
    const DWORD count = GetProcessHeaps(64, heaps);
    const HANDLE processHeap = GetProcessHeap();
    for (DWORD i = 0; i < count && i < 64; ++i) {
        if (HeapValidate(heaps[i], 0, nullptr)) {
            continue;
        }
        if (!g_HeapCorruptLogged) {
            g_HeapCorruptLogged = true;
            char msg[256];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"heap_check\",\"ok\":false,\"where\":\"%s\",\"frame\":%d,"
                          "\"last_good_frame\":%d,\"heap\":%lu,\"process_heap\":%s",
                          where, g_TotalFrames, g_HeapLastGoodFrame, static_cast<unsigned long>(i),
                          heaps[i] == processHeap ? "true" : "false");
            WriteLogLineRaw(msg);
        }
        return false;
    }
    g_HeapLastGoodFrame = g_TotalFrames;
    return true;
}

void MaybeCheckHeaps() {
    if (g_Config.heapCheckFrames <= 0 || g_HeapCorruptLogged ||
        g_TotalFrames % g_Config.heapCheckFrames != 0) {
        return;
    }
    ValidateProcessHeaps("frame");
}

void InitializeProbe() {
    g_AttachTickMs = GetTickCount64();
    InitializeCriticalSection(&g_Lock);
    InitializeCriticalSection(&g_InputLock);
    g_InputLockInitialized = true;
    InitializeCriticalSection(&g_VideoLock);
    g_VideoLockInitialized = true;

    const std::string exeDir = GetExeDir();
    g_ScenarioPath = GetEnvString("FL_PROBE_SCENARIO");
    if (g_ScenarioPath.empty()) {
        g_ScenarioPath = JoinPath(exeDir, "fl_probe.ini");
    }
    g_ScenarioRelPath = GetEnvString("FL_PROBE_SCENARIO_REL");
    if (g_ScenarioRelPath.empty()) {
        g_ScenarioRelPath = NormalizeScenarioRelPath(g_ScenarioPath);
    }
    g_LogPath = GetEnvString("FL_PROBE_LOG");
    if (g_LogPath.empty()) {
        g_LogPath = JoinPath(exeDir, "fl_probe.log");
    }
    g_OutDir = GetEnvString("FL_PROBE_OUT_DIR");
    g_TracePath = GetEnvString("FL_PROBE_TRACE");

    g_Config = LoadScenario(g_ScenarioPath);
    g_ProbeRole = ToLower(GetEnvString("FL_PROBE_ROLE"));
    if (g_ProbeRole.empty() && ToLower(ModuleNameOfAddress(GetModuleHandleA(nullptr))) == "flserver.exe") {
        g_ProbeRole = "server";
    }
    // Input isolation applies to the game; the server has no game input.
    g_InputIsolation = g_Config.valid && g_Config.inputIsolation && g_ProbeRole != "server";
    g_VirtualInputActive = g_Config.valid && (g_Config.virtualInput || g_InputIsolation);

    char initMsg[1024];
    std::snprintf(
        initMsg, sizeof(initMsg),
        "\"event\":\"dll_attach\",\"scenario\":\"%s\",\"valid\":%s,\"steps\":%u,\"max_seconds\":%.2f,\"virtual_input\":%s,"
        "\"input_isolation\":%s,\"skip_animations\":%s",
        JsonEscape(g_ScenarioRelPath).c_str(), g_Config.valid ? "true" : "false",
        static_cast<unsigned int>(g_Config.steps.size()), g_Config.maxSeconds,
        g_VirtualInputActive ? "true" : "false", g_InputIsolation ? "true" : "false",
        g_Config.skipAnimations ? "true" : "false");
    WriteLogLine(initMsg);
    if (!InstallNetworkGuard()) {
        WriteLogLine("\"event\":\"error\",\"detail\":\"network guard incomplete, process ended\"");
        TerminateProcess(GetCurrentProcess(), kNetGuardFailedExitCode);
    }
    // The probe stays loaded until the process ends: the guard lasts as long, and the watchdog
    // thread, which ends a run whose game does not exit after the quit, runs to the end.
    {
        HMODULE pinned = nullptr;
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                           reinterpret_cast<LPCSTR>(&InitializeProbe), &pinned);
    }
    InstallDirectPlayHostHook();
    g_UserDirRoot = GetEnvString("FL_PROBE_USER_DIR");
    if (g_ProbeRole == "client" || g_ProbeRole == "server") {
        StartVirtualRegistry();
        if (g_ProbeRole == "server") {
            PatchRegistryImports(GetModuleHandleA("mfc140.dll"));
        }
    }

    if (!g_Config.valid) {
        return;
    }

    InstallModalDialogHooks();
    if (g_ProbeRole != "server") {
        InstallMovieHooks();
    }
    if (g_Config.faultLog) {
        InstallFaultHandler();
    }
    if (g_ProbeRole == "server") {
        // The server runs on the real clock, ticks in ServerTick and has no render pipeline.
        g_Config.virtualClockFps = 0.0;
        StartVirtualClock();
        return;
    }
    InstallVirtualInputHooks();
    StartVirtualClock();
    g_StepIndex = 0;
    BeginCurrentStep();

    HMODULE dacomMod = GetModuleHandleA("dacom.dll");
    if (!dacomMod) {
        WriteLogLine("\"event\":\"error\",\"detail\":\"dacom.dll not loaded\"");
        return;
    }
    auto pfnAcquire = reinterpret_cast<DacomAcquireFn>(GetProcAddress(dacomMod, "DACOM_Acquire"));
    if (!pfnAcquire) {
        WriteLogLine("\"event\":\"error\",\"detail\":\"DACOM_Acquire missing\"");
        return;
    }
    ICOManager* dacom = pfnAcquire();
    if (!dacom) {
        WriteLogLine("\"event\":\"error\",\"detail\":\"DACOM_Acquire returned null\"");
        return;
    }

    dacom->EnumerateComponents("DirectX9", FindOriginalDirectX9Cb, nullptr);
    if (!g_OrigDirectX9Factory) {
        WriteLogLine("\"event\":\"error\",\"detail\":\"DirectX9 factory not registered\"");
        return;
    }

    // Priority 0x50000000 sorts ahead of RP9.dll's 0x40000000.
    const Genresult regGr = dacom->RegisterComponent(
        &g_ProbeFactory, "DirectX9", reinterpret_cast<void*>(static_cast<uintptr_t>(0x50000000)));
    char regMsg[128];
    std::snprintf(regMsg, sizeof(regMsg), "\"event\":\"factory_registered\",\"gr\":%ld", regGr);
    WriteLogLine(regMsg);
}

void ShutdownProbe(bool processTerminating) {
    InterlockedExchange(&g_ShutdownRequested, 1);
    InterlockedExchange(&g_ProbeDetaching, 1);
    if (g_FaultHandler != nullptr) {
        RemoveVectoredExceptionHandler(g_FaultHandler);
        g_FaultHandler = nullptr;
    }
    InterlockedExchange(&g_FaultLogClosed, 1);
    ClearAllVirtualInputs();
    if (!processTerminating && g_WatchdogThread) {
        WaitForSingleObject(g_WatchdogThread, 1000);
    }
    if (g_WatchdogThread) {
        CloseHandle(g_WatchdogThread);
        g_WatchdogThread = nullptr;
    }

    if (!processTerminating) {
        StopVideoCaptureIfActive("dll_detach", -1);
        if (g_DissectWicFactory) {
            g_DissectWicFactory->Release();
            g_DissectWicFactory = nullptr;
        }
        if (g_MfStarted) {
            MFShutdown();
            g_MfStarted = false;
        }
        if (g_ComInitializedByProbe) {
            CoUninitialize();
            g_ComInitializedByProbe = false;
        }
    }

    LogNetGuardSummary();
    char msg[160];
    if (!processTerminating) {
        RemoveNetworkGuard();
    }
    const ULONGLONG quitAt = static_cast<ULONGLONG>(g_QuitRequestedMs);
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"dll_detach\",\"frames\":%d,\"scene_frames\":%d,\"quit_to_exit_ms\":%lld",
                  g_TotalFrames, g_SceneFrames,
                  quitAt != 0 ? static_cast<long long>(GetTickCount64() - quitAt) : -1LL);
    WriteLogLine(msg);

    if (!processTerminating && g_OrigDirectX9Factory) {
        g_OrigDirectX9Factory->Release();
    }
    g_OrigDirectX9Factory = nullptr;

    if (g_VideoLockInitialized) {
        DeleteCriticalSection(&g_VideoLock);
        g_VideoLockInitialized = false;
    }
    if (g_InputLockInitialized) {
        DeleteCriticalSection(&g_InputLock);
        g_InputLockInitialized = false;
    }

    EnterCriticalSection(&g_Lock);
    if (g_LogFile) {
        std::fclose(g_LogFile);
        g_LogFile = nullptr;
    }
    if (g_TraceFile) {
        std::fclose(g_TraceFile);
        g_TraceFile = nullptr;
    }
    LeaveCriticalSection(&g_Lock);
    DeleteCriticalSection(&g_Lock);
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID reserved) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_SelfModule = module;
        DisableThreadLibraryCalls(module);
        InitializeProbe();
    } else if (reason == DLL_PROCESS_DETACH) {
        ShutdownProbe(reserved != nullptr);
    }
    return TRUE;
}
