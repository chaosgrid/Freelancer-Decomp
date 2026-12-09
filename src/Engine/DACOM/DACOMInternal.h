// Declarations shared by the dacom.dll source files: the string copy helpers, the private
// IProfileParser2 interface and the built-in profile parser factory.
//
// The component manager is in DACOM.cpp, the INI parser in INIParser.cpp and the g_RegExp
// component in RegExp.cpp.

#pragma once

#include "DACOM/DACOM.h"

#include <cstring>
#include <new>

namespace
{
    // Every INI and registry string is copied with new[strlen + 1] and freed with FreeString.
    // A null source stays null.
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

    // The visitor IProfileParser2::EnumerateSections / EnumerateKeys call with (face, name,
    // value, context); a zero return stops the walk.
    struct IProfileParserVisitor
    {
        virtual int DACOM_API Visit(IProfileParser2* parser, const char* name, const char* value,
                                    void* context) = 0;
    };

    // "1.11_IProfileParser2", the parser's second face. Private to dacom.dll: SetINIConfig
    // (flag 2) is its only user. The methods it shares with IProfileParser carry the same names
    // so one override serves both faces.
    struct IProfileParser2 : IDAComponent
    {
        virtual Genresult DACOM_API LoadFile(const char* path, unsigned int flags) = 0;
        virtual Genresult DACOM_API LoadFromMemory(const char* buffer, unsigned int size) = 0;
        virtual void* DACOM_API OpenSection(const char* name, unsigned int flags) = 0;
        virtual int DACOM_API CloseSection(void* handle) = 0;
        virtual int DACOM_API ReadLine(void* handle, int index, char* buffer,
                                       unsigned int bufferSize) = 0;
        virtual int DACOM_API GetString(void* handle, const char* key, char* buffer,
                                        unsigned int bufferSize) = 0;
        virtual int DACOM_API EnumerateSections(IProfileParserVisitor* visitor, void* context) = 0;
        virtual int DACOM_API EnumerateKeys(IProfileParserVisitor* visitor, void* handle,
                                            void* context) = 0;
    };
}

// The factory of the built-in parser, registered as "ProfileParser" and as "ProfileParser2";
// both behave the same.
class CProfileParserFactory final : public IComponentFactory
{
public:
    explicit CProfileParserFactory(const char* nameIn) : m_RefCount(1), m_Name(nameIn) {}

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override
    {
        *out = nullptr;
        if (std::strcmp(iid, Iids::g_ComponentFactory) != 0)
            return GR_INTERFACE_UNSUPPORTED;
        *out = static_cast<IComponentFactory*>(this);
        AddRef();
        return GR_OK;
    }

    unsigned long DACOM_API AddRef() override { return ++m_RefCount; }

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

    // The descriptor is an AggregatedComponentDesc: the factory name, the controlling outer
    // unknown and the inner-unknown output.
    Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) override;

private:
    unsigned long m_RefCount;
    const char* m_Name;
};

// Called from DllMain: registers the g_RegExp factory (RegExp.cpp).
void RegisterRegExpComponent();
