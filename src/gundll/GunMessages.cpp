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
#include "gun_protocol.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>

namespace
{
    // .bss 0x10055058 / 0x1005505c / 0x10055060: the spin lock, its owner and the 0xffff-character
    // buffer every message is serialised into.
    volatile LONG GSerialLock = 0;
    DWORD GSerialOwner = 0;
    wchar_t GSerialBuffer[0x10000];

    const int GSerialChars = 0xffff;

    // Formats of the leaf serialisers (wide strings 0x10050228..0x10050600).
    const wchar_t GFormatOpen[] = L"<%hs ";                                      // 0x10050c18
    const wchar_t GFormatCx[] = L"%hs=\"0x%x\" ";                                // 0x10050c24
    const wchar_t GFormatCxHr[] = L"%hs=\"0x%x\" %hs=\"0x%x\" ";                 // 0x10050c3c
    const wchar_t GFormatStrEmpty[] = L"%hs=\"%ls\" />";                         // 0x10050228
    const wchar_t GFormatClose[] = L"</%hs> ";                                   // 0x10050244
    const wchar_t GFormatIntOpen[] = L"%hs=\"%d\" >";                            // 0x10050254
    const wchar_t GFormatIntStrOpen[] = L"%hs=\"%d\" %hs=\"%ls\" >";             // 0x1005026c
    const wchar_t GFormatIntEmpty[] = L"%hs=\"%d\" />";                          // 0x10050298
    const wchar_t GFormatEmpty[] = L"/>";                                        // 0x100502b0
    const wchar_t GFormatGt[] = L">";                                            // 0x100502fc
    const wchar_t GFormatPage[] = L"%hs=\"%d\" %hs=\"%d\" %hs=\"%d\" %hs=\"%ls\" />";   // 0x100505a8
    const wchar_t GFormatPageRes[] = L"%hs=\"%d\" %hs=\"%d\" %hs=\"%d\" %hs=\"%d\" >";  // 0x100505f8

    // Element names (.rdata 0x10049eb8.., 0x1004a5cc..).
    const char GElementConnect[] = "Connect";
    const char GElementConnectRes[] = "ConnectRes";
    const char GElementConInfo[] = "ConInfo";
    const char GElementConInfoRes[] = "ConInfoRes";
    const char GElementConnectEv[] = "ConnectEv";
    const char GElementDisconnectEv[] = "DisconnectEv";
    const char GElementConnectFailedEv[] = "ConnectFailedEv";
    const char GElementHostData[] = "HostData";
    const char GElementHostDataRes[] = "HostDataRes";
    const char GElementPage[] = "Page";
    const char GElementPageRes[] = "PageRes";

    // The 0x10075060 the original passes as the node of every document call: never written, so
    // always the root element.
    FXmlNode* const GRootNode = nullptr;

    const char* ElementOf(unsigned long Type)
    {
        const FGunMessageClass* const Class = GunFindMessageClass(Type);
        return Class != nullptr ? Class->Element : "";
    }
}

// 0x1001c480
void GunInitSerialLock()
{
    GSerialLock = 0;
    GSerialOwner = 0;
}

namespace
{
    // 0x1001c470: the static initialiser that runs GunInitSerialLock when the library loads.
    struct FSerialLockInit
    {
        FSerialLockInit()
        {
            GunInitSerialLock();
        }
    } GSerialLockInit;
}

// ---------------------------------------------------------------------------------------------
// Base classes
// ---------------------------------------------------------------------------------------------

// 0x1001c3f0
CGunMessage::CGunMessage(unsigned long TypeIn)
{
    bReady = 0;
    Type = TypeIn;
    Document = nullptr;
    Text = nullptr;
    TextLength = 0;
    TextCapacity = 0;
}

// 0x1001c3a0
CGunMessage::CGunMessage(unsigned long TypeIn, CXmlDocument* DocumentIn)
{
    Type = TypeIn;
    bReady = 0;
    Document = DocumentIn;
    Text = nullptr;
    TextLength = 0;
    TextCapacity = 0;
}

// 0x1001c420
CGunMessage::~CGunMessage()
{
    if (Document != nullptr)
    {
        GunXmlRelease(Document);
        Document = nullptr;
    }
    if (Text != nullptr)
    {
        GunFree(Text);
        Text = nullptr;
    }
}

// 0x1001c460
HRESULT __stdcall CGunMessage::Parse()
{
    bReady = 1;
    return S_OK;
}

// 0x1001c490. The spin waits with Sleep(0) (its counter starts and stays at 0). A serialiser
// failing with anything but 0xC1120002 is not noticed; the text is then converted as it stands.
HRESULT __stdcall CGunMessage::Render()
{
    int Chars = 0;
    char* Utf8 = nullptr;
    int Written = 0;
    HRESULT Result;
    while (InterlockedExchange(&GSerialLock, 1) == 1)
        Sleep(0);
    GSerialOwner = GetCurrentThreadId();
    if (Document != nullptr)
        Result = Document->Serialize(GSerialBuffer, GSerialChars, &Chars);
    else
        Result = Serialize(GSerialBuffer, GSerialChars, &Chars);
    if (Result == GUN_E_BUFFERTOOSMALL)
    {
        Result = GUN_E_STRINGTOOLONG;
    }
    else
    {
        int Size = Chars * 2;
        GSerialBuffer[GSerialChars] = 0;
        Utf8 = static_cast<char*>(GunAlloc(Size));
        if (Utf8 == nullptr)
        {
            Result = E_OUTOFMEMORY;
        }
        else
        {
            Result = GunWideToUtf8(GSerialBuffer, Utf8, Size, &Written);
            bool bStore = true;
            if (Result == GUN_E_BUFFERTOOSMALL)
            {
                GunFree(Utf8);
                // The original keeps the freed pointer here and frees it again when the next
                // call fails (0x1001c5dd); that call fails only when memory runs out.
                Utf8 = nullptr;
                Result = GunWideToUtf8Alloc(GSerialBuffer, &Utf8, &Written);
                if (Result < 0)
                    bStore = false;
                else
                    Size = Written;
            }
            if (bStore)
            {
                Text = Utf8;
                Utf8 = nullptr;
                TextLength = Written;
                TextCapacity = Size;
            }
        }
    }
    GSerialOwner = 0;
    InterlockedExchange(&GSerialLock, 0);
    if (Utf8 != nullptr)
        GunFree(Utf8);
    return Result;
}

// 0x1001c600
HRESULT __stdcall CGunMessage::GetBytes(char* Buffer, unsigned long Size, unsigned long* Length)
{
    HRESULT Result = S_OK;
    if (bReady == 0)
        return GUN_E_NOTINITIALIZED;
    if (Text == nullptr)
    {
        Result = Render();
        if (Result < 0)
            return Result;
    }
    if (Size < TextLength)
        return GUN_E_BUFFERTOOSMALL;
    memcpy(Buffer, Text, TextLength);
    *Length = TextLength;
    return Result;
}

// 0x1001c6a0
HRESULT __stdcall CGunMessage::WriteOpenTag(wchar_t* Buffer, const char* Name, int MaxChars, int* Length)
{
    const int Written = _snwprintf(Buffer, MaxChars, GFormatOpen, Name);
    if (Written < 0)
        return GUN_E_BUFFERTOOSMALL;
    *Length = Written;
    return S_OK;
}

// 0x1001c9a0
CGunMessageEvent::CGunMessageEvent(unsigned long TypeIn)
    : CGunMessage(TypeIn)
{
}

// 0x1001c9e0
CGunMessageEvent::CGunMessageEvent(unsigned long TypeIn, CXmlDocument* DocumentIn)
    : CGunMessage(TypeIn, DocumentIn)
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
HRESULT __stdcall CGunMessageEvent::SetHeader(unsigned long Unused)
{
    (void)Unused;
    return S_OK;
}

// 0x1001ca30
HRESULT __stdcall CGunMessageEvent::WriteEventOpenTag(wchar_t* Buffer, const char* Name, int MaxChars, int* Length)
{
    int Written = 0;
    const HRESULT Result = WriteOpenTag(Buffer, Name, MaxChars, &Written);
    if (Result >= 0)
        *Length = Written;
    return Result;
}

// 0x1001c6e0
CGunMessageCx::CGunMessageCx(unsigned long TypeIn)
    : CGunMessage(TypeIn)
{
    Cx = 0;
}

// 0x1001c720
CGunMessageCx::CGunMessageCx(unsigned long TypeIn, CXmlDocument* DocumentIn)
    : CGunMessage(TypeIn, DocumentIn)
{
    Cx = 0;
}

// 0x1001c750
CGunMessageCx::~CGunMessageCx()
{
}

// 0x1001c770
HRESULT __stdcall CGunMessageCx::Parse()
{
    const HRESULT Result = CGunMessage::Parse();
    if (Result < 0)
        return Result;
    return Document->GetAttrHex(GRootNode, GunAttr_Cx, reinterpret_cast<int*>(&Cx));
}

// 0x1001c760
HRESULT __stdcall CGunMessageCx::SetCx(unsigned long CxIn)
{
    Cx = CxIn;
    return S_OK;
}

// 0x1001c7a0
HRESULT __stdcall CGunMessageCx::WriteCxOpenTag(wchar_t* Buffer, const char* Name, int MaxChars, int* Length)
{
    int Written = 0;
    const HRESULT Result = WriteOpenTag(Buffer, Name, MaxChars, &Written);
    if (Result < 0)
        return Result;
    const int Header = _snwprintf(Buffer + Written, MaxChars - Written, GFormatCx, GunAttr_Cx, Cx);
    if (Header < 0)
        return GUN_E_BUFFERTOOSMALL;
    *Length = Written + Header;
    return Result;
}

// 0x1001c820
CGunMessageCxHr::CGunMessageCxHr(unsigned long TypeIn)
    : CGunMessage(TypeIn)
{
    Cx = 0;
    HR = 0;
}

// 0x1001c870
CGunMessageCxHr::CGunMessageCxHr(unsigned long TypeIn, CXmlDocument* DocumentIn)
    : CGunMessage(TypeIn, DocumentIn)
{
    Cx = 0;
    HR = 0;
}

// 0x1001c8a0
CGunMessageCxHr::~CGunMessageCxHr()
{
}

// 0x1001c8d0
HRESULT __stdcall CGunMessageCxHr::Parse()
{
    HRESULT Result = CGunMessage::Parse();
    if (Result < 0)
        return Result;
    Result = Document->GetAttrHex(GRootNode, GunAttr_Cx, reinterpret_cast<int*>(&Cx));
    if (Result < 0)
        return Result;
    return Document->GetAttrHex2(GRootNode, GunAttr_HR, reinterpret_cast<int*>(&HR));
}

// 0x1001c8b0
HRESULT __stdcall CGunMessageCxHr::SetCxHr(unsigned long CxIn, HRESULT HrIn)
{
    Cx = CxIn;
    HR = HrIn;
    return S_OK;
}

// 0x1001c920
HRESULT __stdcall CGunMessageCxHr::WriteCxHrOpenTag(wchar_t* Buffer, const char* Name, int MaxChars, int* Length)
{
    int Written = 0;
    const HRESULT Result = WriteOpenTag(Buffer, Name, MaxChars, &Written);
    if (Result < 0)
        return Result;
    const int Header = _snwprintf(Buffer + Written, MaxChars - Written, GFormatCxHr, GunAttr_Cx, Cx, GunAttr_HR, HR);
    if (Header < 0)
        return GUN_E_BUFFERTOOSMALL;
    *Length = Written + Header;
    return Result;
}

// ---------------------------------------------------------------------------------------------
// 0x1100 Connect
// ---------------------------------------------------------------------------------------------

// 0x1000cba0
CGunConnectMsg::CGunConnectMsg()
    : CGunMessageCx(GunType_Connect)
{
    ProtoVer = nullptr;
}

// 0x1000cbe0
CGunConnectMsg::CGunConnectMsg(CXmlDocument* DocumentIn)
    : CGunMessageCx(GunType_Connect, DocumentIn)
{
    ProtoVer = nullptr;
}

// 0x1000cd00
CGunConnectMsg::~CGunConnectMsg()
{
    if (Document == nullptr)
        GunFree(ProtoVer);
}

// 0x1000cc10
HRESULT __stdcall CGunConnectMsg::Init(unsigned long CxIn, const wchar_t* ProtoVerIn)
{
    if (Document != nullptr)
        return GUN_E_READONLY;
    const HRESULT Result = SetCx(CxIn);
    if (Result < 0)
        return Result;
    wchar_t* const Copy = GunStrDupW(ProtoVerIn);
    if (Copy == nullptr && ProtoVerIn != nullptr)
        return E_OUTOFMEMORY;
    ProtoVer = Copy;
    bReady = 1;
    return S_OK;
}

// 0x1000cc70
HRESULT __stdcall CGunConnectMsg::Parse()
{
    wchar_t* Value = nullptr;
    if (Document == nullptr)
        return GUN_E_MISSINGOBJECT;
    HRESULT Result = CGunMessageCx::Parse();
    if (Result >= 0)
    {
        Result = Document->GetAttr(GRootNode, GunAttr_ProtoVer, &Value);
        if (Result == GUN_E_ATTRIBUTENOTFOUND)
        {
            ProtoVer = Value;
            return S_OK;
        }
        if (Result >= 0)
        {
            ProtoVer = Value;
            return Result;
        }
    }
    if (Value != nullptr)
        GunFree(Value);
    return Result;
}

// 0x1000cd60
HRESULT __stdcall CGunConnectMsg::Serialize(wchar_t* Buffer, int MaxChars, int* Length)
{
    wchar_t* Escaped = nullptr;
    int Written = 0;
    HRESULT Result = WriteCxOpenTag(Buffer, GElementConnect, MaxChars, &Written);
    if (Result >= 0)
    {
        const int Total = Written;
        Buffer += Written;
        MaxChars -= Written;
        Result = GunXmlEscape(ProtoVer, &Escaped);
        if (Result >= 0)
        {
            Result = GunXmlPrintf(Buffer, MaxChars, &Written, GFormatStrEmpty, GunAttr_ProtoVer, Escaped);
            if (Result >= 0)
                *Length = Total + Written;
        }
    }
    if (Escaped != ProtoVer)
        GunFree(Escaped);
    return Result;
}

// ---------------------------------------------------------------------------------------------
// 0x1103 ConInfo
// ---------------------------------------------------------------------------------------------

// 0x1000d110
CGunConInfoMsg::CGunConInfoMsg()
    : CGunMessageCx(GunType_ConInfo)
{
    Locale = 0;
    CdKey = nullptr;
    AppGuid = nullptr;
    Random = nullptr;
}

// 0x1000d160
CGunConInfoMsg::CGunConInfoMsg(CXmlDocument* DocumentIn)
    : CGunMessageCx(GunType_ConInfo, DocumentIn)
{
    Locale = 0;
    CdKey = nullptr;
    AppGuid = nullptr;
    Random = nullptr;
}

// 0x1000d3e0
CGunConInfoMsg::~CGunConInfoMsg()
{
    GunFreeBlob(Document != nullptr, CdKey);
    GunFreeBlob(Document != nullptr, Random);
    if (Document == nullptr)
        GunFree(AppGuid);
}

// 0x1000d190
HRESULT __stdcall CGunConInfoMsg::Init(unsigned long CxIn, int LocaleIn, const FGunBlob* CdKeyIn,
                                       const wchar_t* AppGuidIn, const FGunBlob* RandomIn)
{
    FGunBlob* KeyCopy = nullptr;
    FGunBlob* RandomCopy = nullptr;
    wchar_t* GuidCopy = nullptr;
    if (Document != nullptr)
        return GUN_E_READONLY;
    HRESULT Result = SetCx(CxIn);
    if (Result < 0)
        goto Failed;
    Result = GunCopyBlob(&KeyCopy, CdKeyIn);
    if (Result < 0)
        goto Failed;
    GuidCopy = GunStrDupW(AppGuidIn);
    if (GuidCopy == nullptr && AppGuidIn != nullptr)
    {
        Result = E_OUTOFMEMORY;
        goto Failed;
    }
    Result = GunCopyBlob(&RandomCopy, RandomIn);
    if (Result < 0)
        goto Failed;
    CdKey = KeyCopy;
    AppGuid = GuidCopy;
    bReady = 1;
    Locale = LocaleIn;
    Random = RandomCopy;
    return Result;

Failed:
    if (KeyCopy != nullptr)
        GunFreeBlob(Document != nullptr, KeyCopy);
    if (GuidCopy != nullptr)
        GunFree(GuidCopy);
    if (RandomCopy != nullptr)
        GunFreeBlob(Document != nullptr, RandomCopy);
    return Result;
}

// 0x1000d280. When Random fails after AppGuid was found, the original passes AppGuid - a
// pointer into the document - to operator delete (0x1000d3ac); its header word is two characters
// of the text, never a valid tag, so nothing is freed.
HRESULT __stdcall CGunConInfoMsg::Parse()
{
    int LocaleValue = 0;
    FGunBlob* KeyValue = nullptr;
    wchar_t* GuidValue = nullptr;
    FGunBlob* RandomValue = nullptr;
    if (Document == nullptr)
        return GUN_E_MISSINGOBJECT;
    HRESULT Result = CGunMessageCx::Parse();
    if (Result < 0)
        goto Failed;
    Result = Document->GetAttrInt(GRootNode, GunAttr_Locale, &LocaleValue);
    if (Result != GUN_E_ATTRIBUTENOTFOUND && Result < 0)
        goto Failed;
    Result = GunReadBlob(Document, GRootNode, GunAttr_CdKey, &KeyValue);
    if (Result != GUN_E_ATTRIBUTENOTFOUND && Result < 0)
        goto Failed;
    Result = Document->GetAttr(GRootNode, GunAttr_AppGuid, &GuidValue);
    if (Result != GUN_E_ATTRIBUTENOTFOUND && Result < 0)
        goto Failed;
    Result = GunReadBlob(Document, GRootNode, GunAttr_Random, &RandomValue);
    if (Result == GUN_E_ATTRIBUTENOTFOUND)
        Result = S_OK;
    else if (Result < 0)
        goto Failed;
    Locale = LocaleValue;
    Random = RandomValue;
    CdKey = KeyValue;
    AppGuid = GuidValue;
    return Result;

Failed:
    if (KeyValue != nullptr)
        GunFreeBlob(Document != nullptr, KeyValue);
    if (GuidValue != nullptr)
        GunFree(GuidValue);
    if (RandomValue != nullptr)
        GunFreeBlob(Document != nullptr, RandomValue);
    return Result;
}

// 0x1000d470
HRESULT __stdcall CGunConInfoMsg::Serialize(wchar_t* Buffer, int MaxChars, int* Length)
{
    wchar_t* Escaped = nullptr;
    int Written = 0;
    HRESULT Result = WriteCxOpenTag(Buffer, GElementConInfo, MaxChars, &Written);
    if (Result >= 0)
    {
        int Total = Written;
        Buffer += Written;
        MaxChars -= Written;
        Result = GunXmlEscape(AppGuid, &Escaped);
        if (Result < 0)
            goto Done;
        Result = GunXmlPrintf(Buffer, MaxChars, &Written, GFormatIntStrOpen, GunAttr_Locale, Locale,
                              GunAttr_AppGuid, Escaped);
        if (Result < 0)
            goto Done;
        Buffer += Written;
        MaxChars -= Written;
        Total += Written;
        Result = GunWriteBlob(Buffer, MaxChars, &Written, GunAttr_CdKey, CdKey);
        if (Result < 0)
            goto Done;
        Buffer += Written;
        MaxChars -= Written;
        Total += Written;
        Result = GunWriteBlob(Buffer, MaxChars, &Written, GunAttr_Random, Random);
        if (Result < 0)
            goto Done;
        Buffer += Written;
        MaxChars -= Written;
        Total += Written;
        Result = GunXmlPrintf(Buffer, MaxChars, &Written, GFormatClose, GElementConInfo);
        if (Result < 0)
            goto Done;
        *Length = Total + Written;
    }
Done:
    if (Escaped != AppGuid)
        GunFree(Escaped);
    return Result;
}

// ---------------------------------------------------------------------------------------------
// 0x1200 ConnectRes
// ---------------------------------------------------------------------------------------------

// 0x1000ce10
CGunConnectResMsg::CGunConnectResMsg()
    : CGunMessageCxHr(GunType_ConnectRes)
{
    Random = 0;
    RsaKey = nullptr;
}

// 0x1000ce50
CGunConnectResMsg::CGunConnectResMsg(CXmlDocument* DocumentIn)
    : CGunMessageCxHr(GunType_ConnectRes, DocumentIn)
{
    Random = 0;
    RsaKey = nullptr;
}

// 0x1000cff0
CGunConnectResMsg::~CGunConnectResMsg()
{
    GunFreeBlob(Document != nullptr, RsaKey);
}

// 0x1000ce80
HRESULT __stdcall CGunConnectResMsg::Init(unsigned long CxIn, HRESULT HrIn, int RandomIn, const FGunBlob* RsaKeyIn)
{
    FGunBlob* KeyCopy = nullptr;
    if (Document != nullptr)
        return GUN_E_READONLY;
    HRESULT Result = SetCxHr(CxIn, HrIn);
    if (Result >= 0)
    {
        Result = GunCopyBlob(&KeyCopy, RsaKeyIn);
        if (Result >= 0)
        {
            bReady = 1;
            Random = RandomIn;
            RsaKey = KeyCopy;
            return Result;
        }
    }
    if (KeyCopy != nullptr)
        GunFreeBlob(Document != nullptr, KeyCopy);
    return Result;
}

// 0x1000cf10
HRESULT __stdcall CGunConnectResMsg::Parse()
{
    int RandomValue = 0;
    FGunBlob* KeyValue = nullptr;
    if (Document == nullptr)
        return GUN_E_MISSINGOBJECT;
    HRESULT Result = CGunMessageCxHr::Parse();
    if (Result < 0)
        goto Failed;
    Result = Document->GetAttrInt(GRootNode, GunAttr_Random, &RandomValue);
    if (Result != GUN_E_ATTRIBUTENOTFOUND && Result < 0)
        goto Failed;
    Result = GunReadBlob(Document, GRootNode, GunAttr_RSAKey, &KeyValue);
    if (Result == GUN_E_ATTRIBUTENOTFOUND)
        Result = S_OK;
    else if (Result < 0)
        goto Failed;
    Random = RandomValue;
    RsaKey = KeyValue;
    return Result;

Failed:
    if (KeyValue != nullptr)
        GunFreeBlob(Document != nullptr, KeyValue);
    return Result;
}

// 0x1000d050. GunWriteBlob reports a text that does not fit as Length -1 with S_OK; the
// original goes on with it (the buffer pointer then moves back one character).
HRESULT __stdcall CGunConnectResMsg::Serialize(wchar_t* Buffer, int MaxChars, int* Length)
{
    int Written = 0;
    HRESULT Result = WriteCxHrOpenTag(Buffer, GElementConnectRes, MaxChars, &Written);
    if (Result < 0)
        return Result;
    int Total = Written;
    MaxChars -= Written;
    Buffer += Written;
    Result = GunXmlPrintf(Buffer, MaxChars, &Written, GFormatIntOpen, GunAttr_Random, Random);
    if (Result < 0)
        return Result;
    Buffer += Written;
    MaxChars -= Written;
    Total += Written;
    Result = GunWriteBlob(Buffer, MaxChars, &Written, GunAttr_RSAKey, RsaKey);
    if (Result < 0)
        return Result;
    MaxChars -= Written;
    Buffer += Written;
    Total += Written;
    Result = GunXmlPrintf(Buffer, MaxChars, &Written, GFormatClose, GElementConnectRes);
    if (Result < 0)
        return Result;
    *Length = Total + Written;
    return Result;
}

// ---------------------------------------------------------------------------------------------
// 0x1203 ConInfoRes
// ---------------------------------------------------------------------------------------------

// 0x1000d5c0
CGunConInfoResMsg::CGunConInfoResMsg()
    : CGunMessageCxHr(GunType_ConInfoRes)
{
    Time = 0;
}

// 0x1000d600
CGunConInfoResMsg::CGunConInfoResMsg(CXmlDocument* DocumentIn)
    : CGunMessageCxHr(GunType_ConInfoRes, DocumentIn)
{
    Time = 0;
}

// 0x1000d6e0
CGunConInfoResMsg::~CGunConInfoResMsg()
{
}

// 0x1000d630
HRESULT __stdcall CGunConInfoResMsg::Init(unsigned long CxIn, HRESULT HrIn, int TimeIn)
{
    if (Document != nullptr)
        return GUN_E_READONLY;
    const HRESULT Result = SetCxHr(CxIn, HrIn);
    if (Result >= 0)
    {
        bReady = 1;
        Time = TimeIn;
    }
    return Result;
}

// 0x1000d670
HRESULT __stdcall CGunConInfoResMsg::Parse()
{
    int Value = 0;
    if (Document == nullptr)
        return GUN_E_MISSINGOBJECT;
    HRESULT Result = CGunMessageCxHr::Parse();
    if (Result < 0)
        return Result;
    Result = Document->GetAttrInt(GRootNode, GunAttr_Time, &Value);
    if (Result == GUN_E_ATTRIBUTENOTFOUND)
    {
        Time = Value;
        return S_OK;
    }
    if (Result >= 0)
        Time = Value;
    return Result;
}

// 0x1000d6f0
HRESULT __stdcall CGunConInfoResMsg::Serialize(wchar_t* Buffer, int MaxChars, int* Length)
{
    int Written = 0;
    HRESULT Result = WriteCxHrOpenTag(Buffer, GElementConInfoRes, MaxChars, &Written);
    if (Result < 0)
        return Result;
    const int Total = Written;
    int Tail = 0;
    Result = GunXmlPrintf(Buffer + Written, MaxChars - Written, &Tail, GFormatIntEmpty, GunAttr_Time, Time);
    if (Result < 0)
        return Result;
    *Length = Total + Tail;
    return Result;
}

// ---------------------------------------------------------------------------------------------
// 0x1300 ConnectEv, 0x1301 DisconnectEv, 0x1302 ConnectFailedEv
// ---------------------------------------------------------------------------------------------

// 0x1000d760
CGunConnectEvMsg::CGunConnectEvMsg()
    : CGunMessageEvent(GunType_ConnectEv)
{
    Time = 0;
}

// 0x1000d7a0
CGunConnectEvMsg::CGunConnectEvMsg(CXmlDocument* DocumentIn)
    : CGunMessageEvent(GunType_ConnectEv, DocumentIn)
{
    Time = 0;
}

// 0x1000d880
CGunConnectEvMsg::~CGunConnectEvMsg()
{
}

// 0x1000d7d0
HRESULT __stdcall CGunConnectEvMsg::Init(unsigned long Unused, int TimeIn)
{
    if (Document != nullptr)
        return GUN_E_READONLY;
    const HRESULT Result = SetHeader(Unused);
    if (Result >= 0)
    {
        bReady = 1;
        Time = TimeIn;
    }
    return Result;
}

// 0x1000d810
HRESULT __stdcall CGunConnectEvMsg::Parse()
{
    int Value = 0;
    if (Document == nullptr)
        return GUN_E_MISSINGOBJECT;
    HRESULT Result = CGunMessageEvent::Parse();
    if (Result < 0)
        return Result;
    Result = Document->GetAttrInt(GRootNode, GunAttr_Time, &Value);
    if (Result == GUN_E_ATTRIBUTENOTFOUND)
    {
        Time = Value;
        return S_OK;
    }
    if (Result >= 0)
        Time = Value;
    return Result;
}

// 0x1000d890
HRESULT __stdcall CGunConnectEvMsg::Serialize(wchar_t* Buffer, int MaxChars, int* Length)
{
    int Written = 0;
    HRESULT Result = WriteEventOpenTag(Buffer, GElementConnectEv, MaxChars, &Written);
    if (Result < 0)
        return Result;
    const int Total = Written;
    int Tail = 0;
    Result = GunXmlPrintf(Buffer + Written, MaxChars - Written, &Tail, GFormatIntEmpty, GunAttr_Time, Time);
    if (Result < 0)
        return Result;
    *Length = Total + Tail;
    return Result;
}

// 0x1000d900
CGunDisconnectEvMsg::CGunDisconnectEvMsg()
    : CGunMessageEvent(GunType_DisconnectEv)
{
}

// 0x1000d940
CGunDisconnectEvMsg::CGunDisconnectEvMsg(CXmlDocument* DocumentIn)
    : CGunMessageEvent(GunType_DisconnectEv, DocumentIn)
{
}

// 0x1000d9b0
CGunDisconnectEvMsg::~CGunDisconnectEvMsg()
{
}

// 0x1000d960
HRESULT __stdcall CGunDisconnectEvMsg::Init(unsigned long Unused)
{
    if (Document != nullptr)
        return GUN_E_READONLY;
    const HRESULT Result = SetHeader(Unused);
    if (Result >= 0)
        bReady = 1;
    return Result;
}

// 0x1000d990
HRESULT __stdcall CGunDisconnectEvMsg::Parse()
{
    if (Document == nullptr)
        return GUN_E_MISSINGOBJECT;
    return CGunMessageEvent::Parse();
}

// 0x1000d9c0
HRESULT __stdcall CGunDisconnectEvMsg::Serialize(wchar_t* Buffer, int MaxChars, int* Length)
{
    int Written = 0;
    HRESULT Result = WriteEventOpenTag(Buffer, GElementDisconnectEv, MaxChars, &Written);
    if (Result < 0)
        return Result;
    const int Total = Written;
    int Tail = 0;
    Result = GunXmlPrintf(Buffer + Written, MaxChars - Written, &Tail, GFormatEmpty);
    if (Result < 0)
        return Result;
    *Length = Total + Tail;
    return Result;
}

// 0x1000da30
CGunConnectFailedEvMsg::CGunConnectFailedEvMsg()
    : CGunMessageEvent(GunType_ConnectFailedEv)
{
}

// 0x1000da70
CGunConnectFailedEvMsg::CGunConnectFailedEvMsg(CXmlDocument* DocumentIn)
    : CGunMessageEvent(GunType_ConnectFailedEv, DocumentIn)
{
}

// 0x1000dae0
CGunConnectFailedEvMsg::~CGunConnectFailedEvMsg()
{
}

// 0x1000da90
HRESULT __stdcall CGunConnectFailedEvMsg::Init(unsigned long Unused)
{
    if (Document != nullptr)
        return GUN_E_READONLY;
    const HRESULT Result = SetHeader(Unused);
    if (Result >= 0)
        bReady = 1;
    return Result;
}

// 0x1000dac0
HRESULT __stdcall CGunConnectFailedEvMsg::Parse()
{
    if (Document == nullptr)
        return GUN_E_MISSINGOBJECT;
    return CGunMessageEvent::Parse();
}

// 0x1000daf0
HRESULT __stdcall CGunConnectFailedEvMsg::Serialize(wchar_t* Buffer, int MaxChars, int* Length)
{
    int Written = 0;
    HRESULT Result = WriteEventOpenTag(Buffer, GElementConnectFailedEv, MaxChars, &Written);
    if (Result < 0)
        return Result;
    const int Total = Written;
    int Tail = 0;
    Result = GunXmlPrintf(Buffer + Written, MaxChars - Written, &Tail, GFormatEmpty);
    if (Result < 0)
        return Result;
    *Length = Total + Tail;
    return Result;
}

// ---------------------------------------------------------------------------------------------
// 0x7100 HostData, 0x7200 HostDataRes
// ---------------------------------------------------------------------------------------------

// 0x10019250
CGunHostDataMsg::CGunHostDataMsg()
    : CGunMessageCx(GunType_HostData)
{
    HostData = nullptr;
}

// 0x10019290
CGunHostDataMsg::CGunHostDataMsg(CXmlDocument* DocumentIn)
    : CGunMessageCx(GunType_HostData, DocumentIn)
{
    HostData = nullptr;
}

// 0x100193e0
CGunHostDataMsg::~CGunHostDataMsg()
{
    GunFreeHostData(Document != nullptr, HostData);
}

// 0x100192c0
HRESULT __stdcall CGunHostDataMsg::Init(unsigned long CxIn, const FGunHostData* Data)
{
    FGunHostData* Copy = nullptr;
    if (Document != nullptr)
        return GUN_E_READONLY;
    HRESULT Result = SetCx(CxIn);
    if (Result >= 0)
    {
        Result = GunCopyHostData(&Copy, Data);
        if (Result >= 0)
        {
            HostData = Copy;
            bReady = 1;
            return Result;
        }
    }
    if (Copy != nullptr)
        GunFreeHostData(Document != nullptr, Copy);
    return Result;
}

// 0x10019340
HRESULT __stdcall CGunHostDataMsg::Parse()
{
    FGunHostData* Value = nullptr;
    if (Document == nullptr)
        return GUN_E_MISSINGOBJECT;
    HRESULT Result = CGunMessageCx::Parse();
    if (Result >= 0)
    {
        Result = GunReadHostData(Document, GRootNode, GunAttr_HostData, &Value);
        if (Result == GUN_E_ATTRIBUTENOTFOUND)
        {
            HostData = Value;
            return S_OK;
        }
        if (Result >= 0)
        {
            HostData = Value;
            return Result;
        }
    }
    if (Value != nullptr)
        GunFreeHostData(Document != nullptr, Value);
    return Result;
}

// 0x10019440
HRESULT __stdcall CGunHostDataMsg::Serialize(wchar_t* Buffer, int MaxChars, int* Length)
{
    int Written = 0;
    HRESULT Result = WriteCxOpenTag(Buffer, GElementHostData, MaxChars, &Written);
    if (Result < 0)
        return Result;
    int Total = Written;
    MaxChars -= Written;
    Buffer += Written;
    Result = GunXmlPrintf(Buffer, MaxChars, &Written, GFormatGt);
    if (Result < 0)
        return Result;
    Buffer += Written;
    MaxChars -= Written;
    Total += Written;
    Result = GunWriteHostData(Buffer, MaxChars, &Written, GunAttr_HostData, HostData);
    if (Result < 0)
        return Result;
    MaxChars -= Written;
    Buffer += Written;
    Total += Written;
    Result = GunXmlPrintf(Buffer, MaxChars, &Written, GFormatClose, GElementHostData);
    if (Result < 0)
        return Result;
    *Length = Total + Written;
    return Result;
}

// 0x100194f0
CGunHostDataResMsg::CGunHostDataResMsg()
    : CGunMessageCxHr(GunType_HostDataRes)
{
}

// 0x10019530
CGunHostDataResMsg::CGunHostDataResMsg(CXmlDocument* DocumentIn)
    : CGunMessageCxHr(GunType_HostDataRes, DocumentIn)
{
}

// 0x100195b0
CGunHostDataResMsg::~CGunHostDataResMsg()
{
}

// 0x10019550
HRESULT __stdcall CGunHostDataResMsg::Init(unsigned long CxIn, HRESULT HrIn)
{
    if (Document != nullptr)
        return GUN_E_READONLY;
    const HRESULT Result = SetCxHr(CxIn, HrIn);
    if (Result >= 0)
        bReady = 1;
    return Result;
}

// 0x10019590
HRESULT __stdcall CGunHostDataResMsg::Parse()
{
    if (Document == nullptr)
        return GUN_E_MISSINGOBJECT;
    return CGunMessageCxHr::Parse();
}

// 0x100195c0
HRESULT __stdcall CGunHostDataResMsg::Serialize(wchar_t* Buffer, int MaxChars, int* Length)
{
    int Written = 0;
    HRESULT Result = WriteCxHrOpenTag(Buffer, GElementHostDataRes, MaxChars, &Written);
    if (Result < 0)
        return Result;
    const int Total = Written;
    int Tail = 0;
    Result = GunXmlPrintf(Buffer + Written, MaxChars - Written, &Tail, GFormatEmpty);
    if (Result < 0)
        return Result;
    *Length = Total + Tail;
    return Result;
}

// ---------------------------------------------------------------------------------------------
// 0x7104 Page, 0x7204 PageRes
// ---------------------------------------------------------------------------------------------

// 0x10019900
CGunPageMsg::CGunPageMsg()
    : CGunMessageCx(GunType_Page)
{
    Vid = 0;
    PageNo = 0;
    Num = 0;
    Str = nullptr;
}

// 0x10019950
CGunPageMsg::CGunPageMsg(CXmlDocument* DocumentIn)
    : CGunMessageCx(GunType_Page, DocumentIn)
{
    Vid = 0;
    PageNo = 0;
    Num = 0;
    Str = nullptr;
}

// 0x10019b20
CGunPageMsg::~CGunPageMsg()
{
    if (Document == nullptr)
        GunFree(Str);
}

// 0x10019980
HRESULT __stdcall CGunPageMsg::Init(unsigned long CxIn, int VidIn, int PageNoIn, int NumIn, const wchar_t* StrIn)
{
    if (Document != nullptr)
        return GUN_E_READONLY;
    const HRESULT Result = SetCx(CxIn);
    if (Result < 0)
        return Result;
    wchar_t* const Copy = GunStrDupW(StrIn);
    if (Copy == nullptr && StrIn != nullptr)
        return E_OUTOFMEMORY;
    Vid = VidIn;
    PageNo = PageNoIn;
    Str = Copy;
    bReady = 1;
    Num = NumIn;
    return S_OK;
}

// 0x100199f0
HRESULT __stdcall CGunPageMsg::Parse()
{
    int VidValue = 0;
    int PageValue = 0;
    int NumValue = 0;
    wchar_t* StrValue = nullptr;
    if (Document == nullptr)
        return GUN_E_MISSINGOBJECT;
    HRESULT Result = CGunMessageCx::Parse();
    if (Result < 0)
        goto Failed;
    Result = Document->GetAttrInt(GRootNode, GunAttr_Vid, &VidValue);
    if (Result != GUN_E_ATTRIBUTENOTFOUND && Result < 0)
        goto Failed;
    Result = Document->GetAttrInt(GRootNode, GunAttr_PageNo, &PageValue);
    if (Result != GUN_E_ATTRIBUTENOTFOUND && Result < 0)
        goto Failed;
    Result = Document->GetAttrInt(GRootNode, GunAttr_Num, &NumValue);
    if (Result != GUN_E_ATTRIBUTENOTFOUND && Result < 0)
        goto Failed;
    Result = Document->GetAttr(GRootNode, GunAttr_Str, &StrValue);
    if (Result == GUN_E_ATTRIBUTENOTFOUND)
        Result = S_OK;
    else if (Result < 0)
        goto Failed;
    Vid = VidValue;
    Str = StrValue;
    PageNo = PageValue;
    Num = NumValue;
    return Result;

Failed:
    if (StrValue != nullptr)
        GunFree(StrValue);
    return Result;
}

// 0x10019b80
HRESULT __stdcall CGunPageMsg::Serialize(wchar_t* Buffer, int MaxChars, int* Length)
{
    wchar_t* Escaped = nullptr;
    int Written = 0;
    HRESULT Result = WriteCxOpenTag(Buffer, GElementPage, MaxChars, &Written);
    if (Result >= 0)
    {
        const int Total = Written;
        Buffer += Written;
        MaxChars -= Written;
        Result = GunXmlEscape(Str, &Escaped);
        if (Result >= 0)
        {
            Result = GunXmlPrintf(Buffer, MaxChars, &Written, GFormatPage, GunAttr_Vid, Vid, GunAttr_PageNo, PageNo,
                                  GunAttr_Num, Num, GunAttr_Str, Escaped);
            if (Result >= 0)
                *Length = Total + Written;
        }
    }
    if (Escaped != Str)
        GunFree(Escaped);
    return Result;
}

// 0x1001a520
CGunPageResMsg::CGunPageResMsg()
    : CGunMessageCxHr(GunType_PageRes)
{
    RowCount = 0;
    Rows = nullptr;
    Vid = 0;
    VIdx = 0;
    VTotal = 0;
}

// 0x1001a570
CGunPageResMsg::CGunPageResMsg(CXmlDocument* DocumentIn)
    : CGunMessageCxHr(GunType_PageRes, DocumentIn)
{
    RowCount = 0;
    Rows = nullptr;
    Vid = 0;
    VIdx = 0;
    VTotal = 0;
}

// 0x1001a790
CGunPageResMsg::~CGunPageResMsg()
{
    GunFreeRowList(Document != nullptr, Rows, RowCount);
}

// 0x1001a5a0
HRESULT __stdcall CGunPageResMsg::Init(unsigned long CxIn, HRESULT HrIn, unsigned long RowCountIn,
                                       FGunRow* const* RowsIn, int VidIn, int VIdxIn, int VTotalIn)
{
    FGunRow** Copy = nullptr;
    if (Document != nullptr)
        return GUN_E_READONLY;
    HRESULT Result = SetCxHr(CxIn, HrIn);
    if (Result >= 0)
    {
        Result = GunCopyRowList(&Copy, RowsIn, RowCountIn);
        if (Result >= 0)
        {
            Rows = Copy;
            VIdx = VIdxIn;
            RowCount = RowCountIn;
            bReady = 1;
            Vid = VidIn;
            VTotal = VTotalIn;
            return Result;
        }
    }
    if (Copy != nullptr)
        GunFreeRowList(Document != nullptr, Copy, RowCountIn);
    return Result;
}

// 0x1001a640. The row count is written into the slot of the message's own argument
// (0x1001a685): every path of GunReadRowList that succeeds writes it.
HRESULT __stdcall CGunPageResMsg::Parse()
{
    FGunRow** RowsValue = nullptr;
    unsigned long CountValue = 0;
    int VidValue = 0;
    int VIdxValue = 0;
    int VTotalValue = 0;
    if (Document == nullptr)
        return GUN_E_MISSINGOBJECT;
    HRESULT Result = CGunMessageCxHr::Parse();
    if (Result < 0)
        goto Failed;
    Result = GunReadRowList(Document, GRootNode, GunAttr_Row, &RowsValue, &CountValue);
    if (Result != GUN_E_ATTRIBUTENOTFOUND && Result < 0)
        goto Failed;
    Result = Document->GetAttrInt(GRootNode, GunAttr_Vid, &VidValue);
    if (Result != GUN_E_ATTRIBUTENOTFOUND && Result < 0)
        goto Failed;
    Result = Document->GetAttrInt(GRootNode, GunAttr_VIdx, &VIdxValue);
    if (Result != GUN_E_ATTRIBUTENOTFOUND && Result < 0)
        goto Failed;
    Result = Document->GetAttrInt(GRootNode, GunAttr_VTotal, &VTotalValue);
    if (Result == GUN_E_ATTRIBUTENOTFOUND)
        Result = S_OK;
    else if (Result < 0)
        goto Failed;
    RowCount = CountValue;
    Rows = RowsValue;
    VIdx = VIdxValue;
    Vid = VidValue;
    VTotal = VTotalValue;
    return Result;

Failed:
    if (RowsValue != nullptr)
        GunFreeRowList(Document != nullptr, RowsValue, CountValue);
    return Result;
}

// 0x1001a7f0
HRESULT __stdcall CGunPageResMsg::Serialize(wchar_t* Buffer, int MaxChars, int* Length)
{
    int Written = 0;
    HRESULT Result = WriteCxHrOpenTag(Buffer, GElementPageRes, MaxChars, &Written);
    if (Result < 0)
        return Result;
    int Total = Written;
    MaxChars -= Written;
    Buffer += Written;
    Result = GunXmlPrintf(Buffer, MaxChars, &Written, GFormatPageRes, GunAttr_Cnt, RowCount, GunAttr_Vid, Vid,
                          GunAttr_VIdx, VIdx, GunAttr_VTotal, VTotal);
    if (Result < 0)
        return Result;
    Buffer += Written;
    MaxChars -= Written;
    Total += Written;
    Result = GunWriteRowList(Buffer, MaxChars, &Written, GunAttr_Row, Rows, RowCount);
    if (Result < 0)
        return Result;
    Buffer += Written;
    MaxChars -= Written;
    Total += Written;
    Result = GunXmlPrintf(Buffer, MaxChars, &Written, GFormatClose, GElementPageRes);
    if (Result < 0)
        return Result;
    *Length = Total + Written;
    return Result;
}

// ---------------------------------------------------------------------------------------------
// Generic messages (port-only)
// ---------------------------------------------------------------------------------------------

CGunGenericEventMsg::CGunGenericEventMsg(unsigned long TypeIn, CXmlDocument* DocumentIn)
    : CGunMessageEvent(TypeIn, DocumentIn)
{
    memset(Fields, 0, sizeof(Fields));
}

HRESULT __stdcall CGunGenericEventMsg::Parse()
{
    if (Document == nullptr)
        return GUN_E_MISSINGOBJECT;
    return CGunMessageEvent::Parse();
}

HRESULT __stdcall CGunGenericEventMsg::Serialize(wchar_t* Buffer, int MaxChars, int* Length)
{
    int Written = 0;
    HRESULT Result = WriteEventOpenTag(Buffer, ElementOf(Type), MaxChars, &Written);
    if (Result < 0)
        return Result;
    int Tail = 0;
    Result = GunXmlPrintf(Buffer + Written, MaxChars - Written, &Tail, GFormatEmpty);
    if (Result >= 0)
        *Length = Written + Tail;
    return Result;
}

CGunGenericCxMsg::CGunGenericCxMsg(unsigned long TypeIn, CXmlDocument* DocumentIn)
    : CGunMessageCx(TypeIn, DocumentIn)
{
    memset(Fields, 0, sizeof(Fields));
}

HRESULT __stdcall CGunGenericCxMsg::Parse()
{
    if (Document == nullptr)
        return GUN_E_MISSINGOBJECT;
    return CGunMessageCx::Parse();
}

HRESULT __stdcall CGunGenericCxMsg::Serialize(wchar_t* Buffer, int MaxChars, int* Length)
{
    int Written = 0;
    HRESULT Result = WriteCxOpenTag(Buffer, ElementOf(Type), MaxChars, &Written);
    if (Result < 0)
        return Result;
    int Tail = 0;
    Result = GunXmlPrintf(Buffer + Written, MaxChars - Written, &Tail, GFormatEmpty);
    if (Result >= 0)
        *Length = Written + Tail;
    return Result;
}

CGunGenericCxHrMsg::CGunGenericCxHrMsg(unsigned long TypeIn, CXmlDocument* DocumentIn)
    : CGunMessageCxHr(TypeIn, DocumentIn)
{
    memset(Fields, 0, sizeof(Fields));
}

HRESULT __stdcall CGunGenericCxHrMsg::Parse()
{
    if (Document == nullptr)
        return GUN_E_MISSINGOBJECT;
    return CGunMessageCxHr::Parse();
}

HRESULT __stdcall CGunGenericCxHrMsg::Serialize(wchar_t* Buffer, int MaxChars, int* Length)
{
    int Written = 0;
    HRESULT Result = WriteCxHrOpenTag(Buffer, ElementOf(Type), MaxChars, &Written);
    if (Result < 0)
        return Result;
    int Tail = 0;
    Result = GunXmlPrintf(Buffer + Written, MaxChars - Written, &Tail, GFormatEmpty);
    if (Result >= 0)
        *Length = Written + Tail;
    return Result;
}
