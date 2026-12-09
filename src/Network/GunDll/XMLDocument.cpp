// The document of the XML reader: the element nodes, the field accessors messages read
// through, the tree writer, and the element building the parse handler calls.
// Declared in XMLDocument.h.
//
// Retail: gundll.dll, 0x1001cca0 and 0x1001d100..0x1001dadf.

#include "XMLDocument.h"

#include "GunMemory.h"
#include "Text.h"
#include "XMLWriter.h"
#include "GunDll/Protocol.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>

// Constants local to this file.
namespace
{
    // The format and length table of the tree writer (.data 0x10050cd0): each entry a format and
    // the characters it adds besides its strings. The formats of the first four entries are
    // XMLWriter.h's g_XMLFormatOpen, g_XMLFormatStringAttr, g_XMLFormatEmptyEnd and
    // g_XMLFormatTagEnd.
    const wchar_t g_XMLTreeEnd[] = L"</%hs>";
    const int XML_TREE_OPEN_LENGTH = 2;
    const int XML_TREE_ATTR_LENGTH = 4;
    const int XML_TREE_EMPTY_LENGTH = 2;
    const int XML_TREE_CLOSE_LENGTH = 1;
    const int XML_TREE_END_LENGTH = 3;
} // namespace

// ---------------------------------------------------------------------------------------------
// Nodes and the document
// ---------------------------------------------------------------------------------------------

// Retail: 0x1001d100
FXMLNode::FXMLNode(FXMLNode* parentIn)
{
    Name = nullptr;
    Text = nullptr;
    AttrCount = 0;
    Names = nullptr;
    Values = nullptr;
    Next = nullptr;
    FirstChild = nullptr;
    Magic = GUN_XML_NODE_MAGIC;
    Parent = parentIn;
}

// Retail: 0x1001d130
void FXMLNode::Free()
{
    Magic = GUN_XML_NODE_FREED;
    GunFree(Names);
    GunFree(Values);
}

// Retail: 0x1001d150
CXmlDocument::CXmlDocument()
{
    m_Root = nullptr;
    m_Current = nullptr;
    m_TextBuffer = nullptr;
}

// Retail: 0x1001d170
CXmlDocument::~CXmlDocument()
{
    GunFree(m_TextBuffer);
    if (m_Root == nullptr)
        return;

    if (m_Root->FirstChild != nullptr)
    {
        FreeTree(this, m_Root->FirstChild);
        m_Root->FirstChild = nullptr;
    }
    FXMLNode* const node = m_Root;
    if (node != nullptr)
    {
        node->Free();
        GunFree(node);
    }
    m_Root = nullptr;
}

// Retail: 0x1001cca0
HRESULT __stdcall GunXMLRelease(CXmlDocument* document)
{
    if (document != nullptr)
    {
        document->~CXmlDocument();
        GunFree(document);
    }
    return S_OK;
}

// Retail: 0x1001d210
void __stdcall CXmlDocument::FreeTree(CXmlDocument* document, FXMLNode* node)
{
    while (node != nullptr)
    {
        if (node->FirstChild != nullptr)
        {
            FreeTree(document, node->FirstChild);
            node->FirstChild = nullptr;
        }
        FXMLNode* const next = node->Next;
        node->Next = nullptr;
        node->Free();
        GunFree(node);
        node = next;
    }
}

// Retail: 0x1001d260
HRESULT __stdcall CXmlDocument::GetName(FXMLNode* node, char** name)
{
    if (node == nullptr)
        node = m_Root;
    if (node->Magic != GUN_XML_NODE_MAGIC)
        return E_INVALIDARG;
    *name = node->Name;
    return S_OK;
}

// Retail: 0x1001d590
HRESULT __stdcall CXmlDocument::GetAttrCount(FXMLNode* node, unsigned long* count)
{
    if (node == nullptr)
        node = m_Root;
    if (node->Magic != GUN_XML_NODE_MAGIC)
        return E_INVALIDARG;
    *count = node->AttrCount;
    return S_OK;
}

// Retail: 0x1001d5c0
HRESULT __stdcall CXmlDocument::GetAttrAt(FXMLNode* node, unsigned long index, char** name, wchar_t** value)
{
    if (node == nullptr)
        node = m_Root;
    if (node->Magic != GUN_XML_NODE_MAGIC)
        return E_INVALIDARG;
    if (index >= node->AttrCount)
        return GUN_E_XML_BADINDEX;
    *name = node->Names[index];
    *value = node->Values[index];
    return S_OK;
}

// Retail: 0x1001d290
HRESULT __stdcall CXmlDocument::GetAttrStr(FXMLNode* node, const char* name, wchar_t** value)
{
    return GetAttr(node, name, value);
}

// Retail: 0x1001d2a0
HRESULT __stdcall CXmlDocument::GetAttr(FXMLNode* node, const char* name, wchar_t** value)
{
    if (node == nullptr)
        node = m_Root;
    if (node->Magic != GUN_XML_NODE_MAGIC)
        return E_INVALIDARG;
    if (node->Names == nullptr)
        return GUN_E_ATTRIBUTENOTFOUND;
    for (unsigned long index = 0; index < node->AttrCount; ++index)
    {
        if (GunStrICmp(name, node->Names[index]) != 0)
            continue;

        wchar_t* const found = node->Values[index];
        if (found == nullptr)
            return GUN_E_ATTRIBUTENOTFOUND;
        *value = found;
        return S_OK;
    }
    return GUN_E_ATTRIBUTENOTFOUND;
}

// Retail: 0x1001d340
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

// Retail: 0x1001d380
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

// Retail: 0x1001d3c0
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

// Retail: 0x1001d400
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

// Retail: 0x1001d440
HRESULT __stdcall CXmlDocument::GetText(FXMLNode* node, wchar_t** text)
{
    if (node == nullptr)
        node = m_Root;
    if (node->Magic != GUN_XML_NODE_MAGIC)
        return E_INVALIDARG;
    *text = node->Text;
    return S_OK;
}

// Retail: 0x1001d470
HRESULT __stdcall CXmlDocument::GetChildCount(FXMLNode* node, unsigned long* count)
{
    if (node == nullptr)
        node = m_Root;
    if (node->Magic != GUN_XML_NODE_MAGIC)
        return E_INVALIDARG;
    unsigned long number = 0;
    for (FXMLNode* child = node->FirstChild; child != nullptr; child = child->Next)
        ++number;
    *count = number;
    return S_OK;
}

// Retail: 0x1001d4c0
HRESULT __stdcall CXmlDocument::GetChild(FXMLNode* node, unsigned long index, FXMLNode** child)
{
    if (node == nullptr)
        node = m_Root;
    if (node->Magic != GUN_XML_NODE_MAGIC)
        return E_INVALIDARG;
    FXMLNode* found = node->FirstChild;
    for (unsigned long step = 0; step < index; ++step)
    {
        found = found->Next;
        if (found == nullptr)
            return GUN_E_XML_BADINDEX;
    }
    if (found == nullptr)
        return GUN_E_XML_BADINDEX;
    *child = found;
    return S_OK;
}

// Retail: 0x1001d520
HRESULT __stdcall CXmlDocument::GetChildByName(FXMLNode* node, const char* name, FXMLNode** child)
{
    if (node == nullptr)
        node = m_Root;
    if (node->Magic != GUN_XML_NODE_MAGIC)
        return E_INVALIDARG;
    for (FXMLNode* found = node->FirstChild; found != nullptr; found = found->Next)
    {
        if (GunStrICmp(name, found->Name) == 0)
        {
            *child = found;
            return S_OK;
        }
    }
    return GUN_E_XML_NOTFOUND;
}

// Retail: 0x1001d620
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

// Retail: 0x1001d680
int __stdcall CXmlDocument::MeasureNode(CXmlDocument* document, FXMLNode* node)
{
    int size = (int)strlen(node->Name) + XML_TREE_OPEN_LENGTH;
    for (unsigned long index = 0; index < node->AttrCount; ++index)
    {
        unsigned long valueLength;
        GunXMLEscapeTree(document, node->Values[index], nullptr, &valueLength);
        size += (int)strlen(node->Names[index]) + XML_TREE_ATTR_LENGTH + (int)valueLength;
    }
    if (node->FirstChild == nullptr)
    {
        size += XML_TREE_EMPTY_LENGTH;
    }
    else
    {
        size += XML_TREE_CLOSE_LENGTH;
        size += MeasureNode(document, node->FirstChild);
        size += (int)strlen(node->Name) + XML_TREE_END_LENGTH;
    }
    if (node->Next != nullptr)
        size += MeasureNode(document, node->Next);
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
    int written = _snwprintf(buffer, maxChars, g_XMLFormatOpen, node->Name);
    if (written < 0)
        return GUN_E_BUFFERTOOSMALL;
    int left = maxChars - written;
    wchar_t* out = buffer + written;
    for (unsigned long index = 0; index < node->AttrCount; ++index)
    {
        result = GunXMLEscapeTree(document, node->Values[index], &escaped, nullptr);
        if (result < 0)
            return result;
        written = _snwprintf(out, left, g_XMLFormatStringAttr, node->Names[index], escaped);
        if (node->Values[index] != escaped)
            GunFree(escaped);
        escaped = nullptr;
        if (written < 0)
            return GUN_E_BUFFERTOOSMALL;
        left -= written;
        out += written;
    }
    if (node->FirstChild == nullptr)
    {
        written = _snwprintf(out, left, g_XMLFormatEmptyEnd);
        if (written < 0)
            return GUN_E_BUFFERTOOSMALL;
    }
    else
    {
        written = _snwprintf(out, left, g_XMLFormatTagEnd);
        if (written < 0)
            return GUN_E_BUFFERTOOSMALL;
        out += written;
        left -= written;
        int childLength = 0;
        result = WriteNode(document, node->FirstChild, out, maxChars - (int)(out - buffer), &childLength);
        if (result < 0)
            return result;
        left -= childLength;
        out += childLength;
        written = _snwprintf(out, left, g_XMLTreeEnd, node->Name);
        if (written < 0)
            return GUN_E_BUFFERTOOSMALL;
    }
    out += written;
    if (node->Next != nullptr)
    {
        int siblingLength = 0;
        result = WriteNode(document, node->Next, out, maxChars - (int)(out - buffer), &siblingLength);
        if (result < 0)
            return result;
        out += siblingLength;
    }
    *length = (int)(out - buffer);
    return result;
}

// Retail: 0x1001d970
HRESULT __stdcall CXmlDocument::SetText(CXmlDocument* document, wchar_t* text)
{
    document->m_TextBuffer = text;
    return S_OK;
}

// Retail: 0x1001d980
HRESULT __stdcall CXmlDocument::AddNode(CXmlDocument* document, FXMLNode** nodeOut, FXMLNode* parent, char* name,
                                        unsigned long attrCount, char** names, wchar_t** values)
{
    FXMLNode* const node = new (std::nothrow) FXMLNode(parent);
    if (node == nullptr)
        return E_OUTOFMEMORY;
    node->Name = name;
    node->AttrCount = attrCount;
    node->Names = names;
    node->Values = values;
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
        if (parent->FirstChild == nullptr)
        {
            parent->FirstChild = node;
        }
        else
        {
            FXMLNode* last = parent->FirstChild;
            while (last->Next != nullptr)
                last = last->Next;
            last->Next = node;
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

// Retail: 0x1001da50
HRESULT __stdcall CXmlDocument::OpenElement(CXmlDocument* document, char* name, unsigned long attrCount,
                                            char** names, wchar_t** values)
{
    FXMLNode* node = nullptr;
    const HRESULT result = AddNode(document, &node, document->m_Current, name, attrCount, names, values);
    if (result >= 0)
        document->m_Current = node;
    return result;
}

// Retail: 0x1001daa0
HRESULT __stdcall CXmlDocument::CloseElement(CXmlDocument* document)
{
    document->m_Current = document->m_Current->Parent;
    return S_OK;
}

// Retail: 0x1001dac0
HRESULT __stdcall CXmlDocument::SetNodeText(CXmlDocument* document, wchar_t* text)
{
    document->m_Current->Text = text;
    return S_OK;
}
