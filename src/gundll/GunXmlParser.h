// The XML reader of gundll.dll: a lexer with a recursive-descent grammar, the handler that builds
// the element tree, and the document object through which messages read their fields.
//
// One received message is one element. Names are stored as ANSI text converted in place in the
// received UTF-16 buffer, values and text decoded in place (&quot; &amp; &lt; &gt;); every string
// of the tree points into that buffer, which the document owns. A document call takes a node,
// or null for the root element.
//
// Retail: gundll.dll, document and handler (0x1001cb50..0x1001dadf), lexer (0x1002e2a0..
// 0x1002ef2f).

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

// The handler of parse events, vtable 0x1004a918. Holds the stack of open element names
// (0x80 entries) and the document being built.
class CXmlSaxHandler
{
public:
    // 0x1001ccc0
    CXmlSaxHandler();

    // +0x00 0x1001cd10: converts the names to ANSI and decodes the values in place, pushes the
    // element and adds it to the document. Count is the number of name and value entries
    // (two per attribute); Starts and Lengths come from the lexer.
    virtual HRESULT __stdcall StartElement(wchar_t* name, unsigned long nameLength, unsigned long count,
                                           wchar_t** starts, unsigned long* lengths);
    // +0x04 0x1001cec0: pops the element; for an end tag (NameLength not 0) its name must equal
    // the open one, compared case-sensitively (0xC1121C02).
    virtual HRESULT __stdcall EndElement(wchar_t* name, unsigned long nameLength);
    // +0x08 0x1001cf70: decodes the text in place and stores it in the current element.
    virtual HRESULT __stdcall Text(wchar_t* start, unsigned long length);

    // 0x1001cce0
    static HRESULT __stdcall SetDocument(CXmlSaxHandler* handler, CXmlDocument* document);
    // 0x1001ccf0: 0xC1121C02 while an element is still open.
    static HRESULT __stdcall Finish(CXmlSaxHandler* handler);

    CXmlDocument* m_Document;        // +0x04
    char* m_Stack[0x80];             // +0x08 names of the open elements
    unsigned long m_Depth;           // +0x208

private:
    // 0x1001d0a0: 0xC1121C05 when 0x80 elements are open.
    HRESULT Push(char* name);
    // 0x1001d0d0: 0xC1121C02 when no element is open.
    HRESULT Pop(char** name);
};

// 0x1001cfb0: replaces the four entities in Text (Length characters) in place and writes the NUL;
// 0xC1121C06 for any other '&'. Length and Text without '&' are left alone (OutLength is then
// not written).
HRESULT __stdcall GunXMLDecodeEntities(wchar_t* text, unsigned long length, unsigned long* outLength);

// Token codes of XMLLexer::NextToken.
enum XMLToken
{
    XML_TOKEN_SPACE = 0,      // whitespace run
    XML_TOKEN_OPEN = 1,       // "<"
    XML_TOKEN_CLOSE = 2,      // ">"
    XML_TOKEN_END_OPEN = 3,    // "</"
    XML_TOKEN_EMPTY_CLOSE = 4, // "/>"
    XML_TOKEN_EQUALS = 5,     // "="
    XML_TOKEN_QUOTE = 6,      // '"'
    XML_TOKEN_NAME = 7,
    XML_TOKEN_VALUE = 8,
    XML_TOKEN_TEXT = 9,
    XML_TOKEN_END = 10,
    XML_TOKEN_MORE = 11,      // internal: keep scanning
    XML_TOKEN_ERROR = 12,
};

// The lexer and grammar, 0x440 bytes, built on the stack of GunXMLParse.
class XMLLexer
{
public:
    // 0x1002e2a0
    XMLLexer();
    // 0x1002e2e0: E_INVALIDARG for a null handler; fills the character classes once.
    HRESULT Init(CXmlSaxHandler* handlerIn);
    // 0x1002e320: parses Length characters of Text (Length 0: nothing, S_OK).
    HRESULT Parse(wchar_t* text, int length);
    // 0x1002e380: line and column of the last failure.
    HRESULT GetErrorPos(int* line, int* column);

    unsigned long m_State;          // +0x00 scanner state 0..9
    wchar_t* m_Base;                // +0x04
    wchar_t* m_Cursor;              // +0x08 the end sentinel once the text is used up
    int m_Length;                   // +0x0c
    int m_Index;                    // +0x10
    int m_Line;                     // +0x14
    int m_LineStart;                // +0x18
    int m_ErrorLine;                // +0x1c
    int m_ErrorColumn;              // +0x20
    int m_Token;                    // +0x24 the token the grammar looks at
    CXmlSaxHandler* m_Handler;      // +0x28
    wchar_t* m_TokenStart;          // +0x2c
    int m_TokenLength;              // +0x30
    wchar_t* m_Starts[0x80];        // +0x34 attribute names and values of the element
    unsigned long m_Lengths[0x80];  // +0x234
    unsigned long m_Count;          // +0x434 entries in Starts / Lengths
    wchar_t* m_ElementName;         // +0x438
    unsigned long m_ElementLength;  // +0x43c

private:
    // 0x1002e3a0: records the position; returns Result.
    HRESULT Fail(HRESULT result);
    // Steps back one character (inlined by every scanner, e.g. 0x1002e465..0x1002e483).
    void Unget();

    int ScanPunct();              // 0x1002e3e0 state 4, punctuation
    int ScanAfterOpen();          // 0x1002e450 state 7, after '<'
    int ScanAfterSlash();         // 0x1002e490 state 8, after '/'
    int ScanValue();              // 0x1002e4e0 state 5
    int ScanCloseQuote();         // 0x1002e560 state 6
    int ScanSpace(unsigned long nextState); // 0x1002e580 states 0 and 1
    int ScanName();               // 0x1002e5e0 state 9
    int ScanContent();            // 0x1002e650 state 2
    int ScanText();               // 0x1002e6a0 state 3
    int ScanTag();                // 0x1002e6d0 state 4
    // 0x1002e750: the next token.
    int NextToken();

    HRESULT Document();                   // 0x1002e900
    HRESULT Element(int tokenIn);         // 0x1002e940
    HRESULT ElementHead(int tokenIn);     // 0x1002e980
    HRESULT ElementTail(int tokenIn);     // 0x1002e9f0
    HRESULT Content(int tokenIn);         // 0x1002eae0
    HRESULT TextContent(int tokenIn);     // 0x1002eb50
    HRESULT Children(int tokenIn);        // 0x1002ebc0
    HRESULT ChildElement(int tokenIn);    // 0x1002ec10
    HRESULT AttrList(int tokenIn);        // 0x1002ec50
    HRESULT AttrNext(int tokenIn);        // 0x1002ec90
    HRESULT AttrName(int tokenIn);        // 0x1002ece0
    HRESULT AttrEquals(int tokenIn);      // 0x1002ed60
    HRESULT AttrValue(int tokenIn);       // 0x1002eda0
    HRESULT EndTag(int tokenIn);          // 0x1002ee70
    HRESULT EndTagClose(int tokenIn);     // 0x1002eee0
};

// 0x1002e870: the character classes of the lexer (.bss 0x10075068): 0 whitespace, 1 < > = /,
// 2 letters, 3 digits, 4 '"', 5 '_', 6 anything else, 7 NUL.
void GunXMLInitCharClasses();

// 0x1001cb50: parses Length characters of Text into a new document. With bTakeText the document
// takes Text on success (the caller keeps it on failure); without it Text is copied first.
// ErrorLine / ErrorColumn receive the position of a syntax error when not null.
HRESULT __stdcall GunXMLParse(wchar_t* text, int length, bool takeText, CXmlDocument** document,
                              int* errorLine, int* errorColumn);

// 0x10037bf0 in the "C" locale (the library never calls setlocale): case-insensitive compare that
// folds A-Z only. Returns 0 for equal names.
int GunStrICmp(const char* left, const char* right);
