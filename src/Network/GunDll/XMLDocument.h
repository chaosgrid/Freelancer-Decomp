// The document of the XML reader of gundll.dll: the element tree through which messages read
// their fields.
//
// One received message is one element. Names are stored as ANSI text converted in place in the
// received UTF-16 buffer, values and text decoded in place (&quot; &amp; &lt; &gt;); every string
// of the tree points into that buffer, which the document owns. A document call takes a node,
// or null for the root element.
//
// Retail: gundll.dll, the XML document.

#pragma once

#include <windows.h>

// An element. Name, Names and Values point into the document's text; the two arrays are
// allocated, with a null entry at the end.
struct FXMLNode
{
    // Every member zero, Magic 'TLMX', Parent set.
    explicit FXMLNode(FXMLNode* parentIn);
    // Magic 'LMXD'; frees the two arrays.
    void Free();

    unsigned long Magic;        // GUN_XML_NODE_MAGIC while alive
    char* Name;
    wchar_t* Text;              // the last text of the element; no message reads it
    unsigned long AttrCount;
    char** Names;               // null when AttrCount is 0
    wchar_t** Values;           // null when AttrCount is 0
    FXMLNode* Next;             // next sibling
    FXMLNode* FirstChild;
    FXMLNode* Parent;
};

constexpr unsigned long GUN_XML_NODE_MAGIC = 0x584d4c54;     // 'TLMX'
constexpr unsigned long GUN_XML_NODE_FREED = 0x44584d4c;     // 'LMXD'

// The document. Every accessor takes the node first (null = the root element).
class CXmlDocument
{
public:
    CXmlDocument();
    // Frees the text, the tree and the root; not virtual (GunXMLRelease calls it).
    ~CXmlDocument();

    // The element's name.
    virtual HRESULT __stdcall GetName(FXMLNode* node, char** name);
    virtual HRESULT __stdcall GetAttrCount(FXMLNode* node, unsigned long* count);
    // GUN_E_XML_BADINDEX when index is not below the count.
    virtual HRESULT __stdcall GetAttrAt(FXMLNode* node, unsigned long index, char** name, wchar_t** value);
    // The same as GetAttr.
    virtual HRESULT __stdcall GetAttrStr(FXMLNode* node, const char* name, wchar_t** value);
    // The first attribute whose name matches case-insensitively; GUN_E_ATTRIBUTENOTFOUND when
    // there is none. value points into the document.
    virtual HRESULT __stdcall GetAttr(FXMLNode* node, const char* name, wchar_t** value);
    // GetAttr, then the decimal number (GunParseDecimalW).
    virtual HRESULT __stdcall GetAttrInt(FXMLNode* node, const char* name, int* value);
    // GetAttr, then CLSIDFromString into a local GUID; the result is not written to guid, as in
    // the original (no caller).
    virtual HRESULT __stdcall GetAttrGUID(FXMLNode* node, const char* name, GUID* guid);
    // GetAttrStr, then the hexadecimal number (GunParseHexW).
    virtual HRESULT __stdcall GetAttrHex(FXMLNode* node, const char* name, int* value);
    // The same code as GetAttrHex.
    virtual HRESULT __stdcall GetAttrHex2(FXMLNode* node, const char* name, int* value);
    virtual HRESULT __stdcall GetText(FXMLNode* node, wchar_t** text);
    virtual HRESULT __stdcall GetChildCount(FXMLNode* node, unsigned long* count);
    // GUN_E_XML_BADINDEX when there is no child index. With no child at all and index above 0
    // it reads through a null pointer, as in the original; every caller asks only for indexes
    // below GetChildCount.
    virtual HRESULT __stdcall GetChild(FXMLNode* node, unsigned long index, FXMLNode** child);
    // The first child whose name matches case-insensitively; GUN_E_XML_NOTFOUND when there is
    // none.
    virtual HRESULT __stdcall GetChildByName(FXMLNode* node, const char* name, FXMLNode** child);
    // Writes the tree as text (buffer null: length receives the size needed).
    virtual HRESULT __stdcall Serialize(wchar_t* buffer, int maxChars, int* length);

    // The document takes the text buffer.
    static HRESULT __stdcall SetText(CXmlDocument* document, wchar_t* text);
    // Adds an element under the current one and makes it current.
    static HRESULT __stdcall OpenElement(CXmlDocument* document, char* name, unsigned long attrCount,
                                         char** names, wchar_t** values);
    // The parent of the current element becomes current.
    static HRESULT __stdcall CloseElement(CXmlDocument* document);
    // text becomes the current element's text.
    static HRESULT __stdcall SetNodeText(CXmlDocument* document, wchar_t* text);

private:
    FXMLNode* m_Root;
    FXMLNode* m_Current;   // the open element while parsing
    wchar_t* m_TextBuffer; // the received text, owned

    // Frees node, its siblings and their subtrees.
    static void __stdcall FreeTree(CXmlDocument* document, FXMLNode* node);
    // A new node with parent; it becomes the root when there is none (parent must be
    // null then), else the last child of parent (parent must not be null). E_INVALIDARG frees
    // the node and its two arrays.
    static HRESULT __stdcall AddNode(CXmlDocument* document, FXMLNode** node, FXMLNode* parent, char* name,
                                     unsigned long attrCount, char** names, wchar_t** values);
    // The characters WriteNode writes for node and its following siblings.
    static int __stdcall MeasureNode(CXmlDocument* document, FXMLNode* node);
    // Writes node and its following siblings.
    static HRESULT __stdcall WriteNode(CXmlDocument* document, FXMLNode* node, wchar_t* buffer, int maxChars,
                                       int* length);
};

// Destroys and frees the document; null is allowed. Always S_OK.
HRESULT __stdcall GunXMLRelease(CXmlDocument* document);
