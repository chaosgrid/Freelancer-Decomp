// UIPage: IUIPage, CPage and CMasterWin, the objects a PAGE_*.txt layout becomes once
// instantiated, plus the helpers shared by the UI* widgets' SetTransform and Draw overrides.
//
// Retail: freelancer.exe, Client\Interface UIPage.

#pragma once

// CMasterWin derives from CWin3D; the UI* widgets from CWinControl, CTextWin or CWinObject.

#include "Interface/EventHandler.h"
#include "UIPageDesc.h"
#include "Interface/WinControl.h"

#include "X86Math/X86Math.h"

#include <map>
#include <string>

// The UI_PAGE widgets' shared lazily acquired 3DMathEngine, used by every UI*
// SetTransform override.
CI3DMathEngine* UIWidgetMathEngine();

// Shared body of the UI* SetTransform overrides after their orientation / position calls: with
// M = mat (the placement rotation) and z = the new translation z,
//   outWidth  = |(M * (width, 0, z)).x - (M * (0, 0, z)).x|
//   outHeight = |(M * (0, height, z)).y - (M * (0, 0, z)).y|
// via four TransformMatrix calls in that order.
void UIWidgetProjectExtent(Matrix const* mat, float z, float width, float height,
                           float* outWidth, float* outHeight);

// While set, the Draw overrides of CUIStaticText, CUITextMsgButton, CUIListBox, CUIWinObject
// and CUIWinDeform frame their widget in red. The original never sets it; here freelancer.ini
// [Developer] menu_layout_frames sets it.
extern unsigned char g_UIPageLayoutFrames;

// The frame block those Draw overrides share: the model view from the Win3D scene camera and
// model, texture / cull / depth test / blend off, colour (0xff, 0, 0), then a line loop
// (x0, y0) (x1, y0) (x1, y1) (x0, y1) at z = 0.
void UIPageDrawLayoutFrame(Transform const* model, float x0, float y0, float x1, float y1);

namespace UIPage
{
    // The widget lookup a built page offers: by position in name order or by instance name.
    class IUIPage
    {
    public:
        virtual ~IUIPage() {}
        // Widget count.
        virtual unsigned GetCount() = 0;
        // The index-th widget name in map order, or null.
        virtual char const* GetWidgetName(unsigned index) = 0;
        // The index-th widget in map order, or null.
        virtual CWin3D* GetWidget(unsigned index) = 0;
        // Widget by instance name, or null.
        virtual CWin3D* FindWidget(char const* name) = 0;
    };

    // The widgets one PAGE_*.txt layout built, by instance name, and the page's aspect (1.0f
    // until CreatePage copies the descriptor's value).
    class CPage : public IUIPage  // retail: Page
    {
    public:
        CPage();
        // Delete every mapped widget, then the map.
        ~CPage() override;

        unsigned GetCount() override;
        char const* GetWidgetName(unsigned index) override;
        CWin3D* GetWidget(unsigned index) override;
        CWin3D* FindWidget(char const* name) override;

        // Build every entry through the WINFACTORY registry, place it and
        // record it by name. Returns the result of the last child recursion (1 for an empty
        // array); a factory miss returns 0 at once.
        bool Instantiate(UIWidgetEntry** entries, CWin3D* parent, Transform const* mat);

    private:
        float m_Aspect;

        std::map<std::string, CWin3D*> m_Widgets;

        CPage(CPage const&) = delete;
        CPage& operator=(CPage const&) = delete;

        friend CPage* CreatePage(UIPageData* data, Transform const* mat, CWin3D* parent);
    };

    // A new CPage, m_Aspect = data->Aspect, Instantiate(data->Entries, parent,
    // mat); on failure the page is deleted and null returned.
    CPage* CreatePage(UIPageData* data, Transform const* mat, CWin3D* parent);

    // The root window of a PAGE screen: Create builds the CPage from the screen's UIPageData,
    // and the IUIPage lookups go through it. OnEvent consumes no command; the PAGE screens that
    // derive from it override it.
    class CMasterWin : public CWin3D, public IUIPage, public CEventHandler  // retail: MasterWin
    {
    public:
        // data is the owning screen's UIPageDesc::GetPageData().
        explicit CMasterWin(UIPageData* data);
        ~CMasterWin() override;

        bool Create(CWin3D* newParent, void* payload) override;
        void Destroy() override;

        // The IUIPage functions forward to m_PageObject (0 when there is none).
        unsigned GetCount() override;
        char const* GetWidgetName(unsigned index) override;
        CWin3D* GetWidget(unsigned index) override;
        CWin3D* FindWidget(char const* name) override;

        bool OnEvent(unsigned msgID) override;

    protected:
        UIPageData* m_PageData;
        CPage* m_PageObject;

    private:
        CMasterWin(CMasterWin const&) = delete;
        CMasterWin& operator=(CMasterWin const&) = delete;
    };
}
