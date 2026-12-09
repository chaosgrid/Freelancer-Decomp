// The message base classes, the serialisation into the shared buffer and the generic message
// for every received type without a class of its own. The message classes on Freelancer's
// paths are in GunConnectMessages.cpp and GunHostMessages.cpp.
//
// Retail: gundll.dll, base classes (0x1001c3a0..0x1001ca6f).

#include "GunMessages.h"

#include "GunMemory.h"
#include "Text.h"
#include "XMLDocument.h"
#include "XMLWriter.h"
#include "GunDll/Protocol.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>

// Helpers local to this file.
namespace
{
    // .bss 0x10055058 / 0x1005505c / 0x10055060: the spin lock, its owner and the 0xffff-character
    // buffer every message is serialised into.
    volatile LONG g_SerialLock = 0;
    DWORD g_SerialOwner = 0;
    wchar_t g_SerialBuffer[0x10000];

    const int SERIAL_CHARS = 0xffff;

    // Formats of the base classes' open tags (wide strings 0x10050c24, 0x10050c3c).
    const wchar_t g_FormatCx[] = L"%hs=\"0x%x\" ";
    const wchar_t g_FormatCxHr[] = L"%hs=\"0x%x\" %hs=\"0x%x\" ";

    const char* ElementOf(unsigned long type)
    {
        const GunMessageClass* const gunMessageClass = GunFindMessageClass(type);
        return gunMessageClass != nullptr ? gunMessageClass->Element : "";
    }
} // namespace

// Retail: 0x1001c480
void GunInitSerialLock()
{
    g_SerialLock = 0;
    g_SerialOwner = 0;
}

// Types and helpers local to this file.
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
} // namespace

// ---------------------------------------------------------------------------------------------
// Base classes
// ---------------------------------------------------------------------------------------------

// Retail: 0x1001c3f0
CGunMessage::CGunMessage(unsigned long typeIn)
{
    m_Ready = 0;
    m_Type = typeIn;
    m_Document = nullptr;
    m_Text = nullptr;
    m_TextLength = 0;
    m_TextCapacity = 0;
}

// Retail: 0x1001c3a0
CGunMessage::CGunMessage(unsigned long typeIn, CXmlDocument* documentIn)
{
    m_Type = typeIn;
    m_Ready = 0;
    m_Document = documentIn;
    m_Text = nullptr;
    m_TextLength = 0;
    m_TextCapacity = 0;
}

// Retail: 0x1001c420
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

// Retail: 0x1001c460
HRESULT __stdcall CGunMessage::Parse()
{
    m_Ready = 1;
    return S_OK;
}

// The spin waits with Sleep(0) (its counter starts and stays at 0). A serialiser
// failing with anything but 0xC1120002 is not noticed; the text is then converted as it stands.
// Retail: 0x1001c490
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

// Retail: 0x1001c600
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

// Retail: 0x1001c6a0
HRESULT __stdcall CGunMessage::WriteOpenTag(wchar_t* buffer, const char* name, int maxChars, int* length)
{
    const int written = _snwprintf(buffer, maxChars, g_XMLFormatOpen, name);
    if (written < 0)
        return GUN_E_BUFFERTOOSMALL;
    *length = written;
    return S_OK;
}

// Retail: 0x1001c9a0
CGunMessageEvent::CGunMessageEvent(unsigned long typeIn)
    : CGunMessage(typeIn)
{
}

// Retail: 0x1001c9e0
CGunMessageEvent::CGunMessageEvent(unsigned long typeIn, CXmlDocument* documentIn)
    : CGunMessage(typeIn, documentIn)
{
}

// Retail: 0x1001ca00
CGunMessageEvent::~CGunMessageEvent()
{
}

// Retail: 0x1001ca20
HRESULT __stdcall CGunMessageEvent::Parse()
{
    return CGunMessage::Parse();
}

// Retail: 0x1001ca10
HRESULT __stdcall CGunMessageEvent::SetHeader(unsigned long unused)
{
    (void)unused;
    return S_OK;
}

// Retail: 0x1001ca30
HRESULT __stdcall CGunMessageEvent::WriteEventOpenTag(wchar_t* buffer, const char* name, int maxChars, int* length)
{
    int written = 0;
    const HRESULT result = WriteOpenTag(buffer, name, maxChars, &written);
    if (result >= 0)
        *length = written;
    return result;
}

// Retail: 0x1001c6e0
CGunMessageCx::CGunMessageCx(unsigned long typeIn)
    : CGunMessage(typeIn)
{
    m_Cx = 0;
}

// Retail: 0x1001c720
CGunMessageCx::CGunMessageCx(unsigned long typeIn, CXmlDocument* documentIn)
    : CGunMessage(typeIn, documentIn)
{
    m_Cx = 0;
}

// Retail: 0x1001c750
CGunMessageCx::~CGunMessageCx()
{
}

// Retail: 0x1001c770
HRESULT __stdcall CGunMessageCx::Parse()
{
    const HRESULT result = CGunMessage::Parse();
    if (result < 0)
        return result;
    return GetDocument()->GetAttrHex(g_RootNode, g_GunAttr_Cx,reinterpret_cast<int*>(&m_Cx));
}

// Retail: 0x1001c760
HRESULT __stdcall CGunMessageCx::SetCx(unsigned long cxIn)
{
    m_Cx = cxIn;
    return S_OK;
}

// Retail: 0x1001c7a0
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

// Retail: 0x1001c820
CGunMessageCxHr::CGunMessageCxHr(unsigned long typeIn)
    : CGunMessage(typeIn)
{
    m_Cx = 0;
    m_HR = 0;
}

// Retail: 0x1001c870
CGunMessageCxHr::CGunMessageCxHr(unsigned long typeIn, CXmlDocument* documentIn)
    : CGunMessage(typeIn, documentIn)
{
    m_Cx = 0;
    m_HR = 0;
}

// Retail: 0x1001c8a0
CGunMessageCxHr::~CGunMessageCxHr()
{
}

// Retail: 0x1001c8d0
HRESULT __stdcall CGunMessageCxHr::Parse()
{
    HRESULT result = CGunMessage::Parse();
    if (result < 0)
        return result;
    result = GetDocument()->GetAttrHex(g_RootNode, g_GunAttr_Cx, reinterpret_cast<int*>(&m_Cx));
    if (result < 0)
        return result;
    return GetDocument()->GetAttrHex2(g_RootNode, g_GunAttr_HR, reinterpret_cast<int*>(&m_HR));
}

// Retail: 0x1001c8b0
HRESULT __stdcall CGunMessageCxHr::SetCxHr(unsigned long cxIn, HRESULT hrIn)
{
    m_Cx = cxIn;
    m_HR = hrIn;
    return S_OK;
}

// Retail: 0x1001c920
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
// Generic messages (port-only)
// ---------------------------------------------------------------------------------------------

CGunGenericEventMsg::CGunGenericEventMsg(unsigned long typeIn, CXmlDocument* documentIn)
    : CGunMessageEvent(typeIn, documentIn)
{
    memset(m_Fields, 0, sizeof(m_Fields));
}

HRESULT __stdcall CGunGenericEventMsg::Parse()
{
    if (GetDocument() == nullptr)
        return GUN_E_MISSINGOBJECT;
    return CGunMessageEvent::Parse();
}

HRESULT __stdcall CGunGenericEventMsg::Serialize(wchar_t* buffer, int maxChars, int* length)
{
    int written = 0;
    HRESULT result = WriteEventOpenTag(buffer, ElementOf(GetType()), maxChars, &written);
    if (result < 0)
        return result;
    int tail = 0;
    result = GunXMLPrintf(buffer + written, maxChars - written, &tail, g_XMLFormatEmptyEnd);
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
    if (GetDocument() == nullptr)
        return GUN_E_MISSINGOBJECT;
    return CGunMessageCx::Parse();
}

HRESULT __stdcall CGunGenericCxMsg::Serialize(wchar_t* buffer, int maxChars, int* length)
{
    int written = 0;
    HRESULT result = WriteCxOpenTag(buffer, ElementOf(GetType()), maxChars, &written);
    if (result < 0)
        return result;
    int tail = 0;
    result = GunXMLPrintf(buffer + written, maxChars - written, &tail, g_XMLFormatEmptyEnd);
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
    if (GetDocument() == nullptr)
        return GUN_E_MISSINGOBJECT;
    return CGunMessageCxHr::Parse();
}

HRESULT __stdcall CGunGenericCxHrMsg::Serialize(wchar_t* buffer, int maxChars, int* length)
{
    int written = 0;
    HRESULT result = WriteCxHrOpenTag(buffer, ElementOf(GetType()), maxChars, &written);
    if (result < 0)
        return result;
    int tail = 0;
    result = GunXMLPrintf(buffer + written, maxChars - written, &tail, g_XMLFormatEmptyEnd);
    if (result >= 0)
        *length = written + tail;
    return result;
}
