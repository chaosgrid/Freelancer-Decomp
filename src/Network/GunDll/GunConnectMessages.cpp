// The message classes of the connection: 0x1100 Connect, 0x1103 ConInfo, 0x1200 ConnectRes,
// 0x1203 ConInfoRes and the events 0x1300 ConnectEv, 0x1301 DisconnectEv, 0x1302
// ConnectFailedEv.
//
// Retail: gundll.dll, 0x1000cba0..0x1000db51.

#include "GunMessages.h"

#include "GunMemory.h"
#include "Text.h"
#include "XMLDocument.h"
#include "XMLWriter.h"
#include "GunDll/Protocol.h"

// Constants local to this file.
namespace
{
    // Formats of the leaf serialisers (wide strings 0x10050228..0x10050298).
    const wchar_t g_FormatStrEmpty[] = L"%hs=\"%ls\" />";
    const wchar_t g_FormatIntOpen[] = L"%hs=\"%d\" >";
    const wchar_t g_FormatIntStrOpen[] = L"%hs=\"%d\" %hs=\"%ls\" >";
    const wchar_t g_FormatIntEmpty[] = L"%hs=\"%d\" />";

    // Element names (.rdata 0x10049eb8..).
    const char g_ElementConnect[] = "Connect";
    const char g_ElementConnectRes[] = "ConnectRes";
    const char g_ElementConInfo[] = "ConInfo";
    const char g_ElementConInfoRes[] = "ConInfoRes";
    const char g_ElementConnectEv[] = "ConnectEv";
    const char g_ElementDisconnectEv[] = "DisconnectEv";
    const char g_ElementConnectFailedEv[] = "ConnectFailedEv";
} // namespace

// ---------------------------------------------------------------------------------------------
// 0x1100 Connect
// ---------------------------------------------------------------------------------------------

// Retail: 0x1000cba0
CGunConnectMsg::CGunConnectMsg()
    : CGunMessageCx(GUN_TYPE_CONNECT)
{
    m_ProtoVer = nullptr;
}

// Retail: 0x1000cbe0
CGunConnectMsg::CGunConnectMsg(CXmlDocument* documentIn)
    : CGunMessageCx(GUN_TYPE_CONNECT, documentIn)
{
    m_ProtoVer = nullptr;
}

// Retail: 0x1000cd00
CGunConnectMsg::~CGunConnectMsg()
{
    if (GetDocument() == nullptr)
        GunFree(m_ProtoVer);
}

// Retail: 0x1000cc10
HRESULT __stdcall CGunConnectMsg::Init(unsigned long cxIn, const wchar_t* protoVerIn)
{
    if (GetDocument() != nullptr)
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

// Retail: 0x1000cc70
HRESULT __stdcall CGunConnectMsg::Parse()
{
    wchar_t* value = nullptr;
    if (GetDocument() == nullptr)
        return GUN_E_MISSINGOBJECT;
    HRESULT result = CGunMessageCx::Parse();
    if (result >= 0)
    {
        result = GetDocument()->GetAttr(g_RootNode, g_GunAttr_ProtoVer, &value);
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

// Retail: 0x1000cd60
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

// Retail: 0x1000d110
CGunConInfoMsg::CGunConInfoMsg()
    : CGunMessageCx(GUN_TYPE_CON_INFO)
{
    m_Locale = 0;
    m_CDKey = nullptr;
    m_AppGUID = nullptr;
    m_Random = nullptr;
}

// Retail: 0x1000d160
CGunConInfoMsg::CGunConInfoMsg(CXmlDocument* documentIn)
    : CGunMessageCx(GUN_TYPE_CON_INFO, documentIn)
{
    m_Locale = 0;
    m_CDKey = nullptr;
    m_AppGUID = nullptr;
    m_Random = nullptr;
}

// Retail: 0x1000d3e0
CGunConInfoMsg::~CGunConInfoMsg()
{
    GunFreeBlob(GetDocument() != nullptr, m_CDKey);
    GunFreeBlob(GetDocument() != nullptr, m_Random);
    if (GetDocument() == nullptr)
        GunFree(m_AppGUID);
}

// Retail: 0x1000d190
HRESULT __stdcall CGunConInfoMsg::Init(unsigned long cxIn, int localeIn, const GunBlob* cdKeyIn,
                                       const wchar_t* appGUIDIn, const GunBlob* randomIn)
{
    GunBlob* keyCopy = nullptr;
    GunBlob* randomCopy = nullptr;
    wchar_t* guidCopy = nullptr;
    if (GetDocument() != nullptr)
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
        GunFreeBlob(GetDocument() != nullptr, keyCopy);
    if (guidCopy != nullptr)
        GunFree(guidCopy);
    if (randomCopy != nullptr)
        GunFreeBlob(GetDocument() != nullptr, randomCopy);
    return result;
}

// 0x1000d280. When Random fails after AppGuid was found, the original passes AppGuid - a
// pointer into the document - to operator delete (0x1000d3ac); its header word is two characters
// of the text, never a valid tag, so nothing is freed.
HRESULT __stdcall CGunConInfoMsg::Parse()
{
    int localeValue = 0;
    GunBlob* keyValue = nullptr;
    wchar_t* guidValue = nullptr;
    GunBlob* randomValue = nullptr;
    if (GetDocument() == nullptr)
        return GUN_E_MISSINGOBJECT;
    HRESULT result = CGunMessageCx::Parse();
    if (result < 0)
        goto Failed;
    result = GetDocument()->GetAttrInt(g_RootNode, g_GunAttr_Locale, &localeValue);
    if (result != GUN_E_ATTRIBUTENOTFOUND && result < 0)
        goto Failed;
    result = GunReadBlob(GetDocument(), g_RootNode, g_GunAttr_CDKey, &keyValue);
    if (result != GUN_E_ATTRIBUTENOTFOUND && result < 0)
        goto Failed;
    result = GetDocument()->GetAttr(g_RootNode, g_GunAttr_AppGUID, &guidValue);
    if (result != GUN_E_ATTRIBUTENOTFOUND && result < 0)
        goto Failed;
    result = GunReadBlob(GetDocument(), g_RootNode, g_GunAttr_Random, &randomValue);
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
        GunFreeBlob(GetDocument() != nullptr, keyValue);
    if (guidValue != nullptr)
        GunFree(guidValue);
    if (randomValue != nullptr)
        GunFreeBlob(GetDocument() != nullptr, randomValue);
    return result;
}

// Retail: 0x1000d470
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
        result = GunXMLPrintf(buffer, maxChars, &written, g_XMLFormatClose, g_ElementConInfo);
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

// Retail: 0x1000ce10
CGunConnectResMsg::CGunConnectResMsg()
    : CGunMessageCxHr(GUN_TYPE_CONNECT_RES)
{
    m_Random = 0;
    m_RsaKey = nullptr;
}

// Retail: 0x1000ce50
CGunConnectResMsg::CGunConnectResMsg(CXmlDocument* documentIn)
    : CGunMessageCxHr(GUN_TYPE_CONNECT_RES, documentIn)
{
    m_Random = 0;
    m_RsaKey = nullptr;
}

// Retail: 0x1000cff0
CGunConnectResMsg::~CGunConnectResMsg()
{
    GunFreeBlob(GetDocument() != nullptr, m_RsaKey);
}

// Retail: 0x1000ce80
HRESULT __stdcall CGunConnectResMsg::Init(unsigned long cxIn, HRESULT hrIn, int randomIn, const GunBlob* rsaKeyIn)
{
    GunBlob* keyCopy = nullptr;
    if (GetDocument() != nullptr)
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
        GunFreeBlob(GetDocument() != nullptr, keyCopy);
    return result;
}

// Retail: 0x1000cf10
HRESULT __stdcall CGunConnectResMsg::Parse()
{
    int randomValue = 0;
    GunBlob* keyValue = nullptr;
    if (GetDocument() == nullptr)
        return GUN_E_MISSINGOBJECT;
    HRESULT result = CGunMessageCxHr::Parse();
    if (result < 0)
        goto Failed;
    result = GetDocument()->GetAttrInt(g_RootNode, g_GunAttr_Random, &randomValue);
    if (result != GUN_E_ATTRIBUTENOTFOUND && result < 0)
        goto Failed;
    result = GunReadBlob(GetDocument(), g_RootNode, g_GunAttr_RSAKey, &keyValue);
    if (result == GUN_E_ATTRIBUTENOTFOUND)
        result = S_OK;
    else if (result < 0)
        goto Failed;
    m_Random = randomValue;
    m_RsaKey = keyValue;
    return result;

Failed:
    if (keyValue != nullptr)
        GunFreeBlob(GetDocument() != nullptr, keyValue);
    return result;
}

// GunWriteBlob reports a text that does not fit as Length -1 with S_OK; the
// original goes on with it (the buffer pointer then moves back one character).
// Retail: 0x1000d050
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
    result = GunXMLPrintf(buffer, maxChars, &written, g_XMLFormatClose, g_ElementConnectRes);
    if (result < 0)
        return result;
    *length = total + written;
    return result;
}

// ---------------------------------------------------------------------------------------------
// 0x1203 ConInfoRes
// ---------------------------------------------------------------------------------------------

// Retail: 0x1000d5c0
CGunConInfoResMsg::CGunConInfoResMsg()
    : CGunMessageCxHr(GUN_TYPE_CON_INFO_RES)
{
    m_Time = 0;
}

// Retail: 0x1000d600
CGunConInfoResMsg::CGunConInfoResMsg(CXmlDocument* documentIn)
    : CGunMessageCxHr(GUN_TYPE_CON_INFO_RES, documentIn)
{
    m_Time = 0;
}

// Retail: 0x1000d6e0
CGunConInfoResMsg::~CGunConInfoResMsg()
{
}

// Retail: 0x1000d630
HRESULT __stdcall CGunConInfoResMsg::Init(unsigned long cxIn, HRESULT hrIn, int timeIn)
{
    if (GetDocument() != nullptr)
        return GUN_E_READONLY;
    const HRESULT result = SetCxHr(cxIn, hrIn);
    if (result >= 0)
    {
        m_Ready = 1;
        m_Time = timeIn;
    }
    return result;
}

// Retail: 0x1000d670
HRESULT __stdcall CGunConInfoResMsg::Parse()
{
    int value = 0;
    if (GetDocument() == nullptr)
        return GUN_E_MISSINGOBJECT;
    HRESULT result = CGunMessageCxHr::Parse();
    if (result < 0)
        return result;
    result = GetDocument()->GetAttrInt(g_RootNode, g_GunAttr_Time, &value);
    if (result == GUN_E_ATTRIBUTENOTFOUND)
    {
        m_Time = value;
        return S_OK;
    }
    if (result >= 0)
        m_Time = value;
    return result;
}

// Retail: 0x1000d6f0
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

// Retail: 0x1000d760
CGunConnectEvMsg::CGunConnectEvMsg()
    : CGunMessageEvent(GUN_TYPE_CONNECT_EV)
{
    m_Time = 0;
}

// Retail: 0x1000d7a0
CGunConnectEvMsg::CGunConnectEvMsg(CXmlDocument* documentIn)
    : CGunMessageEvent(GUN_TYPE_CONNECT_EV, documentIn)
{
    m_Time = 0;
}

// Retail: 0x1000d880
CGunConnectEvMsg::~CGunConnectEvMsg()
{
}

// Retail: 0x1000d7d0
HRESULT __stdcall CGunConnectEvMsg::Init(unsigned long unused, int timeIn)
{
    if (GetDocument() != nullptr)
        return GUN_E_READONLY;
    const HRESULT result = SetHeader(unused);
    if (result >= 0)
    {
        m_Ready = 1;
        m_Time = timeIn;
    }
    return result;
}

// Retail: 0x1000d810
HRESULT __stdcall CGunConnectEvMsg::Parse()
{
    int value = 0;
    if (GetDocument() == nullptr)
        return GUN_E_MISSINGOBJECT;
    HRESULT result = CGunMessageEvent::Parse();
    if (result < 0)
        return result;
    result = GetDocument()->GetAttrInt(g_RootNode, g_GunAttr_Time, &value);
    if (result == GUN_E_ATTRIBUTENOTFOUND)
    {
        m_Time = value;
        return S_OK;
    }
    if (result >= 0)
        m_Time = value;
    return result;
}

// Retail: 0x1000d890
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

// Retail: 0x1000d900
CGunDisconnectEvMsg::CGunDisconnectEvMsg()
    : CGunMessageEvent(GUN_TYPE_DISCONNECT_EV)
{
}

// Retail: 0x1000d940
CGunDisconnectEvMsg::CGunDisconnectEvMsg(CXmlDocument* documentIn)
    : CGunMessageEvent(GUN_TYPE_DISCONNECT_EV, documentIn)
{
}

// Retail: 0x1000d9b0
CGunDisconnectEvMsg::~CGunDisconnectEvMsg()
{
}

// Retail: 0x1000d960
HRESULT __stdcall CGunDisconnectEvMsg::Init(unsigned long unused)
{
    if (GetDocument() != nullptr)
        return GUN_E_READONLY;
    const HRESULT result = SetHeader(unused);
    if (result >= 0)
        m_Ready = 1;
    return result;
}

// Retail: 0x1000d990
HRESULT __stdcall CGunDisconnectEvMsg::Parse()
{
    if (GetDocument() == nullptr)
        return GUN_E_MISSINGOBJECT;
    return CGunMessageEvent::Parse();
}

// Retail: 0x1000d9c0
HRESULT __stdcall CGunDisconnectEvMsg::Serialize(wchar_t* buffer, int maxChars, int* length)
{
    int written = 0;
    HRESULT result = WriteEventOpenTag(buffer, g_ElementDisconnectEv, maxChars, &written);
    if (result < 0)
        return result;
    const int total = written;
    int tail = 0;
    result = GunXMLPrintf(buffer + written, maxChars - written, &tail, g_XMLFormatEmptyEnd);
    if (result < 0)
        return result;
    *length = total + tail;
    return result;
}

// Retail: 0x1000da30
CGunConnectFailedEvMsg::CGunConnectFailedEvMsg()
    : CGunMessageEvent(GUN_TYPE_CONNECT_FAILED_EV)
{
}

// Retail: 0x1000da70
CGunConnectFailedEvMsg::CGunConnectFailedEvMsg(CXmlDocument* documentIn)
    : CGunMessageEvent(GUN_TYPE_CONNECT_FAILED_EV, documentIn)
{
}

// Retail: 0x1000dae0
CGunConnectFailedEvMsg::~CGunConnectFailedEvMsg()
{
}

// Retail: 0x1000da90
HRESULT __stdcall CGunConnectFailedEvMsg::Init(unsigned long unused)
{
    if (GetDocument() != nullptr)
        return GUN_E_READONLY;
    const HRESULT result = SetHeader(unused);
    if (result >= 0)
        m_Ready = 1;
    return result;
}

// Retail: 0x1000dac0
HRESULT __stdcall CGunConnectFailedEvMsg::Parse()
{
    if (GetDocument() == nullptr)
        return GUN_E_MISSINGOBJECT;
    return CGunMessageEvent::Parse();
}

// Retail: 0x1000daf0
HRESULT __stdcall CGunConnectFailedEvMsg::Serialize(wchar_t* buffer, int maxChars, int* length)
{
    int written = 0;
    HRESULT result = WriteEventOpenTag(buffer, g_ElementConnectFailedEv, maxChars, &written);
    if (result < 0)
        return result;
    const int total = written;
    int tail = 0;
    result = GunXMLPrintf(buffer + written, maxChars - written, &tail, g_XMLFormatEmptyEnd);
    if (result < 0)
        return result;
    *length = total + tail;
    return result;
}
