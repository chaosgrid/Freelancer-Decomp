// CRDLNode and its twelve node classes (CNullNode through CRDLRefNode): the elements of a rich
// text display list.
//
// Each node type implements its own sizing, drawing and serialisation; Update is empty for all
// but CRDLRefNode. The list is in RenderDisplayList.cpp.
//
// Retail: Common.dll, Common\RichDisplayList.cpp.

#include "TextInternal.h"
#include "DACOM/DACOM.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <cwctype>
#include <map>
#include <string>
#include <deque>
#include <list>
#include <new>
#include <vector>
#include <windows.h>

// ============================================================================
// RDLNode hierarchy
// ============================================================================

CRDLNode::CRDLNode()
{
}

CRDLNode::CRDLNode(const CRDLNode& other)
{
}

CRDLNode::~CRDLNode()
{
}

// The 24 node-type queries. Every base body returns null; each subclass overrides its own pair
// to return this.
CRDLNode::operator CTextNode*() { return nullptr; }
CRDLNode::operator const CTextNode*() const { return nullptr; }
CRDLNode::operator CTRANode*() { return nullptr; }
CRDLNode::operator const CTRANode*() const { return nullptr; }
CRDLNode::operator CPositionNode*() { return nullptr; }
CRDLNode::operator const CPositionNode*() const { return nullptr; }
CRDLNode::operator CParagraphNode*() { return nullptr; }
CRDLNode::operator const CParagraphNode*() const { return nullptr; }
CRDLNode::operator CJustifyNode*() { return nullptr; }
CRDLNode::operator const CJustifyNode*() const { return nullptr; }
CRDLNode::operator CClipNode*() { return nullptr; }
CRDLNode::operator const CClipNode*() const { return nullptr; }
CRDLNode::operator CStyleNode*() { return nullptr; }
CRDLNode::operator const CStyleNode*() const { return nullptr; }
CRDLNode::operator CNullNode*() { return nullptr; }
CRDLNode::operator const CNullNode*() const { return nullptr; }
CRDLNode::operator CRDLRefNode*() { return nullptr; }
CRDLNode::operator const CRDLRefNode*() const { return nullptr; }
CRDLNode::operator CTextPtrNode*() { return nullptr; }
CRDLNode::operator const CTextPtrNode*() const { return nullptr; }
CRDLNode::operator CImageNode*() { return nullptr; }
CRDLNode::operator const CImageNode*() const { return nullptr; }
CRDLNode::operator CAttribStackNode*() { return nullptr; }
CRDLNode::operator const CAttribStackNode*() const { return nullptr; }

CNullNode::operator CNullNode*() { return this; }
CNullNode::operator const CNullNode*() const { return this; }
CTRANode::operator CTRANode*() { return this; }
CTRANode::operator const CTRANode*() const { return this; }
CTextNode::operator CTextNode*() { return this; }
CTextNode::operator const CTextNode*() const { return this; }
CTextPtrNode::operator CTextPtrNode*() { return this; }
CTextPtrNode::operator const CTextPtrNode*() const { return this; }
CAttribStackNode::operator CAttribStackNode*() { return this; }
CAttribStackNode::operator const CAttribStackNode*() const { return this; }
CImageNode::operator CImageNode*() { return this; }
CImageNode::operator const CImageNode*() const { return this; }
CPositionNode::operator CPositionNode*() { return this; }
CPositionNode::operator const CPositionNode*() const { return this; }
CParagraphNode::operator CParagraphNode*() { return this; }
CParagraphNode::operator const CParagraphNode*() const { return this; }
CJustifyNode::operator CJustifyNode*() { return this; }
CJustifyNode::operator const CJustifyNode*() const { return this; }
CClipNode::operator CClipNode*() { return this; }
CClipNode::operator const CClipNode*() const { return this; }
CStyleNode::operator CStyleNode*() { return this; }
CStyleNode::operator const CStyleNode*() const { return this; }
CRDLRefNode::operator CRDLRefNode*() { return this; }
CRDLRefNode::operator const CRDLRefNode*() const { return this; }

// Update(float): pure in CRDLNode; every node but CRDLRefNode exports the same empty body.
void CNullNode::Update(float) {}
void CTRANode::Update(float) {}
void CTextNode::Update(float) {}
void CTextPtrNode::Update(float) {}
void CAttribStackNode::Update(float) {}
void CImageNode::Update(float) {}
void CPositionNode::Update(float) {}
void CParagraphNode::Update(float) {}
void CJustifyNode::Update(float) {}
void CClipNode::Update(float) {}
void CStyleNode::Update(float) {}

// --- CNullNode ---

CNullNode::CNullNode() : CRDLNode() {}
CNullNode::CNullNode(const CNullNode& other) : CRDLNode(other) {}

// Every Clone() below is a VC6 new-expression: MSVCRT operator new returns null on failure and
// the constructor is skipped -- `new (std::nothrow)`.
// Retail: 0x06328630
CRDLNode* CNullNode::Clone() const
{
    return new (std::nothrow) CNullNode(*this);
}

void CNullNode::Execute(CTextRenderContext&, bool) {}
void CNullNode::GetVisualSize(const CTextRenderContext&, VisualSize& size) const
{
    size.Width = 0; size.Height = 0; size.Ascent = 0; size.Descent = 0;
}
void CNullNode::GetElementSize(int& outSize) const { outSize = 0; }
void CNullNode::GetElementPos(int, CTextRenderContext&, int& outPos) const { outPos = 0; }
bool CNullNode::SplitAtSize(const CTextRenderContext&, int, unsigned int, CRDLNode*& outLeft, CRDLNode*& outRight) const
{
    outLeft = nullptr; outRight = nullptr; return false;
}

// --- CTRANode ---

// Retail: 0x06328650
CTRANode::CTRANode() : CRDLNode()
{
    // m_Attrs starts as DEFAULT_TEXT_ATTRIBS_PACKED. The original leaves m_Unused08 unset
    // (nothing reads it); here it starts at zero.
    m_Attrs.Packed = DEFAULT_TEXT_ATTRIBS_PACKED;
    m_Unused08 = 0;
    m_Mask = 0;
    m_DefaultMask = 0;
}

// Retail: 0x06328670
CTRANode::CTRANode(const TextRenderAttributes& inAttrs, unsigned int inMask, unsigned int inDefaultMask)
    : CRDLNode()
{
    // m_Attrs is masked rather than copied. The original leaves m_Unused08 unset; here it is
    // zeroed.
    m_Mask = inMask;
    m_Attrs.Packed = inAttrs.Packed & inMask;
    m_DefaultMask = inDefaultMask;
    m_Unused08 = 0;
}

// Retail: 0x06325490
CTRANode::CTRANode(const CTRANode& other) : CRDLNode(other)
{
    // m_Unused08 is not copied (here it is zeroed).
    m_Attrs = other.m_Attrs;
    m_Unused08 = 0;
    m_Mask = other.m_Mask;
    m_DefaultMask = other.m_DefaultMask;
}

// Retail: 0x063254c0
CTRANode& CTRANode::operator=(const CTRANode& other)
{
    // m_Unused08 is not copied; no self test.
    m_Attrs = other.m_Attrs;
    m_Mask = other.m_Mask;
    m_DefaultMask = other.m_DefaultMask;
    return *this;
}

// Retail: 0x063286a0
void CTRANode::SetAttributes(const TextRenderAttributes& inAttrs, unsigned int inMask)
{
    // m_Attrs is masked, as in the 3-argument constructor.
    m_Mask = inMask;
    m_Attrs.Packed = inAttrs.Packed & inMask;
}

// Retail: 0x0632e7a0
const TextRenderAttributes& CTRANode::GetAttributes() { return m_Attrs; }
// Retail: 0x0629fb90
unsigned int CTRANode::GetMask() { return m_Mask; }
// Retail: 0x06332f40
void CTRANode::SetMask(unsigned int inMask) { m_Mask = inMask; }
// Retail: 0x06263a70
unsigned int CTRANode::GetDefaultMask() { return m_DefaultMask; }
// Retail: 0x06332f50
void CTRANode::SetDefaultMask(unsigned int inMask) { m_DefaultMask = inMask; }

// Retail: 0x06328710
CRDLNode* CTRANode::Clone() const
{
    // The 3-argument constructor rather than a field copy: the clone's attributes are
    // re-masked.
    return new (std::nothrow) CTRANode(m_Attrs, m_Mask, m_DefaultMask);
}

// Retail: 0x063286c0
void CTRANode::Execute(CTextRenderContext& ctx, bool)
{
    // m_DefaultMask selects the bits inherited from the context's default attributes (the
    // attribute-stack top, or m_DefaultAttrs); m_Mask selects the bits this node applies at
    // all; bits outside m_Mask are left untouched in the context.
    unsigned long currentSrc = ctx.GetDefaultAttributes().Packed;
    unsigned long merged = (m_Attrs.Packed & ~m_DefaultMask) | (currentSrc & m_DefaultMask);
    merged &= m_Mask;
    unsigned long prevCurrent = ctx.GetCurrentAttributes().Packed;
    TextRenderAttributes newAttrs;
    newAttrs.Packed = merged | (prevCurrent & ~m_Mask);
    ctx.SetCurrentAttributes(newAttrs);
}

void CTRANode::GetVisualSize(const CTextRenderContext&, VisualSize& size) const
{
    size.Width = 0; size.Height = 0; size.Ascent = 0; size.Descent = 0;
}

void CTRANode::GetElementSize(int& outSize) const
{
    outSize = 0;
}

void CTRANode::GetElementPos(int, CTextRenderContext&, int& outPos) const
{
    outPos = 0;
}

// The same body serves every non-text node's SplitAtSize.
// Retail: 0x06329810
bool CTRANode::SplitAtSize(const CTextRenderContext&, int, unsigned int, CRDLNode*& outLeft, CRDLNode*& outRight) const
{
    outLeft = nullptr;
    outRight = nullptr;
    return false;
}

// --- CTextNode ---
//
// The original keeps one VC6 basic_string<unsigned short>; here it is a std::wstring.

// Retail: 0x06328750
CTextNode::CTextNode() : CRDLNode()
{
}

// Retail: 0x06325540
CTextNode::CTextNode(const CTextNode& other) : CRDLNode(other), m_Text(other.m_Text)
{
}

// Retail: 0x06328770
CTextNode::CTextNode(const std::wstring& inText, int len) : CRDLNode()
{
    // The count is clamped to inText.size().
    if (len < 0)
    {
        len = (int)inText.size();
    }
    m_Text.assign(inText, 0, (std::wstring::size_type)len);
}

// Retail: 0x063288e0
CTextNode::CTextNode(const wchar_t* inText, int len) : CRDLNode()
{
    if (len < 0)
    {
        len = (int)wcslen(inText);
    }
    m_Text.assign(inText, (std::wstring::size_type)len);
}

// Retail: 0x063289f0
CTextNode::~CTextNode()
{
}

// Retail: 0x063256c0
CTextNode& CTextNode::operator=(const CTextNode& other)
{
    m_Text = other.m_Text;
    return *this;
}

// Retail: 0x06328a40
void CTextNode::SetText(const std::wstring& inText, int len)
{
    // The count is clamped to inText.size().
    if (len < 0)
    {
        len = (int)inText.size();
    }
    m_Text.assign(inText, 0, (std::wstring::size_type)len);
}

// Retail: 0x06328ba0
void CTextNode::SetText(const wchar_t* inText, int len)
{
    if (len < 0)
    {
        len = (int)wcslen(inText);
    }
    m_Text.assign(inText, (std::wstring::size_type)len);
}

// Retail: 0x06328c60
void CTextNode::AppendText(const wchar_t* inText, int len)
{
    // len is taken as unsigned: a negative len fails the length check the same way
    // std::wstring::append throws length_error.
    m_Text.append(inText, (std::wstring::size_type)len);
}

// Retail: 0x06328d30
void CTextNode::AppendText(const std::wstring& inText, int len)
{
    // The count is min(inText.size(), unsigned len).
    m_Text.append(inText, 0, (std::wstring::size_type)len);
}

// Retail: 0x0632e7a0
const std::wstring& CTextNode::GetText() const
{
    return m_Text;
}

// Retail: 0x06329130
CRDLNode* CTextNode::Clone() const
{
    return new (std::nothrow) CTextNode(*this);
}

// Retail: 0x06328e10
void CTextNode::Execute(CTextRenderContext& ctx, bool draw)
{
    ctx.ExecuteText(m_Text.c_str(), draw, (int)m_Text.size());
}

// Retail: 0x06328e40
void CTextNode::GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const
{
    ctx.GetTextVisualSize(m_Text.c_str(), size, (int)m_Text.size());
}

// Retail: 0x06328e70
void CTextNode::GetElementSize(int& outSize) const
{
    outSize = (int)m_Text.size();
}

// Retail: 0x06328e80
void CTextNode::GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const
{
    // The bound comes from the virtual GetElementSize.
    int count = 0;
    GetElementSize(count);
    if (index >= 0 && index < count)
    {
        VisualSize size;
        ctx.GetTextVisualSize(m_Text.c_str(), size, index);
        outPos = size.Width;
    }
    else
    {
        outPos = 0;
    }
}

// Helpers local to this file.
namespace
{
    // Shared by CTextNode::SplitAtSize and CTextPtrNode::SplitAtSize. Unless splitFlags bit 0 is
    // set, the fit count is moved back to just after the last whitespace (the left part keeps
    // it); a run without whitespace fails the split rather than cutting the word. The only known
    // caller (LayoutRichText) passes 0; other flag bits are not read.
    // Retail: 0x06328f20
    bool SplitTextAtSize(const wchar_t* text, int textLen,
                         const CTextRenderContext& ctx, int maxWidth,
                         unsigned int splitFlags,
                         CRDLNode*& outLeft, CRDLNode*& outRight)
    {
        int fitCount = 0;
        VisualSize fitSize;
        ctx.GetTextFit(text, maxWidth, fitCount, nullptr, fitSize, textLen);

        if (fitCount >= textLen)
        {
            outRight = nullptr;
            outLeft = nullptr;
            return false;
        }

        if ((splitFlags & 1) == 0)
        {
            int splitPos = fitCount;
            while (splitPos > 0)
            {
                if (iswspace((wint_t)text[splitPos - 1]) != 0)
                {
                    break;
                }
                --splitPos;
            }
            fitCount = splitPos;
        }

        if (fitCount == 0)
        {
            outRight = nullptr;
            outLeft = nullptr;
            return false;
        }

        // Each allocation may come back null; the split still reports success.
        CTextNode* const leftNode = new (std::nothrow) CTextNode(text, fitCount);
        CTextNode* const rightNode = new (std::nothrow) CTextNode(text + fitCount, textLen - fitCount);
        outLeft = leftNode;
        outRight = rightNode;
        return true;
    }
} // namespace

// Retail: 0x06328ee0
bool CTextNode::SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                            CRDLNode*& outLeft, CRDLNode*& outRight) const
{
    return SplitTextAtSize(m_Text.c_str(), (int)m_Text.size(),
                           ctx, maxSize, splitFlags, outLeft, outRight);
}

// --- CTextPtrNode ---

// Retail: 0x06329300
CTextPtrNode::CTextPtrNode() : CRDLNode()
{
    m_TextPtr = nullptr;
    m_TextLen = 0;
}

// Retail: 0x06325890
CTextPtrNode::CTextPtrNode(const CTextPtrNode& other) : CRDLNode(other)
{
    m_TextPtr = other.m_TextPtr;
    m_TextLen = other.m_TextLen;
}

// Retail: 0x06329320
CTextPtrNode::CTextPtrNode(const wchar_t* text, int len) : CRDLNode()
{
    // A negative len means wcslen(text).
    if (len < 0)
    {
        len = (int)wcslen(text);
    }
    m_TextPtr = text;
    m_TextLen = len;
}

// Retail: 0x06329350
void CTextPtrNode::SetText(const wchar_t* text, int len)
{
    if (len < 0)
    {
        len = (int)wcslen(text);
    }
    m_TextPtr = text;
    m_TextLen = len;
}

// Retail: 0x062d1ad0
const wchar_t* CTextPtrNode::GetText() const
{
    return m_TextPtr;
}

// Retail: 0x062a66a0
int CTextPtrNode::GetTextLength() const
{
    return m_TextLen;
}

// Retail: 0x06329470
CRDLNode* CTextPtrNode::Clone() const
{
    // The (text, len) constructor rather than the copy constructor: a negative length is
    // replaced by wcslen.
    return new (std::nothrow) CTextPtrNode(m_TextPtr, m_TextLen);
}

// Retail: 0x06329390
void CTextPtrNode::Execute(CTextRenderContext& ctx, bool draw)
{
    ctx.ExecuteText(m_TextPtr, draw, m_TextLen);
}

// Retail: 0x063293b0
void CTextPtrNode::GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const
{
    ctx.GetTextVisualSize(m_TextPtr, size, m_TextLen);
}

// Retail: 0x063293d0
void CTextPtrNode::GetElementSize(int& outSize) const
{
    outSize = m_TextLen;
}

// Retail: 0x063293e0
void CTextPtrNode::GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const
{
    // No null test of m_TextPtr.
    int count = 0;
    GetElementSize(count);
    if (index >= 0 && index < count)
    {
        VisualSize size;
        ctx.GetTextVisualSize(m_TextPtr, size, index);
        outPos = size.Width;
    }
    else
    {
        outPos = 0;
    }
}

// Retail: 0x06329440
bool CTextPtrNode::SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                               CRDLNode*& outLeft, CRDLNode*& outRight) const
{
    return SplitTextAtSize(m_TextPtr, m_TextLen, ctx, maxSize, splitFlags,
                           outLeft, outRight);
}

// --- CAttribStackNode ---

// The operation starts as 3, which Execute ignores.
// Retail: 0x063294b0
CAttribStackNode::CAttribStackNode() : CRDLNode() { m_Operation = OP_NONE; }

// No validation.
// Retail: 0x063294c0
CAttribStackNode::CAttribStackNode(Op op) : CRDLNode() { m_Operation = op; }

CAttribStackNode::CAttribStackNode(const CAttribStackNode& other) : CRDLNode(other)
{
    m_Operation = other.m_Operation;
}

// Retail: 0x06325980
CAttribStackNode& CAttribStackNode::operator=(const CAttribStackNode& other)
{
    // No self test.
    m_Operation = other.m_Operation;
    return *this;
}

// Retail: 0x062d1ad0
CAttribStackNode::Op CAttribStackNode::GetOperation()
{
    return m_Operation;
}

// Retail: 0x06309b30
void CAttribStackNode::SetOperation(Op op)
{
    m_Operation = op;
}

// Retail: 0x063295b0
CRDLNode* CAttribStackNode::Clone() const { return new (std::nothrow) CAttribStackNode(*this); }

// Retail: 0x063294e0
void CAttribStackNode::Execute(CTextRenderContext& ctx, bool)
{
    // Each case is the matching CTextRenderContext call inlined.
    switch (m_Operation)
    {
    case CAttribStackNode::OP_PUSH:
        ctx.PushDefaultAttributes();
        break;
    case CAttribStackNode::OP_POP:
        ctx.PopDefaultAttributes();
        break;
    case CAttribStackNode::OP_CLEAR:
        ctx.ClearDefaultAttributes();
        break;
    default:
        break;
    }
}

// Retail: 0x06329af0
void CAttribStackNode::GetVisualSize(const CTextRenderContext&, VisualSize& size) const
{
    size.Width = 0; size.Height = 0; size.Ascent = 0; size.Descent = 0;
}
// Retail: 0x06328620
void CAttribStackNode::GetElementSize(int& outSize) const { outSize = 0; }
// Retail: 0x063299b0
void CAttribStackNode::GetElementPos(int, CTextRenderContext&, int& outPos) const { outPos = 0; }
bool CAttribStackNode::SplitAtSize(const CTextRenderContext&, int, unsigned int, CRDLNode*& l, CRDLNode*& r) const
{
    l = nullptr; r = nullptr; return false;
}

// --- CImageNode ---

CImageNode::CImageNode() : CRDLNode() { m_Img = nullptr; }
CImageNode::CImageNode(const CImageNode& other) : CRDLNode(other) { m_Img = other.m_Img; }

// Retail: 0x063295f0
CImageNode::CImageNode(CTextRenderContext::CTextImage const* inImg) : CRDLNode() { m_Img = inImg; }

// m_Img is non-owning: cleared, not deleted.
// Retail: 0x06329610
CImageNode::~CImageNode()
{
    m_Img = nullptr;
}

// Retail: 0x06325980
CImageNode& CImageNode::operator=(const CImageNode& other)
{
    // No self test.
    m_Img = other.m_Img;
    return *this;
}

// Retail: 0x063296c0
CRDLNode* CImageNode::Clone() const { return new (std::nothrow) CImageNode(*this); }

// Retail: 0x06329620
void CImageNode::Execute(CTextRenderContext& ctx, bool draw)
{
    // No null check of m_Img.
    ctx.ExecuteImage(m_Img, draw);
}

// Retail: 0x062d1ad0
CTextRenderContext::CTextImage const* CImageNode::GetImage() { return m_Img; }
// Retail: 0x06309b30
void CImageNode::SetImage(CTextRenderContext::CTextImage const* inImg) { m_Img = inImg; }

// Retail: 0x06329640
void CImageNode::GetVisualSize(const CTextRenderContext&, VisualSize& size) const
{
    // Both axes are scaled by the one image scale (g_RichTextImageScale).
    if (m_Img == nullptr)
    {
        size.Height = 0;
        size.Width = 0;
        size.Ascent = 0;
        size.Descent = 0;
        return;
    }
    size.Width = (int)((double)g_RichTextImageScale * (double)m_Img->Width);
    const int scaledHeight = (int)((double)g_RichTextImageScale * (double)m_Img->Height);
    size.Descent = 0;
    size.Ascent = scaledHeight;
    size.Height = scaledHeight;
}

// Retail: 0x063296a0
void CImageNode::GetElementSize(int& outSize) const
{
    outSize = (m_Img != nullptr) ? 1 : 0;
}

void CImageNode::GetElementPos(int, CTextRenderContext&, int& outPos) const { outPos = 0; }
bool CImageNode::SplitAtSize(const CTextRenderContext&, int, unsigned int, CRDLNode*& l, CRDLNode*& r) const
{
    l = nullptr; r = nullptr; return false;
}

// --- CPositionNode ---

// Retail: 0x063296f0
CPositionNode::CPositionNode() : CRDLNode()
{
    m_RelH = false; m_RelV = false; m_PosV = 0.0f; m_PosH = 0.0f;
}

CPositionNode::CPositionNode(const CPositionNode& other) : CRDLNode(other)
{
    m_RelH = other.m_RelH;
    m_RelV = other.m_RelV;
    m_PosV = other.m_PosV;
    m_PosH = other.m_PosH;
}

// Retail: 0x06325a20
CPositionNode& CPositionNode::operator=(const CPositionNode& other)
{
    // No self test.
    m_RelH = other.m_RelH;
    m_RelV = other.m_RelV;
    m_PosV = other.m_PosV;
    m_PosH = other.m_PosH;
    return *this;
}

// Retail: 0x06329720
void CPositionNode::SetPos(float h, float v)
{
    m_PosH = h;
    m_PosV = v;
}

// Retail: 0x06329740
bool CPositionNode::IsRelH() { return m_RelH; }
// Retail: 0x06329750
bool CPositionNode::IsRelV() { return m_RelV; }
// Retail: 0x06261db0
float CPositionNode::GetPosH() { return m_PosH; }
// Retail: 0x06261da0
float CPositionNode::GetPosV() { return m_PosV; }
// Retail: 0x06332f40
void CPositionNode::SetPosH(float h) { m_PosH = h; }
// Retail: 0x0631d940
void CPositionNode::SetPosV(float v) { m_PosV = v; }
// Retail: 0x06329760
void CPositionNode::SetRelH(bool rel) { m_RelH = rel; }
// Retail: 0x06329770
void CPositionNode::SetRelV(bool rel) { m_RelV = rel; }

// Retail: 0x06329830
CRDLNode* CPositionNode::Clone() const
{
    // The fields are copied unconditionally after the null-checked new: a failed allocation
    // writes through null, as in the original.
    CPositionNode* const newNode = new (std::nothrow) CPositionNode();
    newNode->m_RelH = m_RelH;
    newNode->m_RelV = m_RelV;
    newNode->m_PosH = m_PosH;
    newNode->m_PosV = m_PosV;
    return newNode;
}

// Retail: 0x06329780
void CPositionNode::Execute(CTextRenderContext& ctx, bool)
{
    // The sums are formed in double so an int32 context position is added without float
    // rounding, as the x87 stack does; V is stored first.
    double h = m_PosH;
    if (m_RelH)
        h += (double)ctx.GetPosH();
    double v = m_PosV;
    if (m_RelV)
        v += (double)ctx.GetPosV();
    ctx.SetPosV((int)v);
    ctx.SetPosH((int)h);
}

// Retail: 0x063297c0
void CPositionNode::GetVisualSize(const CTextRenderContext&, VisualSize& size) const
{
    size.Width = 0; size.Height = 0; size.Ascent = 0; size.Descent = 0;
    if (m_RelH)
    {
        size.Width = (int)m_PosH;
    }
    if (m_RelV)
    {
        size.Height = (int)m_PosV;
    }
}

void CPositionNode::GetElementSize(int& outSize) const { outSize = 0; }
void CPositionNode::GetElementPos(int, CTextRenderContext&, int& outPos) const { outPos = 0; }
bool CPositionNode::SplitAtSize(const CTextRenderContext&, int, unsigned int, CRDLNode*& l, CRDLNode*& r) const
{
    l = nullptr; r = nullptr; return false;
}

// --- CParagraphNode ---

CParagraphNode::CParagraphNode() : CRDLNode() {}
CParagraphNode::CParagraphNode(const CParagraphNode& other) : CRDLNode(other) {}

// Retail: 0x063298b0
CRDLNode* CParagraphNode::Clone() const { return new (std::nothrow) CParagraphNode(*this); }

// Retail: 0x0628f050
void CParagraphNode::Execute(CTextRenderContext&, bool)
{
    // Does nothing.
}

// Retail: 0x06329880
void CParagraphNode::GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const
{
    // A line break measures as an empty run one text line tall.
    size.Width = 0;
    size.Height = ctx.GetCellHeight();
    ctx.GetFontMetrics(size.Ascent, size.Descent);
}

void CParagraphNode::GetElementSize(int& outSize) const { outSize = 0; }
void CParagraphNode::GetElementPos(int, CTextRenderContext&, int& outPos) const { outPos = 0; }
bool CParagraphNode::SplitAtSize(const CTextRenderContext&, int, unsigned int, CRDLNode*& l, CRDLNode*& r) const
{
    l = nullptr; r = nullptr; return false;
}

// --- CJustifyNode ---

// The default argument (TEXT_JUSTIFY_LEFT) is the original's own: its exported default
// constructor closure passes 0.
// Retail: 0x063298d0
CJustifyNode::CJustifyNode(TextJustify mode) : CRDLNode()
{
    m_JustifyMode = mode;
}
CJustifyNode::CJustifyNode(const CJustifyNode& other) : CRDLNode(other)
{
    m_JustifyMode = other.m_JustifyMode;
}

// Retail: 0x06325980
CJustifyNode& CJustifyNode::operator=(const CJustifyNode& other)
{
    // No self test.
    m_JustifyMode = other.m_JustifyMode;
    return *this;
}

// Retail: 0x062d1ad0
TextJustify CJustifyNode::GetJustify()
{
    return m_JustifyMode;
}

// Retail: 0x06309b30
void CJustifyNode::SetJustify(TextJustify mode)
{
    m_JustifyMode = mode;
}

// Retail: 0x063298f0
CRDLNode* CJustifyNode::Clone() const { return new (std::nothrow) CJustifyNode(*this); }

// Retail: 0x0628f050
void CJustifyNode::Execute(CTextRenderContext&, bool)
{
    // Does nothing.
}

void CJustifyNode::GetVisualSize(const CTextRenderContext&, VisualSize& size) const
{
    size.Width = 0; size.Height = 0; size.Ascent = 0; size.Descent = 0;
}
void CJustifyNode::GetElementSize(int& outSize) const { outSize = 0; }
void CJustifyNode::GetElementPos(int, CTextRenderContext&, int& outPos) const { outPos = 0; }
bool CJustifyNode::SplitAtSize(const CTextRenderContext&, int, unsigned int, CRDLNode*& l, CRDLNode*& r) const
{
    l = nullptr; r = nullptr; return false;
}

// --- CClipNode ---

CClipNode::CClipNode() : CRDLNode()
{
    m_ClipRect.left = 0; m_ClipRect.top = 0; m_ClipRect.right = 0; m_ClipRect.bottom = 0;
}

// Retail: 0x06329940
CClipNode::CClipNode(tagRECT const& rect) : CRDLNode()
{
    m_ClipRect.left = rect.left;
    m_ClipRect.top = rect.top;
    m_ClipRect.right = rect.right;
    m_ClipRect.bottom = rect.bottom;
}

CClipNode::CClipNode(const CClipNode& other) : CRDLNode(other)
{
    m_ClipRect.left = other.m_ClipRect.left;
    m_ClipRect.top = other.m_ClipRect.top;
    m_ClipRect.right = other.m_ClipRect.right;
    m_ClipRect.bottom = other.m_ClipRect.bottom;
}

// Retail: 0x06325b40
CClipNode& CClipNode::operator=(const CClipNode& other)
{
    // No self test.
    m_ClipRect.left = other.m_ClipRect.left;
    m_ClipRect.top = other.m_ClipRect.top;
    m_ClipRect.right = other.m_ClipRect.right;
    m_ClipRect.bottom = other.m_ClipRect.bottom;
    return *this;
}

// Retail: 0x06329970
void CClipNode::SetRect(tagRECT const& rect)
{
    m_ClipRect.left = rect.left;
    m_ClipRect.top = rect.top;
    m_ClipRect.right = rect.right;
    m_ClipRect.bottom = rect.bottom;
}

// Retail: 0x0632e7a0
const tagRECT& CClipNode::GetRect()
{
    return m_ClipRect;
}

// Retail: 0x063299c0
CRDLNode* CClipNode::Clone() const { return new (std::nothrow) CClipNode(*this); }

void CClipNode::Execute(CTextRenderContext& ctx, bool)
{
    RECT r;
    r.left = m_ClipRect.left; r.top = m_ClipRect.top; r.right = m_ClipRect.right; r.bottom = m_ClipRect.bottom;
    ctx.SetClipRect(r);
}

void CClipNode::GetVisualSize(const CTextRenderContext&, VisualSize& size) const
{
    size.Width = 0; size.Height = 0; size.Ascent = 0; size.Descent = 0;
}
void CClipNode::GetElementSize(int& outSize) const { outSize = 0; }
void CClipNode::GetElementPos(int, CTextRenderContext&, int& outPos) const { outPos = 0; }
bool CClipNode::SplitAtSize(const CTextRenderContext&, int, unsigned int, CRDLNode*& l, CRDLNode*& r) const
{
    l = nullptr; r = nullptr; return false;
}

// --- CStyleNode ---

CStyleNode::CStyleNode() : CRDLNode() { m_StyleID = 0; }

// Only the 16-bit id is written.
// Retail: 0x06329a10
CStyleNode::CStyleNode(unsigned short id) : CRDLNode()
{
    m_StyleID = id;
}
CStyleNode::CStyleNode(const CStyleNode& other) : CRDLNode(other)
{
    m_StyleID = other.m_StyleID;
}

// Retail: 0x06325b90
CStyleNode& CStyleNode::operator=(const CStyleNode& other)
{
    // No self test.
    m_StyleID = other.m_StyleID;
    return *this;
}

// Non-const in the original.
// Retail: 0x06329a30
unsigned short CStyleNode::GetStyleID() { return m_StyleID; }
// Retail: 0x06329a40
void CStyleNode::SetStyleID(unsigned short id) { m_StyleID = id; }

// Retail: 0x06329b10
CRDLNode* CStyleNode::Clone() const { return new (std::nothrow) CStyleNode(*this); }

// Retail: 0x06329a50
void CStyleNode::Execute(CTextRenderContext& ctx, bool draw)
{
    StyleCollection::GetStyle(m_StyleID).Execute(ctx, draw);
}

void CStyleNode::GetVisualSize(const CTextRenderContext&, VisualSize& size) const
{
    size.Width = 0; size.Height = 0; size.Ascent = 0; size.Descent = 0;
}
void CStyleNode::GetElementSize(int& outSize) const { outSize = 0; }
void CStyleNode::GetElementPos(int, CTextRenderContext&, int& outPos) const { outPos = 0; }
bool CStyleNode::SplitAtSize(const CTextRenderContext&, int, unsigned int, CRDLNode*& l, CRDLNode*& r) const
{
    l = nullptr; r = nullptr; return false;
}

// --- CRDLRefNode ---

// Retail: 0x06325df0
CRDLRefNode::CRDLRefNode(RenderDisplayList& ref) : CRDLNode(), m_List(ref)
{
}

// Copies the reference (the same list, not a copy of it).
// Retail: 0x06325e10
CRDLRefNode::CRDLRefNode(const CRDLRefNode& other) : CRDLNode(other), m_List(other.m_List)
{
}

// Retail: 0x062d1ad0
const RenderDisplayList& CRDLRefNode::GetList()
{
    return m_List;
}

// Retail: 0x06329b70
void CRDLRefNode::Update(float dt)
{
    // No null tests.
    RdlListNode* const sentinel = m_List.GetNodeList();
    for (RdlListNode* cur = sentinel->Next; cur != sentinel; cur = cur->Next)
    {
        cur->Node->Update(dt);
    }
}

// Retail: 0x06329c40
CRDLNode* CRDLRefNode::Clone() const { return new (std::nothrow) CRDLRefNode(*this); }

// Retail: 0x06329b40
void CRDLRefNode::Execute(CTextRenderContext& ctx, bool draw)
{
    // The referenced list's Execute inlined.
    m_List.Execute(ctx, draw);
}

// Retail: 0x0628f050
void CRDLRefNode::GetVisualSize(const CTextRenderContext&, VisualSize&) const
{
    // size is left exactly as the caller had it.
}

// Retail: 0x06329ba0
void CRDLRefNode::GetElementSize(int& outSize) const
{
    // The referenced list's GetElementCount inlined.
    RdlListNode* const sentinel = m_List.GetNodeList();
    int accum = 0;
    for (RdlListNode* cur = sentinel->Next; cur != sentinel; cur = cur->Next)
    {
        int nodeSize = 0;
        cur->Node->GetElementSize(nodeSize);
        accum += nodeSize;
    }
    outSize = accum;
}

// Retail: 0x06329bf0
void CRDLRefNode::GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const
{
    // The original leaves the three floats uninitialised; here they start at zero.
    float outH = 0.0f;
    float outV = 0.0f;
    float outDepth = 0.0f;
    if (m_List.GetElementPos(ctx, index, outH, outV, outDepth))
    {
        outPos = (int)outH;
    }
    else
    {
        outPos = 0;
    }
}
bool CRDLRefNode::SplitAtSize(const CTextRenderContext&, int, unsigned int, CRDLNode*& l, CRDLNode*& r) const
{
    l = nullptr; r = nullptr; return false;
}
