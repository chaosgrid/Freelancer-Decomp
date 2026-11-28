// Declarations shared by the dacom.dll source files: the string copy helpers, the private
// IProfileParser2 interface and the built-in profile parser factory.
//
// The component manager is in dacom.cpp, the INI parser in dacom_iniparser.cpp and the RegExp
// component in dacom_regexp.cpp.

#pragma once

#include "dacom.h"

#include <cstring>
#include <new>

namespace
{
    // Retail copies every INI / registry string with operator new(strlen + 1) and a byte loop,
    // and frees it with operator delete (FUN_065b5ec2). A null source stays null.
    char* DuplicateString(const char* Source)
    {
        if (Source == nullptr)
            return nullptr;
        const size_t Bytes = std::strlen(Source) + 1;
        char* Copy = new char[Bytes];
        std::memcpy(Copy, Source, Bytes);
        return Copy;
    }

    void FreeString(char* Text)
    {
        delete[] Text;
    }

    struct IProfileParser2;

    // The visitor IProfileParser2::EnumerateSections / EnumerateKeys call: vtable slot 0,
    // stdcall (visitor, face, name, value, context); a zero return stops the walk.
    struct IProfileParserVisitor
    {
        virtual int DACOM_API Visit(IProfileParser2* Parser, const char* Name, const char* Value,
                                    void* Context) = 0;
    };

    // "1.11_IProfileParser2", vtable 065b7118 on the parser object (+4). Private to dacom.dll:
    // SetINIConfig (flag 2) is its only retail user. The slots it shares with IProfileParser
    // carry the same names so one override serves both faces.
    struct IProfileParser2 : IDAComponent
    {
        virtual GENRESULT DACOM_API LoadFile(const char* Path, unsigned int Flags) = 0; // +0x0C
        virtual GENRESULT DACOM_API LoadFromMemory(const char* Buffer, unsigned int Size) = 0;      // +0x10 065b45a0
        virtual void* DACOM_API OpenSection(const char* Name, unsigned int Flags) = 0;              // +0x14 065b49a0
        virtual int DACOM_API CloseSection(void* Handle) = 0;                                       // +0x18 065b49b0
        virtual int DACOM_API ReadLine(void* Handle, int Index, char* Buffer,
                                       unsigned int BufferSize) = 0;                                // +0x1C 065b49c0
        virtual int DACOM_API GetString(void* Handle, const char* Key, char* Buffer,
                                        unsigned int BufferSize) = 0;                               // +0x20 065b49d0
        virtual int DACOM_API EnumerateSections(IProfileParserVisitor* Visitor, void* Context) = 0; // +0x24 065b45c0
        virtual int DACOM_API EnumerateKeys(IProfileParserVisitor* Visitor, void* Handle,
                                            void* Context) = 0;                                     // +0x28 065b4620
    };
}

// Factories "ProfileParser" (FUN_065b46d0, vtable 065b7108) and "ProfileParser2"
// (FUN_065b46a0, vtable 065b70f8): 0xC bytes {vtable, RefCount, Name}, identical slots.
class FProfileParserFactory final : public IComponentFactory
{
public:
    explicit FProfileParserFactory(const char* NameIn) : RefCount(1), Name(NameIn) {}

    // Retail LAB_065b4700.
    GENRESULT DACOM_API QueryInterface(const char* Iid, void** Out) override
    {
        *Out = nullptr;
        if (std::strcmp(Iid, Iids::ComponentFactory) != 0)
            return GR_INTERFACE_UNSUPPORTED;
        *Out = static_cast<IComponentFactory*>(this);
        AddRef();
        return GR_OK;
    }

    // Retail LAB_065b4740.
    unsigned long DACOM_API AddRef() override { return ++RefCount; }

    // Retail FUN_065b5c90.
    unsigned long DACOM_API Release() override
    {
        if (RefCount > 0)
            --RefCount;
        if (RefCount != 0)
            return RefCount;
        RefCount = 1;
        delete this;
        return 0;
    }

    // Retail FUN_065b4750. The descriptor is the 0x14-byte aggregate form: +4 the factory
    // name, +8 the controlling outer unknown, +0xC the inner-unknown output.
    GENRESULT DACOM_API CreateInstance(AGGDESC* Desc, void** Instance) override;

private:
    unsigned long RefCount; // +4
    const char* Name;       // +8
};

// Retail FUN_065b5c40 (dacom_regexp.cpp), called from DllMain: registers the RegExp factory.
void RegisterRegExpComponent();
