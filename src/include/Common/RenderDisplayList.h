// The render display list: the RDL node classes, RenderDisplayList, StyleCollection and the
// binary and XML readers and writers.
//
// Retail: Common.dll, Common\RichDisplayList.cpp.

#pragma once

#include "Common/TextRenderContext.h"

#include <windows.h>
#include <list>
#include <map>
#include <string>

// ============================================================================
// CRDLNode hierarchy — Render Display List nodes.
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

// Base node: one element of a render display list.
class COMMON_API CRDLNode  // retail: RDLNode
{
public:
    virtual ~CRDLNode();

    CRDLNode();
    CRDLNode(const CRDLNode& other);

    virtual CRDLNode* Clone() const = 0;
    virtual void Execute(CTextRenderContext& ctx, bool draw) = 0;
    // Pure in CRDLNode. Every concrete node exports its own override; all but CRDLRefNode's
    // (which forwards to its referenced list) are the same empty body.
    virtual void Update(float dt) = 0;
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const = 0;
    virtual void GetElementSize(int& outSize) const = 0;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const = 0;
    // splitFlags bit 0 set splits exactly at the last character that fits; clear (the only
    // value LayoutRichText passes) first scans back to a word boundary (shared split helper
    // SplitTextAtSize, RDLNodes.cpp). Other bits are not read.
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const = 0;

    // The node-type query: 24 exported virtual conversion operators, one non-const/const pair
    // per concrete node class. The base bodies return null; each subclass overrides its own
    // pair to return this.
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
    // No data members.
};

// CNullNode — empty/no-op node.
class COMMON_API CNullNode : public CRDLNode  // retail: NullNode
{
public:
    CNullNode();
    CNullNode(const CNullNode& other);

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override;
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CNullNode*() override;
    virtual operator const CNullNode*() const override;
};

// CTRANode — text render attributes node.
class COMMON_API CTRANode : public CRDLNode  // retail: TRANode
{
public:
    CTRANode();
    CTRANode(const TextRenderAttributes& inAttrs, unsigned int inMask, unsigned int inDefaultMask);
    CTRANode(const CTRANode& other);

    CTRANode& operator=(const CTRANode& other);

    // retail: set_attributes
    void SetAttributes(const TextRenderAttributes& inAttrs, unsigned int inMask);

    // Accessors, all non-const as in the original:
    // retail: get_attributes
    const TextRenderAttributes& GetAttributes();
    unsigned int GetMask();                      // retail: get_mask
    void SetMask(unsigned int inMask);           // retail: set_mask
    // retail: get_default_mask
    unsigned int GetDefaultMask();
    // retail: set_default_mask
    void SetDefaultMask(unsigned int inMask);

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override;
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CTRANode*() override;
    virtual operator const CTRANode*() const override;
    friend class CBinaryRDLWriter; // WriteBuffer reads the fields directly

private:
    TextRenderAttributes m_Attrs;
    // The original's constructors leave this unset and nothing reads it; here they zero it.
    unsigned int m_Unused08;
    unsigned int m_Mask;
    unsigned int m_DefaultMask;
};

// CTextNode — owns a wide string (a VC6 basic_string<unsigned short> in the original, a
// std::wstring here).
class COMMON_API CTextNode : public CRDLNode  // retail: TextNode
{
public:
    CTextNode();
    CTextNode(const CTextNode& other);
    // len < 0 means "the whole string" in both constructors, SetText overloads and the
    // basic_string AppendText; the pointer forms measure with wcslen.
    CTextNode(const std::wstring& inText, int len);
    CTextNode(const wchar_t* inText, int len);
    ~CTextNode();

    CTextNode& operator=(const CTextNode& other);

    void SetText(const std::wstring& inText, int len);    // retail: set_text
    void SetText(const wchar_t* inText, int len);         // retail: set_text
    void AppendText(const wchar_t* inText, int len);      // retail: append_text
    void AppendText(const std::wstring& inText, int len); // retail: append_text
    const std::wstring& GetText() const;  // retail: get_text

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override;
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CTextNode*() override;
    virtual operator const CTextNode*() const override;
    friend class CBinaryRDLWriter; // WriteBuffer reads the fields directly

private:
    std::wstring m_Text;
};

// CTextPtrNode — references external text (no ownership).
class COMMON_API CTextPtrNode : public CRDLNode  // retail: TextPtrNode
{
public:
    CTextPtrNode();
    CTextPtrNode(const CTextPtrNode& other);
    CTextPtrNode(const wchar_t* text, int len);

    void SetText(const wchar_t* text, int len);  // retail: set_text
    // Both const.
    const wchar_t* GetText() const;  // retail: get_text
    int GetTextLength() const;  // retail: get_text_length

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override;
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CTextPtrNode*() override;
    virtual operator const CTextPtrNode*() const override;
    friend class CBinaryRDLWriter; // WriteBuffer reads the fields directly

private:
    const wchar_t* m_TextPtr;
    int m_TextLen;                   // signed: the constructor tests it for a negative value
};

// CAttribStackNode — pushes/pops attribute state.
class COMMON_API CAttribStackNode : public CRDLNode  // retail: AttribStackNode
{
public:
    // Execute() handles OP_PUSH, OP_POP and 2 (clear the attribute stack); the default
    // constructor's 3 does nothing. 2 and 3 stay unnamed (hence the fixed int type).
    enum Op : int { OP_PUSH = 0, OP_POP = 1 };

    CAttribStackNode();
    explicit CAttribStackNode(Op op);
    CAttribStackNode(const CAttribStackNode& other);

    CAttribStackNode& operator=(const CAttribStackNode& other);

    // Non-const.
    Op GetOperation();  // retail: get_operation
    void SetOperation(Op op);  // retail: set_operation

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override;
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CAttribStackNode*() override;
    virtual operator const CAttribStackNode*() const override;

private:
    Op m_Operation;
};

// CImageNode — displays an image.
class COMMON_API CImageNode : public CRDLNode  // retail: ImageNode
{
public:
    CImageNode();
    CImageNode(const CImageNode& other);
    // The node holds a pointer to the image.
    explicit CImageNode(CTextRenderContext::CTextImage const* img);
    virtual ~CImageNode();

    CImageNode& operator=(const CImageNode& other);

    // retail: get_image
    CTextRenderContext::CTextImage const* GetImage();
    // retail: set_image
    void SetImage(CTextRenderContext::CTextImage const* inImg);

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override;
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CImageNode*() override;
    virtual operator const CImageNode*() const override;

private:
    CTextRenderContext::CTextImage const* m_Img;
};

// CPositionNode — sets cursor position.
class COMMON_API CPositionNode : public CRDLNode  // retail: PositionNode
{
public:
    CPositionNode();
    CPositionNode(const CPositionNode& other);

    CPositionNode& operator=(const CPositionNode& other);

    // Two floats, stored raw.
    void SetPos(float h, float v);  // retail: set_pos
    // Accessors, all non-const as in the original:
    float GetPosH();              // retail: get_pos_h
    float GetPosV();              // retail: get_pos_v
    void SetPosH(float h);        // retail: set_pos_h
    void SetPosV(float v);        // retail: set_pos_v
    bool IsRelH();                // retail: is_rel_h
    bool IsRelV();                // retail: is_rel_v
    void SetRelH(bool rel);  // retail: set_rel_h
    void SetRelV(bool rel);  // retail: set_rel_v

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override;
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CPositionNode*() override;
    virtual operator const CPositionNode*() const override;
    friend class CBinaryRDLWriter; // WriteBuffer reads the fields directly
    friend class CBinaryRDLReader; // ReadBuffer writes the fields directly

private:
    // Two separate relative flags, then the position as two floats, V before H.
    bool m_RelH;
    bool m_RelV;
    float m_PosV;
    float m_PosH;
};

// CParagraphNode — paragraph break.
class COMMON_API CParagraphNode : public CRDLNode  // retail: ParagraphNode
{
public:
    CParagraphNode();
    CParagraphNode(const CParagraphNode& other);

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override;
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CParagraphNode*() override;
    virtual operator const CParagraphNode*() const override;
};

// CJustifyNode — text justification.
class COMMON_API CJustifyNode : public CRDLNode  // retail: JustifyNode
{
public:
    CJustifyNode(const CJustifyNode& other);
    // The original has no default constructor; its exported default constructor closure
    // (which calls this with 0) is what a defaulted argument produces.
    explicit CJustifyNode(TextJustify mode = TEXT_JUSTIFY_LEFT);

    CJustifyNode& operator=(const CJustifyNode& other);

    TextJustify GetJustify();  // retail: get_justify
    void SetJustify(TextJustify mode);  // retail: set_justify

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override;
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CJustifyNode*() override;
    virtual operator const CJustifyNode*() const override;

private:
    TextJustify m_JustifyMode;
};

// CClipNode — clipping rectangle.
class COMMON_API CClipNode : public CRDLNode  // retail: ClipNode
{
public:
    CClipNode();
    CClipNode(const CClipNode& other);
    // Copies the four RECT members in order.
    explicit CClipNode(tagRECT const& rect);

    CClipNode& operator=(const CClipNode& other);

    // Takes a single RECT reference.
    void SetRect(tagRECT const& rect);  // retail: set_rect
    // A reference to m_ClipRect. Non-const.
    const tagRECT& GetRect();  // retail: get_rect

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override;
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CClipNode*() override;
    virtual operator const CClipNode*() const override;

private:
    // One RECT: GetRect hands out its address.
    tagRECT m_ClipRect;
};

// CStyleNode — references a style by ID.
class COMMON_API CStyleNode : public CRDLNode  // retail: StyleNode
{
public:
    CStyleNode();
    CStyleNode(const CStyleNode& other);
    explicit CStyleNode(unsigned short id);

    CStyleNode& operator=(const CStyleNode& other);

    // Non-const.
    unsigned short GetStyleID();  // retail: get_style_id
    void SetStyleID(unsigned short id);  // retail: set_style_id

    virtual CRDLNode* Clone() const override;
    virtual void Execute(CTextRenderContext& ctx, bool draw) override;
    virtual void Update(float dt) override;
    virtual void GetVisualSize(const CTextRenderContext& ctx, VisualSize& size) const override;
    virtual void GetElementSize(int& outSize) const override;
    virtual void GetElementPos(int index, CTextRenderContext& ctx, int& outPos) const override;
    virtual bool SplitAtSize(const CTextRenderContext& ctx, int maxSize, unsigned int splitFlags,
                             CRDLNode*& outLeft, CRDLNode*& outRight) const override;
    virtual operator CStyleNode*() override;
    virtual operator const CStyleNode*() const override;

private:
    unsigned short m_StyleID;
};

// CRDLRefNode — references another RenderDisplayList.
class COMMON_API CRDLRefNode : public CRDLNode  // retail: RDLRefNode
{
public:
    CRDLRefNode(RenderDisplayList& ref);
    CRDLRefNode(const CRDLRefNode& other);

    // The member is a reference, which also deletes the implicit copy assignment; the
    // original exports no operator= either.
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
    friend class CBinaryRDLWriter; // WriteBuffer reads the fields directly

private:
    RenderDisplayList& m_List;
};

// ============================================================================
// RenderDisplayList — ordered list of CRDLNode pointers.
// ============================================================================
// One cell of RenderDisplayList's node list (the cell of a VC6 std::list<CRDLNode*>). The
// sentinel is a cell too; its Node is never read.
struct RdlListNode
{
    RdlListNode* Next;
    RdlListNode* Prev;
    CRDLNode* Node;
};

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
    // An empty body in retail.
    void Optimize();  // retail: optimize

    RdlListNode* GetNodeList() const { return m_NodeList; }
    int GetCount() const { return m_Count; }
    // Count one node linked into, or unlinked from, the node list.
    void IncrementCount() { ++m_Count; }
    void DecrementCount() { --m_Count; }

private:
    // The original is a VC6 std::list<CRDLNode*>: allocator byte, head sentinel, size. List
    // cells are RdlListNode blocks; every module allocates them with malloc and frees them with
    // free.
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

    // The registry value type; nothing of it is exported. Used exactly as a RenderDisplayList
    // (GetStyle returns it as one, SetStyle walks its list), so it is modelled as the list
    // itself.
    class Style : public RenderDisplayList
    {
    public:
        // SetStyle(id, attrs)'s body: erases every node and appends one
        // CTRANode carrying attrs (RenderDisplayList.cpp).
        void ResetToAttributes(TextRenderAttributes const& attrs);
    };

    // retail: set_style
    static void __cdecl SetStyle(unsigned short id, const RenderDisplayList& rdl);
    // retail: set_style
    static void __cdecl SetStyle(unsigned short id, const TextRenderAttributes& attrs);
    static RenderDisplayList& __cdecl GetStyle(unsigned short id);  // retail: get_style
    // An empty body in retail: it never removes anything.
    static void __cdecl RemoveStyle(unsigned short id);  // retail: remove_style

protected:
    // Keyed by the 16-bit style id.
    static std::map<unsigned short, Style> s_Styles;  // retail: mStyles
};

// ============================================================================
// CBinaryRDLReader / CBinaryRDLWriter -- binary serialization for RDL (the chat wire format).
// Both are concrete, with no data and no destructor: the original exports constructor, copy
// constructor and operator= for each, and neither has a virtual destructor.
//
// Stream = back-to-back records {int32 Type; uint32 Length; byte Payload[Length]}:
//   1 CTRANode       Length 8: +0 Attrs.Packed, +4 mask (m_Mask)
//   2 Text           Length 2*n+2: n UTF-16 units and a terminating NUL
//                    (written from CTextNode or CTextPtrNode, read back as a CTextNode)
//   4 CPositionNode  Length 9: +0 byte flags (bit0 = m_RelH, bit1 = m_RelV),
//                    +1 float = m_PosV, +5 float = m_PosH (unaligned)
//   5 CParagraphNode Length 0
//   6 CStyleNode     Length 2: +0 uint16 style id
// A CRDLRefNode is written as the records of the list it references, inline.
// ============================================================================

// The record type in each binary RDL record header (the table above); Server's chat checks
// the same records.
enum RdlRecordType
{
    RDL_RECORD_TRA = 1,
    RDL_RECORD_TEXT = 2,
    RDL_RECORD_POSITION = 4,
    RDL_RECORD_PARAGRAPH = 5,
    RDL_RECORD_STYLE = 6,
};

class COMMON_API CBinaryRDLReader  // retail: BinaryRDLReader
{
public:
    CBinaryRDLReader();
    CBinaryRDLReader(const CBinaryRDLReader& other);

    // retail: read_buffer
    virtual bool ReadBuffer(RenderDisplayList& rdl, const char* buffer, unsigned int size);
    // A shared "return false" stub.
    virtual bool ReadFile(RenderDisplayList& rdl, const char* filename);  // retail: read_file
    // Concatenates the text of every RDL_RECORD_TEXT record. Never touches outSize.
    // retail: extract_text_from_buffer
    virtual bool ExtractTextFromBuffer(wchar_t* dest, unsigned int maxSize, unsigned int& outSize,
                                          const char* buffer, unsigned int size);
};

class COMMON_API CBinaryRDLWriter  // retail: BinaryRDLWriter
{
public:
    CBinaryRDLWriter();
    CBinaryRDLWriter(const CBinaryRDLWriter& other);

    // outSize receives the bytes written -- on failure, the bytes of the records that did
    // fit. Server.dll hands it straight to IServerImpl::SubmitChat.
    // retail: write_buffer
    virtual bool WriteBuffer(const RenderDisplayList& rdl, char* dest, unsigned int maxSize,
                              unsigned int& outSize);
    // A shared "return false" stub.
    // retail: write_file
    virtual bool WriteFile(const RenderDisplayList& rdl, const char* filename);
};

// ============================================================================
// CXMLReader / CXMLWriter — XML serialization for RDL.
// ============================================================================
class COMMON_API CXMLReader  // retail: XMLReader
{
public:
    CXMLReader();
    CXMLReader(const CXMLReader& other);
    // No destructor: the virtual functions are exactly the three below.

    // Same SAX wiring as ReadFile, but wraps (buffer, size) in a BSTR and calls
    // ISAXXMLReader::parse(VARIANT). A failed allocation of the BSTR copy or a failed
    // VariantClear throws through _com_issue_error, as in the original (which also throws
    // when the _bstr_t wrapper cannot be allocated). See XMLReader.cpp.
    // retail: read_buffer
    virtual bool ReadBuffer(RenderDisplayList& rdl, const char* buffer, unsigned int size);
    // Creates MSXML2's SAXXMLReader COM object, registers an ISAXContentHandler sink
    // (CRDLXParser, XMLReader.cpp), mbstowcs's filename and calls parseURL.
    virtual bool ReadFile(RenderDisplayList& rdl, const char* filename);  // retail: read_file
    // Concrete, always false.
    // retail: extract_text_from_buffer
    virtual bool ExtractTextFromBuffer(wchar_t* dest, unsigned int maxSize, unsigned int& outSize,
                                          const char* buffer, unsigned int size);
};

class COMMON_API CXMLWriter  // retail: XMLWriter
{
public:
    CXMLWriter();
    CXMLWriter(const CXMLWriter& other);
    // No destructor: the virtual functions are exactly the two below.

    // Concrete, always false.
    // retail: write_buffer
    virtual bool WriteBuffer(const RenderDisplayList& rdl, char* dest, unsigned int maxSize,
                              unsigned int& outSize);
    // The shared "return false" stub.
    // retail: write_file
    virtual bool WriteFile(const RenderDisplayList& rdl, const char* filename);
};
