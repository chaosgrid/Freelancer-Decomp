// RDL readers and writers: the RDLX tag markup parser (a SAX2 content handler), BinaryRDLReader
// and BinaryRDLWriter, XMLReader and XMLWriter.
//
// They convert between text markup, binary streams and a RenderDisplayList. The node classes are
// in common_rdlnodes.cpp, the list itself in common_renderdisplaylist.cpp.
//
// Retail: Common.dll, Common\RichDisplayList.cpp.

#include "Common/Text.h"
#include "Text/common_text_internal.h"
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
#include <vector>
#include <windows.h>
#include <objbase.h>   // CoCreateInstance, IUnknown -- for the XMLReader::read_buffer/read_file
#include <oleauto.h>   // BSTR/VARIANT, SysAllocStringByteLen family -- same purpose
#include <comdef.h>    // _bstr_t / _com_issue_error (XMLReader::read_buffer); links comsuppw(d).lib

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "uuid.lib")   // IID_IUnknown's definition lives here

// DAT_063ed98c / PTR_u_gray_063ed9ac: the named colors of the TRA tag's "color=" attribute.
struct RdlxNamedColor
{
    wchar_t const* name;
    unsigned long value; // COLORREF (0x00BBGGRR)
};
static const RdlxNamedColor g_RdlxNamedColors[8] = {
    {L"gray", 0x00808080},   {L"blue", 0x00E04848},  {L"green", 0x001DBF3B},
    {L"aqua", 0x00E0C387},   {L"red", 0x001D1DBF},    {L"fuchsia", 0x00C20088},
    {L"yellow", 0x0052EAF5}, {L"white", 0x00FFFFFF},
};

// ============================================================================
// RDLX tag-markup parser. The SAX-handler helpers are Common.dll-internal (not exported), so
// they are file-local here.
// ============================================================================

// The MSXML SAX2 interfaces the RDLX parser talks to, hand-declared from Microsoft's public SAX2
// IDL because sax2.h / msxml2.h are not available in this toolchain.
namespace
{
    // {079AA557-4A18-424A-8EEE-E39F0A8D41B9} CLSID_SAXXMLReader and
    // {A4F96ED0-F829-476E-81C0-CDC7BD2A0802} IID_ISAXXMLReader (DAT_063ed96c / DAT_063ed97c).
    const CLSID CLSID_SAXXMLReader_Rdlx =
        { 0x079aa557, 0x4a18, 0x424a, { 0x8e, 0xee, 0xe3, 0x9f, 0x0a, 0x8d, 0x41, 0xb9 } };
    const IID IID_ISAXXMLReader_Rdlx =
        { 0xa4f96ed0, 0xf829, 0x476e, { 0x81, 0xc0, 0xcd, 0xc7, 0xbd, 0x2a, 0x08, 0x02 } };

    // ISAXAttributes. ParseRdlxTag uses getLength (+0x0C), getLocalName (+0x14) and getValue
    // (+0x34).
    struct ISAXAttributesRdlx : public IUnknown
    {
        virtual HRESULT STDMETHODCALLTYPE getLength(int* pnLength) = 0;
        virtual HRESULT STDMETHODCALLTYPE getURI(int nIndex, const wchar_t** ppwchUri, int* pcchUri) = 0;
        virtual HRESULT STDMETHODCALLTYPE getLocalName(int nIndex, const wchar_t** ppwchLocalName,
                                                       int* pcchLocalName) = 0;
        virtual HRESULT STDMETHODCALLTYPE getQName(int nIndex, const wchar_t** ppwchQName, int* pcchQName) = 0;
        virtual HRESULT STDMETHODCALLTYPE getName(int nIndex, const wchar_t** ppwchUri, int* pcchUri,
                                                  const wchar_t** ppwchLocalName, int* pcchLocalName,
                                                  const wchar_t** ppwchQName, int* pcchQName) = 0;
        virtual HRESULT STDMETHODCALLTYPE getIndexFromName(const wchar_t* pwchUri, int cchUri,
                                                           const wchar_t* pwchLocalName, int cchLocalName,
                                                           int* pnIndex) = 0;
        virtual HRESULT STDMETHODCALLTYPE getIndexFromQName(const wchar_t* pwchQName, int cchQName,
                                                            int* pnIndex) = 0;
        virtual HRESULT STDMETHODCALLTYPE getType(int nIndex, const wchar_t** ppwchType, int* pcchType) = 0;
        virtual HRESULT STDMETHODCALLTYPE getTypeFromName(const wchar_t* pwchUri, int cchUri,
                                                          const wchar_t* pwchLocalName, int cchLocalName,
                                                          const wchar_t** ppwchType, int* pcchType) = 0;
        virtual HRESULT STDMETHODCALLTYPE getTypeFromQName(const wchar_t* pwchQName, int cchQName,
                                                           const wchar_t** ppwchType, int* pcchType) = 0;
        virtual HRESULT STDMETHODCALLTYPE getValue(int nIndex, const wchar_t** ppwchValue, int* pcchValue) = 0;
        virtual HRESULT STDMETHODCALLTYPE getValueFromName(const wchar_t* pwchUri, int cchUri,
                                                           const wchar_t* pwchLocalName, int cchLocalName,
                                                           const wchar_t** ppwchValue, int* pcchValue) = 0;
        virtual HRESULT STDMETHODCALLTYPE getValueFromQName(const wchar_t* pwchQName, int cchQName,
                                                            const wchar_t** ppwchValue, int* pcchValue) = 0;
    };

    // ISAXContentHandler, implemented by the RDLX sink below.
    struct ISAXContentHandlerRdlx : public IUnknown
    {
        virtual HRESULT STDMETHODCALLTYPE putDocumentLocator(IUnknown* pLocator) = 0;
        virtual HRESULT STDMETHODCALLTYPE startDocument() = 0;
        virtual HRESULT STDMETHODCALLTYPE endDocument() = 0;
        virtual HRESULT STDMETHODCALLTYPE startPrefixMapping(const wchar_t* pwchPrefix, int cchPrefix,
                                                              const wchar_t* pwchUri, int cchUri) = 0;
        virtual HRESULT STDMETHODCALLTYPE endPrefixMapping(const wchar_t* pwchPrefix, int cchPrefix) = 0;
        virtual HRESULT STDMETHODCALLTYPE startElement(const wchar_t* pwchNamespaceUri, int cchNamespaceUri,
                                                       const wchar_t* pwchLocalName, int cchLocalName,
                                                       const wchar_t* pwchQName, int cchQName,
                                                       ISAXAttributesRdlx* pAttributes) = 0;
        virtual HRESULT STDMETHODCALLTYPE endElement(const wchar_t* pwchNamespaceUri, int cchNamespaceUri,
                                                     const wchar_t* pwchLocalName, int cchLocalName,
                                                     const wchar_t* pwchQName, int cchQName) = 0;
        virtual HRESULT STDMETHODCALLTYPE characters(const wchar_t* pwchChars, int cchChars) = 0;
        virtual HRESULT STDMETHODCALLTYPE ignorableWhitespace(const wchar_t* pwchChars, int cchChars) = 0;
        virtual HRESULT STDMETHODCALLTYPE processingInstruction(const wchar_t* pwchTarget, int cchTarget,
                                                                 const wchar_t* pwchData, int cchData) = 0;
        virtual HRESULT STDMETHODCALLTYPE skippedEntity(const wchar_t* pwchName, int cchName) = 0;
    };

    // ISAXXMLReader. XMLReader::read_buffer / read_file use putContentHandler (+0x28), parse
    // (+0x4c) and parseURL (+0x50). Uncalled slots take IUnknown* for their handler types.
    struct ISAXXMLReaderRdlx : public IUnknown
    {
        virtual HRESULT STDMETHODCALLTYPE getFeature(const wchar_t* pwchName, VARIANT_BOOL* pvfValue) = 0;
        virtual HRESULT STDMETHODCALLTYPE putFeature(const wchar_t* pwchName, VARIANT_BOOL vfValue) = 0;
        virtual HRESULT STDMETHODCALLTYPE getProperty(const wchar_t* pwchName, VARIANT* pvarValue) = 0;
        virtual HRESULT STDMETHODCALLTYPE putProperty(const wchar_t* pwchName, VARIANT varValue) = 0;
        virtual HRESULT STDMETHODCALLTYPE getEntityResolver(IUnknown** ppResolver) = 0;
        virtual HRESULT STDMETHODCALLTYPE putEntityResolver(IUnknown* pResolver) = 0;
        virtual HRESULT STDMETHODCALLTYPE getContentHandler(ISAXContentHandlerRdlx** ppHandler) = 0;
        virtual HRESULT STDMETHODCALLTYPE putContentHandler(ISAXContentHandlerRdlx* pHandler) = 0;
        virtual HRESULT STDMETHODCALLTYPE getDTDHandler(IUnknown** ppHandler) = 0;
        virtual HRESULT STDMETHODCALLTYPE putDTDHandler(IUnknown* pHandler) = 0;
        virtual HRESULT STDMETHODCALLTYPE getErrorHandler(IUnknown** ppHandler) = 0;
        virtual HRESULT STDMETHODCALLTYPE putErrorHandler(IUnknown* pHandler) = 0;
        virtual HRESULT STDMETHODCALLTYPE getBaseURL(const wchar_t** ppwchBaseUrl) = 0;
        virtual HRESULT STDMETHODCALLTYPE putBaseURL(const wchar_t* pwchBaseUrl) = 0;
        virtual HRESULT STDMETHODCALLTYPE getSecureBaseURL(const wchar_t** ppwchSecureBaseUrl) = 0;
        virtual HRESULT STDMETHODCALLTYPE putSecureBaseURL(const wchar_t* pwchSecureBaseUrl) = 0;
        virtual HRESULT STDMETHODCALLTYPE parse(VARIANT varInput) = 0;
        virtual HRESULT STDMETHODCALLTYPE parseURL(const wchar_t* pwchUrl) = 0;
    };
}

// The parser state retail's SAX sink carries behind its vtable (layout from XMLReader::
// read_buffer's stack initialisation, .text:0632ac5a).
struct RdlxParseContext
{
    ISAXXMLReaderRdlx* reader;    // +0x04 -- created straight into this slot by CoCreateInstance
    unsigned char skipParse;     // +0x08 -- zeroed and never written again; read_buffer / read_file
                                  //          skip the parse and fail when it is set
    RenderDisplayList* rdl;       // +0x0C -- target list new nodes are appended to
    bool textNodeOpen;           // +0x10 -- set once a TEXT tag has created its TextNode for the
                                  //          current RDL; cleared by the matching </TEXT>
};

// The three content callbacks of the RDLX sink (vftable .rdata:063a4644): slot 8 startElement
// (FUN_0632b020), slot 9 endElement (LAB_0632bdd0), slot 10 characters (LAB_0632be60). Retail
// passes the full SAX argument list; the port passes only the arguments that are read. Every
// other sink slot is a no-op.

// startElement: RDL returns at once; TRA, TEXT, PARA, POS, STYLE, JUST, PUSH and POP each append
// one node to Ctx.Rdl; any other tag name does nothing.
static void __cdecl ParseRdlxTag(RdlxParseContext& ctx, wchar_t const* tagName,
                                 unsigned int tagNameLen, ISAXAttributesRdlx* attributes);

// endElement: only a "TEXT" end tag has an effect (clears Ctx.textNodeOpen).
static void __cdecl ParseRdlxEndElement(RdlxParseContext& ctx, wchar_t const* tagName,
                                        unsigned int tagNameLen);

// characters: appends the run to the last node of Ctx.Rdl when a TEXT tag is open and that node
// is a TextNode (RDLNode slot +0x20).
static void __cdecl ParseRdlxCharacters(RdlxParseContext& ctx, wchar_t const* text,
                                        unsigned int len);

// ============================================================================
// ParseRdlxTag (FUN_0632b020). PUSH/POP tags only build an AttribStackNode; the attribute
// push/pop happens at AttribStackNode::Execute() time.
// ============================================================================

namespace CmnText
{
    // Every append site of the RDLX parser and of BinaryRDLReader::read_buffer: the stack node
    // is cloned, FUN_0632c490 links a second Clone() of that clone, then the first clone is
    // deleted.
    void RdlxAppendNode(RenderDisplayList& rdl, CRDLNode const& node)
    {
        CRDLNode* firstClone = node.Clone();
        InsertRdlCloneBefore(rdl, rdl.m_NodeList, firstClone);
        delete firstClone;
    }
}

namespace
{
    // FUN_0632bd10: single hex digit -> value, anything else -> 0.
    unsigned int RdlxHexNibble(wchar_t ch)
    {
        if (iswdigit(ch)) return (unsigned int)ch - 0x30;
        if (ch > 0x40 && ch < 0x47) return (unsigned int)ch - 0x37; // 'A'-'F'
        if (ch > 0x60 && ch < 0x67) return (unsigned int)ch - 0x57; // 'a'-'f'
        return 0;
    }

    // FUN_0632bd50, also inlined at every numeric RDLX attribute. Retail copies Len+1
    // characters (the one after the value, normally the closing quote, too) into an alloca
    // buffer without a terminator; "0x" is case-sensitive. The port copies the same Len+1
    // characters and terminates them; retail's parse could run on into uninitialised stack
    // (undefined behaviour, not reproduced).
    unsigned long ParseRdlxNumber(wchar_t const* value, int len)
    {
        std::wstring temp(value, (std::wstring::size_type)len + 1);
        if (len > 2 && temp[0] == L'0' && temp[1] == L'x')
        {
            return wcstoul(temp.c_str(), nullptr, 16);
        }
        return (unsigned long)wcstol(temp.c_str(), nullptr, 10);
    }

    // Boolean attribute parser for TRA's bold/italic/underline and POS's relV/relH (inlined at
    // each site in retail, e.g. near 0632b1f0).
    bool ParseRdlxBool(wchar_t const* value, int len)
    {
        if (wcsncmp(value, L"true", len) == 0)
        {
            return true;
        }
        if (wcsncmp(value, L"false", len) != 0)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
                  "E:\\FL\\Scratch\\Source\\Common\\RichDisplayList.cpp", 0xd5a,
                  "Invalid boolean in RDLX file. Assuming false.\n");
        }
        return false;
    }
}

void __cdecl ParseRdlxTag(RdlxParseContext& ctx, wchar_t const* tagName, unsigned int tagNameLen,
                          ISAXAttributesRdlx* attributes)
{
    if (wcsncmp(tagName, L"RDL", tagNameLen) == 0)
    {
        return;
    }

    // Ctx.Rdl is dereferenced at each append without a test.
    RenderDisplayList* rdl = ctx.rdl;

    if (wcsncmp(tagName, L"TRA", tagNameLen) == 0)
    {
        unsigned int mask = 0;    // which bit-ranges this node applies
        unsigned int defBits = 0; // which bit-ranges are inherited from context
        unsigned int attrsIn = 0; // explicit packed value (color in bits 8-31, font index +
                                  // bold/italic/underline in bits 0-7)

        auto applyDefaultBit = [&](unsigned int bit)
        {
            // LAB_0632b543: a value of "default" marks its bit range as applied and inherited,
            // leaving AttrsIn's bits untouched.
            mask |= bit;
            defBits |= bit;
        };

        int attrCount = 0;
        attributes->getLength(&attrCount);
        for (int i = 0; i < attrCount; ++i)
        {
            wchar_t const* name = nullptr; int nameLen = 0;
            wchar_t const* value = nullptr; int valueLen = 0;
            attributes->getLocalName(i, &name, &nameLen);
            attributes->getValue(i, &value, &valueLen);

            bool explicitValue = (wcsncmp(value, L"default", valueLen) != 0);

            if (wcsncmp(name, L"mask", nameLen) == 0)
            {
                mask = ParseRdlxNumber(value, valueLen);
            }
            else if (wcsncmp(name, L"def", nameLen) == 0)
            {
                defBits = ParseRdlxNumber(value, valueLen);
            }
            else if (wcsncmp(name, L"data", nameLen) == 0)
            {
                attrsIn = ParseRdlxNumber(value, valueLen);
            }
            else if (wcsncmp(name, L"color", nameLen) == 0)
            {
                unsigned int colorValue = 0xffffff;
                bool apply = true;
                if (value[0] == L'#')
                {
                    if (valueLen == 7)
                    {
                        // #RRGGBB. Retail quirk kept: each channel's two hex digits are
                        // SWAPPED (second digit in the high nibble) before packing as a
                        // 0x00BBGGRR COLORREF.
                        unsigned int r2 = RdlxHexNibble(value[2]);
                        unsigned int r1 = RdlxHexNibble(value[1]);
                        unsigned int g2 = RdlxHexNibble(value[4]);
                        unsigned int g1 = RdlxHexNibble(value[3]);
                        unsigned int b2 = RdlxHexNibble(value[6]);
                        unsigned int b1 = RdlxHexNibble(value[5]);
                        unsigned int swappedR = (r2 * 0x10 + r1) & 0xff;
                        unsigned int swappedG = (g2 * 0x10 + g1) & 0xff;
                        unsigned int swappedB = (b2 * 0x10 + b1) & 0xff;
                        colorValue = swappedR | (swappedG << 8) | (swappedB << 16);
                    }
                    else
                    {
                        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
                              "E:\\FL\\Scratch\\Source\\Common\\RichDisplayList.cpp", 0xd67,
                              "Invalid color name in RDLX file. Assuming white.\n");
                        colorValue = 0xffffff;
                    }
                }
                else if (!explicitValue)
                {
                    applyDefaultBit(TEXT_ATTR_COLOR_MASK);
                    apply = false;
                }
                else if (!iswdigit(value[0]))
                {
                    bool found = false;
                    for (int c = 0; c < 8; ++c)
                    {
                        if (wcsncmp(value, g_RdlxNamedColors[c].name, valueLen) == 0)
                        {
                            colorValue = g_RdlxNamedColors[c].value;
                            found = true;
                            break;
                        }
                    }
                    if (!found)
                    {
                        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
                              "E:\\FL\\Scratch\\Source\\Common\\RichDisplayList.cpp", 0xd94,
                              "Invalid color name in RDLX file. Assuming white.\n");
                        colorValue = 0xffffff;
                    }
                }
                else
                {
                    colorValue = ParseRdlxNumber(value, valueLen) - 1;
                }

                if (apply)
                {
                    attrsIn = (attrsIn & 0xff) | (colorValue << 8);
                    mask |= TEXT_ATTR_COLOR_MASK;
                }
            }
            else if (wcsncmp(name, L"font", nameLen) == 0)
            {
                if (explicitValue)
                {
                    // Byte arithmetic (0632b45b): the font index lands in bits 3-7 (1-based,
                    // hence -1) and bits 0-2 keep bold/italic/underline; an index of 0 or above
                    // 32 wraps inside bits 3-7 and never reaches the colour bits.
                    unsigned char const fontByte = (unsigned char)ParseRdlxNumber(value, valueLen);
                    unsigned char const oldByte0 = (unsigned char)(attrsIn & 0xff);
                    unsigned char const byte0 =
                        (unsigned char)((unsigned char)(fontByte * 8 - 1) ^ (~oldByte0 & TEXT_ATTR_STYLE_MASK));
                    attrsIn = (attrsIn & ~0xffu) | byte0;
                    mask |= TEXT_ATTR_FONT_MASK;
                }
                else
                {
                    applyDefaultBit(TEXT_ATTR_FONT_MASK);
                }
            }
            else if (wcsncmp(name, L"bold", nameLen) == 0)
            {
                if (explicitValue)
                {
                    bool set = ParseRdlxBool(value, valueLen);
                    unsigned int byte0 = attrsIn & 0xff;
                    byte0 = set ? (byte0 | TEXT_ATTR_BOLD) : (byte0 & ~TEXT_ATTR_BOLD);
                    attrsIn = (attrsIn & ~0xffu) | byte0;
                    mask |= TEXT_ATTR_BOLD;
                }
                else
                {
                    applyDefaultBit(TEXT_ATTR_BOLD);
                }
            }
            else if (wcsncmp(name, L"italic", nameLen) == 0)
            {
                if (explicitValue)
                {
                    bool set = ParseRdlxBool(value, valueLen);
                    unsigned int byte0 = attrsIn & 0xff;
                    byte0 = set ? (byte0 | TEXT_ATTR_ITALIC) : (byte0 & ~TEXT_ATTR_ITALIC);
                    attrsIn = (attrsIn & ~0xffu) | byte0;
                    mask |= TEXT_ATTR_ITALIC;
                }
                else
                {
                    applyDefaultBit(TEXT_ATTR_ITALIC);
                }
            }
            else if (wcsncmp(name, L"underline", nameLen) == 0)
            {
                if (explicitValue)
                {
                    bool set = ParseRdlxBool(value, valueLen);
                    unsigned int byte0 = attrsIn & 0xff;
                    byte0 = set ? (byte0 | TEXT_ATTR_UNDERLINE) : (byte0 & ~TEXT_ATTR_UNDERLINE);
                    attrsIn = (attrsIn & ~0xffu) | byte0;
                    mask |= TEXT_ATTR_UNDERLINE;
                }
                else
                {
                    applyDefaultBit(TEXT_ATTR_UNDERLINE);
                }
            }
        }

        TextRenderAttributes rawAttrs;
        rawAttrs.packed = attrsIn;
        CTRANode temp(rawAttrs, mask, defBits); // ctor masks Packed by Mask internally
        RdlxAppendNode(*rdl, temp);
        return;
    }

    if (wcsncmp(tagName, L"TEXT", tagNameLen) == 0)
    {
        // An EMPTY TextNode; ParseRdlxCharacters appends the text.
        if (!ctx.textNodeOpen)
        {
            CTextNode temp;
            RdlxAppendNode(*rdl, temp);
            ctx.textNodeOpen = true;
        }
        return;
    }

    if (wcsncmp(tagName, L"PARA", tagNameLen) == 0)
    {
        CParagraphNode temp;
        RdlxAppendNode(*rdl, temp);
        return;
    }

    if (wcsncmp(tagName, L"POS", tagNameLen) == 0)
    {
        CPositionNode temp;
        float posH = 0.0f, posV = 0.0f;
        int attrCount = 0;
        attributes->getLength(&attrCount);
        for (int i = 0; i < attrCount; ++i)
        {
            wchar_t const* name = nullptr; int nameLen = 0;
            wchar_t const* value = nullptr; int valueLen = 0;
            attributes->getLocalName(i, &name, &nameLen);
            attributes->getValue(i, &value, &valueLen);

            // "v"/"h": wcstol straight on the attribute pointer, no copy and no "0x" case.
            if (wcsncmp(name, L"v", nameLen) == 0)
            {
                posV = (float)wcstol(value, nullptr, 10);
            }
            else if (wcsncmp(name, L"h", nameLen) == 0)
            {
                posH = (float)wcstol(value, nullptr, 10);
            }
            else if (wcsncmp(name, L"relV", nameLen) == 0)
            {
                temp.SetRelV(ParseRdlxBool(value, valueLen));
            }
            else if (wcsncmp(name, L"relH", nameLen) == 0)
            {
                temp.SetRelH(ParseRdlxBool(value, valueLen));
            }
        }
        temp.SetPos(posH, posV);
        RdlxAppendNode(*rdl, temp);
        return;
    }

    if (wcsncmp(tagName, L"STYLE", tagNameLen) == 0)
    {
        // Retail also compares "name" but discards the result.
        CStyleNode temp;
        unsigned short styleID = 0;
        int attrCount = 0;
        attributes->getLength(&attrCount);
        for (int i = 0; i < attrCount; ++i)
        {
            wchar_t const* name = nullptr; int nameLen = 0;
            wchar_t const* value = nullptr; int valueLen = 0;
            attributes->getLocalName(i, &name, &nameLen);
            attributes->getValue(i, &value, &valueLen);
            if (wcsncmp(name, L"id", nameLen) == 0)
            {
                styleID = (unsigned short)ParseRdlxNumber(value, valueLen);
            }
        }
        temp.SetStyleID(styleID);
        RdlxAppendNode(*rdl, temp);
        return;
    }

    if (wcsncmp(tagName, L"JUST", tagNameLen) == 0)
    {
        TextJustify mode = TEXT_JUSTIFY_LEFT;
        int attrCount = 0;
        attributes->getLength(&attrCount);
        for (int i = 0; i < attrCount; ++i)
        {
            wchar_t const* name = nullptr; int nameLen = 0;
            wchar_t const* value = nullptr; int valueLen = 0;
            attributes->getLocalName(i, &name, &nameLen);
            attributes->getValue(i, &value, &valueLen);
            if (wcsncmp(name, L"loc", nameLen) != 0)
                continue;

            wchar_t c = value[0];
            if (c == L'C' || c == L'c') mode = TEXT_JUSTIFY_CENTER;
            else if (c == L'R' || c == L'r') mode = TEXT_JUSTIFY_RIGHT;
            else mode = TEXT_JUSTIFY_LEFT;
        }
        CJustifyNode temp(mode);
        RdlxAppendNode(*rdl, temp);
        return;
    }

    if (wcsncmp(tagName, L"PUSH", tagNameLen) == 0)
    {
        CAttribStackNode temp(CAttribStackNode::OP_PUSH);
        RdlxAppendNode(*rdl, temp);
        return;
    }

    if (wcsncmp(tagName, L"POP", tagNameLen) == 0)
    {
        CAttribStackNode temp(CAttribStackNode::OP_POP);
        RdlxAppendNode(*rdl, temp);
        return;
    }
}

// ParseRdlxEndElement (LAB_0632bdd0). "RDL" and "TRA" are compared FIRST, which matters: wcsncmp
// over TagNameLen also matches prefixes, so a length of 0 or a name such as "T" stops at those
// probes and never clears the flag. The POS/PARA/STYLE probes after TEXT have no effect and are
// not reproduced.
void __cdecl ParseRdlxEndElement(RdlxParseContext& ctx, wchar_t const* tagName, unsigned int tagNameLen)
{
    if (wcsncmp(tagName, L"RDL", tagNameLen) == 0)
        return;
    if (wcsncmp(tagName, L"TRA", tagNameLen) == 0)
        return;
    if (wcsncmp(tagName, L"TEXT", tagNameLen) == 0)
    {
        ctx.textNodeOpen = false;
    }
}

// ParseRdlxCharacters (LAB_0632be60).
void __cdecl ParseRdlxCharacters(RdlxParseContext& ctx, wchar_t const* text, unsigned int len)
{
    // Ctx.Rdl and the tail pointers are used without a test.
    RenderDisplayList* rdl = ctx.rdl;
    if (rdl->m_Count == 0 || !ctx.textNodeOpen)
    {
        return;
    }

    CRDLNode* lastNode = rdl->m_NodeList->prev->node;

    CTextNode* asText = lastNode->operator CTextNode*();
    if (asText == nullptr)
    {
        return;
    }

    // Retail inlines the wstring append here; TextNode::append_text does the same.
    asText->AppendText(text, (int)len);
}

// ============================================================================
// BinaryRDLReader / BinaryRDLWriter / XMLReader / XMLWriter
// The record format is documented on BinaryRDLReader in common_text.h.
// ============================================================================

namespace
{
    // Every binary RDL record starts with this 8-byte header; Length payload bytes follow.
    struct RdlRecordHeader
    {
        int type;               // +0x00  1 TRA, 2 text, 4 position, 5 paragraph, 6 style
        unsigned int length;    // +0x04  payload bytes after the header
    };
    static_assert(sizeof(RdlRecordHeader) == 8, "FRdlRecordHeader must be 8 bytes");

    // RdlRecordHeader::Type of the record kinds the reader and the writer handle.
    enum RdlRecordType
    {
        RDL_RECORD_TRA = 1,
        RDL_RECORD_TEXT = 2,
        RDL_RECORD_POSITION = 4,
        RDL_RECORD_PARAGRAPH = 5,
        RDL_RECORD_STYLE = 6,
    };

    // The fixed-size records. Type 2 (text) is a header plus Length bytes of NUL-terminated
    // UTF-16; type 5 (paragraph) is a bare header.
#pragma pack(push, 1)
    struct RdlTraRecord        // type 1, Length 8
    {
        RdlRecordHeader header;
        unsigned long attrs;    // +0x08  TRANode +0x04
        unsigned int mask;      // +0x0c  TRANode +0x0c
    };
    struct RdlPositionRecord   // type 4, Length 9
    {
        RdlRecordHeader header;
        unsigned char flags;    // +0x08  bit 0 relH (+0x04), bit 1 relV (+0x05)
        float posV;             // +0x09  PositionNode +0x08
        float posH;             // +0x0d  PositionNode +0x0c
    };
    struct RdlStyleRecord      // type 6, Length 2
    {
        RdlRecordHeader header;
        unsigned short styleID; // +0x08  StyleNode +0x04
    };
#pragma pack(pop)
    static_assert(sizeof(RdlTraRecord) == 0x10, "TRA record is 0x10 bytes");
    static_assert(sizeof(RdlPositionRecord) == 0x11, "position record is 0x11 bytes");
    static_assert(sizeof(RdlStyleRecord) == 0xa, "style record is 0xa bytes");
}

// 0x06325ee0 / 0x06325ef0: store the vtable, nothing else.
CBinaryRDLReader::CBinaryRDLReader() {}
CBinaryRDLReader::CBinaryRDLReader(const CBinaryRDLReader&) {}

// 0x0632a560. Type 0, 3 and anything above 6 clear Ok; parsing continues. A record with Length 0
// is skipped whatever its type. Retail never writes TRANode +0x08 or StyleNode +0x06 here (the
// port's constructors zero them; neither is read).
bool CBinaryRDLReader::ReadBuffer(RenderDisplayList& rdl, const char* buffer, unsigned int size)
{
    bool ok = true;
    if (size == 0)
    {
        return ok;
    }

    const unsigned char* cur = reinterpret_cast<const unsigned char*>(buffer);
    do
    {
        // Retail (0632a848..0632a860) steps by Length + 8 and takes that from Size without a
        // test, reads the fixed records' fields whatever Length says and the text to its
        // terminator; the port returns false at a record that does not fit in the bytes left,
        // a fixed record shorter than its fields, or a text record without a terminator.
        if (size < sizeof(RdlRecordHeader))
            return false;
        const RdlRecordHeader* const header = reinterpret_cast<const RdlRecordHeader*>(cur);
        const unsigned int length = header->length;
        if (length > size - sizeof(RdlRecordHeader))
            return false;
        if (length != 0)
        {
            const unsigned char* payload = cur + 8;
            switch (header->type)
            {
            case RDL_RECORD_TRA:
            {
                if (length < sizeof(RdlTraRecord) - sizeof(RdlRecordHeader))
                    return false;
                const RdlTraRecord* const tra = reinterpret_cast<const RdlTraRecord*>(cur);
                TextRenderAttributes attrs;
                attrs.packed = tra->attrs;
                CTRANode node;
                node.SetAttributes(attrs, tra->mask);
                RdlxAppendNode(rdl, node);
                break;
            }
            case RDL_RECORD_TEXT:
            {
                if (wmemchr(reinterpret_cast<const wchar_t*>(payload), L'\0', length / 2) == nullptr)
                    return false;
                CTextNode node;
                node.SetText(reinterpret_cast<const wchar_t*>(payload), -1);
                RdlxAppendNode(rdl, node);
                break;
            }
            case RDL_RECORD_POSITION:
            {
                if (length < sizeof(RdlPositionRecord) - sizeof(RdlRecordHeader))
                    return false;
                const RdlPositionRecord* const pos = reinterpret_cast<const RdlPositionRecord*>(cur);
                CPositionNode node;
                node.m_RelH = (pos->flags & 1) != 0;
                node.m_RelV = ((pos->flags >> 1) & 1) != 0;
                node.m_PosV = pos->posV; // a float load / store, not a raw copy
                node.m_PosH = pos->posH;
                RdlxAppendNode(rdl, node);
                break;
            }
            case RDL_RECORD_PARAGRAPH:
            {
                CParagraphNode node;
                RdlxAppendNode(rdl, node);
                break;
            }
            case RDL_RECORD_STYLE:
            {
                if (length < sizeof(RdlStyleRecord) - sizeof(RdlRecordHeader))
                    return false;
                CStyleNode node(reinterpret_cast<const RdlStyleRecord*>(cur)->styleID);
                RdlxAppendNode(rdl, node);
                break;
            }
            default:
                ok = false;
                break;
            }
        }
        cur += length + 8;
        size -= length + 8;
    } while (size != 0);

    return ok;
}

// 0x0632c0c0: always false in retail.
bool CBinaryRDLReader::ReadFile(RenderDisplayList&, const char*)
{
    return false;
}

// RVA 0xca8a0. Concatenates the text of every type 2 record into Dest, truncating to MaxSize
// wide characters and always NUL-terminating. Retail quirk: everything except 1..5 -- INCLUDING
// 6, the StyleNode record the writer emits -- clears the success flag (the jump table covers only
// 1..5), so a styled message extracts its full text and still returns false. The third
// parameter is never touched.
bool CBinaryRDLReader::ExtractTextFromBuffer(wchar_t* dest, unsigned int maxSize,
                                               unsigned int& /*OutSize*/,
                                               const char* buffer, unsigned int size)
{
    wchar_t* outBuf = dest;
    const unsigned char* cur = reinterpret_cast<const unsigned char*>(buffer);
    unsigned int written = 0;
    bool ok = true;

    // Retail's early-out checks the INPUT buffer size (Size), not the output
    // capacity (MaxSize) -- an empty input just yields an empty output string.
    if (size == 0)
    {
        outBuf[0] = 0;
        return true;
    }

    while (size != 0 && written < maxSize)
    {
        // Retail (0632a916) steps by Length + 8 and takes that from Size without a test (a
        // Length of 0xfffffff8 never moves) and runs wcslen on a text record with no bound;
        // the port ends the walk (false, the text so far kept) at a record that does not fit
        // in the bytes left or a text record without a terminator.
        if (size < sizeof(RdlRecordHeader))
        {
            ok = false;
            break;
        }
        const RdlRecordHeader* const header = reinterpret_cast<const RdlRecordHeader*>(cur);
        int type = header->type;
        unsigned int length = header->length;
        if (length > size - sizeof(RdlRecordHeader))
        {
            ok = false;
            break;
        }
        if (length != 0)
        {
            if (type == RDL_RECORD_TEXT)
            {
                const wchar_t* src = reinterpret_cast<const wchar_t*>((cur + 8));
                if (wmemchr(src, L'\0', length / 2) == nullptr)
                {
                    ok = false;
                    break;
                }
                size_t srcLen = wcslen(src);
                unsigned int count = (unsigned int)(srcLen + 1);
                if (maxSize - written < count)
                {
                    count = maxSize - written;
                }
                wcsncpy(outBuf + written, src, count);
                written = written + count - 1;
            }
            else if (type != RDL_RECORD_TRA && type != 3 && type != RDL_RECORD_POSITION && type != RDL_RECORD_PARAGRAPH)
            {
                ok = false;
            }
        }
        cur += length + 8;
        size -= (length + 8);
    }

    outBuf[written] = 0;
    return ok;
}

// 0x06325f00 / 0x06325f10: store the vtable, nothing else.
CBinaryRDLWriter::CBinaryRDLWriter() {}
CBinaryRDLWriter::CBinaryRDLWriter(const CBinaryRDLWriter&) {}

// 0x0632a970. Per node, all SEVEN type queries are made before any test, in this order: TRANode,
// PositionNode, TextNode, RDLRefNode, ParagraphNode, StyleNode, TextPtrNode; the first match in
// test order wins, and NullNode/JustifyNode/ClipNode/ImageNode/AttribStackNode are skipped without
// a record. An RDLRefNode recurses through the virtual write_buffer. On overflow OutSize holds the
// bytes of the records already written. All size arithmetic is 32-bit unsigned.
bool CBinaryRDLWriter::WriteBuffer(const RenderDisplayList& rdl, char* dest, unsigned int maxSize,
                                   unsigned int& outSize)
{
    RdlListNode* cur = rdl.m_NodeList->next;
    unsigned int written = 0;
    if (cur == rdl.m_NodeList)
    {
        outSize = written;
        return true;
    }

    do
    {
        CRDLNode* node = cur->node;
        char* rec = dest + written;
        RdlRecordHeader* const header = reinterpret_cast<RdlRecordHeader*>(rec);

        CTRANode* asTra = node->operator CTRANode*();
        CPositionNode* asPos = node->operator CPositionNode*();
        CTextNode* asText = node->operator CTextNode*();
        CRDLRefNode* asRef = node->operator CRDLRefNode*();
        CParagraphNode* asPara = node->operator CParagraphNode*();
        CStyleNode* asStyle = node->operator CStyleNode*();
        CTextPtrNode* asTextPtr = node->operator CTextPtrNode*();

        if (asTra != nullptr)
        {
            if (written + sizeof(RdlTraRecord) > maxSize)
            {
                outSize = written;
                return false;
            }
            RdlTraRecord* const tra = reinterpret_cast<RdlTraRecord*>(rec);
            tra->header.type = RDL_RECORD_TRA;
            tra->header.length = 8;
            tra->attrs = asTra->m_Attrs.packed;
            tra->mask = asTra->m_Mask;
            written += sizeof(RdlTraRecord);
        }
        else if (asPos != nullptr)
        {
            if (written + sizeof(RdlPositionRecord) > maxSize)
            {
                outSize = written;
                return false;
            }
            RdlPositionRecord* const pos = reinterpret_cast<RdlPositionRecord*>(rec);
            pos->header.type = RDL_RECORD_POSITION;
            pos->header.length = 9;
            pos->flags = (asPos->m_RelV ? 2 : 0) | (asPos->m_RelH ? 1 : 0);
            pos->posV = asPos->m_PosV;
            pos->posH = asPos->m_PosH;
            written += sizeof(RdlPositionRecord);
        }
        else if (asTextPtr != nullptr)
        {
            const unsigned int recLen = asTextPtr->m_TextLen * 2 + 2;
            if (recLen + written + 8 > maxSize)
            {
                outSize = written;
                return false;
            }
            header->length = recLen;
            header->type = RDL_RECORD_TEXT;
            memcpy(rec + 8, asTextPtr->m_TextPtr, recLen - 2);
            *(wchar_t*)(rec + 8 + recLen - 2) = 0;
            written += recLen + 8;
        }
        else if (asText != nullptr)
        {
            const unsigned int recLen = (unsigned int)asText->m_Text.size() * 2 + 2;
            if (recLen + written + 8 > maxSize)
            {
                outSize = written;
                return false;
            }
            header->type = RDL_RECORD_TEXT;
            header->length = recLen;
            // The string's terminator is copied too (RecLen includes it).
            const wchar_t* src = asText->m_Text.c_str();
            memcpy(rec + 8, src, recLen);
            written += recLen + 8;
        }
        else if (asPara != nullptr)
        {
            if (written + 8 > maxSize)
            {
                outSize = written;
                return false;
            }
            header->type = RDL_RECORD_PARAGRAPH;
            header->length = 0;
            written += 8;
        }
        else if (asStyle != nullptr)
        {
            if (written + sizeof(RdlStyleRecord) > maxSize)
            {
                outSize = written;
                return false;
            }
            RdlStyleRecord* const styleRec = reinterpret_cast<RdlStyleRecord*>(rec);
            styleRec->header.length = 2;
            styleRec->header.type = RDL_RECORD_STYLE;
            styleRec->styleID = asStyle->GetStyleID();
            written += sizeof(RdlStyleRecord);
        }
        else if (asRef != nullptr)
        {
            unsigned int subSize = 0;
            if (!WriteBuffer(asRef->m_List, rec, maxSize - written, subSize))
            {
                outSize = subSize + written;
                return false;
            }
            written += subSize;
        }

        cur = cur->next;
    } while (cur != rdl.m_NodeList);

    outSize = written;
    return true;
}

// 0x0632c0c0: always false in retail.
bool CBinaryRDLWriter::WriteFile(const RenderDisplayList&, const char*)
{
    return false;
}

// RVA 0xc5ea0
CXMLReader::CXMLReader() {}
CXMLReader::CXMLReader(const CXMLReader&) {}

// ============================================================================
// XMLReader::read_buffer / read_file (0632ac30 / 0632bf80) drive MSXML2's SAXXMLReader COM
// object (not a DOM document) with a sink built on their own stack. Neither initialises COM:
// the calling thread must already have done so, else CoCreateInstance fails and they return
// false, as in retail.
// ============================================================================

namespace
{
    // Retail's base layer of the sink, RTTI .?AVContentHandler@@, vftable .rdata:063a4684 (15
    // slots): every interface slot is an ICF-folded "return 0" stub (QueryInterface returns S_OK
    // WITHOUT writing *ppv); slot 14 is the scalar deleting destructor LAB_0632af90. No reference
    // count: the sink lives on the stack of read_buffer / read_file.
    class CContentHandler : public ISAXContentHandlerRdlx  // retail: ContentHandler
    {
    public:
        virtual ~CContentHandler() {}

        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void**) override { return 0; }
        ULONG STDMETHODCALLTYPE AddRef() override { return 0; }
        ULONG STDMETHODCALLTYPE Release() override { return 0; }
        HRESULT STDMETHODCALLTYPE putDocumentLocator(IUnknown*) override { return 0; }
        HRESULT STDMETHODCALLTYPE startDocument() override { return 0; }
        HRESULT STDMETHODCALLTYPE endDocument() override { return 0; }
        HRESULT STDMETHODCALLTYPE startPrefixMapping(const wchar_t*, int, const wchar_t*, int) override { return 0; }
        HRESULT STDMETHODCALLTYPE endPrefixMapping(const wchar_t*, int) override { return 0; }
        HRESULT STDMETHODCALLTYPE startElement(const wchar_t*, int, const wchar_t*, int, const wchar_t*, int,
                                               ISAXAttributesRdlx*) override { return 0; }
        HRESULT STDMETHODCALLTYPE endElement(const wchar_t*, int, const wchar_t*, int, const wchar_t*, int) override { return 0; }
        HRESULT STDMETHODCALLTYPE characters(const wchar_t*, int) override { return 0; }
        HRESULT STDMETHODCALLTYPE ignorableWhitespace(const wchar_t*, int) override { return 0; }
        HRESULT STDMETHODCALLTYPE processingInstruction(const wchar_t*, int, const wchar_t*, int) override { return 0; }
        HRESULT STDMETHODCALLTYPE skippedEntity(const wchar_t*, int) override { return 0; }
    };

    // The sink itself, RTTI .?AVRDLXParser@@, vftable .rdata:063a4644: overrides startElement /
    // endElement / characters (slots 8/9/10) and the destructor (slot 14, FUN_0632bf60).
    class CRDLXParser : public CContentHandler  // retail: RDLXParser
    {
    public:
        // +0x04..+0x10 behind the vptr. Public because read_file / read_buffer pass &Ctx.Reader
        // straight to CoCreateInstance, as retail does.
        RdlxParseContext m_Ctx;

        explicit CRDLXParser(RenderDisplayList& rdl)
        {
            m_Ctx.reader = nullptr;
            m_Ctx.skipParse = 0;
            m_Ctx.rdl = &rdl;
            m_Ctx.textNodeOpen = false;
        }

        // FUN_0632afb0 (body of the slot-14 scalar deleting destructor). The sink owns the
        // reference CoCreateInstance writes into Ctx.Reader; the Release calls in read_buffer's
        // epilogues are this destructor inlined.
        virtual ~CRDLXParser()
        {
            if (m_Ctx.reader != nullptr)
            {
                m_Ctx.reader->Release();
                m_Ctx.reader = nullptr;
            }
        }

        HRESULT STDMETHODCALLTYPE startElement(const wchar_t*, int, const wchar_t* pwchLocalName,
                                               int cchLocalName, const wchar_t*, int,
                                               ISAXAttributesRdlx* attributes) override
        {
            ParseRdlxTag(m_Ctx, pwchLocalName, (unsigned int)cchLocalName, attributes);
            return S_OK;
        }
        HRESULT STDMETHODCALLTYPE endElement(const wchar_t*, int, const wchar_t* pwchLocalName,
                                             int cchLocalName, const wchar_t*, int) override
        {
            ParseRdlxEndElement(m_Ctx, pwchLocalName, (unsigned int)cchLocalName);
            return S_OK;
        }
        HRESULT STDMETHODCALLTYPE characters(const wchar_t* pwchChars, int cchChars) override
        {
            ParseRdlxCharacters(m_Ctx, pwchChars, (unsigned int)cchChars);
            return S_OK;
        }
    };
}

// 0x0632bf80. The sink is constructed FIRST and the reader is created straight into its +0x04;
// only the sink's destructor releases it.
bool CXMLReader::ReadFile(RenderDisplayList& rdl, const char* filename)
{
    CRDLXParser handler(rdl);
    HRESULT hr = CoCreateInstance(CLSID_SAXXMLReader_Rdlx, nullptr,
                                  CLSCTX_INPROC_SERVER | CLSCTX_INPROC_HANDLER | CLSCTX_LOCAL_SERVER,
                                  IID_ISAXXMLReader_Rdlx, reinterpret_cast<void**>(&handler.m_Ctx.reader));
    // Only a negative HRESULT fails; the reader is then used without a null check.
    if (hr < 0)
    {
        return false;
    }

    // Anything but exactly S_OK fails.
    if (handler.m_Ctx.reader->putContentHandler(&handler) != S_OK)
    {
        return false;
    }

    // Always zero in practice (never written after the zero-init).
    if (handler.m_Ctx.skipParse != 0)
    {
        return false;
    }

    // A 999-char cap. Retail does not terminate a name that fills the cap (UB in retail); the
    // port terminates the last slot to stay deterministic.
    wchar_t wideFilename[1000];
    mbstowcs(wideFilename, filename, 0x3e7);
    wideFilename[999] = L'\0';

    return handler.m_Ctx.reader->parseURL(wideFilename) == S_OK;
}

// RVA 0xcc0a0: always false in retail.
bool CXMLReader::ExtractTextFromBuffer(wchar_t* /*Dest*/, unsigned int /*MaxSize*/,
                                         unsigned int& /*OutSize*/,
                                         const char* /*Buffer*/, unsigned int /*Size*/)
{
    return false;
}

bool CXMLReader::ReadBuffer(RenderDisplayList& rdl, const char* buffer, unsigned int size)
{
    // .text:0632ac30. Same sink / reader ownership and result checks as read_file.
    CRDLXParser handler(rdl);
    HRESULT hr = CoCreateInstance(CLSID_SAXXMLReader_Rdlx, nullptr,
                                  CLSCTX_INPROC_SERVER | CLSCTX_INPROC_HANDLER | CLSCTX_LOCAL_SERVER,
                                  IID_ISAXXMLReader_Rdlx, reinterpret_cast<void**>(&handler.m_Ctx.reader));
    if (hr < 0)
    {
        return false;
    }

    if (handler.m_Ctx.reader->putContentHandler(&handler) != S_OK)
    {
        return false;
    }

    if (handler.m_Ctx.skipParse != 0)
    {
        return false;
    }

    // _bstr_t::Data_t(BSTR, false) is FUN_0632ae70.
    _bstr_t raw(SysAllocStringByteLen(buffer, size), false);

    // VC6's inline _variant_t(const _bstr_t&). Retail writes only vt and bstrVal; the reserved
    // words are zeroed here rather than left as stack contents.
    VARIANT input;
    memset(&input, 0, sizeof(input));
    input.vt = VT_BSTR;
    wchar_t* rawChars = raw;
    input.bstrVal = SysAllocStringByteLen(reinterpret_cast<const char*>(rawChars), SysStringByteLen(rawChars));
    if (input.bstrVal == nullptr)
    {
        _com_issue_error(E_OUTOFMEMORY);
    }

    HRESULT parseHr = handler.m_Ctx.reader->parse(input);

    // VC6's ~_variant_t.
    HRESULT clearHr = VariantClear(&input);
    if (clearHr < 0)
    {
        _com_issue_error(clearHr);
    }

    // Raw is released next (FUN_0632aed0), then the sink.
    return parseHr == S_OK;
}

// RVA 0xc5ec0
CXMLWriter::CXMLWriter() {}
CXMLWriter::CXMLWriter(const CXMLWriter&) {}

// RVA 0xcc0b0: always fails in retail.
bool CXMLWriter::WriteBuffer(const RenderDisplayList&, char*, unsigned int, unsigned int&)
{
    return false;
}

// .text:0632c0c0: always fails (ICF stub shared with BinaryRDLWriter::write_file).
bool CXMLWriter::WriteFile(const RenderDisplayList&, const char*)
{
    return false;
}
