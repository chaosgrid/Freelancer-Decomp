// Helpers shared by the intro pages, declared in IntroPageUtil.h.
//
// Port-only: factored out of code retail spells inline in each page.

#include "IntroPageUtil.h"

#include "Common/Fonts/IDsRdl.h"     // LoadIDsIntoRdl, RdlAppendNode, RdlClear, RdlRemoveLastParagraph
#include "Interface/Controls/UIPulse.h" // g_HUDChromeColorRGBA (DAT_00679bb4)
#include "Interface/Win3D.h"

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

    unsigned long const* ChromeColor()
    {
        return reinterpret_cast<unsigned long const*>(g_HUDChromeColorRGBA);
    }

    int EdgeCount(std::vector<float> const& edges)
    {
        return (int)edges.size();
    }
}
