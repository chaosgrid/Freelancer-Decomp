// Received text to message objects, message objects to text.
//
// The original's factory is one switch over 174 type codes, each case allocating its class and
// calling the class's constructor with the document. The port builds its eight classes the same
// way and every other code of that switch as a generic message from GGunMessageClasses, so the
// reader receives an object of the right type code for every element the original accepts.
//
// Retail: gundll.dll, 0x10008de0, 0x10008e60, factory 0x10008f80, name lookup 0x1001b110.

#include "GunMessageFactory.h"

#include "GunMemory.h"
#include "GunMessages.h"
#include "GunText.h"
#include "GunXmlParser.h"
#include "gun_protocol.h"

#include <string.h>
#include <wchar.h>

// 0x1001b110
unsigned long __stdcall GunMessageCodeFromName(const char* Name)
{
    for (const FGunMessageName& Entry : GGunMessageNames)
    {
        if (GunStrICmp(Name, Entry.Element) == 0)
            return Entry.Type;
    }
    return 0;
}

// 0x10008f80
CGunMessage* __stdcall GunCreateMessage(unsigned long Type, CXmlDocument* Document)
{
    switch (Type)
    {
    case GunType_Connect:
        return new (std::nothrow) CGunConnectMsg(Document);
    case GunType_ConInfo:
        return new (std::nothrow) CGunConInfoMsg(Document);
    case GunType_ConnectRes:
        return new (std::nothrow) CGunConnectResMsg(Document);
    case GunType_ConInfoRes:
        return new (std::nothrow) CGunConInfoResMsg(Document);
    case GunType_HostData:
        return new (std::nothrow) CGunHostDataMsg(Document);
    case GunType_HostDataRes:
        return new (std::nothrow) CGunHostDataResMsg(Document);
    case GunType_Page:
        return new (std::nothrow) CGunPageMsg(Document);
    case GunType_PageRes:
        return new (std::nothrow) CGunPageResMsg(Document);
    default:
        break;
    }
    // The other 166 cases of the original: classes not rebuilt (GunMessages.h).
    const FGunMessageClass* const Class = GunFindMessageClass(Type);
    if (Class == nullptr || Class->Size == 0)
        return nullptr;
    switch (Class->Base)
    {
    case GunBase_None:
        return new (std::nothrow) CGunGenericEventMsg(Type, Document);
    case GunBase_Cx:
        return new (std::nothrow) CGunGenericCxMsg(Type, Document);
    default:
        return new (std::nothrow) CGunGenericCxHrMsg(Type, Document);
    }
}

// 0x10008e60. The text is converted into Size characters and parsed as Size characters long
// (0x10008eb8). When the converted text is shorter - a NUL byte inside the data, or characters of
// several bytes - a value or text running to its end makes the original lexer read the
// uninitialised rest of that block; the port clears the rest first.
HRESULT __stdcall GunParseMessage(const char* Data, unsigned long Size, CGunMessage** Message)
{
    wchar_t* Wide = nullptr;
    char* Name = nullptr;
    CXmlDocument* Document = nullptr;
    CGunMessage* Created = nullptr;
    if (Size == 0 || Data == nullptr || Data[Size - 1] != 0)
        return E_INVALIDARG;
    HRESULT Result = GunUtf8ToWide(Data, static_cast<int>(Size), &Wide);
    if (Result >= 0)
    {
        const size_t Converted = wcslen(Wide) + 1;
        if (Converted < Size)
            memset(Wide + Converted, 0, (Size - Converted) * sizeof(wchar_t));
        Result = GunXmlParse(Wide, static_cast<int>(Size), true, &Document, nullptr, nullptr);
        if (Result >= 0)
        {
            Wide = nullptr;
            Result = Document->GetName(nullptr, &Name);
            if (Result >= 0)
            {
                const unsigned long Type = GunMessageCodeFromName(Name);
                if (Type == 0)
                {
                    Result = GUN_E_MISSINGOBJECT;
                }
                else
                {
                    Created = GunCreateMessage(Type, Document);
                    if (Created == nullptr)
                    {
                        Result = E_OUTOFMEMORY;
                    }
                    else
                    {
                        Document = nullptr;
                        Result = Created->Parse();
                        if (Result >= 0)
                        {
                            *Message = Created;
                            Created = nullptr;
                        }
                    }
                }
            }
        }
    }
    if (Wide != nullptr)
        GunFree(Wide);
    if (Document != nullptr)
        GunXmlRelease(Document);
    if (Created != nullptr)
        delete Created;
    return Result;
}

// 0x10008de0
HRESULT __stdcall GunSerializeMessage(CGunMessage* Message, char** Bytes, unsigned long* Length)
{
    unsigned long Size = 500;
    for (;;)
    {
        char* const Buffer = static_cast<char*>(GunAlloc(Size));
        if (Buffer == nullptr)
            return E_OUTOFMEMORY;
        unsigned long Written = 0;
        const HRESULT Result = Message->GetBytes(Buffer, Size, &Written);
        if (Result == GUN_E_BUFFERTOOSMALL)
        {
            GunFree(Buffer);
            Size += Size;
            continue;
        }
        if (Result < 0)
        {
            GunFree(Buffer);
            return Result;
        }
        *Bytes = Buffer;
        *Length = Written;
        return Result;
    }
}
