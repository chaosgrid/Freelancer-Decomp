// The XML reader: lexer and grammar, the handler that builds the element tree, the document with
// its field accessors, and the writer that turns a parsed tree back into text.
//
// Retail: gundll.dll, document and handler (0x1001cb50..0x1001dadf), lexer (0x1002e2a0..
// 0x1002ef2f).

#include "GunXmlParser.h"

#include "GunMemory.h"
#include "GunText.h"
#include "GunXmlWriter.h"
#include "GunDll/Protocol.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>

namespace
{
    // .bss 0x10075068: 0x101 classes, filled once by GunXMLInitCharClasses (flag 0x1007546e).
    int g_XMLCharClass[0x101];
    bool g_XMLCharClassReady = false;

    // .bss 0x1007546c: the character the cursor points at once the text is used up.
    wchar_t g_XMLEndOfText = 0;

    enum XMLCharClass
    {
        XML_CLASS_SPACE = 0,
        XML_CLASS_PUNCT = 1,
        XML_CLASS_LETTER = 2,
        XML_CLASS_DIGIT = 3,
        XML_CLASS_QUOTE = 4,
        XML_CLASS_UNDERSCORE = 5,
        XML_CLASS_OTHER = 6,
        XML_CLASS_NUL = 7,
    };

    // The format and length table of the tree writer (.data 0x10050cd0): each entry a format and
    // the characters it adds besides its strings.
    const wchar_t g_XMLTreeOpen[] = L"<%hs ";          // 0x10050c18, 2
    const wchar_t g_XMLTreeAttr[] = L"%hs=\"%ls\" ";   // 0x10050d08, 4
    const wchar_t g_XMLTreeEmpty[] = L"/>";            // 0x100502b0, 2
    const wchar_t g_XMLTreeClose[] = L">";             // 0x100502fc, 1
    const wchar_t g_XMLTreeEnd[] = L"</%hs>";          // 0x10050cf8, 3
    const int XML_TREE_OPEN_LENGTH = 2;
    const int XML_TREE_ATTR_LENGTH = 4;
    const int XML_TREE_EMPTY_LENGTH = 2;
    const int XML_TREE_CLOSE_LENGTH = 1;
    const int XML_TREE_END_LENGTH = 3;

    // One entity of 0x10050c70: the characters after '&' (';' included) and what they stand for.
    struct FXMLEntity
    {
        wchar_t name[8];
        unsigned long length;
        wchar_t character;
    };

    const FXMLEntity g_XMLEntities[4] = {
        {L"quot;", 5, L'"'},
        {L"amp;", 4, L'&'},
        {L"lt;", 3, L'<'},
        {L"gt;", 3, L'>'},
    };
}

int GunStrICmp(const char* left, const char* right)
{
    int leftChar;
    int rightChar;
    do
    {
        leftChar = (unsigned char)(*left++);
        rightChar = (unsigned char)(*right++);
        if (leftChar >= 'A' && leftChar <= 'Z')
            leftChar += 'a' - 'A';
        if (rightChar >= 'A' && rightChar <= 'Z')
            rightChar += 'a' - 'A';
    } while (leftChar != 0 && leftChar == rightChar);
    return leftChar - rightChar;
}

// ---------------------------------------------------------------------------------------------
// Nodes and the document
// ---------------------------------------------------------------------------------------------

// 0x1001d100
FXMLNode::FXMLNode(FXMLNode* parentIn)
{
    m_Name = nullptr;
    m_Text = nullptr;
    m_AttrCount = 0;
    m_Names = nullptr;
    m_Values = nullptr;
    m_Next = nullptr;
    m_FirstChild = nullptr;
    m_Magic = GUN_XML_NODE_MAGIC;
    m_Parent = parentIn;
}

// 0x1001d130
void FXMLNode::Free()
{
    m_Magic = GUN_XML_NODE_FREED;
    GunFree(m_Names);
    GunFree(m_Values);
}

// 0x1001d150
CXmlDocument::CXmlDocument()
{
    m_Root = nullptr;
    m_Current = nullptr;
    m_TextBuffer = nullptr;
}

// 0x1001d170
CXmlDocument::~CXmlDocument()
{
    GunFree(m_TextBuffer);
    if (m_Root == nullptr)
        return;

    if (m_Root->m_FirstChild != nullptr)
    {
        FreeTree(this, m_Root->m_FirstChild);
        m_Root->m_FirstChild = nullptr;
    }
    FXMLNode* const node = m_Root;
    if (node != nullptr)
    {
        node->Free();
        GunFree(node);
    }
    m_Root = nullptr;
}

// 0x1001cca0
HRESULT __stdcall GunXMLRelease(CXmlDocument* document)
{
    if (document != nullptr)
    {
        document->~CXmlDocument();
        GunFree(document);
    }
    return S_OK;
}

// 0x1001d210
void __stdcall CXmlDocument::FreeTree(CXmlDocument* document, FXMLNode* node)
{
    while (node != nullptr)
    {
        if (node->m_FirstChild != nullptr)
        {
            FreeTree(document, node->m_FirstChild);
            node->m_FirstChild = nullptr;
        }
        FXMLNode* const next = node->m_Next;
        node->m_Next = nullptr;
        node->Free();
        GunFree(node);
        node = next;
    }
}

// 0x1001d260
HRESULT __stdcall CXmlDocument::GetName(FXMLNode* node, char** name)
{
    if (node == nullptr)
        node = m_Root;
    if (node->m_Magic != GUN_XML_NODE_MAGIC)
        return E_INVALIDARG;
    *name = node->m_Name;
    return S_OK;
}

// 0x1001d590
HRESULT __stdcall CXmlDocument::GetAttrCount(FXMLNode* node, unsigned long* count)
{
    if (node == nullptr)
        node = m_Root;
    if (node->m_Magic != GUN_XML_NODE_MAGIC)
        return E_INVALIDARG;
    *count = node->m_AttrCount;
    return S_OK;
}

// 0x1001d5c0
HRESULT __stdcall CXmlDocument::GetAttrAt(FXMLNode* node, unsigned long index, char** name, wchar_t** value)
{
    if (node == nullptr)
        node = m_Root;
    if (node->m_Magic != GUN_XML_NODE_MAGIC)
        return E_INVALIDARG;
    if (index >= node->m_AttrCount)
        return GUN_E_XML_BADINDEX;
    *name = node->m_Names[index];
    *value = node->m_Values[index];
    return S_OK;
}

// 0x1001d290
HRESULT __stdcall CXmlDocument::GetAttrStr(FXMLNode* node, const char* name, wchar_t** value)
{
    return GetAttr(node, name, value);
}

// 0x1001d2a0
HRESULT __stdcall CXmlDocument::GetAttr(FXMLNode* node, const char* name, wchar_t** value)
{
    if (node == nullptr)
        node = m_Root;
    if (node->m_Magic != GUN_XML_NODE_MAGIC)
        return E_INVALIDARG;
    if (node->m_Names == nullptr)
        return GUN_E_ATTRIBUTENOTFOUND;
    for (unsigned long index = 0; index < node->m_AttrCount; ++index)
    {
        if (GunStrICmp(name, node->m_Names[index]) != 0)
            continue;

        wchar_t* const found = node->m_Values[index];
        if (found == nullptr)
            return GUN_E_ATTRIBUTENOTFOUND;
        *value = found;
        return S_OK;
    }
    return GUN_E_ATTRIBUTENOTFOUND;
}

// 0x1001d340
HRESULT __stdcall CXmlDocument::GetAttrInt(FXMLNode* node, const char* name, int* value)
{
    wchar_t* text;
    HRESULT result = GetAttr(node, name, &text);
    if (result < 0)
        return result;
    int number;
    result = GunParseDecimalW(text, &number);
    if (result >= 0)
        *value = number;
    return result;
}

// 0x1001d380
HRESULT __stdcall CXmlDocument::GetAttrGUID(FXMLNode* node, const char* name, GUID* guid)
{
    (void)guid;
    wchar_t* text;
    HRESULT result = GetAttr(node, name, &text);
    if (result < 0)
        return result;
    GUID local;
    return CLSIDFromString(text, &local);
}

// 0x1001d3c0
HRESULT __stdcall CXmlDocument::GetAttrHex(FXMLNode* node, const char* name, int* value)
{
    wchar_t* text;
    HRESULT result = GetAttrStr(node, name, &text);
    if (result < 0)
        return result;
    int number;
    result = GunParseHexW(text, &number);
    if (result >= 0)
        *value = number;
    return result;
}

// 0x1001d400
HRESULT __stdcall CXmlDocument::GetAttrHex2(FXMLNode* node, const char* name, int* value)
{
    wchar_t* text;
    HRESULT result = GetAttrStr(node, name, &text);
    if (result < 0)
        return result;
    int number;
    result = GunParseHexW(text, &number);
    if (result >= 0)
        *value = number;
    return result;
}

// 0x1001d440
HRESULT __stdcall CXmlDocument::GetText(FXMLNode* node, wchar_t** text)
{
    if (node == nullptr)
        node = m_Root;
    if (node->m_Magic != GUN_XML_NODE_MAGIC)
        return E_INVALIDARG;
    *text = node->m_Text;
    return S_OK;
}

// 0x1001d470
HRESULT __stdcall CXmlDocument::GetChildCount(FXMLNode* node, unsigned long* count)
{
    if (node == nullptr)
        node = m_Root;
    if (node->m_Magic != GUN_XML_NODE_MAGIC)
        return E_INVALIDARG;
    unsigned long number = 0;
    for (FXMLNode* child = node->m_FirstChild; child != nullptr; child = child->m_Next)
        ++number;
    *count = number;
    return S_OK;
}

// 0x1001d4c0
HRESULT __stdcall CXmlDocument::GetChild(FXMLNode* node, unsigned long index, FXMLNode** child)
{
    if (node == nullptr)
        node = m_Root;
    if (node->m_Magic != GUN_XML_NODE_MAGIC)
        return E_INVALIDARG;
    FXMLNode* found = node->m_FirstChild;
    for (unsigned long step = 0; step < index; ++step)
    {
        found = found->m_Next;
        if (found == nullptr)
            return GUN_E_XML_BADINDEX;
    }
    if (found == nullptr)
        return GUN_E_XML_BADINDEX;
    *child = found;
    return S_OK;
}

// 0x1001d520
HRESULT __stdcall CXmlDocument::GetChildByName(FXMLNode* node, const char* name, FXMLNode** child)
{
    if (node == nullptr)
        node = m_Root;
    if (node->m_Magic != GUN_XML_NODE_MAGIC)
        return E_INVALIDARG;
    for (FXMLNode* found = node->m_FirstChild; found != nullptr; found = found->m_Next)
    {
        if (GunStrICmp(name, found->m_Name) == 0)
        {
            *child = found;
            return S_OK;
        }
    }
    return GUN_E_XML_NOTFOUND;
}

// 0x1001d620
HRESULT __stdcall CXmlDocument::Serialize(wchar_t* buffer, int maxChars, int* length)
{
    if (buffer == nullptr)
    {
        *length = MeasureNode(this, m_Root);
        return S_OK;
    }
    int written = 0;
    const HRESULT result = WriteNode(this, m_Root, buffer, maxChars, &written);
    if (result >= 0)
        *length = written;
    return result;
}

// 0x1001d680
int __stdcall CXmlDocument::MeasureNode(CXmlDocument* document, FXMLNode* node)
{
    int size = (int)strlen(node->m_Name) + XML_TREE_OPEN_LENGTH;
    for (unsigned long index = 0; index < node->m_AttrCount; ++index)
    {
        unsigned long valueLength;
        GunXMLEscapeTree(document, node->m_Values[index], nullptr, &valueLength);
        size += (int)strlen(node->m_Names[index]) + XML_TREE_ATTR_LENGTH + (int)valueLength;
    }
    if (node->m_FirstChild == nullptr)
    {
        size += XML_TREE_EMPTY_LENGTH;
    }
    else
    {
        size += XML_TREE_CLOSE_LENGTH;
        size += MeasureNode(document, node->m_FirstChild);
        size += (int)strlen(node->m_Name) + XML_TREE_END_LENGTH;
    }
    if (node->m_Next != nullptr)
        size += MeasureNode(document, node->m_Next);
    return size;
}

// 0x1001d740. The space left for children and siblings is computed from MaxChars and what this
// call has written, as the original does (0x1001d87a..0x1001d88f).
HRESULT __stdcall CXmlDocument::WriteNode(CXmlDocument* document, FXMLNode* node, wchar_t* buffer, int maxChars,
                                          int* length)
{
    HRESULT result = S_OK;
    wchar_t* escaped = nullptr;
    if (maxChars <= 0)
        return GUN_E_BUFFERTOOSMALL;
    int written = _snwprintf(buffer, maxChars, g_XMLTreeOpen, node->m_Name);
    if (written < 0)
        return GUN_E_BUFFERTOOSMALL;
    int left = maxChars - written;
    wchar_t* out = buffer + written;
    for (unsigned long index = 0; index < node->m_AttrCount; ++index)
    {
        result = GunXMLEscapeTree(document, node->m_Values[index], &escaped, nullptr);
        if (result < 0)
            return result;
        written = _snwprintf(out, left, g_XMLTreeAttr, node->m_Names[index], escaped);
        if (node->m_Values[index] != escaped)
            GunFree(escaped);
        escaped = nullptr;
        if (written < 0)
            return GUN_E_BUFFERTOOSMALL;
        left -= written;
        out += written;
    }
    if (node->m_FirstChild == nullptr)
    {
        written = _snwprintf(out, left, g_XMLTreeEmpty);
        if (written < 0)
            return GUN_E_BUFFERTOOSMALL;
    }
    else
    {
        written = _snwprintf(out, left, g_XMLTreeClose);
        if (written < 0)
            return GUN_E_BUFFERTOOSMALL;
        out += written;
        left -= written;
        int childLength = 0;
        result = WriteNode(document, node->m_FirstChild, out, maxChars - (int)(out - buffer), &childLength);
        if (result < 0)
            return result;
        left -= childLength;
        out += childLength;
        written = _snwprintf(out, left, g_XMLTreeEnd, node->m_Name);
        if (written < 0)
            return GUN_E_BUFFERTOOSMALL;
    }
    out += written;
    if (node->m_Next != nullptr)
    {
        int siblingLength = 0;
        result = WriteNode(document, node->m_Next, out, maxChars - (int)(out - buffer), &siblingLength);
        if (result < 0)
            return result;
        out += siblingLength;
    }
    *length = (int)(out - buffer);
    return result;
}

// 0x1001d970
HRESULT __stdcall CXmlDocument::SetText(CXmlDocument* document, wchar_t* text)
{
    document->m_TextBuffer = text;
    return S_OK;
}

// 0x1001d980
HRESULT __stdcall CXmlDocument::AddNode(CXmlDocument* document, FXMLNode** nodeOut, FXMLNode* parent, char* name,
                                        unsigned long attrCount, char** names, wchar_t** values)
{
    FXMLNode* const node = new (std::nothrow) FXMLNode(parent);
    if (node == nullptr)
        return E_OUTOFMEMORY;
    node->m_Name = name;
    node->m_AttrCount = attrCount;
    node->m_Names = names;
    node->m_Values = values;
    if (document->m_Root == nullptr)
    {
        if (parent == nullptr)
        {
            document->m_Root = node;
            *nodeOut = node;
            return S_OK;
        }
    }
    else if (parent != nullptr)
    {
        if (parent->m_FirstChild == nullptr)
        {
            parent->m_FirstChild = node;
        }
        else
        {
            FXMLNode* last = parent->m_FirstChild;
            while (last->m_Next != nullptr)
                last = last->m_Next;
            last->m_Next = node;
        }
        *nodeOut = node;
        return S_OK;
    }
    // A second root, or a parent without a root. The arrays are freed here and again by
    // StartElement (0x1001ce8b); the lexer reads one element only, so no input reaches this.
    node->Free();
    GunFree(node);
    return E_INVALIDARG;
}

// 0x1001da50
HRESULT __stdcall CXmlDocument::OpenElement(CXmlDocument* document, char* name, unsigned long attrCount,
                                            char** names, wchar_t** values)
{
    FXMLNode* node = nullptr;
    const HRESULT result = AddNode(document, &node, document->m_Current, name, attrCount, names, values);
    if (result >= 0)
        document->m_Current = node;
    return result;
}

// 0x1001daa0
HRESULT __stdcall CXmlDocument::CloseElement(CXmlDocument* document)
{
    document->m_Current = document->m_Current->m_Parent;
    return S_OK;
}

// 0x1001dac0
HRESULT __stdcall CXmlDocument::SetNodeText(CXmlDocument* document, wchar_t* text)
{
    document->m_Current->m_Text = text;
    return S_OK;
}

// ---------------------------------------------------------------------------------------------
// Handler
// ---------------------------------------------------------------------------------------------

// 0x1001ccc0
CXmlSaxHandler::CXmlSaxHandler()
{
    m_Document = nullptr;
    m_Depth = 0;
}

// 0x1001cce0
HRESULT __stdcall CXmlSaxHandler::SetDocument(CXmlSaxHandler* handler, CXmlDocument* documentIn)
{
    handler->m_Document = documentIn;
    return S_OK;
}

// 0x1001ccf0
HRESULT __stdcall CXmlSaxHandler::Finish(CXmlSaxHandler* handler)
{
    return handler->m_Depth >= 1 ? GUN_E_XML_TAGMISMATCH : S_OK;
}

// 0x1001d0a0
HRESULT CXmlSaxHandler::Push(char* name)
{
    if (m_Depth >= 0x80)
        return GUN_E_XML_NESTING;
    m_Stack[m_Depth] = name;
    ++m_Depth;
    return S_OK;
}

// 0x1001d0d0
HRESULT CXmlSaxHandler::Pop(char** name)
{
    if (m_Depth < 1)
        return GUN_E_XML_TAGMISMATCH;
    --m_Depth;
    *name = m_Stack[m_Depth];
    return S_OK;
}

// 0x1001cd10. The NUL written behind each name and value replaces a character the lexer has
// already passed. Every attribute name is checked with the element name's length (0x1001cdc9
// reloads it), so only the element name is held to 0x7e characters; a longer attribute name
// fails in the ANSI conversion instead (its 0x80-byte buffer).
HRESULT __stdcall CXmlSaxHandler::StartElement(wchar_t* name, unsigned long nameLength, unsigned long count,
                                               wchar_t** starts, unsigned long* lengths)
{
    unsigned long narrowed = 0;
    char** names = nullptr;
    wchar_t** values = nullptr;
    name[nameLength] = L'\0';
    HRESULT result = GunNarrowInPlace(name, nameLength, &narrowed);
    if (result < 0)
        return result;
    unsigned long pairs = count;
    if (count != 0)
    {
        names = static_cast<char**>(GunAlloc(count * 4 + 4));
        if (names == nullptr)
        {
            result = E_OUTOFMEMORY;
            goto Cleanup;
        }
        values = static_cast<wchar_t**>(GunAlloc(count * 4 + 4));
        if (values == nullptr)
        {
            result = E_OUTOFMEMORY;
            goto Cleanup;
        }
        pairs = count >> 1;
        for (unsigned long index = 0; index < pairs; ++index)
        {
            wchar_t* const attrName = starts[index * 2];
            attrName[lengths[index * 2]] = L'\0';
            result = GunNarrowInPlace(attrName, nameLength, &narrowed);
            if (result < 0)
                goto Cleanup;
            names[index] = reinterpret_cast<char*>(attrName);
            wchar_t* const value = starts[index * 2 + 1];
            value[lengths[index * 2 + 1]] = L'\0';
            result = GunXMLDecodeEntities(value, lengths[index * 2 + 1], &narrowed);
            if (result < 0)
                goto Cleanup;
            values[index] = value;
        }
        names[pairs] = nullptr;
        values[pairs] = nullptr;
    }
    result = Push(reinterpret_cast<char*>(name));
    if (result < 0)
        goto Cleanup;
    result = CXmlDocument::OpenElement(m_Document, reinterpret_cast<char*>(name), pairs, names, values);
    if (result >= 0)
        return result;
Cleanup:
    if (names != nullptr)
        GunFree(names);
    if (values != nullptr)
        GunFree(values);
    return result;
}

// 0x1001cec0
HRESULT __stdcall CXmlSaxHandler::EndElement(wchar_t* name, unsigned long nameLength)
{
    char* open = nullptr;
    HRESULT result;
    if (nameLength == 0)
    {
        result = Pop(&open);
        if (result < 0)
            return result;
        return CXmlDocument::CloseElement(m_Document);
    }
    result = Pop(&open);
    if (result < 0)
        return result;
    name[nameLength] = L'\0';
    unsigned long narrowed;
    result = GunNarrowInPlace(name, nameLength, &narrowed);
    if (result < 0)
        return result;
    if (strcmp(reinterpret_cast<char*>(name), open) != 0)
        return GUN_E_XML_TAGMISMATCH;
    return CXmlDocument::CloseElement(m_Document);
}

// 0x1001cf70
HRESULT __stdcall CXmlSaxHandler::Text(wchar_t* start, unsigned long length)
{
    unsigned long decoded;
    start[length] = L'\0';
    const HRESULT result = GunXMLDecodeEntities(start, length, &decoded);
    if (result < 0)
        return result;
    return CXmlDocument::SetNodeText(m_Document, start);
}

// 0x1001cfb0. Text[Length] is NUL (the handler writes it first), so the comparisons never read
// past it.
HRESULT __stdcall GunXMLDecodeEntities(wchar_t* text, unsigned long length, unsigned long* outLength)
{
    if (length == 0)
        return S_OK;
    const wchar_t* const first = wcschr(text, L'&');
    if (first == nullptr)
        return S_OK;
    unsigned long in = (unsigned long)(first - text);
    unsigned long out = in;
    for (; in < length; ++in)
    {
        const wchar_t character = text[in];
        if (character != L'&')
        {
            text[out++] = character;
            continue;
        }
        unsigned long entity = 0;
        for (; entity < 4; ++entity)
        {
            const FXMLEntity& candidate = g_XMLEntities[entity];
            if (text[in + 1] == candidate.name[0] && wcsncmp(&text[in + 1], candidate.name, candidate.length) == 0)
                break;
        }
        if (entity >= 4)
            return GUN_E_XML_AMPERSAND;
        text[out++] = g_XMLEntities[entity].character;
        in += g_XMLEntities[entity].length;
    }
    text[out] = L'\0';
    *outLength = out;
    return S_OK;
}

// ---------------------------------------------------------------------------------------------
// Lexer
// ---------------------------------------------------------------------------------------------

// 0x1002e870
void GunXMLInitCharClasses()
{
    for (int index = 0; index < 0x101; ++index)
        g_XMLCharClass[index] = XML_CLASS_OTHER;
    g_XMLCharClass['<'] = XML_CLASS_PUNCT;
    g_XMLCharClass['>'] = XML_CLASS_PUNCT;
    g_XMLCharClass['='] = XML_CLASS_PUNCT;
    g_XMLCharClass['/'] = XML_CLASS_PUNCT;
    g_XMLCharClass[' '] = XML_CLASS_SPACE;
    g_XMLCharClass['\t'] = XML_CLASS_SPACE;
    g_XMLCharClass['\n'] = XML_CLASS_SPACE;
    g_XMLCharClass['\r'] = XML_CLASS_SPACE;
    g_XMLCharClass['"'] = XML_CLASS_QUOTE;
    g_XMLCharClass['_'] = XML_CLASS_UNDERSCORE;
    for (int index = 0; index < 26; ++index)
    {
        g_XMLCharClass['a' + index] = XML_CLASS_LETTER;
        g_XMLCharClass['A' + index] = XML_CLASS_LETTER;
    }
    for (int index = 0; index < 10; ++index)
        g_XMLCharClass['0' + index] = XML_CLASS_DIGIT;
    g_XMLCharClass[0] = XML_CLASS_NUL;
}

// 0x1002e2a0
XMLLexer::XMLLexer()
{
    m_State = 2;
    m_Line = 1;
    m_LineStart = 0;
    m_ErrorLine = 0;
    m_ErrorColumn = 0;
    m_Cursor = nullptr;
    m_Token = 0;
    m_TokenStart = nullptr;
    m_Base = nullptr;
    m_TokenLength = 0;
    m_Handler = nullptr;
    m_ElementName = nullptr;
    m_ElementLength = 0;
    m_Count = 0;
}

// 0x1002e2e0
HRESULT XMLLexer::Init(CXmlSaxHandler* handlerIn)
{
    if (handlerIn == nullptr)
        return E_INVALIDARG;
    m_Handler = handlerIn;
    if (!g_XMLCharClassReady)
    {
        GunXMLInitCharClasses();
        g_XMLCharClassReady = true;
    }
    return S_OK;
}

// 0x1002e320
HRESULT XMLLexer::Parse(wchar_t* text, int lengthIn)
{
    m_State = 2;
    m_Line = 1;
    m_LineStart = 0;
    m_Token = 0;
    m_Count = 0;
    m_Base = text;
    m_Cursor = text;
    m_Length = lengthIn;
    m_TokenStart = text;
    m_Index = -1;
    if (lengthIn == 0)
        return S_OK;
    return Document();
}

// 0x1002e380
HRESULT XMLLexer::GetErrorPos(int* lineOut, int* columnOut)
{
    if (lineOut != nullptr)
        *lineOut = m_ErrorLine;
    if (columnOut != nullptr)
        *columnOut = m_ErrorColumn;
    return S_OK;
}

// 0x1002e3a0. For a syntax error the original also copies up to 15 characters from the cursor
// into a local buffer that nothing reads (0x1002e3ca); that copy is left out.
HRESULT XMLLexer::Fail(HRESULT result)
{
    m_ErrorLine = m_Line;
    m_ErrorColumn = m_Index - m_LineStart;
    return result;
}

void XMLLexer::Unget()
{
    if (m_Index >= 0)
    {
        --m_Index;
        m_Cursor = m_Base + m_Index;
    }
    if (m_Cursor[1] == L'\n')
        --m_Line;
}

// 0x1002e3e0
int XMLLexer::ScanPunct()
{
    switch (*m_Cursor)
    {
    case L'/':
        m_State = 8;
        return XML_TOKEN_MORE;
    case L'<':
        m_State = 7;
        return XML_TOKEN_MORE;
    case L'=':
        return XML_TOKEN_EQUALS;
    case L'>':
        m_State = 2;
        return XML_TOKEN_CLOSE;
    default:
        return XML_TOKEN_ERROR;
    }
}

// 0x1002e450
int XMLLexer::ScanAfterOpen()
{
    m_State = 4;
    if (*m_Cursor == L'/')
        return XML_TOKEN_END_OPEN;
    Unget();
    return XML_TOKEN_OPEN;
}

// 0x1002e490
int XMLLexer::ScanAfterSlash()
{
    m_State = 2;
    if (*m_Cursor == L'>')
    {
        m_TokenStart = m_Cursor + 1;
        return XML_TOKEN_EMPTY_CLOSE;
    }
    Unget();
    return XML_TOKEN_ERROR;
}

// 0x1002e4e0
int XMLLexer::ScanValue()
{
    const wchar_t character = *m_Cursor;
    if (character == L'"')
    {
        m_TokenLength = (int)(m_Cursor - m_TokenStart);
        m_State = 6;
        Unget();
        return XML_TOKEN_VALUE;
    }
    if (character != L'<')
        return XML_TOKEN_MORE;
    Unget();
    return XML_TOKEN_ERROR;
}

// 0x1002e560
int XMLLexer::ScanCloseQuote()
{
    m_State = 4;
    return *m_Cursor == L'"' ? XML_TOKEN_QUOTE : XML_TOKEN_ERROR;
}

// 0x1002e580
int XMLLexer::ScanSpace(unsigned long nextState)
{
    const wchar_t character = *m_Cursor;
    if (character <= 0x7f && g_XMLCharClass[character] == XML_CLASS_SPACE)
        return XML_TOKEN_MORE;
    if (character != 0)
        Unget();
    m_State = nextState;
    return XML_TOKEN_SPACE;
}

// 0x1002e5e0
int XMLLexer::ScanName()
{
    const wchar_t character = *m_Cursor;
    if (character > 0x7f)
        return XML_TOKEN_ERROR;
    const int classValue = g_XMLCharClass[character];
    if (classValue == XML_CLASS_LETTER || classValue == XML_CLASS_DIGIT || classValue == XML_CLASS_UNDERSCORE)
        return XML_TOKEN_MORE;
    m_TokenLength = (int)(m_Cursor - m_TokenStart);
    Unget();
    m_State = 4;
    return XML_TOKEN_NAME;
}

// 0x1002e650
int XMLLexer::ScanContent()
{
    const wchar_t character = *m_Cursor;
    if (character <= 0x7f)
    {
        if (g_XMLCharClass[character] == XML_CLASS_SPACE)
        {
            m_State = 0;
            return XML_TOKEN_MORE;
        }
        if (character == L'<')
        {
            m_State = 7;
            return XML_TOKEN_MORE;
        }
    }
    m_TokenStart = m_Cursor;
    m_State = 3;
    return XML_TOKEN_MORE;
}

// 0x1002e6a0
int XMLLexer::ScanText()
{
    if (*m_Cursor == L'<')
    {
        m_TokenLength = (int)(m_Cursor - m_TokenStart);
        m_State = 7;
        return XML_TOKEN_TEXT;
    }
    return XML_TOKEN_MORE;
}

// 0x1002e6d0
int XMLLexer::ScanTag()
{
    const wchar_t character = *m_Cursor;
    if (character > 0x7f)
        return XML_TOKEN_ERROR;
    switch (g_XMLCharClass[character])
    {
    case XML_CLASS_SPACE:
        m_State = 1;
        return XML_TOKEN_MORE;
    case XML_CLASS_PUNCT:
        return ScanPunct();
    case XML_CLASS_LETTER:
        m_TokenStart = m_Cursor;
        m_State = 9;
        return XML_TOKEN_MORE;
    case XML_CLASS_QUOTE:
        m_TokenStart = m_Cursor + 1;
        m_State = 5;
        return XML_TOKEN_QUOTE;
    case XML_CLASS_NUL:
        return XML_TOKEN_END;
    default:
        return XML_TOKEN_ERROR;
    }
}

// 0x1002e750. Running out of text sets the cursor to the end sentinel, a NUL outside the
// buffer; a step back from there returns to the last character, which is then read again.
int XMLLexer::NextToken()
{
    while (m_Cursor != &g_XMLEndOfText)
    {
        const int next = m_Index + 1;
        if (next < m_Length)
        {
            m_Index = next;
            m_Cursor = m_Base + next;
        }
        else
        {
            m_Cursor = &g_XMLEndOfText;
        }
        if (*m_Cursor == L'\n')
        {
            ++m_Line;
            m_LineStart = m_Index - 1;
        }
        int result;
        switch (m_State)
        {
        case 0:
            result = ScanSpace(2);
            break;
        case 1:
            result = ScanSpace(4);
            break;
        case 2:
            result = ScanContent();
            break;
        case 3:
            result = ScanText();
            break;
        case 4:
            result = ScanTag();
            break;
        case 5:
            result = ScanValue();
            break;
        case 6:
            result = ScanCloseQuote();
            break;
        case 7:
            result = ScanAfterOpen();
            break;
        case 8:
            result = ScanAfterSlash();
            break;
        case 9:
            result = ScanName();
            break;
        default:
            return XML_TOKEN_ERROR;
        }
        if (result != XML_TOKEN_MORE)
            return result;
    }
    if (m_State == 0)
    {
        m_State = 2;
        return XML_TOKEN_SPACE;
    }
    if (m_State == 2)
        return XML_TOKEN_END;
    m_State = 2;
    return XML_TOKEN_ERROR;
}

// 0x1002e900: whitespace, then one element; whatever follows the element is not read.
HRESULT XMLLexer::Document()
{
    m_Token = NextToken();
    if (m_Token == XML_TOKEN_SPACE)
        m_Token = NextToken();
    if (m_Token == XML_TOKEN_OPEN)
        return Element(m_Token);
    return Fail(GUN_E_XML_SYNTAX);
}

// 0x1002e940
HRESULT XMLLexer::Element(int tokenIn)
{
    if (tokenIn != XML_TOKEN_OPEN)
        return Fail(GUN_E_XML_SYNTAX);
    const HRESULT result = ElementHead(XML_TOKEN_OPEN);
    if (result < 0)
        return result;
    return ElementTail(m_Token);
}

// 0x1002e980
HRESULT XMLLexer::ElementHead(int tokenIn)
{
    if (tokenIn != XML_TOKEN_OPEN)
        return Fail(GUN_E_XML_SYNTAX);
    m_Token = NextToken();
    if (m_Token != XML_TOKEN_NAME)
        return Fail(GUN_E_XML_SYNTAX);
    m_ElementLength = m_TokenLength;
    m_Count = 0;
    m_ElementName = m_TokenStart;
    m_Token = NextToken();
    return AttrList(m_Token);
}

// 0x1002e9f0. The token after '>' or "/>" is read before the handler sees the element.
HRESULT XMLLexer::ElementTail(int tokenIn)
{
    if (tokenIn == XML_TOKEN_CLOSE)
    {
        m_Token = NextToken();
        m_Starts[m_Count] = nullptr;
        HRESULT result = m_Handler->StartElement(m_ElementName, m_ElementLength, m_Count, m_Starts, m_Lengths);
        m_Count = 0;
        if (result < 0)
            return result;
        result = Content(m_Token);
        if (result < 0)
            return result;
        return EndTag(m_Token);
    }
    if (tokenIn != XML_TOKEN_EMPTY_CLOSE)
        return Fail(GUN_E_XML_SYNTAX);
    m_Token = NextToken();
    m_Starts[m_Count] = nullptr;
    const HRESULT result = m_Handler->StartElement(m_ElementName, m_ElementLength, m_Count, m_Starts, m_Lengths);
    m_Count = 0;
    if (result < 0)
        return result;
    return m_Handler->EndElement(nullptr, 0);
}

// 0x1002eae0
HRESULT XMLLexer::Content(int tokenIn)
{
    switch (tokenIn)
    {
    case XML_TOKEN_SPACE:
        m_Token = NextToken();
        if (m_Token == XML_TOKEN_OPEN || m_Token == XML_TOKEN_END_OPEN || m_Token == XML_TOKEN_TEXT)
            return TextContent(m_Token);
        return Fail(GUN_E_XML_SYNTAX);
    case XML_TOKEN_OPEN:
    case XML_TOKEN_END_OPEN:
    case XML_TOKEN_TEXT:
        return TextContent(tokenIn);
    default:
        return Fail(GUN_E_XML_SYNTAX);
    }
}

// 0x1002eb50. The handler's result for text is not used (0x1002eb8f returns 0).
HRESULT XMLLexer::TextContent(int tokenIn)
{
    if (tokenIn == XML_TOKEN_OPEN)
    {
        const HRESULT result = Element(XML_TOKEN_OPEN);
        if (result < 0)
            return result;
        return Children(m_Token);
    }
    if (tokenIn == XML_TOKEN_END_OPEN)
        return S_OK;
    if (tokenIn != XML_TOKEN_TEXT)
        return Fail(GUN_E_XML_SYNTAX);
    m_Token = NextToken();
    m_Handler->Text(m_TokenStart, m_TokenLength);
    return S_OK;
}

// 0x1002ebc0
HRESULT XMLLexer::Children(int tokenIn)
{
    if (tokenIn == XML_TOKEN_SPACE)
    {
        m_Token = NextToken();
        return ChildElement(m_Token);
    }
    if (tokenIn == XML_TOKEN_OPEN || tokenIn == XML_TOKEN_END_OPEN)
        return ChildElement(tokenIn);
    return Fail(GUN_E_XML_SYNTAX);
}

// 0x1002ec10. The original calls Children for the next sibling (0x1002ec44), which calls this
// function again: two calls deeper per sibling, so some 40,000 siblings from a server exhaust a
// 1 MB stack. The port takes the siblings in a loop that does what Children does.
HRESULT XMLLexer::ChildElement(int tokenIn)
{
    for (;;)
    {
        if (tokenIn == XML_TOKEN_END_OPEN)
            return S_OK;
        if (tokenIn != XML_TOKEN_OPEN)
            return Fail(GUN_E_XML_SYNTAX);
        const HRESULT result = Element(XML_TOKEN_OPEN);
        if (result < 0)
            return result;
        tokenIn = m_Token;
        if (tokenIn == XML_TOKEN_SPACE)
        {
            m_Token = NextToken();
            tokenIn = m_Token;
        }
        else if (tokenIn != XML_TOKEN_OPEN && tokenIn != XML_TOKEN_END_OPEN)
        {
            return Fail(GUN_E_XML_SYNTAX);
        }
    }
}

// 0x1002ec50
HRESULT XMLLexer::AttrList(int tokenIn)
{
    if (tokenIn == XML_TOKEN_SPACE)
    {
        m_Token = NextToken();
        return AttrNext(m_Token);
    }
    if (tokenIn == XML_TOKEN_CLOSE || tokenIn == XML_TOKEN_EMPTY_CLOSE)
        return S_OK;
    return Fail(GUN_E_XML_SYNTAX);
}

// 0x1002ec90
HRESULT XMLLexer::AttrNext(int tokenIn)
{
    if (tokenIn == XML_TOKEN_CLOSE || tokenIn == XML_TOKEN_EMPTY_CLOSE)
        return S_OK;
    if (tokenIn != XML_TOKEN_NAME)
        return Fail(GUN_E_XML_SYNTAX);
    const HRESULT result = AttrName(XML_TOKEN_NAME);
    if (result < 0)
        return result;
    return AttrList(m_Token);
}

// 0x1002ece0. Name and value take one entry each; 0x7e entries hold 63 attributes.
HRESULT XMLLexer::AttrName(int tokenIn)
{
    if (tokenIn != XML_TOKEN_NAME)
        return Fail(GUN_E_XML_SYNTAX);
    wchar_t* const start = m_TokenStart;
    const int nameLength = m_TokenLength;
    if (m_Count >= 0x7e)
        return Fail(GUN_E_XML_TOOMANYATTRIBUTES);
    m_Starts[m_Count] = start;
    m_Lengths[m_Count] = nameLength;
    ++m_Count;
    m_Token = NextToken();
    return AttrEquals(m_Token);
}

// 0x1002ed60
HRESULT XMLLexer::AttrEquals(int tokenIn)
{
    if (tokenIn == XML_TOKEN_SPACE)
    {
        tokenIn = NextToken();
        m_Token = tokenIn;
    }
    if (tokenIn != XML_TOKEN_EQUALS)
        return Fail(GUN_E_XML_SYNTAX);
    m_Token = NextToken();
    return AttrValue(m_Token);
}

// 0x1002eda0
HRESULT XMLLexer::AttrValue(int tokenIn)
{
    if (tokenIn == XML_TOKEN_SPACE)
    {
        tokenIn = NextToken();
        m_Token = tokenIn;
    }
    if (tokenIn != XML_TOKEN_QUOTE)
        return Fail(GUN_E_XML_SYNTAX);
    m_Token = NextToken();
    if (m_Token != XML_TOKEN_VALUE)
        return Fail(GUN_E_XML_SYNTAX);
    const int valueLength = m_TokenLength;
    wchar_t* const start = m_TokenStart;
    if (m_Count >= 0x7e)
        return Fail(GUN_E_XML_TOOMANYATTRIBUTES);
    m_Starts[m_Count] = start;
    m_Lengths[m_Count] = valueLength;
    ++m_Count;
    m_Token = NextToken();
    if (m_Token != XML_TOKEN_QUOTE)
        return Fail(GUN_E_XML_SYNTAX);
    m_Token = NextToken();
    return S_OK;
}

// 0x1002ee70. "</" not followed by a name is recorded as an error but returns S_OK without
// closing the element (0x1002eea7); the open element then fails Finish.
HRESULT XMLLexer::EndTag(int tokenIn)
{
    if (tokenIn != XML_TOKEN_END_OPEN)
        return Fail(GUN_E_XML_SYNTAX);
    m_Token = NextToken();
    if (m_Token != XML_TOKEN_NAME)
    {
        Fail(GUN_E_XML_SYNTAX);
        return S_OK;
    }
    const int after = NextToken();
    m_Token = after;
    // The name is taken after the next token (0x1002eeb4): when that token is '"' or "/>" its
    // start has replaced the name's while the length is still the name's, and the handler
    // writes its NUL (0x1001cf13) at that start plus the length. At index Length or Length + 1
    // the write lands in the 'ZEnd' word that follows the text in the same block, and the
    // original goes on; beyond that it damages the heap. The port refuses an end tag whose
    // write would leave the block with 0xC1121C02.
    if (m_TokenStart - m_Base + m_TokenLength >= m_Length + 2)
        return GUN_E_XML_TAGMISMATCH;
    const HRESULT result = m_Handler->EndElement(m_TokenStart, m_TokenLength);
    if (result < 0)
        return result;
    return EndTagClose(after);
}

// 0x1002eee0
HRESULT XMLLexer::EndTagClose(int tokenIn)
{
    if (tokenIn == XML_TOKEN_SPACE)
    {
        tokenIn = NextToken();
        m_Token = tokenIn;
    }
    if (tokenIn != XML_TOKEN_CLOSE)
        return Fail(GUN_E_XML_SYNTAX);
    m_Token = NextToken();
    return S_OK;
}

// ---------------------------------------------------------------------------------------------
// Driver
// ---------------------------------------------------------------------------------------------

// 0x1001cb50. Without bTakeText the original frees, after a failed allocation of the document,
// a pointer from an uninitialised stack slot (0x1001cb91, 0x1001cc78); the library always passes
// true, and the port starts that pointer at null.
HRESULT __stdcall GunXMLParse(wchar_t* text, int length, bool takeText, CXmlDocument** documentOut,
                              int* errorLine, int* errorColumn)
{
    XMLLexer lexer;
    CXmlSaxHandler handler;
    wchar_t* source = nullptr;
    HRESULT result;
    CXmlDocument* const document = new (std::nothrow) CXmlDocument;
    if (document == nullptr)
    {
        result = E_OUTOFMEMORY;
        goto FreeSource;
    }
    result = CXmlSaxHandler::SetDocument(&handler, document);
    if (result < 0)
        goto FreeDocument;
    result = lexer.Init(&handler);
    if (result < 0)
        goto FreeDocument;
    if (takeText)
    {
        source = text;
    }
    else
    {
        source = GunStrDupW(text);
        if (source == nullptr)
        {
            result = E_OUTOFMEMORY;
            goto FreeDocument;
        }
    }
    result = lexer.Parse(source, length);
    if (result < 0)
    {
        lexer.GetErrorPos(errorLine, errorColumn);
        goto FreeDocument;
    }
    result = CXmlSaxHandler::Finish(&handler);
    if (result < 0)
        goto FreeDocument;
    CXmlDocument::SetText(document, source);
    *documentOut = document;
    return result;

FreeDocument:
    document->~CXmlDocument();
    GunFree(document);
FreeSource:
    if (source != nullptr && !takeText)
        GunFree(source);
    return result;
}
