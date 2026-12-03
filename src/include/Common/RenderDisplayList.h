// The render display list: the RDL node classes, RenderDisplayList, StyleCollection and the
// binary and XML readers and writers.
//
// Retail: Common.dll, Common\RichDisplayList.cpp.

#pragma once

#include "Common/TextRenderContext.h"

#include <windows.h> // RECT, WORD
#include <list>
#include <map>
#include <string>

// ============================================================================
// RDLNode hierarchy — Render Display List nodes.
// Base class RDLNode has vtable + minimal data.
// All derived nodes share the same base vtable initially, then overwrite.
// ============================================================================

class CNullNode;
class CTRANode;
class CTextNode;
class CTextPtrNode;
class CAttribStackNode;
class CImageNode;
class CPositionNode;
class CParagraphNode;
class CJustifyNode;
class CClipNode;
class CStyleNode;
class CRDLRefNode;

// Base node. Size 0x04 (vtable only).
class COMMON_API CRDLNode  // retail: RDLNode
{
public:
    virtual ~CRDLNode();

    CRDLNode();
    CRDLNode(const CRDLNode& other);

    // Virtual interface (slots from vtable analysis)
    virtual CRDLNode* Clone() const = 0;
    virtual void Execute(CTextRenderContext& ctx, bool draw) = 0;
    // Pure in RDLNode. Every concrete node exports its own override; all but RDLRefNode's
    // (0x06329b70, forwards to its referenced list) are the ICF-folded `RET 4` at 0x062ed730.
    virtual void Update(float dt) = 0;
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const = 0;
    virtual void GetElementSize(int& outSize) const = 0;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const = 0;
    // vtable +0x18. SplitFlags bit 0 set splits exactly at the last character that fits;
    // clear (the only value LayoutRichText passes) first scans back to a word boundary
    // (shared split helper FUN_06328f20). Other bits' meaning is unknown.
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const = 0;

    // Retail's node-type query: 24 virtual conversion operators, one non-const/const pair per
    // concrete node class (exported, ordinals 917-940). The base bodies are one ICF-folded
    // `return null` (0x06325390); each subclass overrides its own pair with the ICF-folded
    // `return this` (0x06261260). RDLNode's vtable (.rdata:063a3e54) is 32 slots: 8 ordinary
    // virtuals, then these 24 from +0x20, in the order declared (TextNode +0x20, TRANode +0x28,
    // ... AttribStackNode +0x78; the non-const operator is the even slot).
    virtual operator CTextNode*();
    virtual operator const CTextNode*() const;
    virtual operator CTRANode*();
    virtual operator const CTRANode*() const;
    virtual operator CPositionNode*();
    virtual operator const CPositionNode*() const;
    virtual operator CParagraphNode*();
    virtual operator const CParagraphNode*() const;
    virtual operator CJustifyNode*();
    virtual operator const CJustifyNode*() const;
    virtual operator CClipNode*();
    virtual operator const CClipNode*() const;
    virtual operator CStyleNode*();
    virtual operator const CStyleNode*() const;
    virtual operator CNullNode*();
    virtual operator const CNullNode*() const;
    virtual operator CRDLRefNode*();
    virtual operator const CRDLRefNode*() const;
    virtual operator CTextPtrNode*();
    virtual operator const CTextPtrNode*() const;
    virtual operator CImageNode*();
    virtual operator const CImageNode*() const;
    virtual operator CAttribStackNode*();
    virtual operator const CAttribStackNode*() const;

protected:
    // Note: MSVC implicitly adds vtable pointer at +0x00 (4 bytes).
    // RDLNode has no additional data members beyond the vtable.
};
static_assert(sizeof(CRDLNode) == 0x04, "RDLNode must be 0x04");

// NullNode — empty/no-op node. Size 0x04.
class COMMON_API CNullNode : public CRDLNode  // retail: NullNode
{
public:
    CNullNode();
    CNullNode(const CNullNode& other);

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override; // 0x062ed730 (ICF-folded empty `RET 4`)
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CNullNode*() override;
    virtual operator const CNullNode*() const override;
};
static_assert(sizeof(CNullNode) == 0x04, "CNullNode must be 0x04");

// TRANode — text render attributes node. Size 0x14.
class COMMON_API CTRANode : public CRDLNode  // retail: TRANode
{
public:
    CTRANode();
    CTRANode(const TextRenderAttributes& inAttrs, unsigned int inMask, unsigned int inDefaultMask);
    CTRANode(const CTRANode& other);

    CTRANode& operator=(const CTRANode& other);

    // retail: set_attributes
    void SetAttributes(const TextRenderAttributes& inAttrs, unsigned int inMask);

    // Retail accessors, all non-const (QAE), each ICF-folded:
    // retail: get_attributes
    const TextRenderAttributes& GetAttributes(); // 0x0632e7a0  LEA EAX,[ECX+0x4]
    unsigned int GetMask();                      // 0x0629fb90  MOV EAX,[ECX+0xC]; retail: get_mask
    void SetMask(unsigned int inMask);           // 0x06332f40  MOV [ECX+0xC],arg; retail: set_mask
    // retail: get_default_mask
    unsigned int GetDefaultMask();              // 0x06263a70  MOV EAX,[ECX+0x10]
    // retail: set_default_mask
    void SetDefaultMask(unsigned int inMask);   // 0x06332f50  MOV [ECX+0x10],arg

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override; // 0x062ed730 (ICF-folded empty `RET 4`)
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CTRANode*() override;
    virtual operator const CTRANode*() const override;
    friend class CBinaryRDLWriter; // write_buffer (0x0632a970) reads the fields directly

private:
    TextRenderAttributes m_Attrs; // +0x04
    unsigned int m_Unused08;      // +0x08  no ctor writes it and nothing reads it
                                //        (retail leaves garbage; the port zeroes it)
    unsigned int m_Mask;          // +0x0C
    unsigned int m_DefaultMask;   // +0x10
};
static_assert(sizeof(CTRANode) == 0x14, "CTRANode must be 0x14");

// TextNode — owns a wide string. Retail: vtable + one VC6 basic_string<unsigned short> at +0x04
// = 0x14 bytes. The port holds a std::wstring, so the size differs.
class COMMON_API CTextNode : public CRDLNode  // retail: TextNode
{
public:
    CTextNode();
    CTextNode(const CTextNode& other);
    // Len < 0 means "the whole string" in both constructors, set_text overloads and the
    // basic_string append_text; the pointer forms measure with wcslen.
    CTextNode(const std::wstring& inText, int len);   // 0x06328770
    CTextNode(const wchar_t* inText, int len);        // 0x063288e0
    ~CTextNode();

    CTextNode& operator=(const CTextNode& other);

    void SetText(const std::wstring& inText, int len);    // 0x06328a40; retail: set_text
    void SetText(const wchar_t* inText, int len);         // 0x06328ba0; retail: set_text
    void AppendText(const wchar_t* inText, int len);      // 0x06328c60; retail: append_text
    void AppendText(const std::wstring& inText, int len); // 0x06328d30; retail: append_text
    // 0x0632e7a0.
    const std::wstring& GetText() const;  // retail: get_text

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override; // 0x062ed730 (ICF-folded empty `RET 4`)
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CTextNode*() override;
    virtual operator const CTextNode*() const override;
    friend class CBinaryRDLWriter; // write_buffer (0x0632a970) reads the fields directly

private:
    std::wstring m_Text;          // +0x04
};

// TextPtrNode — references external text (no ownership). Size 0x0C.
class COMMON_API CTextPtrNode : public CRDLNode  // retail: TextPtrNode
{
public:
    CTextPtrNode();
    CTextPtrNode(const CTextPtrNode& other);
    CTextPtrNode(const wchar_t* text, int len);

    void SetText(const wchar_t* text, int len);  // retail: set_text
    // 0x062d1ad0 / 0x062a66a0; both const.
    const wchar_t* GetText() const;  // retail: get_text
    int GetTextLength() const;  // retail: get_text_length

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override; // 0x062ed730 (ICF-folded empty `RET 4`)
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CTextPtrNode*() override;
    virtual operator const CTextPtrNode*() const override;
    friend class CBinaryRDLWriter; // write_buffer (0x0632a970) reads the fields directly

private:
    // 0x0C bytes: Clone (.text:06329470) allocates operator new(0xc).
    const wchar_t* m_TextPtr;        // +0x04
    int m_TextLen;                   // +0x08  signed: the ctor tests it with JGE (06329334)
};
static_assert(sizeof(CTextPtrNode) == 0x0C, "CTextPtrNode must be 0x0C");

// AttribStackNode — pushes/pops attribute state. Size 0x08.
class COMMON_API CAttribStackNode : public CRDLNode  // retail: AttribStackNode
{
public:
    // Retail Execute() only special-cases 0 (push) and 1 (pop). The field also holds 2
    // (clear) and the default ctor's inert 3, which stay unnamed (hence the fixed int type).
    enum Op : int { OP_PUSH = 0, OP_POP = 1 };

    CAttribStackNode();
    explicit CAttribStackNode(Op op);
    CAttribStackNode(const CAttribStackNode& other);

    CAttribStackNode& operator=(const CAttribStackNode& other);

    // 0x062d1ad0 / 0x06309b30 (ICF-folded); non-const.
    Op GetOperation();  // retail: get_operation
    void SetOperation(Op op);  // retail: set_operation

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override; // 0x062ed730 (ICF-folded empty `RET 4`)
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CAttribStackNode*() override;
    virtual operator const CAttribStackNode*() const override;

private:
    Op m_Operation;               // +0x04
};
static_assert(sizeof(CAttribStackNode) == 0x08, "CAttribStackNode must be 0x08");

// ImageNode — displays an image. Size 0x08.
class COMMON_API CImageNode : public CRDLNode  // retail: ImageNode
{
public:
    CImageNode();
    CImageNode(const CImageNode& other);
    // 063295f0: the node holds a pointer to the image, not an id.
    explicit CImageNode(CTextRenderContext::CTextImage const* img);
    virtual ~CImageNode();

    CImageNode& operator=(const CImageNode& other);

    // retail: get_image
    CTextRenderContext::CTextImage const* GetImage();          // 0x062d1ad0  MOV EAX,[ECX+0x4]
    // retail: set_image
    void SetImage(CTextRenderContext::CTextImage const* inImg); // 0x06309b30  MOV [ECX+0x4],arg

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override; // 0x062ed730 (ICF-folded empty `RET 4`)
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CImageNode*() override;
    virtual operator const CImageNode*() const override;

private:
    CTextRenderContext::CTextImage const* m_Img;  // +0x04
};
static_assert(sizeof(CImageNode) == 0x08, "CImageNode must be 0x08");

// PositionNode — sets cursor position. Size 0x10.
class COMMON_API CPositionNode : public CRDLNode  // retail: PositionNode
{
public:
    CPositionNode();
    CPositionNode(const CPositionNode& other);

    CPositionNode& operator=(const CPositionNode& other);

    // .text:06329720: two floats, stored raw.
    void SetPos(float h, float v);  // retail: set_pos
    // Retail accessors, all non-const (QAE):
    float GetPosH();              // 0x06261db0  FLD [ECX+0xC]; retail: get_pos_h
    float GetPosV();              // 0x06261da0  FLD [ECX+0x8]; retail: get_pos_v
    void SetPosH(float h);        // 0x06332f40  MOV [ECX+0xC],arg; retail: set_pos_h
    void SetPosV(float v);        // 0x0631d940  MOV [ECX+0x8],arg; retail: set_pos_v
    bool IsRelH();                // 0x06329740  MOV AL,[ECX+0x4]; retail: is_rel_h
    bool IsRelV();                // 0x06329750  MOV AL,[ECX+0x5]; retail: is_rel_v
    void SetRelH(bool rel);  // retail: set_rel_h
    void SetRelV(bool rel);  // retail: set_rel_v

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override; // 0x062ed730 (ICF-folded empty `RET 4`)
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CPositionNode*() override;
    virtual operator const CPositionNode*() const override;
    friend class CBinaryRDLWriter; // write_buffer (0x0632a970) reads the fields directly
    friend class CBinaryRDLReader; // read_buffer (0x0632a560) writes the fields directly

private:
    // Retail layout (ctor .text:063296f0): two separate relative-flag bytes, then the
    // position as two floats, V before H.
    bool m_RelH;                 // +0x04
    bool m_RelV;                 // +0x05
    float m_PosV;                 // +0x08
    float m_PosH;                 // +0x0C
};
static_assert(sizeof(CPositionNode) == 0x10, "CPositionNode must be 0x10");

// ParagraphNode — paragraph break. Size 0x04.
class COMMON_API CParagraphNode : public CRDLNode  // retail: ParagraphNode
{
public:
    CParagraphNode();
    CParagraphNode(const CParagraphNode& other);

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override; // 0x062ed730 (ICF-folded empty `RET 4`)
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CParagraphNode*() override;
    virtual operator const CParagraphNode*() const override;
};
static_assert(sizeof(CParagraphNode) == 0x04, "CParagraphNode must be 0x04");

// JustifyNode — text justification. Size 0x08.
class COMMON_API CJustifyNode : public CRDLNode  // retail: JustifyNode
{
public:
    CJustifyNode(const CJustifyNode& other);
    // 063298d0. Retail has no default ctor; its exported default constructor closure
    // (06325af0: calls this with 0) is what a defaulted argument produces.
    explicit CJustifyNode(TextJustify mode = TEXT_JUSTIFY_LEFT);

    CJustifyNode& operator=(const CJustifyNode& other);

    // 0x062d1ad0 / 0x06309b30 (ICF-folded).
    TextJustify GetJustify();  // retail: get_justify
    void SetJustify(TextJustify mode);  // retail: set_justify

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override; // 0x062ed730 (ICF-folded empty `RET 4`)
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CJustifyNode*() override;
    virtual operator const CJustifyNode*() const override;

private:
    TextJustify m_JustifyMode;    // +0x04
};
static_assert(sizeof(CJustifyNode) == 0x08, "CJustifyNode must be 0x08");

// ClipNode — clipping rectangle. Size 0x14.
class COMMON_API CClipNode : public CRDLNode  // retail: ClipNode
{
public:
    CClipNode();
    CClipNode(const CClipNode& other);
    // 06329940 -- copies the four RECT members into +0x04..+0x10 in order.
    explicit CClipNode(tagRECT const& rect);

    CClipNode& operator=(const CClipNode& other);

    // 06329970 -- retail takes a single RECT reference, not four ints.
    void SetRect(tagRECT const& rect);  // retail: set_rect
    // 0x0632e7a0: a reference to the RECT at +0x04. Non-const.
    const tagRECT& GetRect();  // retail: get_rect

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override; // 0x062ed730 (ICF-folded empty `RET 4`)
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CClipNode*() override;
    virtual operator const CClipNode*() const override;

private:
    // One RECT (left/top/right/bottom at +0x04..+0x10): get_rect hands out its address.
    tagRECT m_ClipRect;           // +0x04
};
static_assert(sizeof(CClipNode) == 0x14, "CClipNode must be 0x14");

// StyleNode — references a style by ID. Size 0x08.
class COMMON_API CStyleNode : public CRDLNode  // retail: StyleNode
{
public:
    CStyleNode();
    CStyleNode(const CStyleNode& other);
    // 06329a10 -- stores the id as a WORD at +0x04.
    explicit CStyleNode(unsigned short id);

    CStyleNode& operator=(const CStyleNode& other);

    // 0x06329a30; non-const.
    unsigned short GetStyleID();  // retail: get_style_id
    void SetStyleID(unsigned short id);  // retail: set_style_id

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override; // 0x062ed730 (ICF-folded empty `RET 4`)
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CStyleNode*() override;
    virtual operator const CStyleNode*() const override;

private:
    unsigned short m_StyleID;     // +0x04
};
static_assert(sizeof(CStyleNode) == 0x08, "CStyleNode must be 0x08");

// RDLRefNode — references another RenderDisplayList. Size 0x08.
class COMMON_API CRDLRefNode : public CRDLNode  // retail: RDLRefNode
{
public:
    CRDLRefNode(RenderDisplayList& ref);
    CRDLRefNode(const CRDLRefNode& other);

    // 0x062d1ad0. The +0x04 member is a reference, which also deletes the implicit copy
    // assignment -- retail exports no operator= either.
    const RenderDisplayList& GetList();  // retail: get_list

    virtual void Update(float dt) override;

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CRDLRefNode*() override;
    virtual operator const CRDLRefNode*() const override;
    friend class CBinaryRDLWriter; // write_buffer (0x0632a970) reads the fields directly

private:
    RenderDisplayList& m_List;    // +0x04
};
static_assert(sizeof(CRDLRefNode) == 0x08, "CRDLRefNode must be 0x08");

// ============================================================================
// RenderDisplayList — ordered list of RDLNode pointers. Size 0x0C.
// Linked list at +0x04 (each node 0xC: {prev*, next*, RDLNode*}).
// ============================================================================
// One cell of RenderDisplayList's node list (VC6 std::list<RDLNode*>::_Node, 0x0C bytes). The
// sentinel is a cell too; its Node is never read.
struct RdlListNode
{
    RdlListNode* next;         // +0x00
    RdlListNode* prev;         // +0x04
    CRDLNode* node;              // +0x08
};
static_assert(sizeof(RdlListNode) == 0x0C, "FRdlListNode must be 0x0C");

class COMMON_API RenderDisplayList
{
public:
    RenderDisplayList();
    RenderDisplayList(const RenderDisplayList& other);
    ~RenderDisplayList();

    RenderDisplayList& operator=(const RenderDisplayList& other);

    void Execute(CTextRenderContext& ctx, bool draw);  // retail: execute
    void Update(float dt);  // retail: update
    // retail: get_dimensions
    void GetDimensions(CTextRenderContext& ctx, float& outWidth, float& outHeight, float& outDepth);
    int GetElementCount() const;  // retail: get_element_count
    // retail: get_element_pos
    bool GetElementPos(CTextRenderContext& ctx, int index, float& outH, float& outV, float& outDepth);
    // 0x062a8920, an empty body in retail.
    void Optimize();  // retail: optimize

    // Data members accessible for cross-class iteration (RDLRefNode::Update etc.). Retail is a
    // VC6 std::list<RDLNode*>: allocator byte, head sentinel, size. List cells are 0x0C-byte
    // RdlListNode blocks; every module allocates them with malloc and frees them with free.
    unsigned char m_Allocator;    // +0x00  the list's allocator byte, never read
    RdlListNode* m_NodeList;     // +0x04  head sentinel (Next = first, Prev = last)
    int m_Count;                  // +0x08  element count
};
static_assert(sizeof(RenderDisplayList) == 0x0C, "RenderDisplayList must be 0x0C");

// ============================================================================
// StyleCollection -- static style registry. No instance data (all static members).
// Declared after RenderDisplayList because the registry stores the lists by value.
// ============================================================================
class COMMON_API StyleCollection
{
public:
    // User-declared so that no implicit move members are generated and exported:
    // VC6 had none, and retail exports exactly the copy assignment.
    StyleCollection& operator=(StyleCollection const&) = default;

    // Retail's registry value type; nothing of it is exported. 0x0C bytes and used exactly as
    // a RenderDisplayList (get_style returns it as one, set_style walks its list), so the
    // port models it as the list itself.
    class Style : public RenderDisplayList
    {
    public:
        // FUN_0632a2f0, set_style(Id, Attrs)'s body: erases every node and appends one
        // TRANode carrying attrs (RenderDisplayList.cpp).
        void ResetToAttributes(TextRenderAttributes const& attrs);
    };

    // retail: set_style
    static void __cdecl SetStyle(unsigned short id, const RenderDisplayList& rdl);
    // retail: set_style
    static void __cdecl SetStyle(unsigned short id, const TextRenderAttributes& attrs);
    static RenderDisplayList& __cdecl GetStyle(unsigned short id);  // retail: get_style
    // 0x062a8920, an empty body in retail: it never removes anything.
    static void __cdecl RemoveStyle(unsigned short id);  // retail: remove_style

protected:
    // .data:06401950, keyed by the 16-bit style id.
    static std::map<unsigned short, Style> s_Styles;  // retail: mStyles
};

// ============================================================================
// BinaryRDLReader / BinaryRDLWriter -- binary serialization for RDL (the chat wire format).
// Both are vtable-only (size 0x04), concrete, with no destructor: retail exports ctor, copy
// ctor and operator= for each, and neither vtable has a destructor slot.
//
// Stream = back-to-back records {int32 Type; uint32 Length; byte Payload[Length]}:
//   1 TRANode       Length 8: +0 Attrs.Packed, +4 mask (TRANode+0x0C)
//   2 Text          Length 2*n+2: n UTF-16 units and a terminating NUL
//                   (written from TextNode or TextPtrNode, read back as a TextNode)
//   4 PositionNode  Length 9: +0 byte flags (bit0 = +0x04 rel_h, bit1 = +0x05 rel_v),
//                   +1 float = PositionNode+0x08, +5 float = PositionNode+0x0C (unaligned)
//   5 ParagraphNode Length 0
//   6 StyleNode     Length 2: +0 uint16 style id
// An RDLRefNode is written as the records of the list it references, inline.
// ============================================================================
class COMMON_API CBinaryRDLReader  // retail: BinaryRDLReader
{
public:
    CBinaryRDLReader();
    CBinaryRDLReader(const CBinaryRDLReader& other);

    // vtable .rdata:063a4554, in declaration order.
    // 0x0632a560.
    // retail: read_buffer
    virtual bool ReadBuffer(RenderDisplayList& rdl, const char* buffer, unsigned int size);
    // 0x0632c0c0, a shared "return false" stub.
    virtual bool ReadFile(RenderDisplayList& rdl, const char* filename);  // retail: read_file
    // 0x0632a8a0: concatenates the text of every Type 2 record. Retail never touches OutSize.
    // retail: extract_text_from_buffer
    virtual bool ExtractTextFromBuffer(wchar_t* dest, unsigned int maxSize, unsigned int& outSize,
                                          const char* buffer, unsigned int size);
};
static_assert(sizeof(CBinaryRDLReader) == 0x04, "CBinaryRDLReader must be 0x04");

class COMMON_API CBinaryRDLWriter  // retail: BinaryRDLWriter
{
public:
    CBinaryRDLWriter();
    CBinaryRDLWriter(const CBinaryRDLWriter& other);

    // vtable .rdata:063a4564, in declaration order.
    // 0x0632a970. OutSize receives the bytes written -- on failure, the bytes of the records
    // that did fit. Server.dll hands it straight to IServerImpl::SubmitChat.
    // retail: write_buffer
    virtual bool WriteBuffer(const RenderDisplayList& rdl, char* dest, unsigned int maxSize,
                              unsigned int& outSize);
    // 0x0632c0c0, a shared "return false" stub.
    // retail: write_file
    virtual bool WriteFile(const RenderDisplayList& rdl, const char* filename);
};
static_assert(sizeof(CBinaryRDLWriter) == 0x04, "CBinaryRDLWriter must be 0x04");

// ============================================================================
// XMLReader / XMLWriter — XML serialization for RDL.
// Both are vtable-only (size 0x04).
// ============================================================================
class COMMON_API CXMLReader  // retail: XMLReader
{
public:
    CXMLReader();
    CXMLReader(const CXMLReader& other);
    // No destructor: vftable 063a4538 is {read_buffer, read_file, extract_text_from_buffer}.

    // 0xcac30. Same SAX wiring as read_file, but wraps (Buffer, Size) in a BSTR and calls
    // ISAXXMLReader::parse(VARIANT). A failed allocation of the BSTR copy or a failed
    // VariantClear throws through _com_issue_error, as retail does (0632ad40, 0632ad8f; retail
    // also at 0632ad09 when the _bstr_t wrapper cannot be allocated). See XMLReader.cpp.
    // retail: read_buffer
    virtual bool ReadBuffer(RenderDisplayList& rdl, const char* buffer, unsigned int size);
    // 0xcbf80. Creates MSXML2's SAXXMLReader COM object, registers an ISAXContentHandler sink
    // (RdlxSaxContentHandler, XMLReader.cpp), mbstowcs's Filename and calls parseURL.
    virtual bool ReadFile(RenderDisplayList& rdl, const char* filename);  // retail: read_file
    // 0xcc0a0: concrete, always false.
    // retail: extract_text_from_buffer
    virtual bool ExtractTextFromBuffer(wchar_t* dest, unsigned int maxSize, unsigned int& outSize,
                                          const char* buffer, unsigned int size);
};
static_assert(sizeof(CXMLReader) == 0x04, "CXMLReader must be 0x04");

class COMMON_API CXMLWriter  // retail: XMLWriter
{
public:
    CXMLWriter();
    CXMLWriter(const CXMLWriter& other);
    // No destructor: vftable 063a4548 is {write_buffer, write_file}.

    // 0xcc0b0: concrete, always false.
    // retail: write_buffer
    virtual bool WriteBuffer(const RenderDisplayList& rdl, char* dest, unsigned int maxSize,
                              unsigned int& outSize);
    // .text:0632c0c0, the shared "return false" stub.
    // retail: write_file
    virtual bool WriteFile(const RenderDisplayList& rdl, const char* filename);
};
static_assert(sizeof(CXMLWriter) == 0x04, "CXMLWriter must be 0x04");
