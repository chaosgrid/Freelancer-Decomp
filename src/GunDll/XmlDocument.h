// The document of the XML reader of gundll.dll: the element tree through which messages read
// their fields.
//
// One received message is one element. Names are stored as ANSI text converted in place in the
// received UTF-16 buffer, values and text decoded in place (&quot; &amp; &lt; &gt;); every string
// of the tree points into that buffer, which the document owns. A document call takes a node,
// or null for the root element.
//
// Retail: gundll.dll, 0x1001cca0 and 0x1001d100..0x1001dadf.

#pragma once

#include <windows.h>

// An element, 0x24 bytes (0x1001d100). Name, Names and Values point into the document's text;
// the two arrays are allocated, with a null entry at the end.
struct FXMLNode
{
    // 0x1001d100: every member zero, Magic 'TLMX', Parent set.
    explicit FXMLNode(FXMLNode* parentIn);
    // 0x1001d130: Magic 'LMXD'; frees the two arrays.
    void Free();

    unsigned long m_Magic;        // +0x00 'TLMX' (0x584d4c54) while alive
    char* m_Name;                 // +0x04
    wchar_t* m_Text;              // +0x08 the last text of the element; no message reads it
    unsigned long m_AttrCount;    // +0x0c
    char** m_Names;               // +0x10 null when AttrCount is 0
    wchar_t** m_Values;           // +0x14 null when AttrCount is 0
    FXMLNode* m_Next;             // +0x18 next sibling
    FXMLNode* m_FirstChild;       // +0x1c
    FXMLNode* m_Parent;           // +0x20
};

constexpr unsigned long GUN_XML_NODE_MAGIC = 0x584d4c54;     // 'TLMX'
constexpr unsigned long GUN_XML_NODE_FREED = 0x44584d4c;     // 'LMXD'

// The document, 0x10 bytes, vtable 0x1004a958. Every method is __stdcall with the document
// first, then the node (null = the root element).
class CXmlDocument
{
public:
    // 0x1001d150
    CXmlDocument();
    // 0x1001d170: frees the text, the tree and the root; not virtual (0x1001cca0 calls it).
    ~CXmlDocument();

    // +0x00 0x1001d260: the element's name.
    virtual HRESULT __stdcall GetName(FXMLNode* node, char** name);
    // +0x04 0x1001d590
    virtual HRESULT __stdcall GetAttrCount(FXMLNode* node, unsigned long* count);
    // +0x08 0x1001d5c0: 0xC1121C03 when Index is not below the count.
    virtual HRESULT __stdcall GetAttrAt(FXMLNode* node, unsigned long index, char** name, wchar_t** value);
    // +0x0c 0x1001d290: the same as GetAttr (a jump to slot +0x10).
    virtual HRESULT __stdcall GetAttrStr(FXMLNode* node, const char* name, wchar_t** value);
    // +0x10 0x1001d2a0: the first attribute whose name matches case-insensitively; 0xC1120007
    // when there is none. Value points into the document.
    virtual HRESULT __stdcall GetAttr(FXMLNode* node, const char* name, wchar_t** value);
    // +0x14 0x1001d340: GetAttr, then the decimal number (0x10002480).
    virtual HRESULT __stdcall GetAttrInt(FXMLNode* node, const char* name, int* value);
    // +0x18 0x1001d380: GetAttr, then CLSIDFromString into a local GUID; the result is not
    // written to Guid (retail defect; no caller).
    virtual HRESULT __stdcall GetAttrGUID(FXMLNode* node, const char* name, GUID* guid);
    // +0x1c 0x1001d3c0: GetAttrStr, then the hexadecimal number (0x100025a0).
    virtual HRESULT __stdcall GetAttrHex(FXMLNode* node, const char* name, int* value);
    // +0x20 0x1001d400: the same code as +0x1c.
    virtual HRESULT __stdcall GetAttrHex2(FXMLNode* node, const char* name, int* value);
    // +0x24 0x1001d440
    virtual HRESULT __stdcall GetText(FXMLNode* node, wchar_t** text);
    // +0x28 0x1001d470
    virtual HRESULT __stdcall GetChildCount(FXMLNode* node, unsigned long* count);
    // +0x2c 0x1001d4c0: 0xC1121C03 when there is no child Index. With no child at all and Index
    // above 0 the original reads through a null pointer; every caller asks only for indexes
    // below GetChildCount.
    virtual HRESULT __stdcall GetChild(FXMLNode* node, unsigned long index, FXMLNode** child);
    // +0x30 0x1001d520: the first child whose name matches case-insensitively; 0xC1121C04 when
    // there is none.
    virtual HRESULT __stdcall GetChildByName(FXMLNode* node, const char* name, FXMLNode** child);
    // +0x34 0x1001d620: writes the tree as text (Buffer null: Length receives the size needed).
    virtual HRESULT __stdcall Serialize(wchar_t* buffer, int maxChars, int* length);

    // 0x1001d970: the document takes the text buffer.
    static HRESULT __stdcall SetText(CXmlDocument* document, wchar_t* text);
    // 0x1001da50: adds an element under the current one and makes it current.
    static HRESULT __stdcall OpenElement(CXmlDocument* document, char* name, unsigned long attrCount,
                                         char** names, wchar_t** values);
    // 0x1001daa0: the parent of the current element becomes current.
    static HRESULT __stdcall CloseElement(CXmlDocument* document);
    // 0x1001dac0: Text becomes the current element's text.
    static HRESULT __stdcall SetNodeText(CXmlDocument* document, wchar_t* text);

    FXMLNode* m_Root;      // +0x04
    FXMLNode* m_Current;   // +0x08 the open element while parsing
    wchar_t* m_TextBuffer; // +0x0c the received text, owned

private:
    // 0x1001d210: frees Node, its siblings and their subtrees.
    static void __stdcall FreeTree(CXmlDocument* document, FXMLNode* node);
    // 0x1001d980: a new node with Parent; it becomes the root when there is none (Parent must be
    // null then), else the last child of Parent (Parent must not be null). E_INVALIDARG frees
    // the node and its two arrays.
    static HRESULT __stdcall AddNode(CXmlDocument* document, FXMLNode** node, FXMLNode* parent, char* name,
                                     unsigned long attrCount, char** names, wchar_t** values);
    // 0x1001d680: the characters WriteNode writes for Node and its following siblings.
    static int __stdcall MeasureNode(CXmlDocument* document, FXMLNode* node);
    // 0x1001d740: writes Node and its following siblings.
    static HRESULT __stdcall WriteNode(CXmlDocument* document, FXMLNode* node, wchar_t* buffer, int maxChars,
                                       int* length);
};

// 0x1001cca0: destroys and frees the document; null is allowed. Always S_OK.
HRESULT __stdcall GunXMLRelease(CXmlDocument* document);
