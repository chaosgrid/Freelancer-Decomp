// Helpers shared by the intro pages, declared in intro_page_util.h.
//
// Port-only: factored out of code retail spells inline in each page.

#include "Interface/Pages/intro_page_util.h"

#include "Common/Fonts/ids_rdl.h"     // LoadIDsIntoRdl, RdlAppendNode, RdlClear, RdlRemoveLastParagraph
#include "NeuroNet/Controls/nn_ui_pulse.h" // g_HUDChromeColorRGBA (DAT_00679bb4)
#include "Interface/win3d.h"

namespace IntroPageUtil
{
    void AppendNodeClone(RenderDisplayList& rdl, CRDLNode const& node)
    {
        CRDLNode* const temp = node.Clone();
        RdlAppendNode(rdl, temp->Clone());
        delete temp;
    }

    void LoadIDs(RenderDisplayList& rdl, unsigned ids)
    {
        RdlClear(rdl);
        LoadIDsIntoRdl(ids, rdl);
    }

    void LoadIDsCut(RenderDisplayList& rdl, unsigned ids)
    {
        RdlClear(rdl);
        if (LoadIDsIntoRdl(ids, rdl))
            RdlRemoveLastParagraph(rdl);
    }

    void LoadStyledIDs(RenderDisplayList& rdl, unsigned short style, unsigned ids)
    {
        RdlClear(rdl);
        {
            CStyleNode const node(style);
            AppendNodeClone(rdl, node);
        }
        if (LoadIDsIntoRdl(ids, rdl))
            RdlRemoveLastParagraph(rdl);
    }

    TextRenderAttributes PackTextAttributes(unsigned char a, unsigned char b, unsigned char c,
                                            unsigned char d, unsigned long rgb)
    {
        unsigned char const flags = (unsigned char)(
            (a & 1u) | ((b & 1u) << 1) | ((c & 1u) << 2) | ((d << 3) & 0xf8u));
        TextRenderAttributes attrs;
        attrs.packed = (unsigned long)flags | ((rgb & 0xffffff) << 8);
        return attrs;
    }

    void HideWin3D(CWin3D* object)
    {
        object->m_Flags = static_cast<unsigned char>(object->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
    }

    void ShowWin3D(CWin3D* object)
    {
        object->m_Flags = static_cast<unsigned char>(object->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
    }

    unsigned long const* ChromeColor()
    {
        return reinterpret_cast<unsigned long const*>(g_HUDChromeColorRGBA);
    }

    int EdgeCount(std::vector<float> const& edges)
    {
        return (int)edges.size();
    }
}
