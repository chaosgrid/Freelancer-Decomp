// The messages of gundll.dll: the base class with its three header kinds, the classes on
// Freelancer's paths (connection handshake, host data, page browsing, the local events), and the
// generic message the factory builds for every other type a server can send.
//
// A message is built either locally (constructor, then its Init function, then sent) or from a
// received document (constructor with the document, then Parse). The vtable is {Serialize,
// deleting destructor, Parse}; Serialize and Parse are __stdcall with the message first, the
// destructor __thiscall, as in the original. Strings of a parsed message point into the
// document; a locally built message owns copies.
//
// Retail: gundll.dll, base classes (0x1001c3a0..0x1001ca6f), message classes 0x1100..0x1302
// (0x1000cba0..0x1000db51), 0x7100 / 0x7200 / 0x7104 / 0x7204 (0x10019250..0x1001a8cc).

#pragma once

#include "GunMessageFields.h"
#include "GunMessageTable.h"
#include "GunDll/GunDll.h"

#include <windows.h>

#include <cstddef>

class CXmlDocument;
struct FXMLNode;

// The 0x10075060 the original passes as the node of every document call: never written, so
// always the root element.
inline FXMLNode* const g_RootNode = nullptr;

// The base, vtable 0x1004a8a8 (slot 0 is _purecall in the original).
class CGunMessage
{
public:
    // 0x1001c3f0: a message built locally.
    explicit CGunMessage(unsigned long typeIn);
    // 0x1001c3a0: a received message; it owns Document.
    CGunMessage(unsigned long typeIn, CXmlDocument* documentIn);

    // Slot 0: writes the element into Buffer (MaxChars characters); Length receives the
    // characters written. 0xC1120002 when it does not fit.
    virtual HRESULT __stdcall Serialize(wchar_t* buffer, int maxChars, int* length) = 0;
    // Slot 1: 0x1001c3d0 / destructor 0x1001c420: frees the document and the cached text.
    virtual ~CGunMessage();
    // Slot 2, 0x1001c460: marks the message ready.
    virtual HRESULT __stdcall Parse();

    // 0x1001c490: serialises the message (from its document when it has one) into the shared
    // buffer under the spin lock and keeps the text as UTF-8 with its NUL.
    HRESULT __stdcall Render();
    // 0x1001c600: the UTF-8 text into Buffer (Size bytes); Length receives the bytes, the NUL
    // included. 0xC1120008 before the message is ready, 0xC1120002 when Buffer is too small.
    HRESULT __stdcall GetBytes(char* buffer, unsigned long size, unsigned long* length);
    // 0x1001c6a0: "<Name ".
    HRESULT __stdcall WriteOpenTag(wchar_t* buffer, const char* name, int maxChars, int* length);

    bool IsReady() const { return m_Ready != 0; }
    unsigned long GetType() const { return m_Type; }
    CXmlDocument* GetDocument() const { return m_Document; }

    struct LayoutCheck;

protected:
    unsigned char m_Ready;          // +0x04

private:
    unsigned long m_Type;            // +0x08
    CXmlDocument* m_Document;        // +0x0c received messages only
    char* m_Text;                    // +0x10 UTF-8 text cached by Render
    unsigned long m_TextCapacity;    // +0x14 bytes allocated for Text
    unsigned long m_TextLength;      // +0x18 bytes of Text, the NUL included
};

// No header attribute, vtable 0x1004a8cc.
class CGunMessageEvent : public CGunMessage
{
public:
    // 0x1001c9a0
    explicit CGunMessageEvent(unsigned long typeIn);
    // 0x1001c9e0
    CGunMessageEvent(unsigned long typeIn, CXmlDocument* documentIn);
    // 0x1001c9c0 / 0x1001ca00
    ~CGunMessageEvent() override;
    // 0x1001ca20 (a jump to 0x1001c460)
    HRESULT __stdcall Parse() override;
    // 0x1001ca10: there is no header to set; returns S_OK.
    HRESULT __stdcall SetHeader(unsigned long unused);
    // 0x1001ca30: "<Name ".
    HRESULT __stdcall WriteEventOpenTag(wchar_t* buffer, const char* name, int maxChars, int* length);
};

// Cx header, vtable 0x1004a8b4.
class CGunMessageCx : public CGunMessage
{
public:
    // 0x1001c6e0
    explicit CGunMessageCx(unsigned long typeIn);
    // 0x1001c720
    CGunMessageCx(unsigned long typeIn, CXmlDocument* documentIn);
    // 0x1001c700 / 0x1001c750
    ~CGunMessageCx() override;
    // 0x1001c770: ready, then Cx (hexadecimal, required).
    HRESULT __stdcall Parse() override;
    // 0x1001c760
    HRESULT __stdcall SetCx(unsigned long cxIn);
    // 0x1001c7a0: "<Name Cx="0x%x" ".
    HRESULT __stdcall WriteCxOpenTag(wchar_t* buffer, const char* name, int maxChars, int* length);

private:
    unsigned long m_Cx;              // +0x1c
};

// Cx and HR header, vtable 0x1004a8c0.
class CGunMessageCxHr : public CGunMessage
{
public:
    // 0x1001c820
    explicit CGunMessageCxHr(unsigned long typeIn);
    // 0x1001c870
    CGunMessageCxHr(unsigned long typeIn, CXmlDocument* documentIn);
    // 0x1001c850 / 0x1001c8a0
    ~CGunMessageCxHr() override;
    // 0x1001c8d0: ready, then Cx and HR (hexadecimal, both required).
    HRESULT __stdcall Parse() override;
    // 0x1001c8b0
    HRESULT __stdcall SetCxHr(unsigned long cxIn, HRESULT hrIn);
    // 0x1001c920: "<Name Cx="0x%x" HR="0x%x" ".
    HRESULT __stdcall WriteCxHrOpenTag(wchar_t* buffer, const char* name, int maxChars, int* length);

    unsigned long GetCx() const { return m_Cx; }
    HRESULT GetHR() const { return m_HR; }

    struct LayoutCheck;

private:
    unsigned long m_Cx;              // +0x1c
    HRESULT m_HR;                    // +0x20
};

// 0x1100 Connect, vtable 0x10049638, 0x24 bytes: <Connect Cx="0x%x" ProtoVer="%ls" />
class CGunConnectMsg : public CGunMessageCx
{
public:
    CGunConnectMsg();                                    // 0x1000cba0
    explicit CGunConnectMsg(CXmlDocument* documentIn);   // 0x1000cbe0
    ~CGunConnectMsg() override;                          // 0x1000cbc0 / 0x1000cd00
    HRESULT __stdcall Serialize(wchar_t* buffer, int maxChars, int* length) override;   // 0x1000cd60
    HRESULT __stdcall Parse() override;                                                // 0x1000cc70
    // 0x1000cc10: copies m_ProtoVer.
    HRESULT __stdcall Init(unsigned long cxIn, const wchar_t* protoVerIn);

private:
    wchar_t* m_ProtoVer;             // +0x20
};

// 0x1103 ConInfo, vtable 0x10049650, 0x30 bytes:
// <ConInfo Cx="0x%x" Locale="%d" AppGuid="%ls" ><CdKey Val=""/><Random Val=""/></ConInfo>
class CGunConInfoMsg : public CGunMessageCx
{
public:
    CGunConInfoMsg();                                    // 0x1000d110
    explicit CGunConInfoMsg(CXmlDocument* documentIn);   // 0x1000d160
    ~CGunConInfoMsg() override;                          // 0x1000d140 / 0x1000d3e0
    HRESULT __stdcall Serialize(wchar_t* buffer, int maxChars, int* length) override;   // 0x1000d470
    HRESULT __stdcall Parse() override;                                                // 0x1000d280
    // 0x1000d190: copies the two blobs and m_AppGUID.
    HRESULT __stdcall Init(unsigned long cxIn, int localeIn, const GunBlob* cdKeyIn, const wchar_t* appGUIDIn,
                           const GunBlob* randomIn);

private:
    int m_Locale;                    // +0x20
    GunBlob* m_CDKey;               // +0x24
    wchar_t* m_AppGUID;              // +0x28
    GunBlob* m_Random;              // +0x2c
};

// 0x1200 ConnectRes, vtable 0x10049644, 0x2c bytes:
// <ConnectRes Cx="0x%x" HR="0x%x" Random="%d" ><RSAKey Val=""/></ConnectRes>
class CGunConnectResMsg : public CGunMessageCxHr
{
public:
    CGunConnectResMsg();                                    // 0x1000ce10
    explicit CGunConnectResMsg(CXmlDocument* documentIn);   // 0x1000ce50
    ~CGunConnectResMsg() override;                          // 0x1000ce30 / 0x1000cff0
    HRESULT __stdcall Serialize(wchar_t* buffer, int maxChars, int* length) override;   // 0x1000d050
    HRESULT __stdcall Parse() override;                                                // 0x1000cf10
    // 0x1000ce80: copies the key blob.
    HRESULT __stdcall Init(unsigned long cxIn, HRESULT hrIn, int randomIn, const GunBlob* rsaKeyIn);

    int GetRandom() const { return m_Random; }
    GunBlob* GetRsaKey() const { return m_RsaKey; }

private:
    int m_Random;                    // +0x24
    GunBlob* m_RsaKey;              // +0x28
};

// 0x1203 ConInfoRes, vtable 0x1004965c, 0x28 bytes: <ConInfoRes Cx="0x%x" HR="0x%x" Time="%d" />
class CGunConInfoResMsg : public CGunMessageCxHr
{
public:
    CGunConInfoResMsg();                                    // 0x1000d5c0
    explicit CGunConInfoResMsg(CXmlDocument* documentIn);   // 0x1000d600
    ~CGunConInfoResMsg() override;                          // 0x1000d5e0 / 0x1000d6e0
    HRESULT __stdcall Serialize(wchar_t* buffer, int maxChars, int* length) override;   // 0x1000d6f0
    HRESULT __stdcall Parse() override;                                                // 0x1000d670
    // 0x1000d630
    HRESULT __stdcall Init(unsigned long cxIn, HRESULT hrIn, int timeIn);

    int GetTime() const { return m_Time; }

private:
    int m_Time;                      // +0x24
};

// 0x1300 ConnectEv, vtable 0x10049668, 0x20 bytes: <ConnectEv Time="%d" />
class CGunConnectEvMsg : public CGunMessageEvent
{
public:
    CGunConnectEvMsg();                                    // 0x1000d760
    explicit CGunConnectEvMsg(CXmlDocument* documentIn);   // 0x1000d7a0
    ~CGunConnectEvMsg() override;                          // 0x1000d780 / 0x1000d880
    HRESULT __stdcall Serialize(wchar_t* buffer, int maxChars, int* length) override;   // 0x1000d890
    HRESULT __stdcall Parse() override;                                                // 0x1000d810
    // 0x1000d7d0
    HRESULT __stdcall Init(unsigned long unused, int timeIn);

private:
    int m_Time;                      // +0x1c
};

// 0x1301 DisconnectEv, vtable 0x10049674, 0x1c bytes: <DisconnectEv />
class CGunDisconnectEvMsg : public CGunMessageEvent
{
public:
    CGunDisconnectEvMsg();                                    // 0x1000d900
    explicit CGunDisconnectEvMsg(CXmlDocument* documentIn);   // 0x1000d940
    ~CGunDisconnectEvMsg() override;                          // 0x1000d920 / 0x1000d9b0
    HRESULT __stdcall Serialize(wchar_t* buffer, int maxChars, int* length) override;   // 0x1000d9c0
    HRESULT __stdcall Parse() override;                                                // 0x1000d990
    // 0x1000d960
    HRESULT __stdcall Init(unsigned long unused);
};

// 0x1302 ConnectFailedEv, vtable 0x10049680, 0x1c bytes: <ConnectFailedEv />
class CGunConnectFailedEvMsg : public CGunMessageEvent
{
public:
    CGunConnectFailedEvMsg();                                    // 0x1000da30
    explicit CGunConnectFailedEvMsg(CXmlDocument* documentIn);   // 0x1000da70
    ~CGunConnectFailedEvMsg() override;                          // 0x1000da50 / 0x1000dae0
    HRESULT __stdcall Serialize(wchar_t* buffer, int maxChars, int* length) override;   // 0x1000daf0
    HRESULT __stdcall Parse() override;                                                // 0x1000dac0
    // 0x1000da90
    HRESULT __stdcall Init(unsigned long unused);
};

// 0x7100 HostData, vtable 0x10049a64, 0x24 bytes:
// <HostData Cx="0x%x" ><HostData >...</HostData> </HostData>
class CGunHostDataMsg : public CGunMessageCx
{
public:
    CGunHostDataMsg();                                    // 0x10019250
    explicit CGunHostDataMsg(CXmlDocument* documentIn);   // 0x10019290
    ~CGunHostDataMsg() override;                          // 0x10019270 / 0x100193e0
    HRESULT __stdcall Serialize(wchar_t* buffer, int maxChars, int* length) override;   // 0x10019440
    HRESULT __stdcall Parse() override;                                                // 0x10019340
    // 0x100192c0: keeps a deep copy of Data.
    HRESULT __stdcall Init(unsigned long cxIn, const GunHostData* data);

private:
    GunHostData* m_HostData;        // +0x20
};

// 0x7200 HostDataRes, vtable 0x10049a70, 0x24 bytes: <HostDataRes Cx="0x%x" HR="0x%x" />
class CGunHostDataResMsg : public CGunMessageCxHr
{
public:
    CGunHostDataResMsg();                                    // 0x100194f0
    explicit CGunHostDataResMsg(CXmlDocument* documentIn);   // 0x10019530
    ~CGunHostDataResMsg() override;                          // 0x10019510 / 0x100195b0
    HRESULT __stdcall Serialize(wchar_t* buffer, int maxChars, int* length) override;   // 0x100195c0
    HRESULT __stdcall Parse() override;                                                // 0x10019590
    // 0x10019550
    HRESULT __stdcall Init(unsigned long cxIn, HRESULT hrIn);
};

// 0x7104 Page, vtable 0x10049a94, 0x30 bytes:
// <Page Cx="0x%x" Vid="%d" PageNo="%d" Num="%d" Str="%ls" />
class CGunPageMsg : public CGunMessageCx
{
public:
    CGunPageMsg();                                    // 0x10019900
    explicit CGunPageMsg(CXmlDocument* documentIn);   // 0x10019950
    ~CGunPageMsg() override;                          // 0x10019930 / 0x10019b20
    HRESULT __stdcall Serialize(wchar_t* buffer, int maxChars, int* length) override;   // 0x10019b80
    HRESULT __stdcall Parse() override;                                                // 0x100199f0
    // 0x10019980: copies Str.
    HRESULT __stdcall Init(unsigned long cxIn, int vidIn, int pageNoIn, int numIn, const wchar_t* strIn);

private:
    int m_Vid;                       // +0x20
    int m_PageNo;                    // +0x24
    int m_Num;                       // +0x28
    wchar_t* m_Str;                  // +0x2c
};

// 0x7204 PageRes, vtable 0x10049ac4, 0x38 bytes:
// <PageRes Cx="0x%x" HR="0x%x" Cnt="%d" Vid="%d" VIdx="%d" VTotal="%d" ><Row A=""... />...</PageRes>
class CGunPageResMsg : public CGunMessageCxHr
{
public:
    CGunPageResMsg();                                    // 0x1001a520
    explicit CGunPageResMsg(CXmlDocument* documentIn);   // 0x1001a570
    ~CGunPageResMsg() override;                          // 0x1001a550 / 0x1001a790
    HRESULT __stdcall Serialize(wchar_t* buffer, int maxChars, int* length) override;   // 0x1001a7f0
    HRESULT __stdcall Parse() override;                                                // 0x1001a640
    // 0x1001a5a0: copies the rows.
    HRESULT __stdcall Init(unsigned long cxIn, HRESULT hrIn, unsigned long rowCountIn, GunRow* const* rowsIn,
                           int vidIn, int vIdxIn, int vTotalIn);

    struct LayoutCheck;

private:
    unsigned long m_RowCount;        // +0x24
    GunRow** m_Rows;                // +0x28
    int m_Vid;                       // +0x2c
    int m_VIdx;                      // +0x30
    int m_VTotal;                    // +0x34
};

// The game reads a delivered message and the rows of a PageRes directly through the views of
// GunDll.h (freelancer.exe 0x005ab590: +0x04, +0x08, +0x24, +0x28, row columns 1..5).
struct CGunMessage::LayoutCheck
{
    static_assert(offsetof(CGunMessage, m_Ready) == offsetof(Gun2::GUNMessage, ready), "message ready flag");
    static_assert(offsetof(CGunMessage, m_Type) == offsetof(Gun2::GUNMessage, type), "message type");
};
struct CGunMessageCxHr::LayoutCheck
{
    static_assert(offsetof(CGunMessageCxHr, m_Cx) == offsetof(Gun2::GUNResponse, cx) &&
                      offsetof(CGunMessageCxHr, m_HR) == offsetof(Gun2::GUNResponse, hr),
                  "response header");
};
struct CGunPageResMsg::LayoutCheck
{
    static_assert(offsetof(CGunPageResMsg, m_RowCount) == offsetof(Gun2::GUNPageRes, rowCount) &&
                      offsetof(CGunPageResMsg, m_Rows) == offsetof(Gun2::GUNPageRes, rows),
                  "page rows");
    static_assert(offsetof(CGunPageResMsg, m_Vid) == offsetof(Gun2::GUNPageRes, viewID) &&
                      offsetof(CGunPageResMsg, m_VTotal) == offsetof(Gun2::GUNPageRes, viewTotal) &&
                      sizeof(CGunPageResMsg) == sizeof(Gun2::GUNPageRes),
                  "page header");
};
static_assert(offsetof(GunRow, columnCount) == offsetof(Gun2::GUNServerRow, columnCount) &&
                  offsetof(GunRow, columns) == offsetof(Gun2::GUNServerRow, rowID),
              "row block");

// Port-only: a received message of a type whose class the port does not rebuild (every type of
// the original's factory except the eight above; g_GunMessageClasses). It has the original's
// type code and header (Cx, Cx and HR, or none, read as the original's base class reads them)
// and is as large as the largest original class, 0x3c bytes; everything behind the header is
// zero. Serialize writes the header only: "<Element header... />".
class CGunGenericEventMsg : public CGunMessageEvent
{
public:
    CGunGenericEventMsg(unsigned long typeIn, CXmlDocument* documentIn);
    HRESULT __stdcall Serialize(wchar_t* buffer, int maxChars, int* length) override;
    HRESULT __stdcall Parse() override;

private:
    unsigned long m_Fields[8];       // +0x1c..+0x3c zero
};

class CGunGenericCxMsg : public CGunMessageCx
{
public:
    CGunGenericCxMsg(unsigned long typeIn, CXmlDocument* documentIn);
    HRESULT __stdcall Serialize(wchar_t* buffer, int maxChars, int* length) override;
    HRESULT __stdcall Parse() override;

private:
    unsigned long m_Fields[7];       // +0x20..+0x3c zero
};

class CGunGenericCxHrMsg : public CGunMessageCxHr
{
public:
    CGunGenericCxHrMsg(unsigned long typeIn, CXmlDocument* documentIn);
    HRESULT __stdcall Serialize(wchar_t* buffer, int maxChars, int* length) override;
    HRESULT __stdcall Parse() override;

private:
    unsigned long m_Fields[6];       // +0x24..+0x3c zero
};

// 0x1001c480 (run at load by 0x1001c470): clears the serialisation spin lock and its owner.
void GunInitSerialLock();
