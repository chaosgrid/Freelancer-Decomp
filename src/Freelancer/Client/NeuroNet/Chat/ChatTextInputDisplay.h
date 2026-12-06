// The chat input line "CTID": a rich-text edit box with a target prefix (system, local, group,
// console, universe or a player) and a drawn background, which sends the typed line to the
// chosen chat target.
//
// RTTI ChatTextInputDisplay : RichTextEditWin. ChatBackground, the background, is defined in
// ChatTextInputDisplay.cpp.
//
// Retail: freelancer.exe, Client\nn\NN_Chat.cpp, class ChatTextInputDisplay.

#pragma once

// Retail addresses:
//   WINFACTORY<ChatTextInputDisplay> DAT_0066d920, static init LAB_0045e270; Create
//   FUN_0046be00: operator_new(0x5a8); vftable 0x005cfec4 (53 slots), scalar deleting dtor
//   FUN_0046c620.
//
// Layout past RichTextEditWin (retail offsets, kept for reference only -- the port's
// RichTextEditWin holds current-STL containers):
//   +0x530 ChatChannelTable* Table        +0x534 int m_TableGeneration
//   +0x538 m_DrawBackground                 +0x539 m_CloseAfterSend
//   +0x53c ChatBackground (vftable 0x005cef80; dtor FUN_0045e3c0 / scalar FUN_0045e3e0)
//   +0x564 BinaryRDLWriter                 +0x568 CHAT_ID Target
//   +0x56c / +0x578 / +0x584 / +0x590 / +0x59c the target prefix RDLs (IDS 0x6003b "system",
//          0x6003a "local", 0x60039 "group", 0x60038 "console", 0x6003c "universe").

#include "Interface/Controls/RichDisplay.h"

#include "Server/IServerTypes.h"

#include <string>

class ChatChannelTable;

// vftable 0x005cef80 (slot 0 FUN_0045e3c0, scalar deleting around the dtor FUN_0045e3e0) -- the
// textured background quad behind the input line. Only ever embedded, never deleted through the
// vtable here, so the port holds it without one.
struct ChatBackground
{
    ChatBackground();
    // FUN_0045e3e0: with a loaded texture, TextureLib slot 14 (+0x38)(TextureId) and
    // FUN_0041c830(m_LibraryHandle); m_Loaded = 0; the name string destroyed.
    ~ChatBackground();

    // FUN_0045e470 (RET 0xc) -- draw the tiled quad at the placement (Win3D +0x3c) with the
    // control's normalised width and height; false (no draw) with a zero tile size or no
    // texture. The one caller (0x0045f5c7) ignores the result.
    bool Draw(Transform const* placement, float width, float height);

    std::string m_Name;               // +0x04 (+0x540) -- "ChatBackground"
    unsigned char m_Loaded;          // +0x15 (+0x551)
    int m_LibraryHandle;              // +0x18 (+0x554) -- -1 until loaded
    void* m_TextureID;                // +0x1c (+0x558) -- TextureLib slot 12 out (texture record)
    float m_TileWidth;                // +0x20 (+0x55c) -- 0.08f (0x3da3d70a)
    float m_TileHeight;               // +0x24 (+0x560) -- 0.0533f (0x3d5a740d)

private:
    ChatBackground(ChatBackground const&) = delete;
    ChatBackground& operator=(ChatBackground const&) = delete;
};

class CChatTextInputDisplay : public CRichTextEditWin  // retail: ChatTextInputDisplay
{
public:
    // FUN_0046be40
    CChatTextInputDisplay();
    // FUN_0046c640
    ~CChatTextInputDisplay() override;

    // slot 9 FUN_0045eee0 (RET 8)
    bool Create(CWin3D* newParent, void* data) override;
    // slot 11 FUN_0045f5e0
    void Update() override;
    // slot 13 FUN_0045f4f0
    void Draw() override;
    // slot 49 FUN_0045f700 (RET 4)
    bool OnKeyDown(HUDCmdRecord const* record) override;
    // slot 51 LAB_0045f6a0 / slot 52 LAB_0045f6b0 -- (un)register event 0x14
    void OnActivated() override;
    void OnDeactivating() override;
    // Event::Handler face FUN_0045f6c0 (RET 4)
    bool OnEvent(unsigned msgID) override;

    // FUN_0045eaf0 (RET 4) -- the prefix, fixed style and frame colour for Id.
    void SetTarget(ChatID const& id);
    // FUN_0045e800 -- Down: the next player / channel.
    void NextTarget();
    // FUN_0045e940 -- Up: the previous player / channel.
    void PrevTarget();

    void SetCloseAfterSend(unsigned char value) { m_CloseAfterSend = value; }

private:
    ChatChannelTable* m_Table;           // +0x530
    int m_TableGeneration;                // +0x534
    unsigned char m_DrawBackground;      // +0x538
    unsigned char m_CloseAfterSend;      // +0x539
    ChatBackground m_Background;         // +0x53c
    CBinaryRDLWriter m_Writer;             // +0x564
    ChatID m_Target;                     // +0x568
    RenderDisplayList m_PrefixSystem;     // +0x56c -- CHAT_ID_CHANNEL1
    RenderDisplayList m_PrefixLocal;      // +0x578 -- CHAT_ID_CHANNEL2
    RenderDisplayList m_PrefixGroup;      // +0x584 -- CHAT_ID_CHANNEL3
    RenderDisplayList m_PrefixConsole;    // +0x590 -- CHAT_ID_NONE
    RenderDisplayList m_PrefixUniverse;   // +0x59c -- CHAT_ID_CHANNEL0

private:
    CChatTextInputDisplay(CChatTextInputDisplay const&) = delete;
    CChatTextInputDisplay& operator=(CChatTextInputDisplay const&) = delete;
};
