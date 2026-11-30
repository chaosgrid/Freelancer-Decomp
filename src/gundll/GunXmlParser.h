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
struct FXmlNode
{
    // 0x1001d100: every member zero, Magic 'TLMX', Parent set.
    explicit FXmlNode(FXmlNode* ParentIn);
    // 0x1001d130: Magic 'LMXD'; frees the two arrays.
    void Free();

    unsigned long Magic;        // +0x00 'TLMX' (0x584d4c54) while alive
    char* Name;                 // +0x04
    wchar_t* Text;              // +0x08 the last text of the element; no message reads it
    unsigned long AttrCount;    // +0x0c
    char** Names;               // +0x10 null when AttrCount is 0
    wchar_t** Values;           // +0x14 null when AttrCount is 0
    FXmlNode* Next;             // +0x18 next sibling
    FXmlNode* FirstChild;       // +0x1c
    FXmlNode* Parent;           // +0x20
};

constexpr unsigned long GunXmlNodeMagic = 0x584d4c54;     // 'TLMX'
constexpr unsigned long GunXmlNodeFreed = 0x44584d4c;     // 'LMXD'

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
    virtual HRESULT __stdcall GetName(FXmlNode* Node, char** Name);
    // +0x04 0x1001d590
    virtual HRESULT __stdcall GetAttrCount(FXmlNode* Node, unsigned long* Count);
    // +0x08 0x1001d5c0: 0xC1121C03 when Index is not below the count.
    virtual HRESULT __stdcall GetAttrAt(FXmlNode* Node, unsigned long Index, char** Name, wchar_t** Value);
    // +0x0c 0x1001d290: the same as GetAttr (a jump to slot +0x10).
    virtual HRESULT __stdcall GetAttrStr(FXmlNode* Node, const char* Name, wchar_t** Value);
    // +0x10 0x1001d2a0: the first attribute whose name matches case-insensitively; 0xC1120007
    // when there is none. Value points into the document.
    virtual HRESULT __stdcall GetAttr(FXmlNode* Node, const char* Name, wchar_t** Value);
    // +0x14 0x1001d340: GetAttr, then the decimal number (0x10002480).
    virtual HRESULT __stdcall GetAttrInt(FXmlNode* Node, const char* Name, int* Value);
    // +0x18 0x1001d380: GetAttr, then CLSIDFromString into a local GUID; the result is not
    // written to Guid (retail defect; no caller).
    virtual HRESULT __stdcall GetAttrGuid(FXmlNode* Node, const char* Name, GUID* Guid);
    // +0x1c 0x1001d3c0: GetAttrStr, then the hexadecimal number (0x100025a0).
    virtual HRESULT __stdcall GetAttrHex(FXmlNode* Node, const char* Name, int* Value);
    // +0x20 0x1001d400: the same code as +0x1c.
    virtual HRESULT __stdcall GetAttrHex2(FXmlNode* Node, const char* Name, int* Value);
    // +0x24 0x1001d440
    virtual HRESULT __stdcall GetText(FXmlNode* Node, wchar_t** Text);
    // +0x28 0x1001d470
    virtual HRESULT __stdcall GetChildCount(FXmlNode* Node, unsigned long* Count);
    // +0x2c 0x1001d4c0: 0xC1121C03 when there is no child Index. With no child at all and Index
    // above 0 the original reads through a null pointer; every caller asks only for indexes
    // below GetChildCount.
    virtual HRESULT __stdcall GetChild(FXmlNode* Node, unsigned long Index, FXmlNode** Child);
    // +0x30 0x1001d520: the first child whose name matches case-insensitively; 0xC1121C04 when
    // there is none.
    virtual HRESULT __stdcall GetChildByName(FXmlNode* Node, const char* Name, FXmlNode** Child);
    // +0x34 0x1001d620: writes the tree as text (Buffer null: Length receives the size needed).
    virtual HRESULT __stdcall Serialize(wchar_t* Buffer, int MaxChars, int* Length);

    // 0x1001d970: the document takes the text buffer.
    static HRESULT __stdcall SetText(CXmlDocument* Document, wchar_t* Text);
    // 0x1001da50: adds an element under the current one and makes it current.
    static HRESULT __stdcall OpenElement(CXmlDocument* Document, char* Name, unsigned long AttrCount,
                                         char** Names, wchar_t** Values);
    // 0x1001daa0: the parent of the current element becomes current.
    static HRESULT __stdcall CloseElement(CXmlDocument* Document);
    // 0x1001dac0: Text becomes the current element's text.
    static HRESULT __stdcall SetNodeText(CXmlDocument* Document, wchar_t* Text);

    FXmlNode* Root;      // +0x04
    FXmlNode* Current;   // +0x08 the open element while parsing
    wchar_t* TextBuffer; // +0x0c the received text, owned

private:
    // 0x1001d210: frees Node, its siblings and their subtrees.
    static void __stdcall FreeTree(CXmlDocument* Document, FXmlNode* Node);
    // 0x1001d980: a new node with Parent; it becomes the root when there is none (Parent must be
    // null then), else the last child of Parent (Parent must not be null). E_INVALIDARG frees
    // the node and its two arrays.
    static HRESULT __stdcall AddNode(CXmlDocument* Document, FXmlNode** Node, FXmlNode* Parent, char* Name,
                                     unsigned long AttrCount, char** Names, wchar_t** Values);
    // 0x1001d680: the characters WriteNode writes for Node and its following siblings.
    static int __stdcall MeasureNode(CXmlDocument* Document, FXmlNode* Node);
    // 0x1001d740: writes Node and its following siblings.
    static HRESULT __stdcall WriteNode(CXmlDocument* Document, FXmlNode* Node, wchar_t* Buffer, int MaxChars,
                                       int* Length);
};

// 0x1001cca0: destroys and frees the document; null is allowed. Always S_OK.
HRESULT __stdcall GunXmlRelease(CXmlDocument* Document);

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
    virtual HRESULT __stdcall StartElement(wchar_t* Name, unsigned long NameLength, unsigned long Count,
                                           wchar_t** Starts, unsigned long* Lengths);
    // +0x04 0x1001cec0: pops the element; for an end tag (NameLength not 0) its name must equal
    // the open one, compared case-sensitively (0xC1121C02).
    virtual HRESULT __stdcall EndElement(wchar_t* Name, unsigned long NameLength);
    // +0x08 0x1001cf70: decodes the text in place and stores it in the current element.
    virtual HRESULT __stdcall Text(wchar_t* Start, unsigned long Length);

    // 0x1001cce0
    static HRESULT __stdcall SetDocument(CXmlSaxHandler* Handler, CXmlDocument* Document);
    // 0x1001ccf0: 0xC1121C02 while an element is still open.
    static HRESULT __stdcall Finish(CXmlSaxHandler* Handler);

    CXmlDocument* Document;        // +0x04
    char* Stack[0x80];             // +0x08 names of the open elements
    unsigned long Depth;           // +0x208

private:
    // 0x1001d0a0: 0xC1121C05 when 0x80 elements are open.
    HRESULT Push(char* Name);
    // 0x1001d0d0: 0xC1121C02 when no element is open.
    HRESULT Pop(char** Name);
};

// 0x1001cfb0: replaces the four entities in Text (Length characters) in place and writes the NUL;
// 0xC1121C06 for any other '&'. Length and Text without '&' are left alone (OutLength is then
// not written).
HRESULT __stdcall GunXmlDecodeEntities(wchar_t* Text, unsigned long Length, unsigned long* OutLength);

// Token codes of CXmlLexer::NextToken.
enum EXmlToken
{
    XmlToken_Space = 0,      // whitespace run
    XmlToken_Open = 1,       // "<"
    XmlToken_Close = 2,      // ">"
    XmlToken_EndOpen = 3,    // "</"
    XmlToken_EmptyClose = 4, // "/>"
    XmlToken_Equals = 5,     // "="
    XmlToken_Quote = 6,      // '"'
    XmlToken_Name = 7,
    XmlToken_Value = 8,
    XmlToken_Text = 9,
    XmlToken_End = 10,
    XmlToken_More = 11,      // internal: keep scanning
    XmlToken_Error = 12,
};

// The lexer and grammar, 0x440 bytes, built on the stack of GunXmlParse.
class CXmlLexer
{
public:
    // 0x1002e2a0
    CXmlLexer();
    // 0x1002e2e0: E_INVALIDARG for a null handler; fills the character classes once.
    HRESULT Init(CXmlSaxHandler* HandlerIn);
    // 0x1002e320: parses Length characters of Text (Length 0: nothing, S_OK).
    HRESULT Parse(wchar_t* Text, int Length);
    // 0x1002e380: line and column of the last failure.
    HRESULT GetErrorPos(int* Line, int* Column);

    unsigned long State;          // +0x00 scanner state 0..9
    wchar_t* Base;                // +0x04
    wchar_t* Cursor;              // +0x08 the end sentinel once the text is used up
    int Length;                   // +0x0c
    int Index;                    // +0x10
    int Line;                     // +0x14
    int LineStart;                // +0x18
    int ErrorLine;                // +0x1c
    int ErrorColumn;              // +0x20
    int Token;                    // +0x24 the token the grammar looks at
    CXmlSaxHandler* Handler;      // +0x28
    wchar_t* TokenStart;          // +0x2c
    int TokenLength;              // +0x30
    wchar_t* Starts[0x80];        // +0x34 attribute names and values of the element
    unsigned long Lengths[0x80];  // +0x234
    unsigned long Count;          // +0x434 entries in Starts / Lengths
    wchar_t* ElementName;         // +0x438
    unsigned long ElementLength;  // +0x43c

private:
    // 0x1002e3a0: records the position; returns Result.
    HRESULT Fail(HRESULT Result);
    // Steps back one character (inlined by every scanner, e.g. 0x1002e465..0x1002e483).
    void Unget();

    int ScanPunct();              // 0x1002e3e0 state 4, punctuation
    int ScanAfterOpen();          // 0x1002e450 state 7, after '<'
    int ScanAfterSlash();         // 0x1002e490 state 8, after '/'
    int ScanValue();              // 0x1002e4e0 state 5
    int ScanCloseQuote();         // 0x1002e560 state 6
    int ScanSpace(unsigned long NextState); // 0x1002e580 states 0 and 1
    int ScanName();               // 0x1002e5e0 state 9
    int ScanContent();            // 0x1002e650 state 2
    int ScanText();               // 0x1002e6a0 state 3
    int ScanTag();                // 0x1002e6d0 state 4
    // 0x1002e750: the next token.
    int NextToken();

    HRESULT Document();                   // 0x1002e900
    HRESULT Element(int TokenIn);         // 0x1002e940
    HRESULT ElementHead(int TokenIn);     // 0x1002e980
    HRESULT ElementTail(int TokenIn);     // 0x1002e9f0
    HRESULT Content(int TokenIn);         // 0x1002eae0
    HRESULT TextContent(int TokenIn);     // 0x1002eb50
    HRESULT Children(int TokenIn);        // 0x1002ebc0
    HRESULT ChildElement(int TokenIn);    // 0x1002ec10
    HRESULT AttrList(int TokenIn);        // 0x1002ec50
    HRESULT AttrNext(int TokenIn);        // 0x1002ec90
    HRESULT AttrName(int TokenIn);        // 0x1002ece0
    HRESULT AttrEquals(int TokenIn);      // 0x1002ed60
    HRESULT AttrValue(int TokenIn);       // 0x1002eda0
    HRESULT EndTag(int TokenIn);          // 0x1002ee70
    HRESULT EndTagClose(int TokenIn);     // 0x1002eee0
};

// 0x1002e870: the character classes of the lexer (.bss 0x10075068): 0 whitespace, 1 < > = /,
// 2 letters, 3 digits, 4 '"', 5 '_', 6 anything else, 7 NUL.
void GunXmlInitCharClasses();

// 0x1001cb50: parses Length characters of Text into a new document. With bTakeText the document
// takes Text on success (the caller keeps it on failure); without it Text is copied first.
// ErrorLine / ErrorColumn receive the position of a syntax error when not null.
HRESULT __stdcall GunXmlParse(wchar_t* Text, int Length, bool bTakeText, CXmlDocument** Document,
                              int* ErrorLine, int* ErrorColumn);

// 0x10037bf0 in the "C" locale (the library never calls setlocale): case-insensitive compare that
// folds A-Z only. Returns 0 for equal names.
int GunStrICmp(const char* Left, const char* Right);
