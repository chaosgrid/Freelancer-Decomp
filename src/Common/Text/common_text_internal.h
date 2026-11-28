// Declarations shared by the rich text translation units (common_textrender.cpp,
// common_rdlnodes.cpp, common_renderdisplaylist.cpp and common_rdlio.cpp); internal to
// Common.dll, none of it exported.
//
// Retail keeps them in one translation unit, Common\RichDisplayList.cpp.

#pragma once

#include "common_text.h"

namespace CmnText
{
    // DAT_0640957c: global default text attributes (TextRenderAttributes::Packed layout:
    // byte0 = style index, bytes 1-3 = color), seeded by the static initializer at RVA 0xc6290.
    // TextRenderContext, both DeviceTRC ctors and TRANode (0xc7380/0xc7b40/0xc7bf0/0xc8658) copy
    // it at construction. Nothing but that initializer writes it, so it is a constant here.
    static const unsigned long GDefaultTextAttribsPacked = 0xFFFFFF00u;

    // DAT_063ed66c, the image scale (screen height / 600) InitializeRichText sets. Defined in
    // common_textrender.cpp; DeviceTRC::execute_image and ImageNode::GetVisualSize
    // (common_rdlnodes.cpp) scale both image axes by it.
    extern float GRichTextImageScale;

    // FUN_0632c490: links a new cell before Where and stores Value->Clone() in it.
    void InsertRdlCloneBefore(RenderDisplayList& Rdl, FRdlListNode* Where, RDLNode* const& Value);

    // The append sequence of every RDLX tag and binary RDL record (clone, insert a clone of the
    // clone, delete the first clone). Defined in common_rdlio.cpp.
    void RdlxAppendNode(RenderDisplayList& Rdl, RDLNode const& Node);
}

using namespace CmnText;
