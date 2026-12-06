// CPageCharacterCreate: the multiplayer "new character" page. Declared in
// PageCharacterCreate.h.
//
// Retail: freelancer.exe, Client\Interface\CharCreate.cpp.

#include "PageCharacterCreate.h"

#include "NeuroNet/Chat/ChatInit.h"            // ChatGetBaseName (FUN_0046b890), ChatGetShipArchName (FUN_0046b6c0)
#include "Common/Graphics/EngineCharacter.h"     // EngineCharacterBody
#include "Core/FrameTimer.h"           // GetClientFrameTimeCapped (FUN_0042d680)
#include "Common/Fonts/IDsRdl.h"              // RdlClear, LoadIDsIntoRdl (FUN_0057da40), RdlRemoveLastParagraph
#include "Interface/Controls/UIPulse.h"      // g_HUDChromeColorRGBA (DAT_00679bb4)
#include "Network/LoginMgr.h"            // g_LoginMgr (DAT_0067e7b8)
#include "Interface/UISounds.h"         // PlayUISoundSlot (FUN_00564570), PlayOrRewindUISoundSlot (5645c0)
#include "NeuroNet/Dialogs/NNError.h"             // NNErrorRunModal (FUN_00473cb0)
#include "PageCharacterSelect.h" // g_CharacterCreateSelection (DAT_0067bcf8)
#include "Space/Cameras/SpaceCamera.h"         // AsCamera, CSpaceCamera::SetHalfFovX (FUN_0040f8c0)
#include "Space/SceneObjDraw.h" // CSpaceCamera::SetNearFar (FUN_0040fb60)
#include "Interface/Controls/ToolTipHoverInfo.h"        // ToolTipHoverInfo
#include "Interface/UIPage/UIRichTextWin.h"
#include "Interface/UIPage/UITextEdit.h"
#include "Interface/UIPage/UITextMsgButton.h"
#include "Interface/UIPage/UIWinDeform.h"
#include "Interface/UIPage/UIWinObject.h"
#include "Interface/Win3D.h"                // Win3DGetCamera (FUN_0059da60), Win3DGetMouseRay (FUN_0059da70)
#include "Common/Graphics/OpenGL.h"      // Win3DVec3Add (FUN_00423b30)
#include "MenuNavState.h"

#include "Common/FLIDMaker.h"            // CreateID, ID_String
#include "Common/NewCharDB.h"       // NewChar::TheDB, NewCharPackage, NewCharPilot
#include "Server/IServerTypes.h"  // SCreateCharacterInfo
#include "Common/Universe.h"      // Archetype::GetShipID
#include "DACOM/DACOM.h"                // FDUMP
#include "Resources/StringIDs.h"

#include <stdint.h>               // uintptr_t
#include <string.h>
#include <wchar.h>                // wcscmp, wcscpy
#include <sstream>
#include <string>
#include <vector>

// Helpers local to this file.
namespace
{
    // DAT_0067a890.
    CPageCharacterCreate g_PageCharacterCreate(&g_CharacterCreateSelection.info);

    // .rdata 0x005e1b1c -- the FDUMP source name.
    char const g_CharCreateCpp[] = "E:\\FL\\Scratch\\Source\\Client\\Interface\\CharCreate.cpp";

    // .rdata 0x005e1b7c.
    wchar_t const g_Higeneko[] = L"higeneko";
    // .data 0x00614344 -- the same word in hiragana (U+3072 U+3052 U+306D U+3053).
    wchar_t const g_HigenekoKana[] = L"\x3072\x3052\x306d\x3053";

    // .data 0x00614338 -- the characters the name box refuses. Create passes a count of 5, so
    // the terminator is in the set too.
    wchar_t const g_NameFilter[] = L" \t\r\n";

    // .rdata 0x005cef90 -- the name box's prefix text.
    wchar_t const g_Space[] = L" ";

    // The eight caption loads of Create: the load's result is not tested, the trailing paragraph
    // is cut whatever the load did.
    void LoadIDsAlwaysCut(RenderDisplayList& rdl, unsigned ids)
    {
        RdlClear(rdl);
        LoadIDsIntoRdl(ids, rdl);
        RdlRemoveLastParagraph(rdl);
    }

    void AppendStyle(CUIRichTextWin* win, unsigned short style)
    {
        CStyleNode const node(style);
        win->AppendNode(node);
    }

    void AppendJustify(CUIRichTextWin* win, TextJustify mode)
    {
        CJustifyNode const node(mode);
        win->AppendNode(node);
    }

    void AppendRef(CUIRichTextWin* win, RenderDisplayList& rdl)
    {
        CRDLRefNode const node(rdl);
        win->AppendNode(node);
    }

    void AppendParagraph(CUIRichTextWin* win)
    {
        CParagraphNode const node;
        win->AppendNode(node);
    }

    void SetButtonOffset(CUITextMsgButton* button, Vector const* offset)
    {
        button->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(offset), 0);
    }
} // namespace

CPageCharacterCreate& GetPageCharacterCreate()
{
    return g_PageCharacterCreate;
}

// ---------------------------------------------------------------------------------------------

CPageCharacterCreate::CPageCharacterCreate(CreateCharacterInfo* newSelection)
    : UIPage::CMasterWin(m_Desc.GetPageData())
    , m_Result(0)
    , m_Selection(newSelection)
    , m_SelectionFactionIndex(&g_CharacterCreateSelection.factionIndex)
    , m_SlideT(0.0)
    , m_Leaving(0)
    , m_LeaveDirection(CHAR_CREATE_LEAVE_NONE)
    , m_DataFrameHome{0.0f, 0.0f, 0.0f}
    , m_DataFrame(nullptr)
    , m_BaseCostume(nullptr)
    , m_Back(nullptr)
    , m_SelectShip(nullptr)
    , m_CharacterName(nullptr)
    , m_StartingDesc(nullptr)
    , m_Title(nullptr)
    , m_NameLabel(nullptr)
{
    // FUN_0055fea0. Retail leaves +0xd8..+0xfc unwritten; the static object starts zeroed, which
    // is what the initialisers above reproduce.
}

CPageCharacterCreate::~CPageCharacterCreate()
{
    // FUN_005600c0.
}

int CPageCharacterCreate::GetResult() const
{
    return m_Result;
}

bool CPageCharacterCreate::Load(char const* fullPath)
{
    if (!m_Desc.LoadFromFile(fullPath))
        return false;
    Create(nullptr, nullptr);
    return true;
}

bool CPageCharacterCreate::HasResult() const
{
    return m_Result != MENU_STATE_NONE;
}

void CPageCharacterCreate::Destroy()
{
    // FUN_005602f0.
    UnregisterEvent(USER_CANCEL);
    UIPage::CMasterWin::Destroy();
}

bool CPageCharacterCreate::Create(CWin3D* newParent, void* /*Payload*/)
{
    // FUN_00560310. MasterWin::Create with no payload; its result is not tested.
    UIPage::CMasterWin::Create(newParent, nullptr);
    m_Result = MENU_STATE_NONE;

    // In retail's lookup order.
    m_DataFrame = static_cast<CUIWinObject*>(FindWidget("DataFrame"));
    m_BaseCostume = static_cast<CUIWinDeform*>(FindWidget("BaseCostume"));
    m_Back = static_cast<CUITextMsgButton*>(FindWidget("Back"));
    m_SelectShip = static_cast<CUITextMsgButton*>(FindWidget("SelectShip"));
    m_CharacterName = static_cast<CUITextEdit*>(FindWidget("CharacterName"));
    m_StartingDesc = static_cast<CUIRichTextWin*>(FindWidget("StartingDesc"));
    m_Title = static_cast<CUIRichTextWin*>(FindWidget("Title"));
    m_NameLabel = static_cast<CUIRichTextWin*>(FindWidget("NameLabel"));

    RegisterEvent(USER_CANCEL);

    m_CharacterName->GetToolTipHoverInfo()->m_IDsAlt = 0xad8;
    m_Back->GetToolTipHoverInfo()->m_IDsAlt = 0xadc;
    m_SelectShip->GetToolTipHoverInfo()->m_IDsAlt = 0xadd;

    LoadIDsAlwaysCut(m_BackText, IDS_MP_CANCEL);
    LoadIDsAlwaysCut(m_SelectAnotherAccountText, IDS_SELECT_ANOTHER_ACCOUNT);
    LoadIDsAlwaysCut(m_NameLabelText, IDS_ENTER_NAME);
    LoadIDsAlwaysCut(m_BaseLabelText, IDS_STARTING_LOCATION);
    LoadIDsAlwaysCut(m_ShipLabelText, IDS_MP_SHIP_COLON);
    LoadIDsAlwaysCut(m_LoadoutLabelText, IDS_LOADOUT);
    LoadIDsAlwaysCut(m_MoneyLabelText, IDS_STARTING_FUNDS);
    LoadIDsAlwaysCut(m_TitleText, IDS_CREATE_A_NEW_CHARACTER);

    // m_NameLabel is not emptied first.
    AppendJustify(m_NameLabel, TEXT_JUSTIFY_CENTER);
    AppendStyle(m_NameLabel, TEXT_STYLE_BODY);
    AppendRef(m_NameLabel, m_NameLabelText);

    m_Title->ClearContent();
    AppendStyle(m_Title, TEXT_STYLE_SCREEN_TITLE);
    AppendRef(m_Title, m_TitleText);

    m_BaseCostume->SetPoseZ(-6.0f);
    m_BaseCostume->SetPoseHeight(-0.9f);

    // The preview camera's half horizontal fov is the scene camera's (DAT_0067dc90) scaled by the
    // ratio of the viewport widths, computed in double and stored as float.
    CSpaceCamera* const scene = Win3DGetCamera();
    int const sceneWidth = scene->GetStoredViewport()[2] - scene->GetStoredViewport()[0];
    CSpaceCamera* const preview = &m_BaseCostume->GetCamera();
    int const* const previewRect = AsCamera(preview)->GetViewport();
    int const previewWidth = previewRect[2] - previewRect[0];
    // Port-only Hor+: the scene's +0x98 is its angle on a 4:3 surface, so the width it spans
    // is the scene width over the Hor+ factor (retail divides by the scene width itself).
    preview->SetHalfFovX((float)((double)previewWidth *
                                    (double)scene->GetStoredHalfFovXDeg() /
                                    ((double)sceneWidth / SpaceCameraHorPlusScale(scene))));
    preview->SetNearFar(1.0f, 100.0f);

    RdlClear(m_Back->GetTextBodyList());
    {
        CRDLRefNode const node(m_BackText);
        RdlAppendClone(m_Back->GetTextBodyList(), node);
    }
    m_Back->ApplyCaptionLayout();

    m_StartingDesc->SetAutoScrollbar(true);

    ShowSelection(true);

    m_CharacterName->Activate();
    m_CharacterName->SetMaxLength(0x17);
    m_CharacterName->AddFilterChars(g_NameFilter, 5);
    m_CharacterName->SetFixedStyle(true);

    {
        CStyleNode const node(TEXT_STYLE_BODY);
        RdlAppendClone(m_CharacterName->GetFixedStyle(), node);
    }
    {
        CJustifyNode const node(TEXT_JUSTIFY_CENTER);
        RdlAppendClone(m_CharacterName->GetPrefix(), node);
    }
    {
        CTextNode const node(g_Space, -1);
        RdlAppendClone(m_CharacterName->GetPrefix(), node);
    }

    m_CharacterName->SetDrawFrame(true);
    m_CharacterName->SetFrameColor(reinterpret_cast<unsigned long const*>(g_HUDChromeColorRGBA));
    m_CharacterName->SetAlignMode(RICH_ALIGN_MIDDLE);
    m_CharacterName->SetLayoutFlag(false);

    m_SlideT = -1.0;
    m_LeaveDirection = CHAR_CREATE_LEAVE_NONE;
    m_Leaving = 0;
    m_DataFrameHome = m_DataFrame->GetPosition();

    // Hidden until the slide ends.
    m_CharacterName->HideAndDeactivate();
    m_BaseCostume->HideAndDeactivate();
    m_NameLabel->HideAndDeactivate();
    m_StartingDesc->HideAndDeactivate();
    m_Title->HideAndDeactivate();

    m_Back->SetSkipUpload(true);
    m_SelectShip->SetSkipUpload(true);
    return true;
}

void CPageCharacterCreate::ShowSelection(bool withCostume)
{
    // FUN_00560c00 (RET 4).
    m_CharacterName->ClearText();
    m_CharacterName->SetText(m_Selection->name, nullptr);

    m_StartingDesc->ClearContent();
    AppendStyle(m_StartingDesc, TEXT_STYLE_LIST);
    AppendRef(m_StartingDesc, m_BaseLabelText);
    AppendParagraph(m_StartingDesc);
    AppendStyle(m_StartingDesc, TEXT_STYLE_BODY);
    AppendJustify(m_StartingDesc, TEXT_JUSTIFY_CENTER);
    AppendRef(m_StartingDesc, *ChatGetBaseName(m_Selection->baseID));
    AppendParagraph(m_StartingDesc);
    AppendParagraph(m_StartingDesc);

    NewCharPackage const* const package = NewChar::g_TheDB->FindPackage(m_Selection->packageID);
    if (package != nullptr)
    {
        // Retail formats the money through a basic_stringstream<unsigned short>.
        AppendStyle(m_StartingDesc, TEXT_STYLE_LIST);
        AppendRef(m_StartingDesc, m_MoneyLabelText);
        AppendParagraph(m_StartingDesc);
        AppendStyle(m_StartingDesc, TEXT_STYLE_BODY);
        AppendJustify(m_StartingDesc, TEXT_JUSTIFY_CENTER);
        {
            std::wstringstream money;
            money << package->money << std::ends;
            {
                std::wstring const text = money.str();
                CTextNode const node(text.c_str(), -1);
                m_StartingDesc->AppendNode(node);
            }
            AppendParagraph(m_StartingDesc);
            AppendParagraph(m_StartingDesc);
        }

        AppendStyle(m_StartingDesc, TEXT_STYLE_LIST);
        AppendRef(m_StartingDesc, m_ShipLabelText);
        AppendParagraph(m_StartingDesc);
        AppendStyle(m_StartingDesc, TEXT_STYLE_BODY);
        AppendJustify(m_StartingDesc, TEXT_JUSTIFY_CENTER);
        IDString shipNickname;
        shipNickname.m_ID = CreateID(package->ship.c_str());
        AppendRef(m_StartingDesc, *ChatGetShipArchName(Archetype::GetShipID(shipNickname)));
        AppendParagraph(m_StartingDesc);
        AppendParagraph(m_StartingDesc);

        // A failed load ends the text here.
        RdlClear(m_PackageDescText);
        if (LoadIDsIntoRdl(static_cast<unsigned>(package->stridDesc), m_PackageDescText))
        {
            AppendStyle(m_StartingDesc, TEXT_STYLE_BODY);
            AppendJustify(m_StartingDesc, TEXT_JUSTIFY_LEFT);
            AppendRef(m_StartingDesc, m_PackageDescText);
        }
    }

    if (!withCostume)
        return;

    NewCharPilot const* const pilot = NewChar::g_TheDB->FindPilot(m_Selection->pilotID);
    if (pilot == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", g_CharCreateCpp, 0x19d,
              "Failed to retrieve pilot information.\n");
        return;
    }

    m_BaseCostume->SetCostume(pilot->body.c_str());

    EngineCharacterBody& body = m_BaseCostume->GetBody();
    for (std::vector<std::string>::const_iterator it = pilot->bodyAnims.begin();
         it != pilot->bodyAnims.end(); ++it)
    {
        body.PlayAnimation(it->c_str(), 0, 0.0f, 1.0f, 2);
    }

    // 0.1 s of animation in steps of at most 0.2f (DAT_005d043c; 0.2f when unordered). The step
    // body is FUN_004cba60's. The loop tests the double difference, before it is rounded to float.
    float remaining = 0.1f;
    for (;;)
    {
        float const step = (remaining < 0.2f) ? remaining : 0.2f;
        body.Advance(step);
        double const left = (double)remaining - (double)step;
        remaining = (float)left;
        if (!(left > 0.0))
            break;
    }

    // FUN_004c9a30's body.
    body.StopAnimations();

    for (std::vector<std::string>::const_iterator it = pilot->bodyAnims.begin();
         it != pilot->bodyAnims.end(); ++it)
    {
        body.PlayAnimation(it->c_str(), 0, 0.0f, 1.0f, 2);
    }
}

void CPageCharacterCreate::ReadNameIntoSelection()
{
    m_CharacterName->GetText(m_Selection->name, 0x18);
    // Easter egg: "higeneko" becomes its hiragana and the box is refilled.
    if (wcscmp(m_Selection->name, g_Higeneko) == 0)
    {
        wcscpy(m_Selection->name, g_HigenekoKana);
        m_CharacterName->ClearText();
        m_CharacterName->SetText(m_Selection->name, nullptr);
    }
}

void CPageCharacterCreate::Confirm()
{
    // FUN_00561560.
    ReadNameIntoSelection();

    if (m_Selection->name[0] == L'\0')
        return;

    int const code = g_LoginMgr.CreateNewCharacter(*m_Selection);
    if (code == SERVER_WAIT_ANSWERED)
    {
        m_LeaveDirection = CHAR_CREATE_LEAVE_CREATED;
        m_Leaving = 1;
        BeginLeave();
        return;
    }
    if (code == SERVER_WAIT_NAME_REFUSED)
    {
        // Refused: the page stays.
        NNErrorRunModal(IDS_ERR_CHARACTER_NAME_IN_USE, false, nullptr);
        return;
    }
    m_LeaveDirection = CHAR_CREATE_LEAVE_FAILED;
    m_Leaving = 1;
    BeginLeave();
}

bool CPageCharacterCreate::ProcessMessage(unsigned msg, unsigned a, unsigned /*B*/)
{
    // LAB_00561630 (RET 0xc).
    bool back = false;
    bool confirm = false;
    if (msg == WIN_MSG_COMMAND)
    {
        // A button click; the name is read back whichever button it was.
        PlayOrRewindUISoundSlot(UI_SOUND_SELECT_ITEM);
        ReadNameIntoSelection();
        back = (a == CHAR_CREATE_CMD_BACK);
        confirm = (a == CHAR_CREATE_CMD_SELECT_SHIP);
    }
    else
    {
        back = (msg == WIN_MSG_ESCAPE);
        confirm = (msg == WIN_MSG_ENTER);
    }

    if (back)
    {
        m_LeaveDirection = CHAR_CREATE_LEAVE_BACK;
        BeginLeave();
        return true;
    }
    if (confirm)
    {
        Confirm();
        return true;
    }
    return false;
}

bool CPageCharacterCreate::OnEvent(unsigned msgID)
{
    // LAB_00561700 (RET 4, this = the +0x80 face).
    if (msgID == USER_CANCEL)
    {
        m_LeaveDirection = CHAR_CREATE_LEAVE_BACK;
        BeginLeave();
        return true;
    }
    return false;
}

bool CPageCharacterCreate::MouseEvent(Win3DMouseEvent const* event)
{
    // LAB_00561730 (RET 4): a single press (any button) drops the name box's focus and gives it back
    // when the mouse ray hits the box. Always false.
    if (event->action != WIN3D_MOUSE_PRESS)
        return false;

    m_CharacterName->Deactivate(false);
    Vector ray;
    if (m_CharacterName->HitTest(Win3DGetMouseRay(&ray)))
        m_CharacterName->Activate();
    return false;
}

void CPageCharacterCreate::BeginLeave()
{
    // FUN_00561b20.
    m_Leaving = 1;
    m_SlideT = 0.0;

    m_CharacterName->HideAndDeactivate();
    m_BaseCostume->HideAndDeactivate();
    m_NameLabel->HideAndDeactivate();
    m_StartingDesc->HideAndDeactivate();
    m_Title->HideAndDeactivate();

    m_Back->SetInteractive(0);
    m_SelectShip->SetInteractive(0);

    m_Back->SetSkipUpload(true);
    m_SelectShip->SetSkipUpload(true);
    m_CharacterName->SetToolTipEnabled(false);
    m_Back->SetToolTipEnabled(false);
    m_SelectShip->SetToolTipEnabled(false);

    PlayUISoundSlot(UI_SOUND_MOTION_SWISH);
}

void CPageCharacterCreate::Update()
{
    // LAB_00561790.
    // m_SelectShip is enabled only while the name box holds text.
    unsigned char const hasName = (m_CharacterName->GetTextDisplay().GetElementCount() != 0) ? 1 : 0;
    m_SelectShip->AssignFlag(WIN3D_ACTIVE, hasName != 0);
    m_SelectShip->SetInteractive((unsigned char)m_SelectShip->HasFlag(WIN3D_ACTIVE));

    // The compares below follow retail's x87 tests: an unordered m_SlideT skips the slide-in
    // (1.0, DAT_005c89b8), counts as arrived (0.0) and plays no sound.
    if (m_SlideT <= 1.0 && m_Leaving == 0)
    {
        // A frame time of 0.5 or more (DAT_005c75e8) does not advance the slide; rate DAT_005d3c48.
        double const dt = GetClientFrameTimeCapped();
        if (dt < 0.5)
            m_SlideT = dt * 1.5 + m_SlideT;

        if (m_SlideT < 0.0)
        {
            Vector const backOffset = {(float)m_SlideT, 0.0f, 0.0f};
            SetButtonOffset(m_Back, &backOffset);
            Vector const shipOffset = {(float)(-m_SlideT), 0.0f, 0.0f};
            SetButtonOffset(m_SelectShip, &shipOffset);
            Vector const frameOffset = {0.0f, (float)m_SlideT, 0.0f};
            Vector framePosition;
            Win3DVec3Add(&framePosition, &m_DataFrameHome, &frameOffset);
            m_DataFrame->SetPosition(&framePosition);
        }
        else
        {
            Vector const zero = {0.0f, 0.0f, 0.0f};
            SetButtonOffset(m_Back, &zero);
            SetButtonOffset(m_SelectShip, &zero);
            m_DataFrame->SetPosition(&m_DataFrameHome);
            m_CharacterName->ShowAndActivate();
            m_BaseCostume->ShowAndActivate();
            m_NameLabel->ShowAndActivate();
            m_StartingDesc->ShowAndActivate();
            m_Title->ShowAndActivate();
            m_Back->SetSkipUpload(false);
            m_SelectShip->SetSkipUpload(false);
            m_CharacterName->SetToolTipEnabled(true);
            m_Back->SetToolTipEnabled(true);
            m_SelectShip->SetToolTipEnabled(true);
            m_SlideT = 2.0;
        }

        // Sound strictly between -0.8 (DAT_005d5078) and -0.1 (DAT_005d5070).
        if (m_SlideT > -0.8 && m_SlideT < -0.1)
            PlayUISoundSlot(UI_SOUND_MOTION_SWISH);
    }

    if (m_Leaving != 0 && m_LeaveDirection != CHAR_CREATE_LEAVE_NONE)
    {
        double const dt = GetClientFrameTimeCapped();
        m_SlideT = m_SlideT - dt * 1.5;
        float const slide = (float)m_SlideT;

        Vector const backOffset = {slide, 0.0f, 0.0f};
        SetButtonOffset(m_Back, &backOffset);
        Vector const shipOffset = {(float)(-m_SlideT), 0.0f, 0.0f};
        SetButtonOffset(m_SelectShip, &shipOffset);

        Vector const framePosition = {m_DataFrameHome.x, slide + m_DataFrameHome.y,
                                      m_DataFrameHome.z};
        m_DataFrame->SetPosition(&framePosition);

        // -0.9 is DAT_005e1b90; unordered keeps sliding.
        if (m_SlideT <= -0.9)
        {
            // Retail's unsigned switch: back -> the character list, other values above
            // NAME_IN_USE -> none; NAME_IN_USE -> NN_Error 0x738 then the character list;
            // created -> the character list; failed -> server select.
            unsigned const direction = (unsigned)m_LeaveDirection;
            if (direction > CHAR_CREATE_LEAVE_NAME_IN_USE)
            {
                if (m_LeaveDirection == CHAR_CREATE_LEAVE_BACK)
                    m_Result = MENU_STATE_BACK_TO_CHARACTER_SELECT;
            }
            else if (direction == CHAR_CREATE_LEAVE_NAME_IN_USE)
            {
                NNErrorRunModal(IDS_ERR_CHARACTER_NAME_IN_USE, false, nullptr);
                m_Result = MENU_STATE_BACK_TO_CHARACTER_SELECT;
            }
            else if (direction == CHAR_CREATE_LEAVE_CREATED)
            {
                m_Result = MENU_STATE_BACK_TO_CHARACTER_SELECT;
            }
            else if (direction == CHAR_CREATE_LEAVE_FAILED)
            {
                m_Result = MENU_STATE_SERVER_SELECT;
            }
            m_Leaving = 0;
        }
    }

    // Retail inlines Win3D's Update here.
    CWin3D::Update();
}

void CPageCharacterCreate::Draw()
{
    // FUN_00566500.
    CWin3D::Draw();
}
