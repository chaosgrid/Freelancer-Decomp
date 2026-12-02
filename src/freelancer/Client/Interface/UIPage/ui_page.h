// UIPage: IUIPage, Page and MasterWin, the objects a PAGE_*.txt layout becomes once
// instantiated, plus the helpers shared by the UI* widgets' SetTransform and Draw overrides.
//
// Retail: freelancer.exe, Client\Interface UIPage.

#pragma once

// RTTI (freelancer.exe COL/CHD):
//   UIPage::IUIPage            vftable 0x005e534c  (slot 0 = 0x005914d0, slots 1..4 _purecall)
//   UIPage::Page : IUIPage     vftable 0x005e5334  (0x1c bytes, operator_new in FUN_00594590)
//   UIPage::MasterWin : Win3D, IUIPage (+0x7c), Event::Handler (+0x80)
//                              vftables 0x005e5384 (main), 0x005e536c (IUIPage),
//                              0x005e5364 (Event::Handler)
//
// MasterWin derives from Win3D (win3d.h); the UI* widgets from WinControl, TextWin or WinObject.

#include "Interface/event_handler.h"
#include "Interface/UIPage/ui_page_desc.h"
#include "Interface/wincontrol_base.h"

#include "X86Math/X86Math.h"

#include <map>
#include <string>

// DAT_0067dbc0 -- the UI_PAGE widgets' shared lazily acquired 3DMathEngine, used by every UI*
// SetTransform override.
CI3DMathEngine* UIWidgetMathEngine();

// Shared body of the UI* SetTransform overrides after their orientation / position calls: with
// M = the 3x3 at +0x3c and Z = the new translation Z,
//   OutWidth  = |(M * (Width, 0, Z)).x - (M * (0, 0, Z)).x|
//   OutHeight = |(M * (0, Height, Z)).y - (M * (0, 0, Z)).y|
// via four TransformMatrix calls in that order.
void UIWidgetProjectExtent(Matrix const* mat, float z, float width, float height,
                           float* outWidth, float* outHeight);

// DAT_0067dbc4 (.bss) -- while set, the Draw overrides of UIStaticText, UITextMsgButton,
// UIListBox, UIWinObject and UIWinDeform frame their widget in red. Retail reads it five times
// (0x00599ce0, 0x0059a310, 0x0059a6a0, 0x0059ab6c, 0x0059bda0) and never writes it; the port
// sets it from freelancer.ini [Developer] menu_layout_frames.
extern unsigned char g_UIPageLayoutFrames;

// The frame block each of those Draw overrides inlines in retail: the model view from the Win3D
// scene camera (DAT_0067dbf8) and Model, texture / cull / depth test / blend off, colour
// (0xff, 0, 0), then a line loop (X0, Y0) (X1, Y0) (X1, Y1) (X0, Y1) at z = 0.
void UIPageDrawLayoutFrame(Transform const* model, float x0, float y0, float x1, float y1);

namespace UIPage
{
    // vftable 0x005e534c.
    class IUIPage
    {
    public:
        // slot 0 — FUN_005914d0 scalar deleting destructor.
        virtual ~IUIPage() {}
        // slot 1 (+0x04) — widget count.
        virtual unsigned GetCount() = 0;
        // slot 2 (+0x08) — the Index-th widget name in map order, or null.
        virtual char const* GetWidgetName(unsigned index) = 0;
        // slot 3 (+0x0c) — the Index-th widget in map order, or null.
        virtual CWin3D* GetWidget(unsigned index) = 0;
        // slot 4 (+0x10) — widget by instance name, or null.
        virtual CWin3D* FindWidget(char const* name) = 0;
    };

    // vftable 0x005e5334. Retail layout: +0x04 std::map<std::string, Win3D*> (VC6 _Tree, size
    // at +0x14), +0x18 float Aspect (1.0f from FUN_00594590's construction, then the page
    // descriptor's value).
    class CPage : public IUIPage  // retail: Page
    {
    public:
        CPage();
        // FUN_00591510 (via FUN_005914f0): delete every mapped widget, then the map.
        ~CPage() override;

        // LAB_00415070.
        unsigned GetCount() override;
        // FUN_00591900
        char const* GetWidgetName(unsigned index) override;
        // FUN_00591980
        CWin3D* GetWidget(unsigned index) override;
        // FUN_005919f0
        CWin3D* FindWidget(char const* name) override;

        // FUN_005916b0 — build every entry through the WINFACTORY registry, place it and
        // record it by name. Returns the result of the last child recursion (1 for an empty
        // array); a factory miss returns 0 at once.
        bool Instantiate(UIWidgetEntry** entries, CWin3D* parent, Transform const* mat);

        float m_Aspect;   // +0x18

    private:
        std::map<std::string, CWin3D*> m_Widgets;   // +0x04

        CPage(CPage const&) = delete;
        CPage& operator=(CPage const&) = delete;

        friend CPage* CreatePage(UIPageData* data, Transform const* mat, CWin3D* parent);
    };

    // FUN_00594590 (cdecl) — new Page, Aspect = Data->Aspect, Instantiate(Data->Entries, Parent,
    // Matrix); on failure the page is deleted and null returned.
    CPage* CreatePage(UIPageData* data, Transform const* mat, CWin3D* parent);

    // RTTI .?AVMasterWin@UIPage@@ : Win3D, IUIPage (+0x7c, vftable 0x005e534c), Event::Handler
    // (+0x80). vftable 0x005e5384 (28 slots). Retail +0x84 = UIPageData*, +0x88 = Page*.
    // Event::Handler face at +0x80, vftable 0x005e5364: slot 0 = FUN_0053f330 (false) --
    // MasterWin consumes no command; the PAGE screens that derive from it override the slot.
    class CMasterWin : public CWin3D, public IUIPage, public CEventHandler  // retail: MasterWin
    {
    public:
        // FUN_00591ae0 — Data is the owning screen's UIPageDesc::GetPageData().
        explicit CMasterWin(UIPageData* data);
        // FUN_00591ba0 (scalar deleting FUN_00591b80, IUIPage thunk LAB_00595320).
        ~CMasterWin() override;

        // slot 9 (+0x24) — FUN_00591cd0.
        bool Create(CWin3D* newParent, void* payload) override;
        // slot 10 (+0x28) — FUN_00591de0.
        void Destroy() override;

        // IUIPage face at +0x7c — LAB_00591c60 / 00591c70 / 00591c90 / 00591cb0 forward to
        // the Page at +0x88 (0 when there is none).
        unsigned GetCount() override;
        char const* GetWidgetName(unsigned index) override;
        CWin3D* GetWidget(unsigned index) override;
        CWin3D* FindWidget(char const* name) override;

        bool OnEvent(unsigned msgID) override;

        CPage* GetPage() const { return m_PageObject; }

    protected:
        UIPageData* m_PageData;   // +0x84
        CPage* m_PageObject;        // +0x88

    private:
        CMasterWin(CMasterWin const&) = delete;
        CMasterWin& operator=(CMasterWin const&) = delete;
    };
}
