// UIPage: Page and MasterWin, the objects a PAGE_*.txt layout becomes once instantiated, the
// helpers shared by the UI* widgets' SetTransform overrides, and the layout frame their Draw
// overrides share. Declared in UIPage.h.
//
// Retail: freelancer.exe, Client\Interface UIPage.

#include "UIPage.h"

#include "Core/RenderMgr.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Interface/Win3D.h"
#include "Common/Graphics/OpenGL.h"
#include "Interface/WinFactory.h"

#include "Common/Csys.h"
#include "Port/BitCast.h"

#include <math.h>
#include <string.h>
#include <utility>

// Helpers local to this file.
namespace
{
    // DAT_0067d96c -- Instantiate's own lazily acquired 3DMathEngine.
    CI3DMathEngine* g_UIPageMathEngine = nullptr;

    // .data 0x006155ec (-1e-08f), added to the depth of the top-left unproject in
    // MasterWin::Create.
    unsigned const MASTER_WIN_DEPTH_BIAS_BITS = 0xb22bcc77;
} // namespace

// Variables local to this file.
namespace
{
    CI3DMathEngine* g_UIWidgetMathEngine = nullptr;
} // namespace

// Retail: 0x0067dbc0
CI3DMathEngine* UIWidgetMathEngine()
{
    if (g_UIWidgetMathEngine == nullptr)
        g_UIWidgetMathEngine = Acquire3DMathEngine();
    return g_UIWidgetMathEngine;
}

unsigned char g_UIPageLayoutFrames = 0;

void UIPageDrawLayoutFrame(Transform const* model, float x0, float y0, float x1, float y1)
{
    // Retail inlines this block at each site, e.g. 0x00599d05..0x00599d8c.
    Win3DBindModelview(AsCamera(Win3DGetCamera()), model); // FUN_00422690(&DAT_0067dbf8, Model)
    Win3DDisable(WIN3D_TEXTURE2D);
    Win3DDisable(WIN3D_CULL_FACE);
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DDisable(WIN3D_BLEND);
    Win3DColor3Ub(0xff, 0, 0);
    Win3DBegin(WIN3D_LINE_LOOP);    // 7
    Win3DVertex3f(x0, y0, 0.0f);
    Win3DVertex3f(x1, y0, 0.0f);
    Win3DVertex3f(x1, y1, 0.0f);
    Win3DVertex3f(x0, y1, 0.0f);
    Win3DEnd();
}

void UIWidgetProjectExtent(Matrix const* mat, float z, float width, float height,
                           float* outWidth, float* outHeight)
{
    Matrix const& m = *mat;

    Vector source;
    Vector widthPoint;
    Vector origin;

    source = {width, 0.0f, z};
    UIWidgetMathEngine()->TransformMatrix(widthPoint, m, source);
    source = {0.0f, 0.0f, z};
    UIWidgetMathEngine()->TransformMatrix(origin, m, source);
    *outWidth = fabsf(widthPoint.x - origin.x);

    Vector heightPoint;
    source = {0.0f, height, z};
    UIWidgetMathEngine()->TransformMatrix(heightPoint, m, source);
    source = {0.0f, 0.0f, z};
    UIWidgetMathEngine()->TransformMatrix(origin, m, source);
    *outHeight = fabsf(heightPoint.y - origin.y);
}

namespace UIPage
{
    CPage::CPage()
        : m_Aspect(1.0f)
    {
        // Inlined into FUN_00594590.
    }

    // Retail: 0x00591510
    CPage::~CPage()
    {
        for (std::map<std::string, CWin3D*>::iterator it = m_Widgets.begin();
             it != m_Widgets.end(); ++it)
        {
            if (it->second != nullptr)
                delete it->second;
        }
        m_Widgets.clear();
    }

    // Retail: 0x00415070
    unsigned CPage::GetCount()
    {
        return (unsigned)m_Widgets.size();
    }

    // Retail: 0x00591900
    char const* CPage::GetWidgetName(unsigned index)
    {
        std::map<std::string, CWin3D*>::iterator it = m_Widgets.begin();
        while (it != m_Widgets.end())
        {
            unsigned const remaining = index;
            --index;
            if (remaining == 0)
                break;
            ++it;
        }
        if (it == m_Widgets.end())
            return nullptr;
        return it->first.c_str();
    }

    // Retail: 0x00591980
    CWin3D* CPage::GetWidget(unsigned index)
    {
        std::map<std::string, CWin3D*>::iterator it = m_Widgets.begin();
        while (it != m_Widgets.end())
        {
            unsigned const remaining = index;
            --index;
            if (remaining == 0)
                break;
            ++it;
        }
        if (it == m_Widgets.end())
            return nullptr;
        return it->second;
    }

    // Retail: 0x005919f0
    CWin3D* CPage::FindWidget(char const* name)
    {
        std::map<std::string, CWin3D*>::iterator it = m_Widgets.find(std::string(name));
        if (it == m_Widgets.end())
            return nullptr;
        return it->second;
    }

    // Retail: 0x005916b0
    bool CPage::Instantiate(UIWidgetEntry** entries, CWin3D* parent,
                           Transform const* mat)
    {
        bool result = true;
        if (entries == nullptr || *entries == nullptr)
            return result;

        for (UIWidgetEntry** cursor = entries; *cursor != nullptr; ++cursor)
        {
            UIWidgetEntry* entry = *cursor;

            CWin3D* widget =
                WinFactoryCreate(entry->InstanceName, entry->TypeName, parent, entry->Payload);
            if (widget == nullptr)
                return false;

            // Local = identity rotation, translation (Left, Top, 0).
            Transform local;
            MatrixSetIdentity(local.rotation);
            local.translation = {entry->Left, entry->Top, 0.0f};

            if (g_UIPageMathEngine == nullptr)
                g_UIPageMathEngine = Acquire3DMathEngine();

            Transform placed;
            g_UIPageMathEngine->MulTransform(placed, *mat, local);

            // SetTransform gets a copy, as retail.
            Transform placedCopy = placed;
            widget->SetTransform(&placedCopy);

            // A duplicate name overwrites the earlier entry's pointer.
            std::pair<std::map<std::string, CWin3D*>::iterator, bool> inserted =
                m_Widgets.insert(std::make_pair(std::string(entry->InstanceName),
                                              static_cast<CWin3D*>(nullptr)));
            inserted.first->second = widget;

            // The recursion result overwrites the running result every iteration.
            result = Instantiate(entry->NestedChildren, widget, mat);
        }
        return result;
    }

    // Retail: 0x00594590
    CPage* CreatePage(UIPageData* data, Transform const* mat, CWin3D* parent)
    {
        CPage* newPage = new CPage();

        // Retail clears the map here; on a freshly constructed page it is empty.
        for (std::map<std::string, CWin3D*>::iterator it = newPage->m_Widgets.begin();
             it != newPage->m_Widgets.end(); ++it)
        {
            if (it->second != nullptr)
                delete it->second;
        }
        newPage->m_Widgets.clear();

        newPage->m_Aspect = data->Aspect;
        if (!newPage->Instantiate(data->Entries, parent, mat))
        {
            delete newPage;
            return nullptr;
        }
        return newPage;
    }

    CMasterWin::CMasterWin(UIPageData* data)
        : CWin3D()
        , m_PageData(data)
        , m_PageObject(nullptr)
    {
        // FUN_00591ae0 (RET 4). Nothing is registered with the Event registry here.
    }

    // Retail: 0x00591ba0
    CMasterWin::~CMasterWin()
    {
        if (m_PageObject != nullptr)
        {
            delete m_PageObject;
            m_PageObject = nullptr;
        }
    }

    // Retail: 0x0053f330
    bool CMasterWin::OnEvent(unsigned /*msgID*/)
    {
        return false;
    }

    // Retail: 0x00591cd0
    bool CMasterWin::Create(CWin3D* newParent, void* /*Payload*/)
    {
        CWin3D::Reparent(this, newParent);
        Win3DRegister(this);
        Flags = (unsigned char)((Flags & ~WIN3D_UNREGISTERED) | WIN3D_ACTIVE | WIN3D_VISIBLE);

        if (m_PageData == nullptr)
            return false;

        // The Win3D camera (DAT_0067dbf8).
        ICamera* camera = AsCamera(Win3DGetCamera());
        Vector topLeft;
        camera->Unproject(&topLeft, 0.0f, 0.0f);
        Vector bottomRight;
        // The created surface size (DAT_00610850 / DAT_00610854).
        camera->Unproject(&bottomRight,
                          (float)(int)g_RenderSurfaceWidth,
                          (float)(int)g_RenderSurfaceHeight);

        float const height = topLeft.y - bottomRight.y;

        Transform frame;
        frame.rotation.e[0][0] = height;
        frame.rotation.e[0][1] = 0.0f;
        frame.rotation.e[0][2] = 0.0f;
        frame.rotation.e[1][0] = 0.0f;
        frame.rotation.e[1][1] = height;
        frame.rotation.e[1][2] = 0.0f;
        frame.rotation.e[2][0] = 0.0f;
        frame.rotation.e[2][1] = 0.0f;
        frame.rotation.e[2][2] = 1.0f;
        frame.translation.x = 0.0f;
        frame.translation.y = 0.0f;
        frame.translation.z = BitCast<float>(MASTER_WIN_DEPTH_BIAS_BITS) + topLeft.z;

        m_PageObject = CreatePage(m_PageData, &frame, this);
        return m_PageObject != nullptr;
    }

    // Retail: 0x00591de0
    void CMasterWin::Destroy()
    {
        if (m_PageObject != nullptr)
        {
            delete m_PageObject;
            m_PageObject = nullptr;
        }
        HideAndDeactivate();
        for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
            child->Destroy();
        CWin3D::Unregister(this);
    }

    // Retail: 0x00591c60
    unsigned CMasterWin::GetCount()
    {
        if (m_PageObject == nullptr)
            return 0;
        return m_PageObject->GetCount();
    }

    // Retail: 0x00591c70
    char const* CMasterWin::GetWidgetName(unsigned index)
    {
        if (m_PageObject == nullptr)
            return nullptr;
        return m_PageObject->GetWidgetName(index);
    }

    // Retail: 0x00591c90
    CWin3D* CMasterWin::GetWidget(unsigned index)
    {
        if (m_PageObject == nullptr)
            return nullptr;
        return m_PageObject->GetWidget(index);
    }

    // Retail: 0x00591cb0
    CWin3D* CMasterWin::FindWidget(char const* name)
    {
        if (m_PageObject == nullptr)
            return nullptr;
        return m_PageObject->FindWidget(name);
    }
}
