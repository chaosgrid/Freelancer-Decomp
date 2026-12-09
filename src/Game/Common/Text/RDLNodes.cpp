// RDLNode and its twelve node classes (NullNode through RDLRefNode): the elements of a rich text
// display list.
//
// Each node type implements its own sizing, drawing and serialisation; Update is empty for all
// but RDLRefNode. The list is in RenderDisplayList.cpp.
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

// The 24 node-type queries. Every base body is the ICF-folded `return 0` at 0x06325390
// (ordinals 917-940); each subclass overrides its own pair with 0x06261260 (return this).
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

// Update(float): pure in RDLNode; every node but RDLRefNode exports the ICF-folded empty body
// at 0x062ed730.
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

// --- NullNode ---

CNullNode::CNullNode() : CRDLNode() {}
CNullNode::CNullNode(const CNullNode& other) : CRDLNode(other) {}

// Every Clone() below is a VC6 new-expression: MSVCRT operator new returns null on failure and
// the constructor is skipped -- `new (std::nothrow)`.
CRDLNode* CNullNode::Clone() const
{
    // .text:06328630: operator new(4).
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

// --- TRANode ---

CTRANode::CTRANode() : CRDLNode()
{
    // RVA 0xC8650. Attrs starts as DAT_0640957c (DEFAULT_TEXT_ATTRIBS_PACKED), not 0. Unused08 is
    // left uninitialized by retail (never read anywhere); the port zeroes it.
    m_Attrs.Packed = DEFAULT_TEXT_ATTRIBS_PACKED;
    m_Unused08 = 0;
    m_Mask = 0;
    m_DefaultMask = 0;
}

CTRANode::CTRANode(const TextRenderAttributes& inAttrs, unsigned int inMask, unsigned int inDefaultMask)
    : CRDLNode()
{
    // RVA 0xC8670. Attrs is masked (NOT a straight copy); +0x08 is not written (the port
    // zeroes it).
    m_Mask = inMask;
    m_Attrs.Packed = inAttrs.Packed & inMask;
    m_DefaultMask = inDefaultMask;
    m_Unused08 = 0;
}

CTRANode::CTRANode(const CTRANode& other) : CRDLNode(other)
{
    // .text:06325490: +0x08 is not copied (the port zeroes it).
    m_Attrs = other.m_Attrs;
    m_Unused08 = 0;
    m_Mask = other.m_Mask;
    m_DefaultMask = other.m_DefaultMask;
}

CTRANode& CTRANode::operator=(const CTRANode& other)
{
    // .text:063254c0: +0x08 is not copied; no self test.
    m_Attrs = other.m_Attrs;
    m_Mask = other.m_Mask;
    m_DefaultMask = other.m_DefaultMask;
    return *this;
}

void CTRANode::SetAttributes(const TextRenderAttributes& inAttrs, unsigned int inMask)
{
    // RVA 0xC86A0. Attrs is masked, as in the 3-arg constructor.
    m_Mask = inMask;
    m_Attrs.Packed = inAttrs.Packed & inMask;
}

// Retail accessors (ICF-folded one-liners): +0x04 attributes, +0x0C mask, +0x10 default mask.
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

CRDLNode* CTRANode::Clone() const
{
    // .text:06328710: the 3-argument constructor inlined, not a field copy -- the clone's
    // attributes are re-masked.
    return new (std::nothrow) CTRANode(m_Attrs, m_Mask, m_DefaultMask);
}

void CTRANode::Execute(CTextRenderContext& ctx, bool)
{
    // RVA 0xC86C0. m_DefaultMask selects the bits inherited from the context's default
    // attributes (the attribute-stack top, or m_DefaultAttrs); Mask selects the bits this node
    // applies at all; bits outside Mask are left untouched in the context.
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

// RVA 0xC9810 -- ICF-folded with all non-text node SplitAtSize implementations.
bool CTRANode::SplitAtSize(const CTextRenderContext&, int, unsigned int, CRDLNode*& outLeft, CRDLNode*& outRight) const
{
    outLeft = nullptr;
    outRight = nullptr;
    return false;
}

// --- TextNode ---
//
// Retail keeps one VC6 basic_string<unsigned short> at +0x04; the port holds a std::wstring.
// The MSVCP60 string calls in the listings are that string's own inlined members.

// Retail: 0x06328750
CTextNode::CTextNode() : CRDLNode()
{
}

// Retail: 0x06325540
CTextNode::CTextNode(const CTextNode& other) : CRDLNode(other), m_Text(other.m_Text)
{
}

CTextNode::CTextNode(const std::wstring& inText, int len) : CRDLNode()
{
    // .text:06328770. The count is clamped to InText.size().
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

void CTextNode::SetText(const std::wstring& inText, int len)
{
    // .text:06328a40. The count is clamped to InText.size().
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

void CTextNode::AppendText(const wchar_t* inText, int len)
{
    // .text:06328c60. Len is taken as unsigned: a negative Len fails the length check (_Xlen)
    // the same way std::wstring::append throws length_error.
    m_Text.append(inText, (std::wstring::size_type)len);
}

void CTextNode::AppendText(const std::wstring& inText, int len)
{
    // .text:06328d30. The count is min(InText.size(), unsigned Len).
    m_Text.append(inText, 0, (std::wstring::size_type)len);
}

// Retail: 0x0632e7a0
const std::wstring& CTextNode::GetText() const
{
    return m_Text;
}

CRDLNode* CTextNode::Clone() const
{
    // .text:06329130: operator new(0x14).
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

void CTextNode::GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const
{
    // .text:06328e80. The bound comes from the virtual GetElementSize.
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
    // FUN_06328f20 (cdecl), shared by TextNode::SplitAtSize and TextPtrNode::SplitAtSize. Unless
    // SplitFlags bit 0 is set, the fit count is moved back to just after the last whitespace (the
    // left part keeps it); a run without whitespace fails the split rather than cutting the word.
    // The only known caller (LayoutRichText, 0x06326cad) passes 0; other flag bits are not read.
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

bool CTextNode::SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                            CRDLNode*& outLeft, CRDLNode*& outRight) const
{
    // RVA 0xC8EE0: forwards to FUN_06328f20.
    return SplitTextAtSize(m_Text.c_str(), (int)m_Text.size(),
                           ctx, maxSize, splitFlags, outLeft, outRight);
}

// --- TextPtrNode ---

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

CTextPtrNode::CTextPtrNode(const wchar_t* text, int len) : CRDLNode()
{
    // RVA 0xC9320. A negative Len means wcslen(Text).
    if (len < 0)
    {
        len = (int)wcslen(text);
    }
    m_TextPtr = text;
    m_TextLen = len;
}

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

CRDLNode* CTextPtrNode::Clone() const
{
    // .text:06329470: the (Text, Len) constructor inlined, not the copy constructor -- a
    // negative length is replaced by wcslen.
    return new (std::nothrow) CTextPtrNode(m_TextPtr, m_TextLen);
}

void CTextPtrNode::Execute(CTextRenderContext& ctx, bool draw)
{
    ctx.ExecuteText(m_TextPtr, draw, m_TextLen);
}

void CTextPtrNode::GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const
{
    ctx.GetTextVisualSize(m_TextPtr, size, m_TextLen);
}

void CTextPtrNode::GetElementSize(int& outSize) const
{
    outSize = m_TextLen;
}

void CTextPtrNode::GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const
{
    // .text:063293e0. No null test of m_TextPtr.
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

bool CTextPtrNode::SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                               CRDLNode*& outLeft, CRDLNode*& outRight) const
{
    // .text:06329440: forwards to FUN_06328f20.
    return SplitTextAtSize(m_TextPtr, m_TextLen, ctx, maxSize, splitFlags,
                           outLeft, outRight);
}

// --- AttribStackNode ---

// RVA 0xc94b0: retail default-constructs the operation to 3 (no-op), not 0.
CAttribStackNode::CAttribStackNode() : CRDLNode() { m_Operation = (Op)3; }

// RVA 0xc94c0: no validation.
CAttribStackNode::CAttribStackNode(Op op) : CRDLNode() { m_Operation = op; }

CAttribStackNode::CAttribStackNode(const CAttribStackNode& other) : CRDLNode(other)
{
    m_Operation = other.m_Operation;
}

CAttribStackNode& CAttribStackNode::operator=(const CAttribStackNode& other)
{
    // .text:06325980: no self test.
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

void CAttribStackNode::Execute(CTextRenderContext& ctx, bool)
{
    // .text:063294e0: each case is the matching TextRenderContext call inlined.
    switch ((int)m_Operation)
    {
    case CAttribStackNode::OP_PUSH:
        ctx.PushDefaultAttributes();
        break;
    case CAttribStackNode::OP_POP:
        ctx.PopDefaultAttributes();
        break;
    case 2:
        ctx.ClearDefaultAttributes();
        break;
    default:
        break;
    }
}

void CAttribStackNode::GetVisualSize(const CTextRenderContext&, VisualSize& size) const
{
    size.Width = 0; size.Height = 0; size.Ascent = 0; size.Descent = 0;
}
void CAttribStackNode::GetElementSize(int& outSize) const { outSize = 0; }
void CAttribStackNode::GetElementPos(int, CTextRenderContext&, int& outPos) const { outPos = 0; }
bool CAttribStackNode::SplitAtSize(const CTextRenderContext&, int, unsigned int, CRDLNode*& l, CRDLNode*& r) const
{
    l = nullptr; r = nullptr; return false;
}

// --- ImageNode ---

CImageNode::CImageNode() : CRDLNode() { m_Img = nullptr; }
CImageNode::CImageNode(const CImageNode& other) : CRDLNode(other) { m_Img = other.m_Img; }

CImageNode::CImageNode(CTextRenderContext::CTextImage const* inImg) : CRDLNode() { m_Img = inImg; }

// RVA 0xc9610. Img is non-owning: cleared, not deleted.
CImageNode::~CImageNode()
{
    m_Img = nullptr;
}

CImageNode& CImageNode::operator=(const CImageNode& other)
{
    // .text:06325980 (ICF-shared with AttribStackNode/JustifyNode::operator=), no self test.
    m_Img = other.m_Img;
    return *this;
}

// Retail: 0x063296c0
CRDLNode* CImageNode::Clone() const { return new (std::nothrow) CImageNode(*this); }

void CImageNode::Execute(CTextRenderContext& ctx, bool draw)
{
    // .text:06329620. No null check of Img.
    ctx.ExecuteImage(m_Img, draw);
}

// Retail: 0x062d1ad0
CTextRenderContext::CTextImage const* CImageNode::GetImage() { return m_Img; }
// Retail: 0x06309b30
void CImageNode::SetImage(CTextRenderContext::CTextImage const* inImg) { m_Img = inImg; }

void CImageNode::GetVisualSize(const CTextRenderContext&, VisualSize& size) const
{
    // .text:06329640. Both axes are scaled by the one image scale (DAT_063ed66c).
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

void CImageNode::GetElementSize(int& outSize) const
{
    outSize = (m_Img != nullptr) ? 1 : 0;
}

void CImageNode::GetElementPos(int, CTextRenderContext&, int& outPos) const { outPos = 0; }
bool CImageNode::SplitAtSize(const CTextRenderContext&, int, unsigned int, CRDLNode*& l, CRDLNode*& r) const
{
    l = nullptr; r = nullptr; return false;
}

// --- PositionNode ---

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

CPositionNode& CPositionNode::operator=(const CPositionNode& other)
{
    // .text:06325a20: no self test.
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
void CPositionNode::SetRelH(bool rel) { m_RelH = rel; }
void CPositionNode::SetRelV(bool rel) { m_RelV = rel; }

CRDLNode* CPositionNode::Clone() const
{
    // .text:06329830: the fields are copied UNCONDITIONALLY after the null-checked new -- a
    // failed allocation writes through null (deterministic fault, reproduced).
    CPositionNode* const newNode = new (std::nothrow) CPositionNode();
    newNode->m_RelH = m_RelH;
    newNode->m_RelV = m_RelV;
    newNode->m_PosH = m_PosH;
    newNode->m_PosV = m_PosV;
    return newNode;
}

void CPositionNode::Execute(CTextRenderContext& ctx, bool)
{
    // RVA 0xC9780. The sums are formed in double so an int32 context position is added
    // without float rounding, as the x87 stack does; V is stored first (Ctx+0x2c, then +0x30).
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

// --- ParagraphNode ---

CParagraphNode::CParagraphNode() : CRDLNode() {}
CParagraphNode::CParagraphNode(const CParagraphNode& other) : CRDLNode(other) {}

// Retail: 0x063298b0
CRDLNode* CParagraphNode::Clone() const { return new (std::nothrow) CParagraphNode(*this); }

void CParagraphNode::Execute(CTextRenderContext&, bool)
{
    // The ICF-shared empty body at 0x0628f050 (vftable .rdata:063a4298).
}

void CParagraphNode::GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const
{
    // .text:06329880: a line break measures as an empty run one text line tall.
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

// --- JustifyNode ---

// RVA 0xC98D0. The default argument (TEXT_JUSTIFY_LEFT, 0) is retail's own: its exported
// `default constructor closure' 0x06325af0 passes 0.
CJustifyNode::CJustifyNode(TextJustify mode) : CRDLNode()
{
    m_JustifyMode = mode;
}
CJustifyNode::CJustifyNode(const CJustifyNode& other) : CRDLNode(other)
{
    m_JustifyMode = other.m_JustifyMode;
}

CJustifyNode& CJustifyNode::operator=(const CJustifyNode& other)
{
    // .text:06325980 (ICF-shared with AttribStackNode/ImageNode::operator=), no self test.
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

void CJustifyNode::Execute(CTextRenderContext&, bool)
{
    // RVA 0xC98C0 (ICF-folded to 0x2F050): no-op in retail.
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

// --- ClipNode ---

CClipNode::CClipNode() : CRDLNode()
{
    m_ClipRect.left = 0; m_ClipRect.top = 0; m_ClipRect.right = 0; m_ClipRect.bottom = 0;
}

// RVA 0xC9940: the RECT is stored at +0x04..+0x10.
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

CClipNode& CClipNode::operator=(const CClipNode& other)
{
    // .text:06325b40: no self test.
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

// --- StyleNode ---

CStyleNode::CStyleNode() : CRDLNode() { m_StyleID = 0; }

// RVA 0xC9A10: only the WORD at +0x04 is written.
CStyleNode::CStyleNode(unsigned short id) : CRDLNode()
{
    m_StyleID = id;
}
CStyleNode::CStyleNode(const CStyleNode& other) : CRDLNode(other)
{
    m_StyleID = other.m_StyleID;
}

CStyleNode& CStyleNode::operator=(const CStyleNode& other)
{
    // .text:06325b90: no self test.
    m_StyleID = other.m_StyleID;
    return *this;
}

// Non-const in retail (QAE).
// Retail: 0x06329a30
unsigned short CStyleNode::GetStyleID() { return m_StyleID; }
void CStyleNode::SetStyleID(unsigned short id) { m_StyleID = id; }

// Retail: 0x06329b10
CRDLNode* CStyleNode::Clone() const { return new (std::nothrow) CStyleNode(*this); }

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

// --- RDLRefNode ---

// Retail: 0x06325df0
CRDLRefNode::CRDLRefNode(RenderDisplayList& ref) : CRDLNode(), m_List(ref)
{
}

// Copies the +0x04 reference (the same list, not a copy of it).
// Retail: 0x06325e10
CRDLRefNode::CRDLRefNode(const CRDLRefNode& other) : CRDLNode(other), m_List(other.m_List)
{
}

// Retail: 0x062d1ad0
const RenderDisplayList& CRDLRefNode::GetList()
{
    return m_List;
}

void CRDLRefNode::Update(float dt)
{
    // .text:06329b70. No null tests.
    RdlListNode* const sentinel = m_List.GetNodeList();
    for (RdlListNode* cur = sentinel->Next; cur != sentinel; cur = cur->Next)
    {
        cur->Node->Update(dt);
    }
}

// Retail: 0x06329c40
CRDLNode* CRDLRefNode::Clone() const { return new (std::nothrow) CRDLRefNode(*this); }

void CRDLRefNode::Execute(CTextRenderContext& ctx, bool draw)
{
    // .text:06329b40: the referenced list's execute inlined.
    m_List.Execute(ctx, draw);
}

void CRDLRefNode::GetVisualSize(const CTextRenderContext&, VisualSize&) const
{
    // The ICF-shared empty body at 0x0628f050 (vftable .rdata:063a44c0): Size is left exactly
    // as the caller had it.
}

void CRDLRefNode::GetElementSize(int& outSize) const
{
    // .text:06329ba0: the referenced list's get_element_count inlined.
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

void CRDLRefNode::GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const
{
    // .text:06329bf0. The three floats are uninitialised stack scratch in retail; the port
    // zero-initialises them.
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
