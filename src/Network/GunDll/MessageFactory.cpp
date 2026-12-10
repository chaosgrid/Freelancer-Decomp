// Received text to message objects, message objects to text.
//
// The original's factory is one switch over 174 type codes, each case allocating its class and
// calling the class's constructor with the document. The port builds its eight classes the same
// way and every other code of that switch as a generic message from g_GunMessageClasses, so the
// reader receives an object of the right type code for every element the original accepts.
//
// Retail: gundll.dll, the message factory, its name lookup, the parse and the serialisation of a
// message.

#include "MessageFactory.h"

#include "GunMemory.h"
#include "GunMessages.h"
#include "Text.h"
#include "XMLParser.h"
#include "XMLDocument.h"
#include "GunDll/Protocol.h"

#include <string.h>
#include <wchar.h>

// Retail: 0x1001b110
unsigned long __stdcall GunMessageCodeFromName(const char* name)
{
    for (const GunMessageName& entry : g_GunMessageNames)
    {
        if (GunStrICmp(name, entry.Element) == 0)
            return entry.Type;
    }
    return 0;
}

// Retail: 0x10008f80
CGunMessage* __stdcall GunCreateMessage(unsigned long type, CXmlDocument* document)
{
    switch (type)
    {
    case GUN_TYPE_CONNECT:
        return new (std::nothrow) CGunConnectMsg(document);
    case GUN_TYPE_CON_INFO:
        return new (std::nothrow) CGunConInfoMsg(document);
    case GUN_TYPE_CONNECT_RES:
        return new (std::nothrow) CGunConnectResMsg(document);
    case GUN_TYPE_CON_INFO_RES:
        return new (std::nothrow) CGunConInfoResMsg(document);
    case GUN_TYPE_HOST_DATA:
        return new (std::nothrow) CGunHostDataMsg(document);
    case GUN_TYPE_HOST_DATA_RES:
        return new (std::nothrow) CGunHostDataResMsg(document);
    case GUN_TYPE_PAGE:
        return new (std::nothrow) CGunPageMsg(document);
    case GUN_TYPE_PAGE_RES:
        return new (std::nothrow) CGunPageResMsg(document);
    default:
        break;
    }
    // The other 166 cases of the original: classes not rebuilt (GunMessages.h).
    const GunMessageClass* const gunMessageClass = GunFindMessageClass(type);
    if (gunMessageClass == nullptr || gunMessageClass->Size == 0)
        return nullptr;
    switch (gunMessageClass->Base)
    {
    case GUN_BASE_NONE:
        return new (std::nothrow) CGunGenericEventMsg(type, document);
    case GUN_BASE_CX:
        return new (std::nothrow) CGunGenericCxMsg(type, document);
    default:
        return new (std::nothrow) CGunGenericCxHrMsg(type, document);
    }
}

// The text is converted into size characters and parsed as size characters long. When the
// converted text is shorter - a NUL byte inside the data, or characters of several bytes - a
// value or text running to its end makes the original lexer read the uninitialised rest of that
// block; the port clears the rest first.
// Retail: 0x10008e60
HRESULT __stdcall GunParseMessage(const char* data, unsigned long size, CGunMessage** message)
{
    wchar_t* wide = nullptr;
    char* name = nullptr;
    CXmlDocument* document = nullptr;
    CGunMessage* created = nullptr;
    if (size == 0 || data == nullptr || data[size - 1] != 0)
        return E_INVALIDARG;
    HRESULT result = GunUTF8ToWide(data, (int)size, &wide);
    if (result >= 0)
    {
        const size_t converted = wcslen(wide) + 1;
        if (converted < size)
            memset(wide + converted, 0, (size - converted) * sizeof(wchar_t));
        result = GunXMLParse(wide, (int)size, true, &document, nullptr, nullptr);
        if (result >= 0)
        {
            wide = nullptr;
            result = document->GetName(nullptr, &name);
            if (result >= 0)
            {
                const unsigned long type = GunMessageCodeFromName(name);
                if (type == 0)
                {
                    result = GUN_E_MISSINGOBJECT;
                }
                else
                {
                    created = GunCreateMessage(type, document);
                    if (created == nullptr)
                    {
                        result = E_OUTOFMEMORY;
                    }
                    else
                    {
                        document = nullptr;
                        result = created->Parse();
                        if (result >= 0)
                        {
                            *message = created;
                            created = nullptr;
                        }
                    }
                }
            }
        }
    }
    if (wide != nullptr)
        GunFree(wide);
    if (document != nullptr)
        GunXMLRelease(document);
    if (created != nullptr)
        delete created;
    return result;
}

// Retail: 0x10008de0
HRESULT __stdcall GunSerializeMessage(CGunMessage* message, char** bytes, unsigned long* length)
{
    unsigned long size = 500;
    for (;;)
    {
        char* const buffer = static_cast<char*>(GunAlloc(size));
        if (buffer == nullptr)
            return E_OUTOFMEMORY;
        unsigned long written = 0;
        const HRESULT result = message->GetBytes(buffer, size, &written);
        if (result == GUN_E_BUFFERTOOSMALL)
        {
            GunFree(buffer);
            size += size;
            continue;
        }
        if (result < 0)
        {
            GunFree(buffer);
            return result;
        }
        *bytes = buffer;
        *length = written;
        return result;
    }
}
