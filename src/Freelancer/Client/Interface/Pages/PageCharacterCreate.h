// CPageCharacterCreate: the multiplayer "new character" page (PAGE_CharacterCreate.page): ship,
// pilot body on a UIWinDeform, and the name box. One static instance.
//
// Retail: freelancer.exe, Client\Interface\CharCreate.cpp.

#pragma once

// The FDUMP path is at .rdata 0x005e1b1c. One static instance, DAT_0067a890 (static init
// LAB_00573580 -> ctor FUN_0055fea0(&DAT_0067bcf8), atexit LAB_005735a0 -> dtor FUN_005600c0).
// vftables: main 0x005e1a4c (slot 0 FUN_005600a0 scalar deleting dtor), IUIPage face (+0x7c)
// 0x005e1a34, Event::Handler face (+0x80) 0x005e1a2c.
//
// IntroFocus EnterState case 14 releases the active page and loads this one through Load, or
// moves to state 9 when the file does not load. IntroFocus::Update moves to GetResult() once
// HasResult(); IntroFocus Exit calls Destroy.
//
// The page shows the pick PageCharacterSelect wrote into DAT_0067bcf8 (g_CharacterCreateSelection):
// the home base, the package's money, ship and description, and the pilot's body on a
// UIWinDeform posed with its body.anim scripts. The typed name goes into the pick's Name and
// CLoginMgr::CreateNewCharacter (FUN_005aa750) sends it.
//
// Member offsets are retail's (MasterWin is +0x00..+0x8b). The port's MasterWin has no retail
// byte layout (see PageOptions.h), so the members keep only the order. +0xe8..+0xf3 are never
// accessed and are not held.

#include "Common/RenderDisplayList.h" // RenderDisplayList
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

class CPageCharacterCreate : public UIPage::CMasterWin
{
public:
    // FUN_0055fea0 (RET 4) -- Selection = &DAT_0067bcf8 (SCreateCharacterInfo, then its faction
    // index at +0x40).
    explicit CPageCharacterCreate(CreateCharacterInfo* newSelection);
    // FUN_005600c0.
    ~CPageCharacterCreate() override;

    // slot 9 FUN_00560310 (RET 8).
    bool Create(CWin3D* newParent, void* payload) override;
    // slot 10 FUN_005602f0.
    void Destroy() override;
    // slot 11 LAB_00561790.
    void Update() override;
    // slot 13 FUN_00566500 -- JMP FUN_0059e5c0 (Win3D's sorted children).
    void Draw() override;
    // slot 19 LAB_00561730 (RET 4).
    bool MouseEvent(Win3DMouseEvent const* event) override;
    // slot 23 LAB_00561630 (RET 0xc).
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    // Event::Handler face (+0x80) slot 0 LAB_00561700 (RET 4).
    bool OnEvent(unsigned msgID) override;

    // FUN_005602a0.
    int GetResult() const;
    // FUN_005602b0 (RET 4) -- the descriptor loaded from FullPath; on success Create(0, 0),
    // whose result is not tested, and true.
    bool Load(char const* fullPath);
    // FUN_005602e0.
    bool HasResult() const;

private:
    UIPageDesc m_Desc;                    // +0x8c
    int m_Result;                          // +0xb4 -- the next IntroFocus state (5 / 8)
    CreateCharacterInfo* m_Selection;     // +0xb8 -- &DAT_0067bcf8
    int* m_SelectionFactionIndex;          // +0xbc -- &DAT_0067bd38; no reader in CharCreate.cpp
    RenderDisplayList m_BackText;          // +0xc0 -- IDS 0x60029, Back's text
    // +0xcc -- IDS 0x60028 "Select Another Account"; loaded, never referenced
    RenderDisplayList m_SelectAnotherAccountText;
    double m_SlideT;                       // +0xd8 -- Create -1.0, 0..2 in; Leave 0, down to -0.9
    unsigned char m_Leaving;              // +0xe0
    CharacterCreateLeave m_LeaveDirection; // +0xe4
    Vector m_DataFrameHome;                // +0xf4 -- m_DataFrame's position at Create
    CUIWinObject* m_DataFrame;              // +0x100 -- "m_DataFrame"
    CUIWinDeform* m_BaseCostume;            // +0x104 -- "BaseCostume"
    CUITextMsgButton* m_Back;               // +0x108 -- "Back" (command 0x300c)
    CUITextMsgButton* m_SelectShip;         // +0x10c -- "m_SelectShip" (command 0x300d)
    CUITextEdit* m_CharacterName;           // +0x110 -- "m_CharacterName"
    CUIRichTextWin* m_StartingDesc;         // +0x114 -- "m_StartingDesc"
    CUIRichTextWin* m_Title;                // +0x118 -- "Title"
    CUIRichTextWin* m_NameLabel;            // +0x11c -- "m_NameLabel"
    // +0x120 -- constructed and destroyed only; nothing in the exe reads or writes it.
    RenderDisplayList m_Unused120;
    RenderDisplayList m_NameLabelText;     // +0x12c -- IDS 0x6006c
    RenderDisplayList m_BaseLabelText;     // +0x138 -- IDS 0x6006b
    RenderDisplayList m_ShipLabelText;     // +0x144 -- IDS 0x6006e
    RenderDisplayList m_LoadoutLabelText;  // +0x150 -- IDS 0x6006a "LOADOUT:"; never referenced
    RenderDisplayList m_MoneyLabelText;    // +0x15c -- IDS 0x60063
    RenderDisplayList m_PackageDescText;   // +0x168 -- the package's strid_desc
    RenderDisplayList m_TitleText;         // +0x174 -- IDS 0x60034

private:
    // FUN_00560c00 (RET 4) -- the name box and m_StartingDesc from the pick; with bWithCostume the
    // pilot's body on BaseCostume, settled for 0.1 s and posed.
    void ShowSelection(bool withCostume);
    // FUN_00561560 -- the typed name into the pick ("higeneko" becomes its hiragana), then
    // CLoginMgr::CreateNewCharacter and the leave.
    void Confirm();
    // FUN_00561b20 -- start the leave slide.
    void BeginLeave();
    // The name read-back retail inlines in ProcessMessage and Confirm: GetText into the pick's
    // Name (0x18 chars), and the easter egg.
    void ReadNameIntoSelection();

    CPageCharacterCreate(CPageCharacterCreate const&) = delete;
    CPageCharacterCreate& operator=(CPageCharacterCreate const&) = delete;
};

// DAT_0067a890.
CPageCharacterCreate& GetPageCharacterCreate();
