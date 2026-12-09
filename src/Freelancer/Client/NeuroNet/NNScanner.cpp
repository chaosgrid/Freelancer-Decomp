// The cargo scan window: Create, update, and the message and property handling. See
// NNScanner.h.
//
// Retail: freelancer.exe, class NN_Scanner.

#include "NNScanner.h"

#include "Core/FrameTimer.h"
#include "Space/HUD/HUDTarget.h"
#include "Interface/UISounds.h"
#include "NNModal.h"
#include "Space/PlayerBehavior.h"
#include "Space/Letterbox.h"
#include "Interface/Win3D.h"
#include "Interface/WinFactory.h"

// Retail WINFACTORY<NN_Scanner> DAT_00672294 "NN_Scanner" (static init LAB_004b6b30 -> ctor
// FUN_004b7200; atexit LAB_004b6b50 -> FUN_00579380; Create FUN_004b7270).
CWinfactory<CNNScanner> g_NNScannerFactory("NN_Scanner");

// Helpers local to this file.
namespace
{
    // Port-only helper for the gate FUN_004b6b60 (0x004b6b69) and Update (0x004b6e36) inline.
    bool NNScannerMayStand()
    {
        if (GetPlayerObjRW() == nullptr)
            return false;
        if (Win3DFindByName("NeuroNetMissionMessage") != nullptr)
            return false;
        if (Win3DFindByName("NN_Trade") != nullptr)
            return false;
        if (NNMainButtonHasActivePanel())
            return false;
        if (g_NNScreenUp)
            return false;
        if (IsClientServerTickPaused())
            return false;
        if (IsLetterboxVisible())
            return false;
        return true;
    }
} // namespace

CNNScanner::CNNScanner()
    : CNNInventory()
{
    // Inlined into FUN_004b7270 (0x004b72af).
    m_ScannedCargo.Clear();
}

CNNScanner::~CNNScanner()
{
    // FUN_004b6c80; the member and base destructors do all of it.
}

// Retail: 0x004b6d40
bool CNNScanner::Create(CWin3D* newParent, void* data)
{
    bool const ok = CNNInventory::Create(newParent, data);
    if (ok)
    {
        BindControls();

        if (m_PlayerTitle != nullptr)
            m_PlayerTitle->SetProperty(TEXT_PROP_SET_IDS, 0xbcb, 0);

        // Hide the controls a scan does not use; the full cargo bar pointer is dropped.
        if (m_JettisonButton != nullptr)
            m_JettisonButton->Hide();
        if (m_PlayerCash != nullptr)
            m_PlayerCash->Hide();
        if (m_Ship.Toggle != nullptr)
            m_Ship.Toggle->Hide();
        if (m_CargoLabel != nullptr)
            m_CargoLabel->Hide();
        if (m_FullCargoBar != nullptr)
        {
            m_FullCargoBar->Hide();
            m_FullCargoBar = nullptr;
        }

        SetMode(NN_FILTER_COMMODITY, true); // FUN_0047f240, the commodity filter
    }

    // FUN_005760d0 on the +0x974 face, whatever Create returned.
    RegisterEvent(USER_CANCEL);
    return ok;
}

void CNNScanner::Update()
{
    // LAB_004b6e30. ProcessMessage(0xef02) deletes this.
    if (!NNScannerMayStand())
    {
        ProcessMessage(WIN_MSG_HIDE, 0, 0);
        return;
    }

    CWin3D* child = m_ChildHead;
    while (child != nullptr)
    {
        CWin3D* const next = child->GetNextSibling();
        if (child->HasFlag(WIN3D_ACTIVE))
            child->Update();
        else
            child->UpdateInactive();
        child = next;
    }

    // One FUN_0047c740 row per scanned item; the first that answers true is the selection.
    int counter = 0;
    EquipDesc const* selected = nullptr;
    for (std::list<EquipDesc>::const_iterator it = m_ScannedCargo.begin();
         it != m_ScannedCargo.end(); ++it)
    {
        EquipDesc const& desc = *it;
        bool const isSelected = FillItemRow(&counter, desc.ArchID, GetItemFilterMode(&desc),
                                             desc.Count, 0, 0, 0, 0, 0, 1, 0, 0, 0);
        if (selected == nullptr && isSelected)
            selected = &desc;
    }

    // FUN_0047ba90: the scanned ship, else the selected item's archetype, or 0.
    unsigned infoArchID = 0;
    if (m_ShowShipInfoCard != 0)
        infoArchID = m_Ship.ShipArchID;
    else if (selected != nullptr)
        infoArchID = selected->ArchID;
    ShowInfoCard(infoArchID, 0);

    UpdateRowVisibility(counter);

    // Not ported: retail then calls 0x0053e4a0 on +0x330, a bare `RET 4` (ICF-named
    // IDPMsgHandler::OnAddHost).

    if (counter != m_LastRowCount)
    {
        m_SelectedIndex = -1;
        if (m_InventoryScroll != nullptr)
            m_InventoryScroll->SetProperty(SCROLL_PROP_SET_RANGE, 0, (uintptr_t)(counter - 1));

        // Pull the first row back so the page ends at the list's end (unsigned compares).
        if (m_FirstRow != 0
            && (unsigned)(m_FirstRow + NN_INVENTORY_ROWS) > (unsigned)counter)
        {
            if ((unsigned)counter > (unsigned)NN_INVENTORY_ROWS)
                m_FirstRow = counter - NN_INVENTORY_ROWS;
            else
                m_FirstRow = 0;
            if (m_InventoryScroll != nullptr)
                m_InventoryScroll->SetProperty(SCROLL_PROP_SET_VALUE, (uintptr_t)(m_FirstRow * 10), 0);
        }

        m_LastRowCount = counter;
        Update(); // slot 11 again, recursively
    }

    // The damage bars hidden (no null test).
    for (int row = 0; row < NN_INVENTORY_ROWS; ++row)
        m_ItemDamage[row]->HideAndDeactivate();

    if (m_SelectedIndex == -1)
        m_ShowShipInfoCard = 1;
}

// Retail: 0x004b7180
bool CNNScanner::ProcessMessage(unsigned msg, unsigned a, unsigned b)
{
    if (msg == WIN_MSG_HIDE)
    {
        PlayOrRewindUISoundSlot(UI_SOUND_END_SCAN);
        Close();
        return true;
    }
    return CNNInventory::ProcessMessage(msg, a, b);
}

// Retail: 0x004b7050
intptr_t CNNScanner::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    if (msg == WIN_NOTIFY_CLICK)
    {
        if (a == reinterpret_cast<uintptr_t>(m_CloseButton))
        {
            ProcessMessage(WIN_MSG_HIDE, 0, 0);
            return 1;
        }
    }
    else if (msg == INV_SCANNER_PROP_SET_CARGO)
    {
        // The clear runs first, so A == &m_ScannedCargo leaves the list empty, as in retail.
        m_Ship.ShipArchID = (unsigned)b;
        m_ScannedCargo.Clear();
        EquipDescList const* const source = reinterpret_cast<EquipDescList const*>(a);
        if (source != &m_ScannedCargo)
            m_ScannedCargo = *source;
        Update();
    }
    else if (msg == INV_SCANNER_PROP_SHOW)
    {
        ShowAndActivate();
    }

    return CNNInventory::SetProperty(msg, a, b);
}

// Retail: 0x004b6c50
bool CNNScanner::IsScanner()
{
    return true;
}

// Retail: 0x004b71c0
bool CNNScanner::OnEvent(unsigned msgID)
{
    if (HUDIsMousePickBlocked())
        return false;
    if (msgID != USER_CANCEL)
        return false;
    PlayOrRewindUISoundSlot(UI_SOUND_END_SCAN);
    Close();
    return true;
}

// Retail: 0x004b6b60
void OpenNNScanner(EquipDescList const* cargo, unsigned shipArchID)
{
    NNMainButtonOnModalOpen(); // FUN_0045a460, before any test

    if (!NNScannerMayStand())
        return;

    CWin3D* const created = WinFactoryCreate("NN_Scanner", "NN_Scanner", nullptr, nullptr);
    if (created == nullptr)
        return;
    CWinControl* const window = created->AsWinControl();
    if (window == nullptr)
        return;

    // {0, 0.076, -1.288}.
    Vector const position = {0.0f, 0.076f, -1.288f};
    window->SetPosition(&position);

    window->SetProperty(INV_SCANNER_PROP_SET_CARGO, reinterpret_cast<uintptr_t>(cargo), shipArchID);
    window->SetProperty(INV_SCANNER_PROP_SHOW, 0, 0);

    PlayOrRewindUISoundSlot(UI_SOUND_BEGIN_SCAN);
}
