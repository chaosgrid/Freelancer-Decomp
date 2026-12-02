// TypeSelect and TextMsgButton: the main-menu button column and its caption buttons. Declared
// in type_select.h.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp.

#include "Interface/Pages/type_select.h"

#include "Core/globals.h"
#include "Common/Fonts/ids_rdl.h"      // LoadIDsIntoRdl (FUN_0057da40), RdlRemoveLastParagraph (FUN_0057eb40)
#include "Network/login_mgr.h"
#include "Interface/ui_sounds.h"
#include "Interface/Pages/intro_focus.h"
#include "NeuroNet/Dialogs/nn_prompt.h"    // NNPromptRunYesNo, NNPromptRunChoice

#include "common_errorhandler.h" // ErrorHandler::log_last_error, SEVERITY_LEVEL_WARNING
#include "common_text.h"  // RenderDisplayList
#include "string_ids.h"

#include <mmsystem.h>
#include <string.h>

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
        DWORD size;
        DWORD major;
        DWORD minor;
        DWORD build;
        DWORD platformID;
    };
    typedef HRESULT(CALLBACK* DllGetVersionFn)(DllVersionInfo* info);

    float const SLIDE_X = -0.455000013f;  // 0xbee8f5c3
    float const COLUMN_TOP_Y = 0.172499999f; // DAT_005e28c0
    float const COLUMN_STEP_Y = 0.0822000017f; // DAT_005e28c4
    float const COLUMN_Z = -1.0f;           // DAT_005c7500

    // Button i's slide position for the current m_AnimTime; retail inlines it in both the
    // slide-in and the slide-out.
    void PlaceColumnButton(CTypeSelect* self, unsigned index)
    {
        int const count = 6 - (int)index;
        double const offset = (double)count * 0.1; // DAT_005c7720
        double const slideX = offset + self->m_AnimTime - 0.45500001311302185; // DAT_005e28d0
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
            staticOffset.x = (float)(offset + self->m_AnimTime);
        }
        self->m_Buttons[index].SetPosition(&position);
        self->m_Statics[index]->SetPosition(&staticOffset);
    }

    CTypeSelect g_TypeSelect; // DAT_0067b780
}

// ---------------------------------------------------------------------------------------
// TextMsgButton
// ---------------------------------------------------------------------------------------

CTextMsgButton::CTextMsgButton()
    : m_Command(0)
{
    // FUN_00566380.
    m_Enabled = 1;
}

CTextMsgButton::~CTextMsgButton()
{
}

void CTextMsgButton::MouseEnter(Vector const* /*Ray*/)
{
    // FUN_005664e0.
    if (m_Enabled != 0)
        PlayUIRolloverSound();
}

bool CTextMsgButton::MouseEvent(Win3DMouseEvent const* event)
{
    // FUN_005664a0.
    if (event->action != WIN3D_MOUSE_PRESS)
        return false;
    if (m_Enabled == 0)
        return false;
    if (event->button != WIN3D_MOUSE_LEFT)
        return false;
    if (parent == nullptr)
        return false;
    return parent->ProcessMessage(WIN_MSG_COMMAND, (unsigned)m_Command, 0);
}

void CTextMsgButton::Init(CWin3D* newParent, wchar_t const* caption, float boxWidth,
                         float boxHeight, int newCommand)
{
    // FUN_005753d0.
    m_Command = newCommand;
    m_Enabled = 1;
    Create(newParent, nullptr); // result not checked
    m_Width = boxWidth;
    m_Height = boxHeight;
    SetText(caption);
    SetFont("ButtonText", 1.0f);
}

void CTextMsgButton::SetFlagsE4E5(unsigned char a, unsigned char b)
{
    // FUN_005753b0.
    m_FlagE3 = 1;
    m_FieldE4 = a;
    m_FieldE5 = b;
}

// ---------------------------------------------------------------------------------------
// TypeSelect
// ---------------------------------------------------------------------------------------

CTypeSelect::CTypeSelect()
    : m_NextState(0)
    , m_Version(nullptr)
    , m_SensApi(nullptr)
    , m_IsNetworkAlive(nullptr)
    , m_PollIntervalMs(0)
    , m_LastPollMs(0)
    , Pad55c(0)
    , m_AnimTime(0.0)
    , m_PendingCommand(0)
    , m_Animating(0)
    , m_Phase(0)
{
    // FUN_005662a0 (vftables 0x005e27cc / 0x005e27c4). Retail leaves +0x80, +0x534..+0x548 and
    // +0x554..+0x570 unwritten; the instance is static storage (zero), which the member
    // initialisers reproduce.
    Pad56d[0] = 0;
    Pad56d[1] = 0;
    Pad56d[2] = 0;
    for (unsigned index = 0; index < 5; ++index)
        m_Statics[index] = nullptr;
}

CTypeSelect::~CTypeSelect()
{
    // FUN_005661b0.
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

bool CTypeSelect::Create(CWin3D* newParent, void* /*Data*/)
{
    // FUN_005668f0.
    m_AnimTime = 1.0;
    Win3DReparent(this, newParent);
    Win3DRegister(this);
    m_Flags = (unsigned char)((m_Flags & ~WIN3D_UNREGISTERED) | WIN3D_ACTIVE | WIN3D_VISIBLE);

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
                    info.size = 0x14;
                    info.major = 0;
                    info.minor = 0;
                    info.build = 0;
                    info.platformID = 0;
                    result = getVersion(&info);
                    if (result >= 0)
                    {
                        major = info.major;
                        minor = info.minor;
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

    m_Buttons[2].m_Enabled = ProbeMultiplayerAvailable(); // +0x34a, Multiplayer
    m_PollIntervalMs = 1000;
    m_LastPollMs = timeGetTime();
    return true;
}

void CTypeSelect::Destroy()
{
    // FUN_00566ab0.
    UnregisterAllEvents();
    if (m_SensApi != nullptr)
    {
        if (!FreeLibrary(m_SensApi))
            ErrorHandler::LogLastError(g_IntroSourceFile, 0x17ed, SEVERITY_LEVEL_WARNING,
                                         g_IntroLastErrorFormat, GetLastError());
        m_SensApi = nullptr;
    }
    m_IsNetworkAlive = nullptr;
    m_Flags = (unsigned char)(m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));

    // Every child is destroyed; StaticControls are also deleted. The class name (<= 31 chars) is
    // copied before Destroy and compared afterwards (14 bytes, terminator included).
    CWin3D* child = childHead;
    while (child != nullptr)
    {
        CWin3D* const next = child->nextSibling;
        char classCopy[32];
        classCopy[0] = '\0';
        if (child->m_ClassName != nullptr)
        {
            size_t length = strlen(child->m_ClassName);
            if (length >= 0x20)
                length = 0x1f;
            memcpy(classCopy, child->m_ClassName, length);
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
    Win3DUnregister(this);
}

void CTypeSelect::Update()
{
    // FUN_00566510.
    CWin3D::Update();

    unsigned const now = timeGetTime();
    if (now - m_LastPollMs > m_PollIntervalMs)
    {
        m_Buttons[2].m_Enabled = ProbeMultiplayerAvailable();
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
            PlaceColumnButton(this, index);

        // DAT_005d5078 / DAT_005d5070.
        if (!(m_AnimTime > -0.80000000000000004))
            return;
        if (m_AnimTime < -0.10000000000000001)
            PlayUISoundSlot(UI_SOUND_MOTION_SWISH);
        return;
    }

    // Slide-out, dt uncapped.
    m_AnimTime = m_AnimTime - GetClientFrameTimeCapped() * 1.5;
    for (unsigned index = 0; index < 5; ++index)
        PlaceColumnButton(this, index);

    // DAT_005e28b8 / DAT_005c8ba8.
    if (m_AnimTime < 0.0 && m_AnimTime > -0.40000000000000002)
        PlayUISoundSlot(UI_SOUND_MOTION_SWISH);

    // At or below -0.9 (DAT_005e1b90) the column is hidden; on the second such frame the
    // pending command becomes the next state.
    if (!(m_AnimTime <= -0.90000000000000002))
        return;
    m_Phase = m_Phase + 1;
    for (unsigned index = 0; index < 5; ++index)
    {
        m_Buttons[index].m_Flags =
            (unsigned char)(m_Buttons[index].m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        m_Statics[index]->m_Flags =
            (unsigned char)(m_Statics[index]->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
    }
    if (m_Phase >= 2)
    {
        m_NextState = m_PendingCommand;
        m_Animating = 0;
    }
}

void CTypeSelect::Draw()
{
    // FUN_00566500.
    DrawChildren();
}

bool CTypeSelect::ProcessMessage(unsigned msg, unsigned a, unsigned /*B*/)
{
    // FUN_00566bd0.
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
            if (!NNPromptRunYesNo(IDS_MP_ESRB_NOTICE, 0xc9b7, false, 0, 0))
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
        if (!NNPromptRunChoice(&question, 0xc9b7, &lanCaption, &internetCaption, &choice,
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
        m_NextState = (int)a;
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

CTypeSelect& GetTypeSelect()
{
    return g_TypeSelect;
}
