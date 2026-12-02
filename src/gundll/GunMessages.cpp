// The message base classes, the serialisation into the shared buffer, the message classes on
// Freelancer's paths and the generic message for every other received type.
//
// Retail: gundll.dll, base classes (0x1001c3a0..0x1001ca6f), message classes 0x1100..0x1302
// (0x1000cba0..0x1000db51), 0x7100 / 0x7200 / 0x7104 / 0x7204 (0x10019250..0x1001a8cc).

#include "GunMessages.h"

#include "GunMemory.h"
#include "GunText.h"
#include "GunXmlParser.h"
#include "GunXmlWriter.h"
#include "GunDll/Protocol.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>

namespace
{
    // .bss 0x10055058 / 0x1005505c / 0x10055060: the spin lock, its owner and the 0xffff-character
    // buffer every message is serialised into.
    volatile LONG g_SerialLock = 0;
    DWORD g_SerialOwner = 0;
    wchar_t g_SerialBuffer[0x10000];

    const int SERIAL_CHARS = 0xffff;

    // Formats of the leaf serialisers (wide strings 0x10050228..0x10050600).
    const wchar_t g_FormatOpen[] = L"<%hs ";                                      // 0x10050c18
    const wchar_t g_FormatCx[] = L"%hs=\"0x%x\" ";                                // 0x10050c24
    const wchar_t g_FormatCxHr[] = L"%hs=\"0x%x\" %hs=\"0x%x\" ";                 // 0x10050c3c
    const wchar_t g_FormatStrEmpty[] = L"%hs=\"%ls\" />";                         // 0x10050228
    const wchar_t g_FormatClose[] = L"</%hs> ";                                   // 0x10050244
    const wchar_t g_FormatIntOpen[] = L"%hs=\"%d\" >";                            // 0x10050254
    const wchar_t g_FormatIntStrOpen[] = L"%hs=\"%d\" %hs=\"%ls\" >";             // 0x1005026c
    const wchar_t g_FormatIntEmpty[] = L"%hs=\"%d\" />";                          // 0x10050298
    const wchar_t g_FormatEmpty[] = L"/>";                                        // 0x100502b0
    const wchar_t g_FormatGt[] = L">";                                            // 0x100502fc
    const wchar_t g_FormatPage[] = L"%hs=\"%d\" %hs=\"%d\" %hs=\"%d\" %hs=\"%ls\" />";   // 0x100505a8
    const wchar_t g_FormatPageRes[] = L"%hs=\"%d\" %hs=\"%d\" %hs=\"%d\" %hs=\"%d\" >";  // 0x100505f8

    // Element names (.rdata 0x10049eb8.., 0x1004a5cc..).
    const char g_ElementConnect[] = "Connect";
    const char g_ElementConnectRes[] = "ConnectRes";
    const char g_ElementConInfo[] = "ConInfo";
    const char g_ElementConInfoRes[] = "ConInfoRes";
    const char g_ElementConnectEv[] = "ConnectEv";
    const char g_ElementDisconnectEv[] = "DisconnectEv";
    const char g_ElementConnectFailedEv[] = "ConnectFailedEv";
    const char g_ElementHostData[] = "HostData";
    const char g_ElementHostDataRes[] = "HostDataRes";
    const char g_ElementPage[] = "Page";
    const char g_ElementPageRes[] = "PageRes";

    // The 0x10075060 the original passes as the node of every document call: never written, so
    // always the root element.
    FXMLNode* const g_RootNode = nullptr;

    const char* ElementOf(unsigned long type)
    {
        const GunMessageClass* const gunMessageClass = GunFindMessageClass(type);
        return gunMessageClass != nullptr ? gunMessageClass->element : "";
    }
}

// 0x1001c480
void GunInitSerialLock()
{
    g_SerialLock = 0;
    g_SerialOwner = 0;
}

namespace
{
    // 0x1001c470: the static initialiser that runs GunInitSerialLock when the library loads.
    struct SerialLockInit
    {
        SerialLockInit()
        {
            GunInitSerialLock();
        }
    } g_SerialLockInit;
}

// ---------------------------------------------------------------------------------------------
// Base classes
// ---------------------------------------------------------------------------------------------

// 0x1001c3f0
CGunMessage::CGunMessage(unsigned long typeIn)
{
    m_Ready = 0;
    m_Type = typeIn;
    m_Document = nullptr;
    m_Text = nullptr;
    m_TextLength = 0;
    m_TextCapacity = 0;
}

// 0x1001c3a0
CGunMessage::CGunMessage(unsigned long typeIn, CXmlDocument* documentIn)
{
    m_Type = typeIn;
    m_Ready = 0;
    m_Document = documentIn;
    m_Text = nullptr;
    m_TextLength = 0;
    m_TextCapacity = 0;
}

// 0x1001c420
CGunMessage::~CGunMessage()
{
    if (m_Document != nullptr)
    {
        GunXMLRelease(m_Document);
        m_Document = nullptr;
    }
    if (m_Text != nullptr)
    {
        GunFree(m_Text);
        m_Text = nullptr;
    }
}

// 0x1001c460
HRESULT __stdcall CGunMessage::Parse()
{
    m_Ready = 1;
    return S_OK;
}

// 0x1001c490. The spin waits with Sleep(0) (its counter starts and stays at 0). A serialiser
// failing with anything but 0xC1120002 is not noticed; the text is then converted as it stands.
HRESULT __stdcall CGunMessage::Render()
{
    int chars = 0;
    char* utf8 = nullptr;
    int written = 0;
    HRESULT result;
    while (InterlockedExchange(&g_SerialLock, 1) == 1)
        Sleep(0);
    g_SerialOwner = GetCurrentThreadId();
    if (m_Document != nullptr)
        result = m_Document->Serialize(g_SerialBuffer, SERIAL_CHARS, &chars);
    else
        result = Serialize(g_SerialBuffer, SERIAL_CHARS, &chars);
    if (result == GUN_E_BUFFERTOOSMALL)
    {
        result = GUN_E_STRINGTOOLONG;
    }
    else
    {
        int size = chars * 2;
        g_SerialBuffer[SERIAL_CHARS] = 0;
        utf8 = static_cast<char*>(GunAlloc(size));
        if (utf8 == nullptr)
        {
            result = E_OUTOFMEMORY;
        }
        else
        {
            result = GunWideToUTF8(g_SerialBuffer, utf8, size, &written);
            bool store = true;
            if (result == GUN_E_BUFFERTOOSMALL)
            {
                GunFree(utf8);
                // The original keeps the freed pointer here and frees it again when the next
                // call fails (0x1001c5dd); that call fails only when memory runs out.
                utf8 = nullptr;
                result = GunWideToUTF8Alloc(g_SerialBuffer, &utf8, &written);
                if (result < 0)
                    store = false;
                else
                    size = written;
            }
            if (store)
            {
                m_Text = utf8;
                utf8 = nullptr;
                m_TextLength = written;
                m_TextCapacity = size;
            }
        }
    }
    g_SerialOwner = 0;
    InterlockedExchange(&g_SerialLock, 0);
    if (utf8 != nullptr)
        GunFree(utf8);
    return result;
}

// 0x1001c600
HRESULT __stdcall CGunMessage::GetBytes(char* buffer, unsigned long size, unsigned long* length)
{
    HRESULT result = S_OK;
    if (m_Ready == 0)
        return GUN_E_NOTINITIALIZED;
    if (m_Text == nullptr)
    {
        result = Render();
        if (result < 0)
            return result;
    }
    if (size < m_TextLength)
        return GUN_E_BUFFERTOOSMALL;
    memcpy(buffer, m_Text, m_TextLength);
    *length = m_TextLength;
    return result;
}

// 0x1001c6a0
HRESULT __stdcall CGunMessage::WriteOpenTag(wchar_t* buffer, const char* name, int maxChars, int* length)
{
    const int written = _snwprintf(buffer, maxChars, g_FormatOpen, name);
    if (written < 0)
        return GUN_E_BUFFERTOOSMALL;
    *length = written;
    return S_OK;
}

// 0x1001c9a0
CGunMessageEvent::CGunMessageEvent(unsigned long typeIn)
    : CGunMessage(typeIn)
{
}

// 0x1001c9e0
CGunMessageEvent::CGunMessageEvent(unsigned long typeIn, CXmlDocument* documentIn)
    : CGunMessage(typeIn, documentIn)
{
}

// 0x1001ca00
CGunMessageEvent::~CGunMessageEvent()
{
}

// 0x1001ca20
HRESULT __stdcall CGunMessageEvent::Parse()
{
    return CGunMessage::Parse();
}

// 0x1001ca10
HRESULT __stdcall CGunMessageEvent::SetHeader(unsigned long unused)
{
    (void)unused;
    return S_OK;
}

// 0x1001ca30
HRESULT __stdcall CGunMessageEvent::WriteEventOpenTag(wchar_t* buffer, const char* name, int maxChars, int* length)
{
    int written = 0;
    const HRESULT result = WriteOpenTag(buffer, name, maxChars, &written);
    if (result >= 0)
        *length = written;
    return result;
}

// 0x1001c6e0
CGunMessageCx::CGunMessageCx(unsigned long typeIn)
    : CGunMessage(typeIn)
{
    m_Cx = 0;
}

// 0x1001c720
CGunMessageCx::CGunMessageCx(unsigned long typeIn, CXmlDocument* documentIn)
    : CGunMessage(typeIn, documentIn)
{
    m_Cx = 0;
}

// 0x1001c750
CGunMessageCx::~CGunMessageCx()
{
}

// 0x1001c770
HRESULT __stdcall CGunMessageCx::Parse()
{
    const HRESULT result = CGunMessage::Parse();
    if (result < 0)
        return result;
    return m_Document->GetAttrHex(g_RootNode, g_GunAttr_Cx, reinterpret_cast<int*>(&m_Cx));
}

// 0x1001c760
HRESULT __stdcall CGunMessageCx::SetCx(unsigned long cxIn)
{
    m_Cx = cxIn;
    return S_OK;
}

// 0x1001c7a0
HRESULT __stdcall CGunMessageCx::WriteCxOpenTag(wchar_t* buffer, const char* name, int maxChars, int* length)
{
    int written = 0;
    const HRESULT result = WriteOpenTag(buffer, name, maxChars, &written);
    if (result < 0)
        return result;
    const int header = _snwprintf(buffer + written, maxChars - written, g_FormatCx, g_GunAttr_Cx, m_Cx);
    if (header < 0)
        return GUN_E_BUFFERTOOSMALL;
    *length = written + header;
    return result;
}

// 0x1001c820
CGunMessageCxHr::CGunMessageCxHr(unsigned long typeIn)
    : CGunMessage(typeIn)
{
    m_Cx = 0;
    m_HR = 0;
}

// 0x1001c870
CGunMessageCxHr::CGunMessageCxHr(unsigned long typeIn, CXmlDocument* documentIn)
    : CGunMessage(typeIn, documentIn)
{
    m_Cx = 0;
    m_HR = 0;
}

// 0x1001c8a0
CGunMessageCxHr::~CGunMessageCxHr()
{
}

// 0x1001c8d0
HRESULT __stdcall CGunMessageCxHr::Parse()
{
    HRESULT result = CGunMessage::Parse();
    if (result < 0)
        return result;
    result = m_Document->GetAttrHex(g_RootNode, g_GunAttr_Cx, reinterpret_cast<int*>(&m_Cx));
    if (result < 0)
        return result;
    return m_Document->GetAttrHex2(g_RootNode, g_GunAttr_HR, reinterpret_cast<int*>(&m_HR));
}

// 0x1001c8b0
HRESULT __stdcall CGunMessageCxHr::SetCxHr(unsigned long cxIn, HRESULT hrIn)
{
    m_Cx = cxIn;
    m_HR = hrIn;
    return S_OK;
}

// 0x1001c920
HRESULT __stdcall CGunMessageCxHr::WriteCxHrOpenTag(wchar_t* buffer, const char* name, int maxChars, int* length)
{
    int written = 0;
    const HRESULT result = WriteOpenTag(buffer, name, maxChars, &written);
    if (result < 0)
        return result;
    const int header = _snwprintf(buffer + written, maxChars - written, g_FormatCxHr, g_GunAttr_Cx, m_Cx, g_GunAttr_HR, m_HR);
    if (header < 0)
        return GUN_E_BUFFERTOOSMALL;
    *length = written + header;
    return result;
}

// ---------------------------------------------------------------------------------------------
// 0x1100 Connect
// ---------------------------------------------------------------------------------------------

// 0x1000cba0
CGunConnectMsg::CGunConnectMsg()
    : CGunMessageCx(GUN_TYPE_CONNECT)
{
    m_ProtoVer = nullptr;
}

// 0x1000cbe0
CGunConnectMsg::CGunConnectMsg(CXmlDocument* documentIn)
    : CGunMessageCx(GUN_TYPE_CONNECT, documentIn)
{
    m_ProtoVer = nullptr;
}

// 0x1000cd00
CGunConnectMsg::~CGunConnectMsg()
{
    if (m_Document == nullptr)
        GunFree(m_ProtoVer);
}

// 0x1000cc10
HRESULT __stdcall CGunConnectMsg::Init(unsigned long cxIn, const wchar_t* protoVerIn)
{
    if (m_Document != nullptr)
        return GUN_E_READONLY;
    const HRESULT result = SetCx(cxIn);
    if (result < 0)
        return result;
    wchar_t* const copy = GunStrDupW(protoVerIn);
    if (copy == nullptr && protoVerIn != nullptr)
        return E_OUTOFMEMORY;
    m_ProtoVer = copy;
    m_Ready = 1;
    return S_OK;
}

// 0x1000cc70
HRESULT __stdcall CGunConnectMsg::Parse()
{
    wchar_t* value = nullptr;
    if (m_Document == nullptr)
        return GUN_E_MISSINGOBJECT;
    HRESULT result = CGunMessageCx::Parse();
    if (result >= 0)
    {
        result = m_Document->GetAttr(g_RootNode, g_GunAttr_ProtoVer, &value);
        if (result == GUN_E_ATTRIBUTENOTFOUND)
        {
            m_ProtoVer = value;
            return S_OK;
        }
        if (result >= 0)
        {
            m_ProtoVer = value;
            return result;
        }
    }
    if (value != nullptr)
        GunFree(value);
    return result;
}

// 0x1000cd60
HRESULT __stdcall CGunConnectMsg::Serialize(wchar_t* buffer, int maxChars, int* length)
{
    wchar_t* escaped = nullptr;
    int written = 0;
    HRESULT result = WriteCxOpenTag(buffer, g_ElementConnect, maxChars, &written);
    if (result >= 0)
    {
        const int total = written;
        buffer += written;
        maxChars -= written;
        result = GunXMLEscape(m_ProtoVer, &escaped);
        if (result >= 0)
        {
            result = GunXMLPrintf(buffer, maxChars, &written, g_FormatStrEmpty, g_GunAttr_ProtoVer, escaped);
            if (result >= 0)
                *length = total + written;
        }
    }
    if (escaped != m_ProtoVer)
        GunFree(escaped);
    return result;
}

// ---------------------------------------------------------------------------------------------
// 0x1103 ConInfo
// ---------------------------------------------------------------------------------------------

// 0x1000d110
CGunConInfoMsg::CGunConInfoMsg()
    : CGunMessageCx(GUN_TYPE_CON_INFO)
{
    m_Locale = 0;
    m_CDKey = nullptr;
    m_AppGUID = nullptr;
    m_Random = nullptr;
}

// 0x1000d160
CGunConInfoMsg::CGunConInfoMsg(CXmlDocument* documentIn)
    : CGunMessageCx(GUN_TYPE_CON_INFO, documentIn)
{
    m_Locale = 0;
    m_CDKey = nullptr;
    m_AppGUID = nullptr;
    m_Random = nullptr;
}

// 0x1000d3e0
CGunConInfoMsg::~CGunConInfoMsg()
{
    GunFreeBlob(m_Document != nullptr, m_CDKey);
    GunFreeBlob(m_Document != nullptr, m_Random);
    if (m_Document == nullptr)
        GunFree(m_AppGUID);
}

// 0x1000d190
HRESULT __stdcall CGunConInfoMsg::Init(unsigned long cxIn, int localeIn, const GunBlob* cdKeyIn,
                                       const wchar_t* appGUIDIn, const GunBlob* randomIn)
{
    GunBlob* keyCopy = nullptr;
    GunBlob* randomCopy = nullptr;
    wchar_t* guidCopy = nullptr;
    if (m_Document != nullptr)
        return GUN_E_READONLY;
    HRESULT result = SetCx(cxIn);
    if (result < 0)
        goto Failed;
    result = GunCopyBlob(&keyCopy, cdKeyIn);
    if (result < 0)
        goto Failed;
    guidCopy = GunStrDupW(appGUIDIn);
    if (guidCopy == nullptr && appGUIDIn != nullptr)
    {
        result = E_OUTOFMEMORY;
        goto Failed;
    }
    result = GunCopyBlob(&randomCopy, randomIn);
    if (result < 0)
        goto Failed;
    m_CDKey = keyCopy;
    m_AppGUID = guidCopy;
    m_Ready = 1;
    m_Locale = localeIn;
    m_Random = randomCopy;
    return result;

Failed:
    if (keyCopy != nullptr)
        GunFreeBlob(m_Document != nullptr, keyCopy);
    if (guidCopy != nullptr)
        GunFree(guidCopy);
    if (randomCopy != nullptr)
        GunFreeBlob(m_Document != nullptr, randomCopy);
    return result;
}

// 0x1000d280. When Random fails after m_AppGUID was found, the original passes m_AppGUID - a
// pointer into the document - to operator delete (0x1000d3ac); its header word is two characters
// of the text, never a valid tag, so nothing is freed.
HRESULT __stdcall CGunConInfoMsg::Parse()
{
    int localeValue = 0;
    GunBlob* keyValue = nullptr;
    wchar_t* guidValue = nullptr;
    GunBlob* randomValue = nullptr;
    if (m_Document == nullptr)
        return GUN_E_MISSINGOBJECT;
    HRESULT result = CGunMessageCx::Parse();
    if (result < 0)
        goto Failed;
    result = m_Document->GetAttrInt(g_RootNode, g_GunAttr_Locale, &localeValue);
    if (result != GUN_E_ATTRIBUTENOTFOUND && result < 0)
        goto Failed;
    result = GunReadBlob(m_Document, g_RootNode, g_GunAttr_CDKey, &keyValue);
    if (result != GUN_E_ATTRIBUTENOTFOUND && result < 0)
        goto Failed;
    result = m_Document->GetAttr(g_RootNode, g_GunAttr_AppGUID, &guidValue);
    if (result != GUN_E_ATTRIBUTENOTFOUND && result < 0)
        goto Failed;
    result = GunReadBlob(m_Document, g_RootNode, g_GunAttr_Random, &randomValue);
    if (result == GUN_E_ATTRIBUTENOTFOUND)
        result = S_OK;
    else if (result < 0)
        goto Failed;
    m_Locale = localeValue;
    m_Random = randomValue;
    m_CDKey = keyValue;
    m_AppGUID = guidValue;
    return result;

Failed:
    if (keyValue != nullptr)
        GunFreeBlob(m_Document != nullptr, keyValue);
    if (guidValue != nullptr)
        GunFree(guidValue);
    if (randomValue != nullptr)
        GunFreeBlob(m_Document != nullptr, randomValue);
    return result;
}

// 0x1000d470
HRESULT __stdcall CGunConInfoMsg::Serialize(wchar_t* buffer, int maxChars, int* length)
{
    wchar_t* escaped = nullptr;
    int written = 0;
    HRESULT result = WriteCxOpenTag(buffer, g_ElementConInfo, maxChars, &written);
    if (result >= 0)
    {
        int total = written;
        buffer += written;
        maxChars -= written;
        result = GunXMLEscape(m_AppGUID, &escaped);
        if (result < 0)
            goto Done;
        result = GunXMLPrintf(buffer, maxChars, &written, g_FormatIntStrOpen, g_GunAttr_Locale, m_Locale,
                              g_GunAttr_AppGUID, escaped);
        if (result < 0)
            goto Done;
        buffer += written;
        maxChars -= written;
        total += written;
        result = GunWriteBlob(buffer, maxChars, &written, g_GunAttr_CDKey, m_CDKey);
        if (result < 0)
            goto Done;
        buffer += written;
        maxChars -= written;
        total += written;
        result = GunWriteBlob(buffer, maxChars, &written, g_GunAttr_Random, m_Random);
        if (result < 0)
            goto Done;
        buffer += written;
        maxChars -= written;
        total += written;
        result = GunXMLPrintf(buffer, maxChars, &written, g_FormatClose, g_ElementConInfo);
        if (result < 0)
            goto Done;
        *length = total + written;
    }
Done:
    if (escaped != m_AppGUID)
        GunFree(escaped);
    return result;
}

// ---------------------------------------------------------------------------------------------
// 0x1200 ConnectRes
// ---------------------------------------------------------------------------------------------

// 0x1000ce10
CGunConnectResMsg::CGunConnectResMsg()
    : CGunMessageCxHr(GUN_TYPE_CONNECT_RES)
{
    m_Random = 0;
    m_RsaKey = nullptr;
}

// 0x1000ce50
CGunConnectResMsg::CGunConnectResMsg(CXmlDocument* documentIn)
    : CGunMessageCxHr(GUN_TYPE_CONNECT_RES, documentIn)
{
    m_Random = 0;
    m_RsaKey = nullptr;
}

// 0x1000cff0
CGunConnectResMsg::~CGunConnectResMsg()
{
    GunFreeBlob(m_Document != nullptr, m_RsaKey);
}

// 0x1000ce80
HRESULT __stdcall CGunConnectResMsg::Init(unsigned long cxIn, HRESULT hrIn, int randomIn, const GunBlob* rsaKeyIn)
{
    GunBlob* keyCopy = nullptr;
    if (m_Document != nullptr)
        return GUN_E_READONLY;
    HRESULT result = SetCxHr(cxIn, hrIn);
    if (result >= 0)
    {
        result = GunCopyBlob(&keyCopy, rsaKeyIn);
        if (result >= 0)
        {
            m_Ready = 1;
            m_Random = randomIn;
            m_RsaKey = keyCopy;
            return result;
        }
    }
    if (keyCopy != nullptr)
        GunFreeBlob(m_Document != nullptr, keyCopy);
    return result;
}

// 0x1000cf10
HRESULT __stdcall CGunConnectResMsg::Parse()
{
    int randomValue = 0;
    GunBlob* keyValue = nullptr;
    if (m_Document == nullptr)
        return GUN_E_MISSINGOBJECT;
    HRESULT result = CGunMessageCxHr::Parse();
    if (result < 0)
        goto Failed;
    result = m_Document->GetAttrInt(g_RootNode, g_GunAttr_Random, &randomValue);
    if (result != GUN_E_ATTRIBUTENOTFOUND && result < 0)
        goto Failed;
    result = GunReadBlob(m_Document, g_RootNode, g_GunAttr_RSAKey, &keyValue);
    if (result == GUN_E_ATTRIBUTENOTFOUND)
        result = S_OK;
    else if (result < 0)
        goto Failed;
    m_Random = randomValue;
    m_RsaKey = keyValue;
    return result;

Failed:
    if (keyValue != nullptr)
        GunFreeBlob(m_Document != nullptr, keyValue);
    return result;
}

// 0x1000d050. GunWriteBlob reports a text that does not fit as Length -1 with S_OK; the
// original goes on with it (the buffer pointer then moves back one character).
HRESULT __stdcall CGunConnectResMsg::Serialize(wchar_t* buffer, int maxChars, int* length)
{
    int written = 0;
    HRESULT result = WriteCxHrOpenTag(buffer, g_ElementConnectRes, maxChars, &written);
    if (result < 0)
        return result;
    int total = written;
    maxChars -= written;
    buffer += written;
    result = GunXMLPrintf(buffer, maxChars, &written, g_FormatIntOpen, g_GunAttr_Random, m_Random);
    if (result < 0)
        return result;
    buffer += written;
    maxChars -= written;
    total += written;
    result = GunWriteBlob(buffer, maxChars, &written, g_GunAttr_RSAKey, m_RsaKey);
    if (result < 0)
        return result;
    maxChars -= written;
    buffer += written;
    total += written;
    result = GunXMLPrintf(buffer, maxChars, &written, g_FormatClose, g_ElementConnectRes);
    if (result < 0)
        return result;
    *length = total + written;
    return result;
}

// ---------------------------------------------------------------------------------------------
// 0x1203 ConInfoRes
// ---------------------------------------------------------------------------------------------

// 0x1000d5c0
CGunConInfoResMsg::CGunConInfoResMsg()
    : CGunMessageCxHr(GUN_TYPE_CON_INFO_RES)
{
    m_Time = 0;
}

// 0x1000d600
CGunConInfoResMsg::CGunConInfoResMsg(CXmlDocument* documentIn)
    : CGunMessageCxHr(GUN_TYPE_CON_INFO_RES, documentIn)
{
    m_Time = 0;
}

// 0x1000d6e0
CGunConInfoResMsg::~CGunConInfoResMsg()
{
}

// 0x1000d630
HRESULT __stdcall CGunConInfoResMsg::Init(unsigned long cxIn, HRESULT hrIn, int timeIn)
{
    if (m_Document != nullptr)
        return GUN_E_READONLY;
    const HRESULT result = SetCxHr(cxIn, hrIn);
    if (result >= 0)
    {
        m_Ready = 1;
        m_Time = timeIn;
    }
    return result;
}

// 0x1000d670
HRESULT __stdcall CGunConInfoResMsg::Parse()
{
    int value = 0;
    if (m_Document == nullptr)
        return GUN_E_MISSINGOBJECT;
    HRESULT result = CGunMessageCxHr::Parse();
    if (result < 0)
        return result;
    result = m_Document->GetAttrInt(g_RootNode, g_GunAttr_Time, &value);
    if (result == GUN_E_ATTRIBUTENOTFOUND)
    {
        m_Time = value;
        return S_OK;
    }
    if (result >= 0)
        m_Time = value;
    return result;
}

// 0x1000d6f0
HRESULT __stdcall CGunConInfoResMsg::Serialize(wchar_t* buffer, int maxChars, int* length)
{
    int written = 0;
    HRESULT result = WriteCxHrOpenTag(buffer, g_ElementConInfoRes, maxChars, &written);
    if (result < 0)
        return result;
    const int total = written;
    int tail = 0;
    result = GunXMLPrintf(buffer + written, maxChars - written, &tail, g_FormatIntEmpty, g_GunAttr_Time, m_Time);
    if (result < 0)
        return result;
    *length = total + tail;
    return result;
}

// ---------------------------------------------------------------------------------------------
// 0x1300 ConnectEv, 0x1301 DisconnectEv, 0x1302 ConnectFailedEv
// ---------------------------------------------------------------------------------------------

// 0x1000d760
CGunConnectEvMsg::CGunConnectEvMsg()
    : CGunMessageEvent(GUN_TYPE_CONNECT_EV)
{
    m_Time = 0;
}

// 0x1000d7a0
CGunConnectEvMsg::CGunConnectEvMsg(CXmlDocument* documentIn)
    : CGunMessageEvent(GUN_TYPE_CONNECT_EV, documentIn)
{
    m_Time = 0;
}

// 0x1000d880
CGunConnectEvMsg::~CGunConnectEvMsg()
{
}

// 0x1000d7d0
HRESULT __stdcall CGunConnectEvMsg::Init(unsigned long unused, int timeIn)
{
    if (m_Document != nullptr)
        return GUN_E_READONLY;
    const HRESULT result = SetHeader(unused);
    if (result >= 0)
    {
        m_Ready = 1;
        m_Time = timeIn;
    }
    return result;
}

// 0x1000d810
HRESULT __stdcall CGunConnectEvMsg::Parse()
{
    int value = 0;
    if (m_Document == nullptr)
        return GUN_E_MISSINGOBJECT;
    HRESULT result = CGunMessageEvent::Parse();
    if (result < 0)
        return result;
    result = m_Document->GetAttrInt(g_RootNode, g_GunAttr_Time, &value);
    if (result == GUN_E_ATTRIBUTENOTFOUND)
    {
        m_Time = value;
        return S_OK;
    }
    if (result >= 0)
        m_Time = value;
    return result;
}

// 0x1000d890
HRESULT __stdcall CGunConnectEvMsg::Serialize(wchar_t* buffer, int maxChars, int* length)
{
    int written = 0;
    HRESULT result = WriteEventOpenTag(buffer, g_ElementConnectEv, maxChars, &written);
    if (result < 0)
        return result;
    const int total = written;
    int tail = 0;
    result = GunXMLPrintf(buffer + written, maxChars - written, &tail, g_FormatIntEmpty, g_GunAttr_Time, m_Time);
    if (result < 0)
        return result;
    *length = total + tail;
    return result;
}

// 0x1000d900
CGunDisconnectEvMsg::CGunDisconnectEvMsg()
    : CGunMessageEvent(GUN_TYPE_DISCONNECT_EV)
{
}

// 0x1000d940
CGunDisconnectEvMsg::CGunDisconnectEvMsg(CXmlDocument* documentIn)
    : CGunMessageEvent(GUN_TYPE_DISCONNECT_EV, documentIn)
{
}

// 0x1000d9b0
CGunDisconnectEvMsg::~CGunDisconnectEvMsg()
{
}

// 0x1000d960
HRESULT __stdcall CGunDisconnectEvMsg::Init(unsigned long unused)
{
    if (m_Document != nullptr)
        return GUN_E_READONLY;
    const HRESULT result = SetHeader(unused);
    if (result >= 0)
        m_Ready = 1;
    return result;
}

// 0x1000d990
HRESULT __stdcall CGunDisconnectEvMsg::Parse()
{
    if (m_Document == nullptr)
        return GUN_E_MISSINGOBJECT;
    return CGunMessageEvent::Parse();
}

// 0x1000d9c0
HRESULT __stdcall CGunDisconnectEvMsg::Serialize(wchar_t* buffer, int maxChars, int* length)
{
    int written = 0;
    HRESULT result = WriteEventOpenTag(buffer, g_ElementDisconnectEv, maxChars, &written);
    if (result < 0)
        return result;
    const int total = written;
    int tail = 0;
    result = GunXMLPrintf(buffer + written, maxChars - written, &tail, g_FormatEmpty);
    if (result < 0)
        return result;
    *length = total + tail;
    return result;
}

// 0x1000da30
CGunConnectFailedEvMsg::CGunConnectFailedEvMsg()
    : CGunMessageEvent(GUN_TYPE_CONNECT_FAILED_EV)
{
}

// 0x1000da70
CGunConnectFailedEvMsg::CGunConnectFailedEvMsg(CXmlDocument* documentIn)
    : CGunMessageEvent(GUN_TYPE_CONNECT_FAILED_EV, documentIn)
{
}

// 0x1000dae0
CGunConnectFailedEvMsg::~CGunConnectFailedEvMsg()
{
}

// 0x1000da90
HRESULT __stdcall CGunConnectFailedEvMsg::Init(unsigned long unused)
{
    if (m_Document != nullptr)
        return GUN_E_READONLY;
    const HRESULT result = SetHeader(unused);
    if (result >= 0)
        m_Ready = 1;
    return result;
}

// 0x1000dac0
HRESULT __stdcall CGunConnectFailedEvMsg::Parse()
{
    if (m_Document == nullptr)
        return GUN_E_MISSINGOBJECT;
    return CGunMessageEvent::Parse();
}

// 0x1000daf0
HRESULT __stdcall CGunConnectFailedEvMsg::Serialize(wchar_t* buffer, int maxChars, int* length)
{
    int written = 0;
    HRESULT result = WriteEventOpenTag(buffer, g_ElementConnectFailedEv, maxChars, &written);
    if (result < 0)
        return result;
    const int total = written;
    int tail = 0;
    result = GunXMLPrintf(buffer + written, maxChars - written, &tail, g_FormatEmpty);
    if (result < 0)
        return result;
    *length = total + tail;
    return result;
}

// ---------------------------------------------------------------------------------------------
// 0x7100 m_HostData, 0x7200 HostDataRes
// ---------------------------------------------------------------------------------------------

// 0x10019250
CGunHostDataMsg::CGunHostDataMsg()
    : CGunMessageCx(GUN_TYPE_HOST_DATA)
{
    m_HostData = nullptr;
}

// 0x10019290
CGunHostDataMsg::CGunHostDataMsg(CXmlDocument* documentIn)
    : CGunMessageCx(GUN_TYPE_HOST_DATA, documentIn)
{
    m_HostData = nullptr;
}

// 0x100193e0
CGunHostDataMsg::~CGunHostDataMsg()
{
    GunFreeHostData(m_Document != nullptr, m_HostData);
}

// 0x100192c0
HRESULT __stdcall CGunHostDataMsg::Init(unsigned long cxIn, const GunHostData* data)
{
    GunHostData* copy = nullptr;
    if (m_Document != nullptr)
        return GUN_E_READONLY;
    HRESULT result = SetCx(cxIn);
    if (result >= 0)
    {
        result = GunCopyHostData(&copy, data);
        if (result >= 0)
        {
            m_HostData = copy;
            m_Ready = 1;
            return result;
        }
    }
    if (copy != nullptr)
        GunFreeHostData(m_Document != nullptr, copy);
    return result;
}

// 0x10019340
HRESULT __stdcall CGunHostDataMsg::Parse()
{
    GunHostData* value = nullptr;
    if (m_Document == nullptr)
        return GUN_E_MISSINGOBJECT;
    HRESULT result = CGunMessageCx::Parse();
    if (result >= 0)
    {
        result = GunReadHostData(m_Document, g_RootNode, g_GunAttr_HostData, &value);
        if (result == GUN_E_ATTRIBUTENOTFOUND)
        {
            m_HostData = value;
            return S_OK;
        }
        if (result >= 0)
        {
            m_HostData = value;
            return result;
        }
    }
    if (value != nullptr)
        GunFreeHostData(m_Document != nullptr, value);
    return result;
}

// 0x10019440
HRESULT __stdcall CGunHostDataMsg::Serialize(wchar_t* buffer, int maxChars, int* length)
{
    int written = 0;
    HRESULT result = WriteCxOpenTag(buffer, g_ElementHostData, maxChars, &written);
    if (result < 0)
        return result;
    int total = written;
    maxChars -= written;
    buffer += written;
    result = GunXMLPrintf(buffer, maxChars, &written, g_FormatGt);
    if (result < 0)
        return result;
    buffer += written;
    maxChars -= written;
    total += written;
    result = GunWriteHostData(buffer, maxChars, &written, g_GunAttr_HostData, m_HostData);
    if (result < 0)
        return result;
    maxChars -= written;
    buffer += written;
    total += written;
    result = GunXMLPrintf(buffer, maxChars, &written, g_FormatClose, g_ElementHostData);
    if (result < 0)
        return result;
    *length = total + written;
    return result;
}

// 0x100194f0
CGunHostDataResMsg::CGunHostDataResMsg()
    : CGunMessageCxHr(GUN_TYPE_HOST_DATA_RES)
{
}

// 0x10019530
CGunHostDataResMsg::CGunHostDataResMsg(CXmlDocument* documentIn)
    : CGunMessageCxHr(GUN_TYPE_HOST_DATA_RES, documentIn)
{
}

// 0x100195b0
CGunHostDataResMsg::~CGunHostDataResMsg()
{
}

// 0x10019550
HRESULT __stdcall CGunHostDataResMsg::Init(unsigned long cxIn, HRESULT hrIn)
{
    if (m_Document != nullptr)
        return GUN_E_READONLY;
    const HRESULT result = SetCxHr(cxIn, hrIn);
    if (result >= 0)
        m_Ready = 1;
    return result;
}

// 0x10019590
HRESULT __stdcall CGunHostDataResMsg::Parse()
{
    if (m_Document == nullptr)
        return GUN_E_MISSINGOBJECT;
    return CGunMessageCxHr::Parse();
}

// 0x100195c0
HRESULT __stdcall CGunHostDataResMsg::Serialize(wchar_t* buffer, int maxChars, int* length)
{
    int written = 0;
    HRESULT result = WriteCxHrOpenTag(buffer, g_ElementHostDataRes, maxChars, &written);
    if (result < 0)
        return result;
    const int total = written;
    int tail = 0;
    result = GunXMLPrintf(buffer + written, maxChars - written, &tail, g_FormatEmpty);
    if (result < 0)
        return result;
    *length = total + tail;
    return result;
}

// ---------------------------------------------------------------------------------------------
// 0x7104 Page, 0x7204 PageRes
// ---------------------------------------------------------------------------------------------

// 0x10019900
CGunPageMsg::CGunPageMsg()
    : CGunMessageCx(GUN_TYPE_PAGE)
{
    m_Vid = 0;
    m_PageNo = 0;
    m_Num = 0;
    m_Str = nullptr;
}

// 0x10019950
CGunPageMsg::CGunPageMsg(CXmlDocument* documentIn)
    : CGunMessageCx(GUN_TYPE_PAGE, documentIn)
{
    m_Vid = 0;
    m_PageNo = 0;
    m_Num = 0;
    m_Str = nullptr;
}

// 0x10019b20
CGunPageMsg::~CGunPageMsg()
{
    if (m_Document == nullptr)
        GunFree(m_Str);
}

// 0x10019980
HRESULT __stdcall CGunPageMsg::Init(unsigned long cxIn, int vidIn, int pageNoIn, int numIn, const wchar_t* strIn)
{
    if (m_Document != nullptr)
        return GUN_E_READONLY;
    const HRESULT result = SetCx(cxIn);
    if (result < 0)
        return result;
    wchar_t* const copy = GunStrDupW(strIn);
    if (copy == nullptr && strIn != nullptr)
        return E_OUTOFMEMORY;
    m_Vid = vidIn;
    m_PageNo = pageNoIn;
    m_Str = copy;
    m_Ready = 1;
    m_Num = numIn;
    return S_OK;
}

// 0x100199f0
HRESULT __stdcall CGunPageMsg::Parse()
{
    int vidValue = 0;
    int pageValue = 0;
    int numValue = 0;
    wchar_t* strValue = nullptr;
    if (m_Document == nullptr)
        return GUN_E_MISSINGOBJECT;
    HRESULT result = CGunMessageCx::Parse();
    if (result < 0)
        goto Failed;
    result = m_Document->GetAttrInt(g_RootNode, g_GunAttr_Vid, &vidValue);
    if (result != GUN_E_ATTRIBUTENOTFOUND && result < 0)
        goto Failed;
    result = m_Document->GetAttrInt(g_RootNode, g_GunAttr_PageNo, &pageValue);
    if (result != GUN_E_ATTRIBUTENOTFOUND && result < 0)
        goto Failed;
    result = m_Document->GetAttrInt(g_RootNode, g_GunAttr_Num, &numValue);
    if (result != GUN_E_ATTRIBUTENOTFOUND && result < 0)
        goto Failed;
    result = m_Document->GetAttr(g_RootNode, g_GunAttr_Str, &strValue);
    if (result == GUN_E_ATTRIBUTENOTFOUND)
        result = S_OK;
    else if (result < 0)
        goto Failed;
    m_Vid = vidValue;
    m_Str = strValue;
    m_PageNo = pageValue;
    m_Num = numValue;
    return result;

Failed:
    if (strValue != nullptr)
        GunFree(strValue);
    return result;
}

// 0x10019b80
HRESULT __stdcall CGunPageMsg::Serialize(wchar_t* buffer, int maxChars, int* length)
{
    wchar_t* escaped = nullptr;
    int written = 0;
    HRESULT result = WriteCxOpenTag(buffer, g_ElementPage, maxChars, &written);
    if (result >= 0)
    {
        const int total = written;
        buffer += written;
        maxChars -= written;
        result = GunXMLEscape(m_Str, &escaped);
        if (result >= 0)
        {
            result = GunXMLPrintf(buffer, maxChars, &written, g_FormatPage, g_GunAttr_Vid, m_Vid, g_GunAttr_PageNo, m_PageNo,
                                  g_GunAttr_Num, m_Num, g_GunAttr_Str, escaped);
            if (result >= 0)
                *length = total + written;
        }
    }
    if (escaped != m_Str)
        GunFree(escaped);
    return result;
}

// 0x1001a520
CGunPageResMsg::CGunPageResMsg()
    : CGunMessageCxHr(GUN_TYPE_PAGE_RES)
{
    m_RowCount = 0;
    m_Rows = nullptr;
    m_Vid = 0;
    m_VIdx = 0;
    m_VTotal = 0;
}

// 0x1001a570
CGunPageResMsg::CGunPageResMsg(CXmlDocument* documentIn)
    : CGunMessageCxHr(GUN_TYPE_PAGE_RES, documentIn)
{
    m_RowCount = 0;
    m_Rows = nullptr;
    m_Vid = 0;
    m_VIdx = 0;
    m_VTotal = 0;
}

// 0x1001a790
CGunPageResMsg::~CGunPageResMsg()
{
    GunFreeRowList(m_Document != nullptr, m_Rows, m_RowCount);
}

// 0x1001a5a0
HRESULT __stdcall CGunPageResMsg::Init(unsigned long cxIn, HRESULT hrIn, unsigned long rowCountIn,
                                       GunRow* const* rowsIn, int vidIn, int vIdxIn, int vTotalIn)
{
    GunRow** copy = nullptr;
    if (m_Document != nullptr)
        return GUN_E_READONLY;
    HRESULT result = SetCxHr(cxIn, hrIn);
    if (result >= 0)
    {
        result = GunCopyRowList(&copy, rowsIn, rowCountIn);
        if (result >= 0)
        {
            m_Rows = copy;
            m_VIdx = vIdxIn;
            m_RowCount = rowCountIn;
            m_Ready = 1;
            m_Vid = vidIn;
            m_VTotal = vTotalIn;
            return result;
        }
    }
    if (copy != nullptr)
        GunFreeRowList(m_Document != nullptr, copy, rowCountIn);
    return result;
}

// 0x1001a640. The row count is written into the slot of the message's own argument
// (0x1001a685): every path of GunReadRowList that succeeds writes it.
HRESULT __stdcall CGunPageResMsg::Parse()
{
    GunRow** rowsValue = nullptr;
    unsigned long countValue = 0;
    int vidValue = 0;
    int vIdxValue = 0;
    int vTotalValue = 0;
    if (m_Document == nullptr)
        return GUN_E_MISSINGOBJECT;
    HRESULT result = CGunMessageCxHr::Parse();
    if (result < 0)
        goto Failed;
    result = GunReadRowList(m_Document, g_RootNode, g_GunAttr_Row, &rowsValue, &countValue);
    if (result != GUN_E_ATTRIBUTENOTFOUND && result < 0)
        goto Failed;
    result = m_Document->GetAttrInt(g_RootNode, g_GunAttr_Vid, &vidValue);
    if (result != GUN_E_ATTRIBUTENOTFOUND && result < 0)
        goto Failed;
    result = m_Document->GetAttrInt(g_RootNode, g_GunAttr_VIdx, &vIdxValue);
    if (result != GUN_E_ATTRIBUTENOTFOUND && result < 0)
        goto Failed;
    result = m_Document->GetAttrInt(g_RootNode, g_GunAttr_VTotal, &vTotalValue);
    if (result == GUN_E_ATTRIBUTENOTFOUND)
        result = S_OK;
    else if (result < 0)
        goto Failed;
    m_RowCount = countValue;
    m_Rows = rowsValue;
    m_VIdx = vIdxValue;
    m_Vid = vidValue;
    m_VTotal = vTotalValue;
    return result;

Failed:
    if (rowsValue != nullptr)
        GunFreeRowList(m_Document != nullptr, rowsValue, countValue);
    return result;
}

// 0x1001a7f0
HRESULT __stdcall CGunPageResMsg::Serialize(wchar_t* buffer, int maxChars, int* length)
{
    int written = 0;
    HRESULT result = WriteCxHrOpenTag(buffer, g_ElementPageRes, maxChars, &written);
    if (result < 0)
        return result;
    int total = written;
    maxChars -= written;
    buffer += written;
    result = GunXMLPrintf(buffer, maxChars, &written, g_FormatPageRes, g_GunAttr_Cnt, m_RowCount, g_GunAttr_Vid, m_Vid,
                          g_GunAttr_VIdx, m_VIdx, g_GunAttr_VTotal, m_VTotal);
    if (result < 0)
        return result;
    buffer += written;
    maxChars -= written;
    total += written;
    result = GunWriteRowList(buffer, maxChars, &written, g_GunAttr_Row, m_Rows, m_RowCount);
    if (result < 0)
        return result;
    buffer += written;
    maxChars -= written;
    total += written;
    result = GunXMLPrintf(buffer, maxChars, &written, g_FormatClose, g_ElementPageRes);
    if (result < 0)
        return result;
    *length = total + written;
    return result;
}

// ---------------------------------------------------------------------------------------------
// Generic messages (port-only)
// ---------------------------------------------------------------------------------------------

CGunGenericEventMsg::CGunGenericEventMsg(unsigned long typeIn, CXmlDocument* documentIn)
    : CGunMessageEvent(typeIn, documentIn)
{
    memset(m_Fields, 0, sizeof(m_Fields));
}

HRESULT __stdcall CGunGenericEventMsg::Parse()
{
    if (m_Document == nullptr)
        return GUN_E_MISSINGOBJECT;
    return CGunMessageEvent::Parse();
}

HRESULT __stdcall CGunGenericEventMsg::Serialize(wchar_t* buffer, int maxChars, int* length)
{
    int written = 0;
    HRESULT result = WriteEventOpenTag(buffer, ElementOf(m_Type), maxChars, &written);
    if (result < 0)
        return result;
    int tail = 0;
    result = GunXMLPrintf(buffer + written, maxChars - written, &tail, g_FormatEmpty);
    if (result >= 0)
        *length = written + tail;
    return result;
}

CGunGenericCxMsg::CGunGenericCxMsg(unsigned long typeIn, CXmlDocument* documentIn)
    : CGunMessageCx(typeIn, documentIn)
{
    memset(m_Fields, 0, sizeof(m_Fields));
}

HRESULT __stdcall CGunGenericCxMsg::Parse()
{
    if (m_Document == nullptr)
        return GUN_E_MISSINGOBJECT;
    return CGunMessageCx::Parse();
}

HRESULT __stdcall CGunGenericCxMsg::Serialize(wchar_t* buffer, int maxChars, int* length)
{
    int written = 0;
    HRESULT result = WriteCxOpenTag(buffer, ElementOf(m_Type), maxChars, &written);
    if (result < 0)
        return result;
    int tail = 0;
    result = GunXMLPrintf(buffer + written, maxChars - written, &tail, g_FormatEmpty);
    if (result >= 0)
        *length = written + tail;
    return result;
}

CGunGenericCxHrMsg::CGunGenericCxHrMsg(unsigned long typeIn, CXmlDocument* documentIn)
    : CGunMessageCxHr(typeIn, documentIn)
{
    memset(m_Fields, 0, sizeof(m_Fields));
}

HRESULT __stdcall CGunGenericCxHrMsg::Parse()
{
    if (m_Document == nullptr)
        return GUN_E_MISSINGOBJECT;
    return CGunMessageCxHr::Parse();
}

HRESULT __stdcall CGunGenericCxHrMsg::Serialize(wchar_t* buffer, int maxChars, int* length)
{
    int written = 0;
    HRESULT result = WriteCxHrOpenTag(buffer, ElementOf(m_Type), maxChars, &written);
    if (result < 0)
        return result;
    int tail = 0;
    result = GunXMLPrintf(buffer + written, maxChars - written, &tail, g_FormatEmpty);
    if (result >= 0)
        *length = written + tail;
    return result;
}
