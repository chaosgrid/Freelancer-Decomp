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

CWinfactory<CNNScanner> g_NNScannerFactory("NN_Scanner");

// Helpers local to this file.
namespace
{
    // Whether the scan window may open or stay open; OpenNNScanner and Update both test it.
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
    m_ScannedCargo.Clear();
}

// Retail: 0x004b6c80
CNNScanner::~CNNScanner()
{
    // The member and base destructors do all of it.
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

        SetMode(NN_FILTER_COMMODITY, true);
    }

    // Register the cancel key on the event handler, whatever Create returned.
    RegisterEvent(USER_CANCEL);
    return ok;
}

// Retail: 0x004b6e30
void CNNScanner::Update()
{
    // ProcessMessage(WIN_MSG_HIDE) deletes this.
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

    // One FillItemRow per scanned item; the first that answers true is the selection.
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

    // The info card: the scanned ship, else the selected item's archetype, or 0.
    unsigned infoArchID = 0;
    if (m_ShowShipInfoCard != 0)
        infoArchID = m_Ship.ShipArchID;
    else if (selected != nullptr)
        infoArchID = selected->ArchID;
    ShowInfoCard(infoArchID, 0);

    UpdateRowVisibility(counter);

    // The original then calls an empty function on a member; it is left out.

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
        Update(); // recursively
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
    NNMainButtonOnModalOpen(); // before any test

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
