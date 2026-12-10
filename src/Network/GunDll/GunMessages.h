// The messages of gundll.dll: the base class with its three header kinds, the classes on
// Freelancer's paths (connection handshake, host data, page browsing, the local events), and the
// generic message the factory builds for every other type a server can send.
//
// A message is built either locally (constructor, then its Init function, then sent) or from a
// received document (constructor with the document, then Parse). Strings of a parsed message
// point into the document; a locally built message owns copies.
//
// Retail: gundll.dll, the message base classes and the message classes 0x1100..0x1302, 0x7100,
// 0x7200, 0x7104 and 0x7204.

#pragma once

#include "GunMessageFields.h"
#include "GunMessageTable.h"
#include "GunDll/GunDll.h"

#include <windows.h>

#include <cstddef>

class CXmlDocument;
struct FXMLNode;

// The node every document call gets: the original passes a variable that is never written, so
// it is always the root element.
inline FXMLNode* const g_RootNode = nullptr;

// The base of every message: its type, the ready flag, the received document and the cached
// UTF-8 text.
class CGunMessage
{
public:
    // A message built locally.
    explicit CGunMessage(unsigned long typeIn);
    // A received message; it owns the document.
    CGunMessage(unsigned long typeIn, CXmlDocument* documentIn);

    // Writes the element into buffer (maxChars characters); length receives the characters
    // written. GUN_E_BUFFERTOOSMALL when it does not fit.
    virtual HRESULT __stdcall Serialize(wchar_t* buffer, int maxChars, int* length) = 0;
    // Frees the document and the cached text.
    virtual ~CGunMessage();
    // Marks the message ready.
    virtual HRESULT __stdcall Parse();

    // Serialises the message (from its document when it has one) into the shared
    // buffer under the spin lock and keeps the text as UTF-8 with its NUL.
    HRESULT __stdcall Render();
    // The UTF-8 text into buffer (size bytes); length receives the bytes, the NUL included.
    // GUN_E_NOTINITIALIZED before the message is ready, GUN_E_BUFFERTOOSMALL when buffer is too
    // small.
    HRESULT __stdcall GetBytes(char* buffer, unsigned long size, unsigned long* length);
    // "<Name ".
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

// A message without header attributes.
class CGunMessageEvent : public CGunMessage
{
public:
    explicit CGunMessageEvent(unsigned long typeIn);
    CGunMessageEvent(unsigned long typeIn, CXmlDocument* documentIn);
    ~CGunMessageEvent() override;
    HRESULT __stdcall Parse() override;
    // There is no header to set; returns S_OK.
    HRESULT __stdcall SetHeader(unsigned long unused);
    // "<Name ".
    HRESULT __stdcall WriteEventOpenTag(wchar_t* buffer, const char* name, int maxChars, int* length);
};

// A message with the Cx header attribute.
class CGunMessageCx : public CGunMessage
{
public:
    explicit CGunMessageCx(unsigned long typeIn);
    CGunMessageCx(unsigned long typeIn, CXmlDocument* documentIn);
    ~CGunMessageCx() override;
    // Ready, then Cx (hexadecimal, required).
    HRESULT __stdcall Parse() override;
    HRESULT __stdcall SetCx(unsigned long cxIn);
    // "<Name Cx="0x%x" ".
    HRESULT __stdcall WriteCxOpenTag(wchar_t* buffer, const char* name, int maxChars, int* length);

private:
    unsigned long m_Cx;
};

// A message with the Cx and HR header attributes.
class CGunMessageCxHr : public CGunMessage
{
public:
    explicit CGunMessageCxHr(unsigned long typeIn);
    CGunMessageCxHr(unsigned long typeIn, CXmlDocument* documentIn);
    ~CGunMessageCxHr() override;
    // Ready, then Cx and HR (hexadecimal, both required).
    HRESULT __stdcall Parse() override;
    HRESULT __stdcall SetCxHr(unsigned long cxIn, HRESULT hrIn);
    // "<Name Cx="0x%x" HR="0x%x" ".
    HRESULT __stdcall WriteCxHrOpenTag(wchar_t* buffer, const char* name, int maxChars, int* length);

    unsigned long GetCx() const { return m_Cx; }
    HRESULT GetHR() const { return m_HR; }

    struct LayoutCheck;

private:
    unsigned long m_Cx;              // +0x1c
    HRESULT m_HR;                    // +0x20
};

// 0x1100 Connect: <Connect Cx="0x%x" ProtoVer="%ls" />
class CGunConnectMsg : public CGunMessageCx
{
public:
    CGunConnectMsg();
    explicit CGunConnectMsg(CXmlDocument* documentIn);
    ~CGunConnectMsg() override;
    HRESULT __stdcall Serialize(wchar_t* buffer, int maxChars, int* length) override;
    HRESULT __stdcall Parse() override;
    // Copies m_ProtoVer.
    HRESULT __stdcall Init(unsigned long cxIn, const wchar_t* protoVerIn);

private:
    wchar_t* m_ProtoVer;
};

// 0x1103 ConInfo:
// <ConInfo Cx="0x%x" Locale="%d" AppGuid="%ls" ><CdKey Val=""/><Random Val=""/></ConInfo>
class CGunConInfoMsg : public CGunMessageCx
{
public:
    CGunConInfoMsg();
    explicit CGunConInfoMsg(CXmlDocument* documentIn);
    ~CGunConInfoMsg() override;
    HRESULT __stdcall Serialize(wchar_t* buffer, int maxChars, int* length) override;
    HRESULT __stdcall Parse() override;
    // Copies the two blobs and m_AppGUID.
    HRESULT __stdcall Init(unsigned long cxIn, int localeIn, const GunBlob* cdKeyIn, const wchar_t* appGUIDIn,
                           const GunBlob* randomIn);

private:
    int m_Locale;
    GunBlob* m_CDKey;
    wchar_t* m_AppGUID;
    GunBlob* m_Random;
};

// 0x1200 ConnectRes:
// <ConnectRes Cx="0x%x" HR="0x%x" Random="%d" ><RSAKey Val=""/></ConnectRes>
class CGunConnectResMsg : public CGunMessageCxHr
{
public:
    CGunConnectResMsg();
    explicit CGunConnectResMsg(CXmlDocument* documentIn);
    ~CGunConnectResMsg() override;
    HRESULT __stdcall Serialize(wchar_t* buffer, int maxChars, int* length) override;
    HRESULT __stdcall Parse() override;
    // Copies the key blob.
    HRESULT __stdcall Init(unsigned long cxIn, HRESULT hrIn, int randomIn, const GunBlob* rsaKeyIn);

    int GetRandom() const { return m_Random; }
    GunBlob* GetRsaKey() const { return m_RsaKey; }

private:
    int m_Random;
    GunBlob* m_RsaKey;
};

// 0x1203 ConInfoRes: <ConInfoRes Cx="0x%x" HR="0x%x" Time="%d" />
class CGunConInfoResMsg : public CGunMessageCxHr
{
public:
    CGunConInfoResMsg();
    explicit CGunConInfoResMsg(CXmlDocument* documentIn);
    ~CGunConInfoResMsg() override;
    HRESULT __stdcall Serialize(wchar_t* buffer, int maxChars, int* length) override;
    HRESULT __stdcall Parse() override;
    HRESULT __stdcall Init(unsigned long cxIn, HRESULT hrIn, int timeIn);

    int GetTime() const { return m_Time; }

private:
    int m_Time;
};

// 0x1300 ConnectEv: <ConnectEv Time="%d" />
class CGunConnectEvMsg : public CGunMessageEvent
{
public:
    CGunConnectEvMsg();
    explicit CGunConnectEvMsg(CXmlDocument* documentIn);
    ~CGunConnectEvMsg() override;
    HRESULT __stdcall Serialize(wchar_t* buffer, int maxChars, int* length) override;
    HRESULT __stdcall Parse() override;
    HRESULT __stdcall Init(unsigned long unused, int timeIn);

private:
    int m_Time;
};

// 0x1301 DisconnectEv: <DisconnectEv />
class CGunDisconnectEvMsg : public CGunMessageEvent
{
public:
    CGunDisconnectEvMsg();
    explicit CGunDisconnectEvMsg(CXmlDocument* documentIn);
    ~CGunDisconnectEvMsg() override;
    HRESULT __stdcall Serialize(wchar_t* buffer, int maxChars, int* length) override;
    HRESULT __stdcall Parse() override;
    HRESULT __stdcall Init(unsigned long unused);
};

// 0x1302 ConnectFailedEv: <ConnectFailedEv />
class CGunConnectFailedEvMsg : public CGunMessageEvent
{
public:
    CGunConnectFailedEvMsg();
    explicit CGunConnectFailedEvMsg(CXmlDocument* documentIn);
    ~CGunConnectFailedEvMsg() override;
    HRESULT __stdcall Serialize(wchar_t* buffer, int maxChars, int* length) override;
    HRESULT __stdcall Parse() override;
    HRESULT __stdcall Init(unsigned long unused);
};

// 0x7100 HostData:
// <HostData Cx="0x%x" ><HostData >...</HostData> </HostData>
class CGunHostDataMsg : public CGunMessageCx
{
public:
    CGunHostDataMsg();
    explicit CGunHostDataMsg(CXmlDocument* documentIn);
    ~CGunHostDataMsg() override;
    HRESULT __stdcall Serialize(wchar_t* buffer, int maxChars, int* length) override;
    HRESULT __stdcall Parse() override;
    // Keeps a deep copy of data.
    HRESULT __stdcall Init(unsigned long cxIn, const GunHostData* data);

private:
    GunHostData* m_HostData;
};

// 0x7200 HostDataRes: <HostDataRes Cx="0x%x" HR="0x%x" />
class CGunHostDataResMsg : public CGunMessageCxHr
{
public:
    CGunHostDataResMsg();
    explicit CGunHostDataResMsg(CXmlDocument* documentIn);
    ~CGunHostDataResMsg() override;
    HRESULT __stdcall Serialize(wchar_t* buffer, int maxChars, int* length) override;
    HRESULT __stdcall Parse() override;
    HRESULT __stdcall Init(unsigned long cxIn, HRESULT hrIn);
};

// 0x7104 Page:
// <Page Cx="0x%x" Vid="%d" PageNo="%d" Num="%d" Str="%ls" />
class CGunPageMsg : public CGunMessageCx
{
public:
    CGunPageMsg();
    explicit CGunPageMsg(CXmlDocument* documentIn);
    ~CGunPageMsg() override;
    HRESULT __stdcall Serialize(wchar_t* buffer, int maxChars, int* length) override;
    HRESULT __stdcall Parse() override;
    // Copies strIn.
    HRESULT __stdcall Init(unsigned long cxIn, int vidIn, int pageNoIn, int numIn, const wchar_t* strIn);

private:
    int m_Vid;
    int m_PageNo;
    int m_Num;
    wchar_t* m_Str;
};

// 0x7204 PageRes:
// <PageRes Cx="0x%x" HR="0x%x" Cnt="%d" Vid="%d" VIdx="%d" VTotal="%d" ><Row A=""... />...</PageRes>
class CGunPageResMsg : public CGunMessageCxHr
{
public:
    CGunPageResMsg();
    explicit CGunPageResMsg(CXmlDocument* documentIn);
    ~CGunPageResMsg() override;
    HRESULT __stdcall Serialize(wchar_t* buffer, int maxChars, int* length) override;
    HRESULT __stdcall Parse() override;
    // Copies the rows.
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
// GunDll.h (ready flag, type, row count, rows, row columns 1..5).
struct CGunMessage::LayoutCheck
{
    static_assert(offsetof(CGunMessage, m_Ready) == offsetof(Gun2::GUNMessage, Ready), "message ready flag");
    static_assert(offsetof(CGunMessage, m_Type) == offsetof(Gun2::GUNMessage, Type), "message type");
};
struct CGunMessageCxHr::LayoutCheck
{
    static_assert(offsetof(CGunMessageCxHr, m_Cx) == offsetof(Gun2::GUNResponse, Cx) &&
                      offsetof(CGunMessageCxHr, m_HR) == offsetof(Gun2::GUNResponse, Hr),
                  "response header");
};
struct CGunPageResMsg::LayoutCheck
{
    static_assert(offsetof(CGunPageResMsg, m_RowCount) == offsetof(Gun2::GUNPageRes, RowCount) &&
                      offsetof(CGunPageResMsg, m_Rows) == offsetof(Gun2::GUNPageRes, Rows),
                  "page rows");
    static_assert(offsetof(CGunPageResMsg, m_Vid) == offsetof(Gun2::GUNPageRes, ViewID) &&
                      offsetof(CGunPageResMsg, m_VTotal) == offsetof(Gun2::GUNPageRes, ViewTotal) &&
                      sizeof(CGunPageResMsg) == sizeof(Gun2::GUNPageRes),
                  "page header");
};
static_assert(offsetof(GunRow, ColumnCount) == offsetof(Gun2::GUNServerRow, ColumnCount) &&
                  offsetof(GunRow, Columns) == offsetof(Gun2::GUNServerRow, RowID),
              "row block");

// Port-only: a received message of a type whose class the port does not rebuild (every type of
// the original's factory except the eight above; g_GunMessageClasses). It has the original's
// type code and header (Cx, Cx and HR, or none, read as the original's base class reads them)
// and is as large as the largest original class; everything behind the header is zero.
// Serialize writes the header only: "<Element header... />".
class CGunGenericEventMsg : public CGunMessageEvent
{
public:
    CGunGenericEventMsg(unsigned long typeIn, CXmlDocument* documentIn);
    HRESULT __stdcall Serialize(wchar_t* buffer, int maxChars, int* length) override;
    HRESULT __stdcall Parse() override;

private:
    unsigned long m_Fields[8];       // zero
};

class CGunGenericCxMsg : public CGunMessageCx
{
public:
    CGunGenericCxMsg(unsigned long typeIn, CXmlDocument* documentIn);
    HRESULT __stdcall Serialize(wchar_t* buffer, int maxChars, int* length) override;
    HRESULT __stdcall Parse() override;

private:
    unsigned long m_Fields[7];       // zero
};

class CGunGenericCxHrMsg : public CGunMessageCxHr
{
public:
    CGunGenericCxHrMsg(unsigned long typeIn, CXmlDocument* documentIn);
    HRESULT __stdcall Serialize(wchar_t* buffer, int maxChars, int* length) override;
    HRESULT __stdcall Parse() override;

private:
    unsigned long m_Fields[6];       // zero
};

// Clears the serialisation spin lock and its owner; runs when the library loads.
void GunInitSerialLock();
