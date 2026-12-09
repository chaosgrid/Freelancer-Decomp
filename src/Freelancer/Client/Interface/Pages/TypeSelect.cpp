// TypeSelect and TextMsgButton: the main-menu button column and its caption buttons. Declared
// in TypeSelect.h.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp.

#include "TypeSelect.h"

#include "Core/RenderMgr.h"
#include "Core/FrameTimer.h"
#include "Common/Fonts/IDsRdl.h"
#include "Network/LoginMgr.h"
#include "Interface/UISounds.h"
#include "MenuNavState.h"
#include "NeuroNet/Dialogs/NNPrompt.h"

#include "Common/ErrorHandler.h"
#include "Resources/StringIDs.h"

#include <mmsystem.h>
#include <string.h>

// Types and helpers local to this file.
namespace
{
    // DAT_0067c210 -- set once the multiplayer notice has been accepted.
    unsigned char g_MultiplayerNoticeAccepted = 0;

    // .rdata 0x005e2724 and the WARNING format (0x005e27a0) every ErrorHandler::log_last_error
    // call of Intro.cpp passes.
    char const g_IntroSourceFile[] = "E:\\FL\\Scratch\\Source\\Client\\Interface\\Intro.cpp";
    char g_IntroLastErrorFormat[] = "%s(%d) : WARNING:LastError:%s";

    // DAT_00614ae0 -- 01 in the PE image and never written: the m_IsNetworkAlive call is always
    // skipped.
    unsigned char const SKIP_NETWORK_ALIVE_PROBE = 1;

    // DLLVERSIONINFO as the inlined DllGetVersion probe fills it (cbSize = 0x14).
    struct DllVersionInfo
    {
        DWORD Size;
        DWORD Major;
        DWORD Minor;
        DWORD Build;
        DWORD PlatformID;
    };
    typedef HRESULT(CALLBACK* DllGetVersionFn)(DllVersionInfo* info);

    float const SLIDE_X = -0.455000013f;
    float const COLUMN_TOP_Y = 0.172499999f;
    float const COLUMN_STEP_Y = 0.0822000017f;
    float const COLUMN_Z = -1.0f;

    CTypeSelect g_TypeSelect;
} // namespace

// Button i's slide position for the current m_AnimTime; retail inlines it in both the
// slide-in and the slide-out.
void CTypeSelect::PlaceColumnButton(unsigned index)
{
    int const count = 6 - (int)index;
    double const offset = (double)count * 0.1;
    double const slideX = offset + m_AnimTime - 0.45500001311302185;
    Vector position;
    position.y = (float)((double)COLUMN_TOP_Y -
                                     (double)index *
                                         (double)COLUMN_STEP_Y);
    position.z = COLUMN_Z;
    Vector staticOffset = {0.0f, 0.0f, 0.0f};
    // DAT_005e28c8: at or left of -0.455 (or unordered) the button follows the slide and
    // the mesh is pushed by Offset + m_AnimTime; right of it the button rests at -0.455 and
    // the mesh at its origin.
    if (slideX > -0.45500001311302185)
    {
        position.x = SLIDE_X;
    }
    else
    {
        position.x = (float)slideX;
        staticOffset.x = (float)(offset + m_AnimTime);
    }
    m_Buttons[index].SetPosition(&position);
    m_Statics[index]->SetPosition(&staticOffset);
}

// ---------------------------------------------------------------------------------------
// TextMsgButton
// ---------------------------------------------------------------------------------------

// Retail: 0x00566380
CTextMsgButton::CTextMsgButton()
    : m_Command(0)
{
    m_Enabled = 1;
}

// Retail: 0x0059cda0
CTextMsgButton::~CTextMsgButton()
{
}

// Retail: 0x005664e0
void CTextMsgButton::MouseEnter(Vector const* /*Ray*/)
{
    if (m_Enabled != 0)
        PlayUIRolloverSound();
}

// Retail: 0x005664a0
bool CTextMsgButton::MouseEvent(Win3DMouseEvent const* event)
{
    if (event->Action != WIN3D_MOUSE_PRESS)
        return false;
    if (m_Enabled == 0)
        return false;
    if (event->Button != WIN3D_MOUSE_LEFT)
        return false;
    if (m_Parent == nullptr)
        return false;
    return m_Parent->ProcessMessage(WIN_MSG_COMMAND, (unsigned)m_Command, 0);
}

// Retail: 0x005753d0
void CTextMsgButton::Init(CWin3D* newParent, wchar_t const* caption, float boxWidth,
                         float boxHeight, int newCommand)
{
    m_Command = newCommand;
    m_Enabled = 1;
    Create(newParent, nullptr); // result not checked
    m_Width = boxWidth;
    m_Height = boxHeight;
    SetText(caption);
    SetFont("ButtonText", 1.0f);
}

// ---------------------------------------------------------------------------------------
// TypeSelect
// ---------------------------------------------------------------------------------------

CTypeSelect::CTypeSelect()
    : NextState(MENU_STATE_NONE)
    , m_Version(nullptr)
    , m_SensApi(nullptr)
    , m_IsNetworkAlive(nullptr)
    , m_PollIntervalMs(0)
    , m_LastPollMs(0)
    , m_AnimTime(0.0)
    , m_PendingCommand(MENU_STATE_NONE)
    , m_Animating(0)
    , m_Phase(0)
{
    // FUN_005662a0 (vftables 0x005e27cc / 0x005e27c4). Retail leaves +0x80, +0x534..+0x548 and
    // +0x554..+0x570 unwritten; the instance is static storage (zero), which the member
    // initialisers reproduce.
    for (unsigned index = 0; index < 5; ++index)
        m_Statics[index] = nullptr;
}

// Retail: 0x005661b0
CTypeSelect::~CTypeSelect()
{
    if (m_SensApi != nullptr)
    {
        if (!FreeLibrary(m_SensApi))
            ErrorHandler::LogLastError(g_IntroSourceFile, 0x17ed, SEVERITY_LEVEL_WARNING,
                                         g_IntroLastErrorFormat, GetLastError());
        m_SensApi = nullptr;
    }
    m_IsNetworkAlive = nullptr;
}

unsigned char CTypeSelect::ProbeMultiplayerAvailable()
{
    // CDPClient::GetClient on g_LoginMgr's CDPClient base (DAT_0067e7bc).
    if (g_LoginMgr.GetClient() == nullptr)
        return 0;
    if (SKIP_NETWORK_ALIVE_PROBE != 0 || m_IsNetworkAlive == nullptr)
        return 1;
    DWORD flags = 0;
    return m_IsNetworkAlive(&flags) != 0 ? 1 : 0;
}

// Retail: 0x005668f0
bool CTypeSelect::Create(CWin3D* newParent, void* /*Data*/)
{
    m_AnimTime = 1.0;
    CWin3D::Reparent(this, newParent);
    Win3DRegister(this);
    Flags = (unsigned char)((Flags & ~WIN3D_UNREGISTERED) | WIN3D_ACTIVE | WIN3D_VISIBLE);

    if (m_SensApi == nullptr)
    {
        // DllGetVersion of shdocvw.dll, inlined.
        DWORD major;
        DWORD minor;
        bool haveVersion = false;
        if (!IsBadWritePtr(&major, 4) && !IsBadWritePtr(&minor, 4))
        {
            major = 0;
            minor = 0;
            HMODULE const shDocVw = LoadLibraryA("shdocvw.dll");
            if (shDocVw != nullptr)
            {
                HRESULT result;
                DllGetVersionFn const getVersion = reinterpret_cast<DllGetVersionFn>(
                    GetProcAddress(shDocVw, "DllGetVersion"));
                if (getVersion != nullptr)
                {
                    DllVersionInfo info;
                    info.Size = 0x14;
                    info.Major = 0;
                    info.Minor = 0;
                    info.Build = 0;
                    info.PlatformID = 0;
                    result = getVersion(&info);
                    if (result >= 0)
                    {
                        major = info.Major;
                        minor = info.Minor;
                    }
                }
                else
                {
                    result = (HRESULT)0x80004005L; // E_FAIL
                }
                FreeLibrary(shDocVw);
                // Only E_FAIL itself skips the version test.
                haveVersion = result != (HRESULT)0x80004005L;
            }
        }
        else
        {
            // Retail jumps straight to the version test with whatever the locals held; they are
            // stack slots the probe owns, so this branch is never taken.
            major = 0;
            haveVersion = true;
        }
        (void)minor;

        // Version 5 or later -> sensapi.dll!m_IsNetworkAlive.
        if (haveVersion && major >= 5)
        {
            m_SensApi = LoadLibraryA("sensapi.dll");
            if (m_SensApi != nullptr)
            {
                m_IsNetworkAlive = reinterpret_cast<IsNetworkAliveFn>(
                    GetProcAddress(m_SensApi, "IsNetworkAlive"));
                if (m_IsNetworkAlive == nullptr)
                {
                    if (!FreeLibrary(m_SensApi))
                        ErrorHandler::LogLastError(g_IntroSourceFile, 0x17d9, SEVERITY_LEVEL_WARNING,
                                                     g_IntroLastErrorFormat, GetLastError());
                    m_IsNetworkAlive = nullptr;
                    m_SensApi = nullptr;
                }
            }
            else
            {
                m_IsNetworkAlive = nullptr;
                m_SensApi = nullptr;
            }
        }
        else
        {
            m_IsNetworkAlive = nullptr;
            m_SensApi = nullptr;
        }
    }

    m_Buttons[2].SetEnabled(ProbeMultiplayerAvailable()); // +0x34a, Multiplayer
    m_PollIntervalMs = 1000;
    m_LastPollMs = timeGetTime();
    return true;
}

// Retail: 0x00566ab0
void CTypeSelect::Destroy()
{
    UnregisterAllEvents();
    if (m_SensApi != nullptr)
    {
        if (!FreeLibrary(m_SensApi))
            ErrorHandler::LogLastError(g_IntroSourceFile, 0x17ed, SEVERITY_LEVEL_WARNING,
                                         g_IntroLastErrorFormat, GetLastError());
        m_SensApi = nullptr;
    }
    m_IsNetworkAlive = nullptr;
    HideAndDeactivate();

    // Every child is destroyed; StaticControls are also deleted. The class name (<= 31 chars) is
    // copied before Destroy and compared afterwards (14 bytes, terminator included).
    CWin3D* child = m_ChildHead;
    while (child != nullptr)
    {
        CWin3D* const next = child->GetNextSibling();
        char classCopy[32];
        classCopy[0] = '\0';
        if (child->ClassName != nullptr)
        {
            size_t length = strlen(child->ClassName);
            if (length >= 0x20)
                length = 0x1f;
            memcpy(classCopy, child->ClassName, length);
            classCopy[length] = '\0';
        }
        child->Destroy();
        if (memcmp(classCopy, "StaticControl", sizeof("StaticControl")) == 0)
            delete child;
        child = next;
    }

    if (m_Version != nullptr)
        delete m_Version;
    m_Version = nullptr;
    CWin3D::Unregister(this);
}

// Retail: 0x00566510
void CTypeSelect::Update()
{
    CWin3D::Update();

    unsigned const now = timeGetTime();
    if (now - m_LastPollMs > m_PollIntervalMs)
    {
        m_Buttons[2].SetEnabled(ProbeMultiplayerAvailable());
        m_LastPollMs = now;
    }

    // Above 1.0 (or unordered) only a running slide-out continues; otherwise a running
    // slide-out continues and an idle column slides in.
    bool const slideIn = (m_AnimTime <= 1.0) && m_Animating == 0;
    if (!(m_AnimTime <= 1.0) && m_Animating == 0)
        return;

    if (slideIn)
    {
        // dt capped at 0.5 (DAT_005c75e8), times 1.5 (DAT_005d3c48).
        double dt = GetClientFrameTimeCapped();
        if (dt > 0.5)
            dt = 0.5;
        m_AnimTime = dt * 1.5 + m_AnimTime;
        for (unsigned index = 0; index < 5; ++index)
            PlaceColumnButton(index);

        if (!(m_AnimTime > -0.80000000000000004))
            return;
        if (m_AnimTime < -0.10000000000000001)
            PlayUISoundSlot(UI_SOUND_MOTION_SWISH);
        return;
    }

    // Slide-out, dt uncapped.
    m_AnimTime = m_AnimTime - GetClientFrameTimeCapped() * 1.5;
    for (unsigned index = 0; index < 5; ++index)
        PlaceColumnButton(index);

    if (m_AnimTime < 0.0 && m_AnimTime > -0.40000000000000002)
        PlayUISoundSlot(UI_SOUND_MOTION_SWISH);

    // At or below -0.9 (DAT_005e1b90) the column is hidden; on the second such frame the
    // pending command becomes the next state.
    if (!(m_AnimTime <= -0.90000000000000002))
        return;
    m_Phase = m_Phase + 1;
    for (unsigned index = 0; index < 5; ++index)
    {
        m_Buttons[index].HideAndDeactivate();
        m_Statics[index]->HideAndDeactivate();
    }
    if (m_Phase >= 2)
    {
        NextState = m_PendingCommand;
        m_Animating = 0;
    }
}

// Retail: 0x00566500
void CTypeSelect::Draw()
{
    DrawChildren();
}

// Retail: 0x00566bd0
bool CTypeSelect::ProcessMessage(unsigned msg, unsigned a, unsigned /*B*/)
{
    if (msg != WIN_MSG_COMMAND)
        return false;
    PlayOrRewindUISoundSlot(UI_SOUND_SELECT_ITEM);

    switch (a)
    {
    case MENU_STATE_LOAD_GAME:
    case MENU_STATE_OPTIONS:
    case MENU_STATE_NEW_GAME:
        // Start the slide-out unless one is running.
        if (m_Animating != 0)
            return false;
        m_PendingCommand = (int)a;
        m_Phase = 0;
        m_Animating = 1;
        m_AnimTime = 0.34999999999999998;
        return true;

    case MENU_STATE_MULTIPLAYER:
    {
        // Multiplayer. Until it has been accepted once, the online-play notice (IDS 0x601eb);
        // declined -> true, nothing started, the latch left clear.
        if (g_MultiplayerNoticeAccepted == 0)
        {
            if (!CNNPrompt::RunYesNo(IDS_MP_ESRB_NOTICE, 0xc9b7, false, 0, 0))
                return true;
        }

        // LAN / INTERNET choice; each caption is trimmed only when its load succeeds.
        g_MultiplayerNoticeAccepted = 1;
        RenderDisplayList lanCaption;
        RenderDisplayList internetCaption;
        RenderDisplayList question;
        if (LoadIDsIntoRdl(IDS_LAN, lanCaption))
            RdlRemoveLastParagraph(lanCaption);
        if (LoadIDsIntoRdl(IDS_INTERNET, internetCaption))
            RdlRemoveLastParagraph(internetCaption);
        if (LoadIDsIntoRdl(IDS_MP_GAME_TYPE_PROMPT, question))
            RdlRemoveLastParagraph(question);

        int choice = -1;
        if (!CNNPrompt::RunChoice(&question, 0xc9b7, &lanCaption, &internetCaption, &choice,
                                  false))
            return true;

        g_EnumerateLanHosts = 1;
        g_InternetServerList = 0;
        if (choice == 1)
            g_InternetServerList = 1;
        g_LoginMgr.ResetServerLists();

        // The slide-out of case 3, inlined.
        if (m_Animating != 0)
            return false;
        m_PendingCommand = (int)a;
        m_Phase = 0;
        m_Animating = 1;
        m_AnimTime = 0.34999999999999998;
        return true;
    }

    case MENU_STATE_EXIT:
        // NN_Exit.
        RequestClientQuitDialog();
        return true;

    case MENU_STATE_FLASHER:
        NextState = (int)a;
        return true;

    default:
        return false;
    }
}

bool CTypeSelect::OnEvent(unsigned msgID)
{
    // FUN_00566fc0: USER_CANCEL (0xf) raises NN_Exit.
    if (msgID != USER_CANCEL)
        return false;
    RequestClientQuitDialog();
    return true;
}

// Retail: 0x0067b780
CTypeSelect& GetTypeSelect()
{
    return g_TypeSelect;
}
