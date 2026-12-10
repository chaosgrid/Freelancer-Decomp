// CPageCharacterCreate: the multiplayer "new character" page (PAGE_CharacterCreate.page): ship,
// pilot body on a UIWinDeform, and the name box. One static instance.
//
// Retail: freelancer.exe, Client\Interface\CharCreate.cpp.

#pragma once

// MenuNavState::EnterState (MENU_STATE_CHARACTER_CREATE) releases the active page and loads this
// one through Load, or moves to MENU_STATE_CHARACTER_SELECT when the file does not load.
// MenuNavState::Update moves to GetResult() once HasResult(); CIntroFocus::Destroy calls
// Destroy.
//
// The page shows the pick CPageCharacterSelect wrote into g_CharacterCreateSelection: the home
// base, the package's money, ship and description, and the pilot's body on a UIWinDeform posed
// with its body.anim scripts. The typed name goes into the pick's Name and
// CLoginMgr::CreateNewCharacter sends it.

#include "Common/RenderDisplayList.h"
#include "Interface/UIPage/UIPage.h"
#include "Interface/UIPage/UIPageDesc.h"

struct CreateCharacterInfo;
class CUIRichTextWin;
class CUITextEdit;
class CUITextMsgButton;
class CUIWinDeform;
class CUIWinObject;

// The button commands CPageCharacterCreate::ProcessMessage receives with WIN_MSG_COMMAND.
enum CharacterCreateCommand
{
    CHAR_CREATE_CMD_BACK = 0x300c,
    CHAR_CREATE_CMD_SELECT_SHIP = 0x300d
};

// CPageCharacterCreate::m_LeaveDirection: where the page goes once its leave slide has run.
enum CharacterCreateLeave : int
{
    CHAR_CREATE_LEAVE_BACK = -1,       // the character list
    CHAR_CREATE_LEAVE_NONE = 0,
    CHAR_CREATE_LEAVE_CREATED = 1,     // the character list
    CHAR_CREATE_LEAVE_FAILED = 2,      // server select
    CHAR_CREATE_LEAVE_NAME_IN_USE = 3, // NN_Error, then the character list; never set
};

// The new-character page: the package preview, the pilot's body and the name box.
class CPageCharacterCreate : public UIPage::CMasterWin
{
public:
    // newSelection is g_CharacterCreateSelection's Info.
    explicit CPageCharacterCreate(CreateCharacterInfo* newSelection);
    ~CPageCharacterCreate() override;

    bool Create(CWin3D* newParent, void* payload) override;
    void Destroy() override;
    void Update() override;
    // Win3D's sorted children.
    void Draw() override;
    bool MouseEvent(Win3DMouseEvent const* event) override;
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    // USER_CANCEL leaves back to the character list.
    bool OnEvent(unsigned msgID) override;

    int GetResult() const;
    // The descriptor loaded from fullPath; on success Create(0, 0),
    // whose result is not tested, and true.
    bool Load(char const* fullPath);
    bool HasResult() const;

private:
    UIPageDesc m_Desc;
    // The next CIntroFocus state (MENU_STATE_SERVER_SELECT or
    // MENU_STATE_BACK_TO_CHARACTER_SELECT).
    int m_Result;
    CreateCharacterInfo* m_Selection;
    // g_CharacterCreateSelection.FactionIndex; nothing in this page reads it.
    int* m_SelectionFactionIndex;
    RenderDisplayList m_BackText;          // IDS_MP_CANCEL, Back's text
    // IDS_SELECT_ANOTHER_ACCOUNT "Select Another Account"; loaded, never referenced
    RenderDisplayList m_SelectAnotherAccountText;
    double m_SlideT;                       // Create -1.0, 0..2 in; Leave 0, down to -0.9
    unsigned char m_Leaving;
    CharacterCreateLeave m_LeaveDirection;
    // The original has 12 bytes here that nothing reads or writes.
    Vector m_DataFrameHome;                // m_DataFrame's position at Create
    CUIWinObject* m_DataFrame;              // "DataFrame"
    CUIWinDeform* m_BaseCostume;            // "BaseCostume"
    CUITextMsgButton* m_Back;               // "Back" (CHAR_CREATE_CMD_BACK)
    CUITextMsgButton* m_SelectShip;         // "SelectShip" (CHAR_CREATE_CMD_SELECT_SHIP)
    CUITextEdit* m_CharacterName;           // "CharacterName"
    CUIRichTextWin* m_StartingDesc;         // "StartingDesc"
    CUIRichTextWin* m_Title;                // "Title"
    CUIRichTextWin* m_NameLabel;            // "NameLabel"
    // Constructed and destroyed only; nothing reads or writes it.
    RenderDisplayList m_Unused120;
    RenderDisplayList m_NameLabelText;     // IDS_ENTER_NAME
    RenderDisplayList m_BaseLabelText;     // IDS_STARTING_LOCATION
    RenderDisplayList m_ShipLabelText;     // IDS_MP_SHIP_COLON
    RenderDisplayList m_LoadoutLabelText;  // IDS_LOADOUT "LOADOUT:"; never referenced
    RenderDisplayList m_MoneyLabelText;    // IDS_STARTING_FUNDS
    RenderDisplayList m_PackageDescText;   // the package's strid_desc
    RenderDisplayList m_TitleText;         // IDS_CREATE_A_NEW_CHARACTER

private:
    // The name box and m_StartingDesc from the pick; with withCostume the
    // pilot's body on m_BaseCostume, settled for 0.1 s and posed.
    void ShowSelection(bool withCostume);
    // The typed name into the pick ("higeneko" becomes its hiragana), then
    // CLoginMgr::CreateNewCharacter and the leave.
    void Confirm();
    // Start the leave slide.
    void BeginLeave();
    // The name read-back of ProcessMessage and Confirm: GetText into the pick's Name
    // (0x18 chars), and the easter egg.
    void ReadNameIntoSelection();

    CPageCharacterCreate(CPageCharacterCreate const&) = delete;
    CPageCharacterCreate& operator=(CPageCharacterCreate const&) = delete;
};

CPageCharacterCreate& GetPageCharacterCreate();
