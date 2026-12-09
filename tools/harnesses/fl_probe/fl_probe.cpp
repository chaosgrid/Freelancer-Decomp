// fl_probe.cpp -- In-game DACOM [Libraries] probe DLL for automated rendering,
// wireframe toggling, in-process virtual mouse/keyboard input, PNG screenshot
// capture, Media Foundation MP4 video capture, JSONL logging, and clean exit.
//
// Built as a 32-bit x86 DLL matching Freelancer's DACOM/IRenderPipeline/DirectInput8
// ABI without depending on src/ headers or modifying any game binaries.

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

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

#pragma comment(lib, "dinput8.lib")
#pragma comment(lib, "dxguid.lib")
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "windowscodecs.lib")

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

// Verified 0-based IRenderPipeline vtable slot indices.
constexpr size_t kSlotCreateBuffers = 12;
constexpr size_t kSlotSwapBuffers = 16;
constexpr size_t kSlotLockBuffer = 17;
constexpr size_t kSlotUnlockBuffer = 18;
constexpr size_t kSlotSetPerspective = 37;
constexpr size_t kSlotBeginScene = 57;
constexpr size_t kSlotEndScene = 58;
constexpr size_t kSlotResetRenderStates = 59;
constexpr size_t kSlotSetRenderState = 60;

constexpr unsigned int kD3dRsFillMode = 8;
constexpr int kD3dFillWireframe = 2;
constexpr int kD3dFillSolid = 3;

using FnCreateBuffers = Genresult(__stdcall*)(void* self, HWND hwnd, const RenderModeBlob* mode,
                                              RenderModeBlob* outMode);
using FnSwapBuffers = Genresult(__stdcall*)(void* self);
using FnLockBuffer = Genresult(__stdcall*)(void* self, void* outData);
using FnUnlockBuffer = Genresult(__stdcall*)(void* self);
using FnSetPerspective = Genresult(__stdcall*)(void* self, float fovDeg, float aspect,
                                               float nearPlane, float farPlane);
using FnBeginScene = Genresult(__stdcall*)(void* self);
using FnEndScene = Genresult(__stdcall*)(void* self);
using FnResetRenderStates = Genresult(__stdcall*)(void* self);
using FnSetRenderState = Genresult(__stdcall*)(void* self, unsigned int state, int value);

// ---------------------------------------------------------------------------
// Scenario model & INI parser
// ---------------------------------------------------------------------------

enum class StepAction {
    Wait,
    FillMode,
    Screenshot,
    VideoStart,
    VideoStop,
    KeyDown,
    KeyUp,
    KeyTap,
    MouseDown,
    MouseUp,
    MouseClick,
    MouseMove,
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
        return true;
    default:
        return false;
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
            }
        } else if (curStep != nullptr) {
            if (key == "action") {
                const std::string act = ToLower(val);
                if (act == "wait") curStep->action = StepAction::Wait;
                else if (act == "fill_mode") curStep->action = StepAction::FillMode;
                else if (act == "screenshot") curStep->action = StepAction::Screenshot;
                else if (act == "video_start") curStep->action = StepAction::VideoStart;
                else if (act == "video_stop") curStep->action = StepAction::VideoStop;
                else if (act == "key_down") curStep->action = StepAction::KeyDown;
                else if (act == "key_up") curStep->action = StepAction::KeyUp;
                else if (act == "key_tap") curStep->action = StepAction::KeyTap;
                else if (act == "mouse_down") curStep->action = StepAction::MouseDown;
                else if (act == "mouse_up") curStep->action = StepAction::MouseUp;
                else if (act == "mouse_click") curStep->action = StepAction::MouseClick;
                else if (act == "mouse_move") curStep->action = StepAction::MouseMove;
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
            } else if (key == "key" || key == "keys") {
                curStep->keySpec = val;
                curStep->keys = ParseKeySpecList(val);
            } else if (key == "button") {
                curStep->mouseButton = ParseMouseButtonName(val);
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
            }
        }
    }
    std::fclose(f);

    std::sort(cfg.steps.begin(), cfg.steps.end(), [](const ProbeStep& a, const ProbeStep& b) {
        return a.order < b.order;
    });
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

IComponentFactory* g_OrigDirectX9Factory = nullptr;
bool g_VtableHooked = false;
void** g_HookedVtable = nullptr;

FnCreateBuffers g_OrigCreateBuffers = nullptr;
FnSwapBuffers g_OrigSwapBuffers = nullptr;
FnLockBuffer g_OrigLockBuffer = nullptr;
FnUnlockBuffer g_OrigUnlockBuffer = nullptr;
FnSetPerspective g_OrigSetPerspective = nullptr;
FnBeginScene g_OrigBeginScene = nullptr;
FnEndScene g_OrigEndScene = nullptr;
FnResetRenderStates g_OrigResetRenderStates = nullptr;
FnSetRenderState g_OrigSetRenderState = nullptr;

HWND g_Hwnd = nullptr;
int g_ClientWidth = 1600;
int g_ClientHeight = 900;
HANDLE g_WatchdogThread = nullptr;
volatile LONG g_ShutdownRequested = 0;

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
        if (_stricmp(modName, dllName) != 0) {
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
// In-process virtual mouse, keyboard, focus, and DirectInput8 hooks
// ---------------------------------------------------------------------------

CRITICAL_SECTION g_InputLock;
bool g_InputLockInitialized = false;
bool g_InputHooksInstalled = false;
bool g_VirtualInputActive = false;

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

LRESULT CALLBACK HookWndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    if (g_VirtualInputActive) {
        if (msg == WM_ACTIVATEAPP && wparam == FALSE) {
            return 0;
        }
        if (msg == WM_KILLFOCUS) {
            return 0;
        }
    }
    return g_OrigWndProc ? CallWindowProcA(g_OrigWndProc, hwnd, msg, wparam, lparam)
                         : DefWindowProcA(hwnd, msg, wparam, lparam);
}

void PatchInputIatOnModule(HMODULE mod) {
    if (!mod) {
        return;
    }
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
        PostMessageA(g_Hwnd, down ? WM_KEYDOWN : WM_KEYUP, static_cast<WPARAM>(vk),
                     BuildKeyLParam(vk, !down));
    }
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

    if (g_Hwnd && IsWindow(g_Hwnd)) {
        PostMessageA(g_Hwnd, WM_MOUSEMOVE, CurrentMouseMkFlags(), MAKELPARAM(px, py));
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
    ev.dwTimeStamp = GetTickCount();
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

void RequestCleanQuit(const char* reason) {
    if (g_QuitPosted) {
        return;
    }
    g_QuitPosted = true;
    InterlockedExchange(&g_ShutdownRequested, 1);

    ClearAllVirtualInputs();
    StopVideoCaptureIfActive(reason, -1);

    HWND target = ResolveMainWindow();
    char msg[256];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"quit_requested\",\"reason\":\"%s\",\"hwnd\":\"0x%p\",\"frames\":%d,\"scene_frames\":%d",
                  reason, static_cast<void*>(target), g_TotalFrames, g_SceneFrames);
    WriteLogLine(msg);

    if (target && IsWindow(target)) {
        PostMessageA(target, WM_CLOSE, 0, 0);
    } else {
        PostQuitMessage(0);
    }
}

DWORD WINAPI WatchdogThreadProc(LPVOID) {
    const ULONGLONG deadlineMs = g_AttachTickMs + static_cast<ULONGLONG>(g_Config.maxSeconds * 1000.0);
    for (;;) {
        if (InterlockedCompareExchange(&g_ShutdownRequested, 0, 0) != 0) {
            return 0;
        }
        const ULONGLONG now = GetTickCount64();
        if (now >= deadlineMs) {
            char msg[256];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"watchdog_timeout\",\"max_seconds\":%.2f,\"frames\":%d,\"scene_frames\":%d,\"step\":%u",
                          g_Config.maxSeconds, g_TotalFrames, g_SceneFrames,
                          static_cast<unsigned int>(g_StepIndex));
            WriteLogLine(msg);
            RequestCleanQuit("watchdog_timeout");
            Sleep(4000);
            TerminateProcess(GetCurrentProcess(), 2);
            return 0;
        }
        Sleep(200);
    }
}

void EnsureWatchdogStarted() {
    if (!g_WatchdogThread && g_Config.valid && g_Config.maxSeconds > 0.0) {
        g_WatchdogThread = CreateThread(nullptr, 0, WatchdogThreadProc, nullptr, 0, nullptr);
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
// Scenario step runner
// ---------------------------------------------------------------------------

void BeginCurrentStep() {
    g_StepTimerStarted = false;
    g_StepStartMs = 0;
    g_StepFrames = 0;
    g_StepSceneFrames = 0;
    g_StepPhaseInitialized = false;
    g_StepSubPhase = 0;
}

void AdvanceScenarioPreSwap(void* pipeline) {
    if (!g_Config.valid) {
        return;
    }

    const ULONGLONG now = GetTickCount64();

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
            WriteLogLine(msg);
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
            WriteLogLine(msg);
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
                if (step.hasTo) {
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
            if (g_StepSubPhase == 0) {
                if (g_StepFrames < 2) {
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
            char msg[256];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"mouse_click\",\"step\":%d,\"button\":%d,\"x\":%d,\"y\":%d,\"frame\":%d",
                          step.order, step.mouseButton, g_VirtMouseX, g_VirtMouseY, g_TotalFrames);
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

        if (step.action == StepAction::Quit) {
            RequestCleanQuit("scenario_complete");
            ++g_StepIndex;
            return;
        }
    }
}

// ---------------------------------------------------------------------------
// IRenderPipeline vtable hooks
// ---------------------------------------------------------------------------

Genresult __stdcall HookCreateBuffers(void* self, HWND hwnd, const RenderModeBlob* mode,
                                      RenderModeBlob* outMode) {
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

Genresult __stdcall HookSetPerspective(void* self, float fovDeg, float aspect, float nearPlane,
                                       float farPlane) {
    if (g_InScene) {
        g_DrewPerspectiveThisFrame = true;
    }
    return g_OrigSetPerspective(self, fovDeg, aspect, nearPlane, farPlane);
}

Genresult __stdcall HookBeginScene(void* self) {
    const Genresult gr = g_OrigBeginScene(self);
    if (gr >= 0) {
        g_InScene = true;
        g_DrewPerspectiveThisFrame = false;
        if (g_CurrentFillMode == kD3dFillWireframe && g_OrigSetRenderState) {
            g_OrigSetRenderState(self, kD3dRsFillMode, kD3dFillWireframe);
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
    return gr;
}

Genresult __stdcall HookSetRenderState(void* self, unsigned int state, int value) {
    if (state == kD3dRsFillMode && g_CurrentFillMode == kD3dFillWireframe) {
        value = kD3dFillWireframe;
    }
    return g_OrigSetRenderState(self, state, value);
}

Genresult __stdcall HookSwapBuffers(void* self) {
    ++g_TotalFrames;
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
            WriteLogLine(msg);
        }
    }

    AdvanceScenarioPreSwap(self);
    MaybeCaptureVideoFrame(self);

    const Genresult gr = g_OrigSwapBuffers(self);
    g_DrewPerspectiveThisFrame = false;
    // RenderMgr tests `SwapBuffers() == 0` strictly; S_PRESENT_OCCLUDED (>0) is a
    // success code on non-interactive desktops and must not trigger device-loss reset.
    return (gr > 0) ? kGrOk : gr;
}

bool InstallPipelineVtableHooks(void* pipelineInstance) {
    if (g_VtableHooked || !pipelineInstance) {
        return g_VtableHooked;
    }
    void** vtbl = *reinterpret_cast<void***>(pipelineInstance);
    if (!vtbl) {
        return false;
    }

    g_HookedVtable = vtbl;
    g_OrigCreateBuffers = reinterpret_cast<FnCreateBuffers>(vtbl[kSlotCreateBuffers]);
    g_OrigSwapBuffers = reinterpret_cast<FnSwapBuffers>(vtbl[kSlotSwapBuffers]);
    g_OrigLockBuffer = reinterpret_cast<FnLockBuffer>(vtbl[kSlotLockBuffer]);
    g_OrigUnlockBuffer = reinterpret_cast<FnUnlockBuffer>(vtbl[kSlotUnlockBuffer]);
    g_OrigSetPerspective = reinterpret_cast<FnSetPerspective>(vtbl[kSlotSetPerspective]);
    g_OrigBeginScene = reinterpret_cast<FnBeginScene>(vtbl[kSlotBeginScene]);
    g_OrigEndScene = reinterpret_cast<FnEndScene>(vtbl[kSlotEndScene]);
    g_OrigResetRenderStates = reinterpret_cast<FnResetRenderStates>(vtbl[kSlotResetRenderStates]);
    g_OrigSetRenderState = reinterpret_cast<FnSetRenderState>(vtbl[kSlotSetRenderState]);

    DWORD oldProtect = 0;
    const size_t patchBytes = (kSlotSetRenderState + 1) * sizeof(void*);
    if (!VirtualProtect(vtbl, patchBytes, PAGE_READWRITE, &oldProtect)) {
        return false;
    }

    vtbl[kSlotCreateBuffers] = reinterpret_cast<void*>(&HookCreateBuffers);
    vtbl[kSlotSwapBuffers] = reinterpret_cast<void*>(&HookSwapBuffers);
    vtbl[kSlotSetPerspective] = reinterpret_cast<void*>(&HookSetPerspective);
    vtbl[kSlotBeginScene] = reinterpret_cast<void*>(&HookBeginScene);
    vtbl[kSlotEndScene] = reinterpret_cast<void*>(&HookEndScene);
    vtbl[kSlotResetRenderStates] = reinterpret_cast<void*>(&HookResetRenderStates);
    vtbl[kSlotSetRenderState] = reinterpret_cast<void*>(&HookSetRenderState);

    DWORD dummy = 0;
    VirtualProtect(vtbl, patchBytes, oldProtect, &dummy);
    g_VtableHooked = true;
    WriteLogLine("\"event\":\"vtable_hooked\",\"slots\":[12,16,37,57,58,59,60]");
    return true;
}

// ---------------------------------------------------------------------------
// Optional D3D9Ex fallback for non-interactive desktops where legacy Direct3DCreate9
// returns D3DERR_NOTAVAILABLE. On interactive desktops legacy D3D9 is untouched.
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
    const HRESULT hr =
        g_OrigD3d9CreateDevice(self, adapter, devType, focusWnd, behaviorFlags, pp, outDev);
    if (SUCCEEDED(hr) && outDev && *outDev) {
        PatchDeviceVtableFor9Ex(*outDev);
    }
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

void MaybeEnableD3d9ExFallback() {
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
    if (!pfnCreate9 || !pfnCreate9Ex) {
        return;
    }
    IDirect3D9* probe = pfnCreate9(D3D_SDK_VERSION);
    bool legacyOk = false;
    if (probe) {
        D3DCAPS9 caps = {};
        if (SUCCEEDED(probe->GetDeviceCaps(0, D3DDEVTYPE_HAL, &caps))) {
            legacyOk = true;
        }
        probe->Release();
    }
    if (legacyOk) {
        return;
    }
    g_PfnDirect3DCreate9Ex = pfnCreate9Ex;
    if (PatchModuleIat(rp9, "d3d9.dll", "Direct3DCreate9",
                       reinterpret_cast<void*>(&HookDirect3DCreate9))) {
        WriteLogLine("\"event\":\"d3d9ex_fallback_enabled\",\"reason\":\"legacy_d3d9_not_available\"");
    }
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
        MaybeEnableD3d9ExFallback();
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
    g_LogPath = GetEnvString("FL_PROBE_LOG");
    if (g_LogPath.empty()) {
        g_LogPath = JoinPath(exeDir, "fl_probe.log");
    }
    g_OutDir = GetEnvString("FL_PROBE_OUT_DIR");

    g_Config = LoadScenario(g_ScenarioPath);
    g_VirtualInputActive = g_Config.valid && g_Config.virtualInput;

    char initMsg[1024];
    std::snprintf(
        initMsg, sizeof(initMsg),
        "\"event\":\"dll_attach\",\"scenario\":\"%s\",\"valid\":%s,\"steps\":%u,\"max_seconds\":%.2f,\"virtual_input\":%s",
        JsonEscape(g_ScenarioPath).c_str(), g_Config.valid ? "true" : "false",
        static_cast<unsigned int>(g_Config.steps.size()), g_Config.maxSeconds,
        g_VirtualInputActive ? "true" : "false");
    WriteLogLine(initMsg);

    if (!g_Config.valid) {
        return;
    }

    InstallVirtualInputHooks();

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
        if (g_MfStarted) {
            MFShutdown();
            g_MfStarted = false;
        }
        if (g_ComInitializedByProbe) {
            CoUninitialize();
            g_ComInitializedByProbe = false;
        }
    }

    char msg[160];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"dll_detach\",\"frames\":%d,\"scene_frames\":%d",
                  g_TotalFrames, g_SceneFrames);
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
    LeaveCriticalSection(&g_Lock);
    DeleteCriticalSection(&g_Lock);
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID reserved) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(module);
        InitializeProbe();
    } else if (reason == DLL_PROCESS_DETACH) {
        ShutdownProbe(reserved != nullptr);
    }
    return TRUE;
}
