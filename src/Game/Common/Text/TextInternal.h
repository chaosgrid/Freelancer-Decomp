// Declarations shared by the rich text translation units (TextRenderContext.cpp,
// RDLNodes.cpp, RenderDisplayList.cpp, XMLReader.cpp and BinaryRDLReader.cpp); internal to
// Common.dll, none of it exported.
//
// Retail keeps them in one translation unit, Common\RichDisplayList.cpp.

#pragma once

#include "Common/RenderDisplayList.h"

namespace CmnText
{
    // Global default text attributes (TextRenderAttributes::Packed layout: byte0 = style
    // index, bytes 1-3 = color). CTextRenderContext, both CDeviceTRC constructors and CTRANode
    // copy it at construction. Only its static initializer writes it, so it is a constant here.
    static const unsigned long DEFAULT_TEXT_ATTRIBS_PACKED = 0xFFFFFF00;

    // The image scale (screen height / 600) InitializeRichText sets. Defined in
    // TextRenderContext.cpp; CDeviceTRC::ExecuteImage and CImageNode::GetVisualSize
    // (RDLNodes.cpp) scale both image axes by it.
    extern float g_RichTextImageScale;

    // Links a new cell before where and stores value->Clone() in it.
    void InsertRdlCloneBefore(RenderDisplayList& rdl, RdlListNode* where, CRDLNode* const& value);

    // The append sequence of every RDLX tag and binary RDL record (clone, insert a clone of the
    // clone, delete the first clone). Defined in XMLReader.cpp.
    void RdlxAppendNode(RenderDisplayList& rdl, CRDLNode const& node);
}

using namespace CmnText;
