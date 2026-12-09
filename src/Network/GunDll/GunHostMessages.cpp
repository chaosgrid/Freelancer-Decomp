// The message classes of the host table and the server list: 0x7100 HostData, 0x7200
// HostDataRes, 0x7104 Page and 0x7204 PageRes.
//
// Retail: gundll.dll, 0x10019250..0x1001a8cc.

#include "GunMessages.h"

#include "GunMemory.h"
#include "Text.h"
#include "XMLDocument.h"
#include "XMLWriter.h"
#include "GunDll/Protocol.h"

// Constants local to this file.
namespace
{
    // Formats of the leaf serialisers (wide strings 0x100505a8, 0x100505f8).
    const wchar_t g_FormatPage[] = L"%hs=\"%d\" %hs=\"%d\" %hs=\"%d\" %hs=\"%ls\" />";
    const wchar_t g_FormatPageRes[] = L"%hs=\"%d\" %hs=\"%d\" %hs=\"%d\" %hs=\"%d\" >";

    // Element names (.rdata 0x1004a5cc..).
    const char g_ElementHostData[] = "HostData";
    const char g_ElementHostDataRes[] = "HostDataRes";
    const char g_ElementPage[] = "Page";
    const char g_ElementPageRes[] = "PageRes";
} // namespace

// ---------------------------------------------------------------------------------------------
// 0x7100 HostData, 0x7200 HostDataRes
// ---------------------------------------------------------------------------------------------

// Retail: 0x10019250
CGunHostDataMsg::CGunHostDataMsg()
    : CGunMessageCx(GUN_TYPE_HOST_DATA)
{
    m_HostData = nullptr;
}

// Retail: 0x10019290
CGunHostDataMsg::CGunHostDataMsg(CXmlDocument* documentIn)
    : CGunMessageCx(GUN_TYPE_HOST_DATA, documentIn)
{
    m_HostData = nullptr;
}

// Retail: 0x100193e0
CGunHostDataMsg::~CGunHostDataMsg()
{
    GunFreeHostData(GetDocument() != nullptr, m_HostData);
}

// Retail: 0x100192c0
HRESULT __stdcall CGunHostDataMsg::Init(unsigned long cxIn, const GunHostData* data)
{
    GunHostData* copy = nullptr;
    if (GetDocument() != nullptr)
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
        GunFreeHostData(GetDocument() != nullptr, copy);
    return result;
}

// Retail: 0x10019340
HRESULT __stdcall CGunHostDataMsg::Parse()
{
    GunHostData* value = nullptr;
    if (GetDocument() == nullptr)
        return GUN_E_MISSINGOBJECT;
    HRESULT result = CGunMessageCx::Parse();
    if (result >= 0)
    {
        result = GunReadHostData(GetDocument(), g_RootNode, g_GunAttr_HostData, &value);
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
        GunFreeHostData(GetDocument() != nullptr, value);
    return result;
}

// Retail: 0x10019440
HRESULT __stdcall CGunHostDataMsg::Serialize(wchar_t* buffer, int maxChars, int* length)
{
    int written = 0;
    HRESULT result = WriteCxOpenTag(buffer, g_ElementHostData, maxChars, &written);
    if (result < 0)
        return result;
    int total = written;
    maxChars -= written;
    buffer += written;
    result = GunXMLPrintf(buffer, maxChars, &written, g_XMLFormatTagEnd);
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
    result = GunXMLPrintf(buffer, maxChars, &written, g_XMLFormatClose, g_ElementHostData);
    if (result < 0)
        return result;
    *length = total + written;
    return result;
}

// Retail: 0x100194f0
CGunHostDataResMsg::CGunHostDataResMsg()
    : CGunMessageCxHr(GUN_TYPE_HOST_DATA_RES)
{
}

// Retail: 0x10019530
CGunHostDataResMsg::CGunHostDataResMsg(CXmlDocument* documentIn)
    : CGunMessageCxHr(GUN_TYPE_HOST_DATA_RES, documentIn)
{
}

// Retail: 0x100195b0
CGunHostDataResMsg::~CGunHostDataResMsg()
{
}

// Retail: 0x10019550
HRESULT __stdcall CGunHostDataResMsg::Init(unsigned long cxIn, HRESULT hrIn)
{
    if (GetDocument() != nullptr)
        return GUN_E_READONLY;
    const HRESULT result = SetCxHr(cxIn, hrIn);
    if (result >= 0)
        m_Ready = 1;
    return result;
}

// Retail: 0x10019590
HRESULT __stdcall CGunHostDataResMsg::Parse()
{
    if (GetDocument() == nullptr)
        return GUN_E_MISSINGOBJECT;
    return CGunMessageCxHr::Parse();
}

// Retail: 0x100195c0
HRESULT __stdcall CGunHostDataResMsg::Serialize(wchar_t* buffer, int maxChars, int* length)
{
    int written = 0;
    HRESULT result = WriteCxHrOpenTag(buffer, g_ElementHostDataRes, maxChars, &written);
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

// ---------------------------------------------------------------------------------------------
// 0x7104 Page, 0x7204 PageRes
// ---------------------------------------------------------------------------------------------

// Retail: 0x10019900
CGunPageMsg::CGunPageMsg()
    : CGunMessageCx(GUN_TYPE_PAGE)
{
    m_Vid = 0;
    m_PageNo = 0;
    m_Num = 0;
    m_Str = nullptr;
}

// Retail: 0x10019950
CGunPageMsg::CGunPageMsg(CXmlDocument* documentIn)
    : CGunMessageCx(GUN_TYPE_PAGE, documentIn)
{
    m_Vid = 0;
    m_PageNo = 0;
    m_Num = 0;
    m_Str = nullptr;
}

// Retail: 0x10019b20
CGunPageMsg::~CGunPageMsg()
{
    if (GetDocument() == nullptr)
        GunFree(m_Str);
}

// Retail: 0x10019980
HRESULT __stdcall CGunPageMsg::Init(unsigned long cxIn, int vidIn, int pageNoIn, int numIn, const wchar_t* strIn)
{
    if (GetDocument() != nullptr)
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

// Retail: 0x100199f0
HRESULT __stdcall CGunPageMsg::Parse()
{
    int vidValue = 0;
    int pageValue = 0;
    int numValue = 0;
    wchar_t* strValue = nullptr;
    if (GetDocument() == nullptr)
        return GUN_E_MISSINGOBJECT;
    HRESULT result = CGunMessageCx::Parse();
    if (result < 0)
        goto Failed;
    result = GetDocument()->GetAttrInt(g_RootNode, g_GunAttr_Vid, &vidValue);
    if (result != GUN_E_ATTRIBUTENOTFOUND && result < 0)
        goto Failed;
    result = GetDocument()->GetAttrInt(g_RootNode, g_GunAttr_PageNo, &pageValue);
    if (result != GUN_E_ATTRIBUTENOTFOUND && result < 0)
        goto Failed;
    result = GetDocument()->GetAttrInt(g_RootNode, g_GunAttr_Num, &numValue);
    if (result != GUN_E_ATTRIBUTENOTFOUND && result < 0)
        goto Failed;
    result = GetDocument()->GetAttr(g_RootNode, g_GunAttr_Str, &strValue);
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

// Retail: 0x10019b80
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

// Retail: 0x1001a520
CGunPageResMsg::CGunPageResMsg()
    : CGunMessageCxHr(GUN_TYPE_PAGE_RES)
{
    m_RowCount = 0;
    m_Rows = nullptr;
    m_Vid = 0;
    m_VIdx = 0;
    m_VTotal = 0;
}

// Retail: 0x1001a570
CGunPageResMsg::CGunPageResMsg(CXmlDocument* documentIn)
    : CGunMessageCxHr(GUN_TYPE_PAGE_RES, documentIn)
{
    m_RowCount = 0;
    m_Rows = nullptr;
    m_Vid = 0;
    m_VIdx = 0;
    m_VTotal = 0;
}

// Retail: 0x1001a790
CGunPageResMsg::~CGunPageResMsg()
{
    GunFreeRowList(GetDocument() != nullptr, m_Rows, m_RowCount);
}

// Retail: 0x1001a5a0
HRESULT __stdcall CGunPageResMsg::Init(unsigned long cxIn, HRESULT hrIn, unsigned long rowCountIn,
                                       GunRow* const* rowsIn, int vidIn, int vIdxIn, int vTotalIn)
{
    GunRow** copy = nullptr;
    if (GetDocument() != nullptr)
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
        GunFreeRowList(GetDocument() != nullptr, copy, rowCountIn);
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
    if (GetDocument() == nullptr)
        return GUN_E_MISSINGOBJECT;
    HRESULT result = CGunMessageCxHr::Parse();
    if (result < 0)
        goto Failed;
    result = GunReadRowList(GetDocument(), g_RootNode, g_GunAttr_Row, &rowsValue, &countValue);
    if (result != GUN_E_ATTRIBUTENOTFOUND && result < 0)
        goto Failed;
    result = GetDocument()->GetAttrInt(g_RootNode, g_GunAttr_Vid, &vidValue);
    if (result != GUN_E_ATTRIBUTENOTFOUND && result < 0)
        goto Failed;
    result = GetDocument()->GetAttrInt(g_RootNode, g_GunAttr_VIdx, &vIdxValue);
    if (result != GUN_E_ATTRIBUTENOTFOUND && result < 0)
        goto Failed;
    result = GetDocument()->GetAttrInt(g_RootNode, g_GunAttr_VTotal, &vTotalValue);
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
        GunFreeRowList(GetDocument() != nullptr, rowsValue, countValue);
    return result;
}

// Retail: 0x1001a7f0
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
    result = GunXMLPrintf(buffer, maxChars, &written, g_XMLFormatClose, g_ElementPageRes);
    if (result < 0)
        return result;
    *length = total + written;
    return result;
}
