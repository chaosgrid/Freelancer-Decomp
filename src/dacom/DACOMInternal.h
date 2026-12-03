// Declarations shared by the dacom.dll source files: the string copy helpers, the private
// IProfileParser2 interface and the built-in profile parser factory.
//
// The component manager is in dacom.cpp, the INI parser in dacom_iniparser.cpp and the g_RegExp
// component in dacom_regexp.cpp.

#pragma once

#include "DACOM/DACOM.h"

#include <cstring>
#include <new>

namespace
{
    // Retail copies every INI / registry string with operator new(strlen + 1) and a byte loop,
    // and frees it with operator delete (FUN_065b5ec2). A null source stays null.
    char* DuplicateString(const char* source)
    {
        if (source == nullptr)
            return nullptr;
        const size_t bytes = std::strlen(source) + 1;
        char* copy = new char[bytes];
        std::memcpy(copy, source, bytes);
        return copy;
    }

    void FreeString(char* text)
    {
        delete[] text;
    }

    struct IProfileParser2;

    // The visitor IProfileParser2::EnumerateSections / EnumerateKeys call: vtable slot 0,
    // stdcall (visitor, face, name, value, context); a zero return stops the walk.
    struct IProfileParserVisitor
    {
        virtual int DACOM_API Visit(IProfileParser2* parser, const char* name, const char* value,
                                    void* context) = 0;
    };

    // "1.11_IProfileParser2", vtable 065b7118 on the parser object (+4). Private to dacom.dll:
    // SetINIConfig (flag 2) is its only retail user. The slots it shares with IProfileParser
    // carry the same names so one override serves both faces.
    struct IProfileParser2 : IDAComponent
    {
        virtual Genresult DACOM_API LoadFile(const char* path, unsigned int flags) = 0; // +0x0C
        virtual Genresult DACOM_API LoadFromMemory(const char* buffer, unsigned int size) = 0;      // +0x10 065b45a0
        virtual void* DACOM_API OpenSection(const char* name, unsigned int flags) = 0;              // +0x14 065b49a0
        virtual int DACOM_API CloseSection(void* handle) = 0;                                       // +0x18 065b49b0
        virtual int DACOM_API ReadLine(void* handle, int index, char* buffer,
                                       unsigned int bufferSize) = 0;                                // +0x1C 065b49c0
        virtual int DACOM_API GetString(void* handle, const char* key, char* buffer,
                                        unsigned int bufferSize) = 0;                               // +0x20 065b49d0
        virtual int DACOM_API EnumerateSections(IProfileParserVisitor* visitor, void* context) = 0; // +0x24 065b45c0
        virtual int DACOM_API EnumerateKeys(IProfileParserVisitor* visitor, void* handle,
                                            void* context) = 0;                                     // +0x28 065b4620
    };
}

// Factories "ProfileParser" (FUN_065b46d0, vtable 065b7108) and "ProfileParser2"
// (FUN_065b46a0, vtable 065b70f8): 0xC bytes {vtable, RefCount, Name}, identical slots.
class CProfileParserFactory final : public IComponentFactory
{
public:
    explicit CProfileParserFactory(const char* nameIn) : m_RefCount(1), m_Name(nameIn) {}

    // Retail LAB_065b4700.
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override
    {
        *out = nullptr;
        if (std::strcmp(iid, Iids::g_ComponentFactory) != 0)
            return GR_INTERFACE_UNSUPPORTED;
        *out = static_cast<IComponentFactory*>(this);
        AddRef();
        return GR_OK;
    }

    // Retail LAB_065b4740.
    unsigned long DACOM_API AddRef() override { return ++m_RefCount; }

    // Retail FUN_065b5c90.
    unsigned long DACOM_API Release() override
    {
        if (m_RefCount > 0)
            --m_RefCount;
        if (m_RefCount != 0)
            return m_RefCount;
        m_RefCount = 1;
        delete this;
        return 0;
    }

    // Retail FUN_065b4750. The descriptor is the 0x14-byte aggregate form: +4 the factory
    // name, +8 the controlling outer unknown, +0xC the inner-unknown output.
    Genresult DACOM_API CreateInstance(Aggdesc* desc, void** instance) override;

private:
    unsigned long m_RefCount; // +4
    const char* m_Name;       // +8
};

// Retail FUN_065b5c40 (dacom_regexp.cpp), called from DllMain: registers the g_RegExp factory.
void RegisterRegExpComponent();
