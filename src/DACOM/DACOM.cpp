// The DACOM root module: the component manager (COManager), the DACOM.INI driven library loader
// and the default FDUMP diagnostic handler.
//
// The built-in INI parser is in INIParser.cpp and the g_RegExp component in RegExp.cpp.
// DllMain installs FDUMP and registers the g_RegExp factory; the manager is constructed on the
// first DACOM_Acquire. The file also holds the other exports: the CRC-32 helpers of DACOM_CRC
// (DACOM's own table), stricmp and string comparison, and the DLL version queries. The public ABI
// (ICOManager, IProfileParser, IRegExp) is src/include/DACOM/DACOM.h; docs/re/dacom.md describes the
// contracts.
//
// Retail: dacom.dll, Src\DACOM\Dacom.cpp.

#include "DACOMInternal.h"
#include "LuaProfile/LuaProfile.h"
#include "Port/MsvcrtCompat.h"

#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <list>
#include <map>
#include <new>

#pragma comment(lib, "version.lib")
#pragma comment(lib, "user32.lib")

// Exported data (dacom.def "FDUMP DATA"), zero until DllMain installs DefaultDump. Defined
// ahead of every use so this module reaches it directly rather than through the dllimport
// declaration DACOM.h gives every other module.
extern "C" void(__cdecl* g_Fdump)(int flags, const char* fmt, ...) = nullptr;

namespace
{
    // Retail dacom.dll DAT_065b8530 (not IEEE 0xEDB88320). VMeshRef+4 / material CRCs
    // are exporter hashes of this table; IEEE GetCRC32 misses every on-disk key.
    static const unsigned int g_CRC32Table[256] = {
        0x00000000u, 0x09073096u, 0x120E612Cu, 0x1B0951BAu, 0xFF6DC419, 0xF66AF48F, 0xED63A535, 0xE46495A3,
        0xFEDB8832, 0xF7DCB8A4, 0xECD5E91E, 0xE5D2D988, 0x01B64C2Bu, 0x08B17CBDu, 0x13B82D07u, 0x1ABF1D91u,
        0xFDB71064, 0xF4B020F2, 0xEFB97148, 0xE6BE41DE, 0x02DAD47Du, 0x0BDDE4EBu, 0x10D4B551u, 0x19D385C7u,
        0x036C9856u, 0x0A6BA8C0u, 0x1162F97Au, 0x1865C9ECu, 0xFC015C4F, 0xF5066CD9, 0xEE0F3D63, 0xE7080DF5,
        0xFB6E20C8, 0xF269105E, 0xE96041E4, 0xE0677172, 0x0403E4D1u, 0x0D04D447u, 0x160D85FDu, 0x1F0AB56Bu,
        0x05B5A8FAu, 0x0CB2986Cu, 0x17BBC9D6u, 0x1EBCF940u, 0xFAD86CE3, 0xF3DF5C75, 0xE8D60DCF, 0xE1D13D59,
        0x06D930ACu, 0x0FDE003Au, 0x14D75180u, 0x1DD06116u, 0xF9B4F4B5, 0xF0B3C423, 0xEBBA9599, 0xE2BDA50F,
        0xF802B89E, 0xF1058808, 0xEA0CD9B2, 0xE30BE924, 0x076F7C87u, 0x0E684C11u, 0x15611DABu, 0x1C662D3Du,
        0xF6DC4190, 0xFFDB7106, 0xE4D220BC, 0xEDD5102A, 0x09B18589u, 0x00B6B51Fu, 0x1BBFE4A5u, 0x12B8D433u,
        0x0807C9A2u, 0x0100F934u, 0x1A09A88Eu, 0x130E9818u, 0xF76A0DBB, 0xFE6D3D2D, 0xE5646C97, 0xEC635C01,
        0x0B6B51F4u, 0x026C6162u, 0x196530D8u, 0x1062004Eu, 0xF40695ED, 0xFD01A57B, 0xE608F4C1, 0xEF0FC457,
        0xF5B0D9C6, 0xFCB7E950, 0xE7BEB8EA, 0xEEB9887C, 0x0ADD1DDFu, 0x03DA2D49u, 0x18D37CF3u, 0x11D44C65u,
        0x0DB26158u, 0x04B551CEu, 0x1FBC0074u, 0x16BB30E2u, 0xF2DFA541, 0xFBD895D7, 0xE0D1C46D, 0xE9D6F4FB,
        0xF369E96A, 0xFA6ED9FC, 0xE1678846, 0xE860B8D0, 0x0C042D73u, 0x05031DE5u, 0x1E0A4C5Fu, 0x170D7CC9u,
        0xF005713C, 0xF90241AA, 0xE20B1010, 0xEB0C2086, 0x0F68B525u, 0x066F85B3u, 0x1D66D409u, 0x1461E49Fu,
        0x0EDEF90Eu, 0x07D9C998u, 0x1CD09822u, 0x15D7A8B4u, 0xF1B33D17, 0xF8B40D81, 0xE3BD5C3B, 0xEABA6CAD,
        0xEDB88320, 0xE4BFB3B6, 0xFFB6E20C, 0xF6B1D29A, 0x12D54739u, 0x1BD277AFu, 0x00DB2615u, 0x09DC1683u,
        0x13630B12u, 0x1A643B84u, 0x016D6A3Eu, 0x086A5AA8u, 0xEC0ECF0B, 0xE509FF9D, 0xFE00AE27, 0xF7079EB1,
        0x100F9344u, 0x1908A3D2u, 0x0201F268u, 0x0B06C2FEu, 0xEF62575D, 0xE66567CB, 0xFD6C3671, 0xF46B06E7,
        0xEED41B76, 0xE7D32BE0, 0xFCDA7A5A, 0xF5DD4ACC, 0x11B9DF6Fu, 0x18BEEFF9u, 0x03B7BE43u, 0x0AB08ED5u,
        0x16D6A3E8u, 0x1FD1937Eu, 0x04D8C2C4u, 0x0DDFF252u, 0xE9BB67F1, 0xE0BC5767, 0xFBB506DD, 0xF2B2364B,
        0xE80D2BDA, 0xE10A1B4C, 0xFA034AF6, 0xF3047A60, 0x1760EFC3u, 0x1E67DF55u, 0x056E8EEFu, 0x0C69BE79u,
        0xEB61B38C, 0xE266831A, 0xF96FD2A0, 0xF068E236, 0x140C7795u, 0x1D0B4703u, 0x060216B9u, 0x0F05262Fu,
        0x15BA3BBEu, 0x1CBD0B28u, 0x07B45A92u, 0x0EB36A04u, 0xEAD7FFA7, 0xE3D0CF31, 0xF8D99E8B, 0xF1DEAE1D,
        0x1B64C2B0u, 0x1263F226u, 0x096AA39Cu, 0x006D930Au, 0xE40906A9, 0xED0E363F, 0xF6076785, 0xFF005713,
        0xE5BF4A82, 0xECB87A14, 0xF7B12BAE, 0xFEB61B38, 0x1AD28E9Bu, 0x13D5BE0Du, 0x08DCEFB7u, 0x01DBDF21u,
        0xE6D3D2D4, 0xEFD4E242, 0xF4DDB3F8, 0xFDDA836E, 0x19BE16CDu, 0x10B9265Bu, 0x0BB077E1u, 0x02B74777u,
        0x18085AE6u, 0x110F6A70u, 0x0A063BCAu, 0x03010B5Cu, 0xE7659EFF, 0xEE62AE69, 0xF56BFFD3, 0xFC6CCF45,
        0xE00AE278, 0xE90DD2EE, 0xF2048354, 0xFB03B3C2, 0x1F672661u, 0x166016F7u, 0x0D69474Du, 0x046E77DBu,
        0x1ED16A4Au, 0x17D65ADCu, 0x0CDF0B66u, 0x05D83BF0u, 0xE1BCAE53, 0xE8BB9EC5, 0xF3B2CF7F, 0xFAB5FFE9,
        0x1DBDF21Cu, 0x14BAC28Au, 0x0FB39330u, 0x06B4A3A6u, 0xE2D03605, 0xEBD70693, 0xF0DE5729, 0xF9D967BF,
        0xE3667A2E, 0xEA614AB8, 0xF1681B02, 0xF86F2B94, 0x1C0BBE37u, 0x150C8EA1u, 0x0E05DF1Bu, 0x0702EF8Du,
    };

    // Signed bytes index the preceding CRC-table bytes as well as the ASCII fold table.
    unsigned int FoldCRCChar(char ch)
    {
        const int index = (int)((signed char)ch);
        if (index < 0)
        {
            const unsigned int offset = 0x400 + (unsigned int)index; // 0x380..0x3FF
            return (g_CRC32Table[offset >> 2] >> ((offset & 3) * 8u)) & 0xFF;
        }
        if (index >= 'A' && index <= 'Z')
            return (unsigned int)(index + ('a' - 'A'));
        return (unsigned int)index;
    }

    // One CRC step (as in FUN_065b60f0): crc = table[fold(ch) ^ (crc & 0xff)] ^ (crc >> 8).
    unsigned int StepCRC(unsigned int crc, char ch)
    {
        const unsigned int index = FoldCRCChar(ch) ^ (crc & 0xFF);
        return g_CRC32Table[index] ^ (crc >> 8);
    }

    // Retail DAT_065b8428, the fold table of the exported stricmp (unsigned index, ASCII only).
    unsigned char FoldStricmpChar(unsigned char ch)
    {
        if (ch >= 'A' && ch <= 'Z')
            return (unsigned char)(ch + ('a' - 'A'));
        return ch;
    }

    // ---------------------------------------------------------------------------------------
    // FDUMP helpers


    const char g_DacomSourceFile[] = "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\DACOM\\Dacom.cpp";
    const char g_ErrorFormat[] = "%s(%d) : ERROR:General:%s";
    const char g_WarningFormat[] = "%s(%d) : WARNING:General:%s";
    const char g_NoticeFormat[] = "%s(%d) : NOTICE:General:%s";

    // Retail FUN_065b27e0: _vsnprintf into the caller's 0x2000-byte buffer, returns the buffer.
    char* FormatDumpText(char* buffer, const char* format, ...)
    {
        va_list args;
        va_start(args, format);
        _vsnprintf(buffer, 0x2000, format, args);
        va_end(args);
        return buffer;
    }

    // Retail DAT_065b8a30: set when the user answers Ignore to a warning dialog.
    bool g_IgnoreWarnings = false;

    // Retail LAB_065b30e0, installed into FDUMP by DllMain. Retail returns int (0, or 1 after
    // Retry); the port's FDUMP pointer type (DACOM.h) returns void, so the value is dropped.
    void __cdecl DefaultDump(int flags, const char* format, ...)
    {
        char text[0x1000];
        va_list args;
        va_start(args, format);
        vsprintf(text, format, args);
        va_end(args);
        OutputDebugStringA(text);

        // SHL ESI,0x1c; SAR ESI,0x1c -- the low nibble, sign-extended.
        const int severity = (int)((unsigned int)flags << 28) >> 28;
        if ((unsigned int)severity < 3)
            OutputDebugStringA("\n");

        if (!(severity == 0 || severity == 1 || (!g_IgnoreWarnings && severity == 2)))
            return;

        const int answer = MessageBoxA(nullptr, text, "DACOM::STANDARD_DUMP", MB_ABORTRETRYIGNORE | MB_ICONERROR | MB_TOPMOST);
        if (answer == IDABORT)
        {
            PostQuitMessage(-1);
            abort();
        }
        if (answer == IDRETRY)
        {
            __debugbreak();
            return;
        }
        if (answer == IDIGNORE && severity == 2)
            g_IgnoreWarnings = true;
    }

    // ---------------------------------------------------------------------------------------
    // COManager

    // Retail registry link, payload of a 0x18-byte list node: {+8 factory, +0xC name,
    // +0x10 priority, +0x14 name of the library that registered it}.
    struct FactoryLink
    {
        IComponentFactory* m_Factory;
        char* m_Name;
        unsigned long m_Priority;
        char* m_LibraryName;

        // Retail FUN_065b2490 (the destructor; also FUN_065b4320 and the inline copy in
        // FUN_065b3dc0). Called before the list node is erased.
        void Destroy()
        {
            if (m_Factory != nullptr)
            {
                m_Factory->Release();
                m_Factory = nullptr;
            }
            m_Priority = 0;
            FreeString(m_Name);
            m_Name = nullptr;
            FreeString(m_LibraryName);
            m_LibraryName = nullptr;
        }
    };

    // Retail library record (0x10-byte list node): {+8 HMODULE, +0xC name without extension}.
    struct FLibraryRecord
    {
        HMODULE module;
        char* name;
    };

    typedef std::list<FactoryLink> FactoryLinkList;
    // Retail std::map keyed by DACOM_CRC::GetCRC32(name), ascending (COManager +0x08).
    typedef std::map<unsigned long, FactoryLinkList> ComponentRegistry;

    class CFCOManager final : public ICOManager
    {
    public:
        CFCOManager();

        CFCOManager(const CFCOManager&) = delete;
        CFCOManager& operator=(const CFCOManager&) = delete;

        // Retail LAB_065b2090: ICOManager here, every other IID through the aggregated
        // parser's inner unknown.
        Genresult DACOM_API QueryInterface(const char* iid, void** out) override
        {
            *out = nullptr;
            if (std::strcmp(iid, Iids::g_COManager) == 0)
            {
                AddRef();
                *out = static_cast<ICOManager*>(this);
                return GR_OK;
            }
            if (m_ParserInner != nullptr)
                return m_ParserInner->QueryInterface(iid, out);
            return GR_INTERFACE_UNSUPPORTED;
        }

        // Retail LAB_065b20f0 (both slots).
        unsigned long DACOM_API AddRef() override { return 1; }
        unsigned long DACOM_API Release() override { return 1; }

        Genresult DACOM_API CreateInstance(Aggdesc* desc, void** instance) override;
        Genresult DACOM_API RegisterComponent(IDAComponent* factory, const char* name, void* priority) override;
        Genresult DACOM_API UnregisterComponent(IDAComponent* factory, const char* name) override;
        Genresult DACOM_API EnumerateComponents(const char* name, ComponentEnumCallback callback,
                                                void* context) override;
        Genresult DACOM_API AddLibrary(const char* dllName) override;
        Genresult DACOM_API RemoveLibrary(const char* dllName) override;
        Genresult DACOM_API Shutdown() override;
        Genresult DACOM_API SetINIConfig(const char* iniFile, unsigned int flags) override;

        // Retail FUN_065b3210, registered with _onexit by DACOM_Acquire.
        void TearDown();

    private:
        bool LoadConfiguration();
        bool LoadLibraries();
        bool UnregisterLibraryComponents(const char* libraryName);

        bool m_Initialized;                   // +0x04
        ComponentRegistry m_Registry;         // +0x08
        std::list<FLibraryRecord> m_Libraries; // +0x20 (count +0x24)
        IProfileParser* m_Parser;              // +0x28
        IDAComponent* m_ParserInner;           // +0x2c
        char m_CurrentLibrary[0x104];          // +0x30
        char* m_DllPath;                       // +0x134
    };

    // Retail FUN_065b1f80.
    CFCOManager::CFCOManager()
        : m_Initialized(false)
        , m_Parser(nullptr)
        , m_ParserInner(nullptr)
        , m_DllPath(nullptr)
    {
        m_CurrentLibrary[0] = '\0';

        IComponentFactory* factory = new (std::nothrow) CProfileParserFactory("ProfileParser");
        RegisterComponent(factory, "ProfileParser", reinterpret_cast<void*>((uintptr_t)0x80000000));
        factory->Release();

        factory = new (std::nothrow) CProfileParserFactory("ProfileParser2");
        RegisterComponent(factory, "ProfileParser2", reinterpret_cast<void*>((uintptr_t)0x80000000));

        // {0x14, "ProfileParser2", outer = this, &this+0x2c, 0}: the parser is aggregated, its
        // IProfileParser* lands in +0x28 and its inner unknown in +0x2c.
        Faggdesc14 desc = {};
        desc.size = sizeof(Faggdesc14);
        desc.nameAt4 = "ProfileParser2";
        desc.outerUnknown = static_cast<ICOManager*>(this);
        desc.innerUnknown = &m_ParserInner;
        factory->CreateInstance(reinterpret_cast<Aggdesc*>(&desc), reinterpret_cast<void**>(&m_Parser));
        factory->Release();
    }

    // Retail FUN_065b2100. The lookup name is desc+4; none, or exactly "COManager"
    // (case-sensitive), answers with the manager itself.
    Genresult DACOM_API CFCOManager::CreateInstance(Aggdesc* desc, void** instance)
    {
        *instance = nullptr;
        if (desc == nullptr || desc->interfaceName == nullptr || std::strcmp(desc->interfaceName, "COManager") == 0)
        {
            *instance = static_cast<ICOManager*>(this);
            AddRef();
            return GR_OK;
        }

        ComponentRegistry::iterator bucket = m_Registry.find(DACOM_CRC::GetCRC32(desc->interfaceName));
        if (bucket == m_Registry.end())
            return GR_INTERFACE_UNSUPPORTED;
        FactoryLinkList& links = bucket->second;
        if (links.empty())
            return GR_INTERFACE_UNSUPPORTED;

        Genresult result = GR_INTERFACE_UNSUPPORTED;
        for (FactoryLinkList::iterator it = links.begin(); it != links.end(); ++it)
        {
            result = it->m_Factory->CreateInstance(desc, instance);
            if (result == GR_OK)
                return GR_OK;
        }
        return result;
    }

    // Retail FUN_065b21e0. The link goes in front of the first one whose priority is <= the
    // new one (unsigned compare), so among equal priorities the most recent
    // registration wins.
    Genresult DACOM_API CFCOManager::RegisterComponent(IDAComponent* factory, const char* name, void* priority)
    {
        if (factory == nullptr || name == nullptr)
            return GR_INVALID_PARMS;

        FactoryLinkList& links = m_Registry[DACOM_CRC::GetCRC32(name)];
        const unsigned long newPriority = (unsigned long)((uintptr_t)priority);
        FactoryLinkList::iterator position = links.begin();
        while (position != links.end() && newPriority < position->m_Priority)
            ++position;

        FactoryLink link;
        link.m_Factory = static_cast<IComponentFactory*>(factory);
        link.m_Name = DuplicateString(name);
        link.m_Priority = newPriority;
        link.m_LibraryName = DuplicateString(m_CurrentLibrary);
        factory->AddRef();
        links.insert(position, link);
        return GR_OK;
    }

    // Retail LAB_065b23a0. Without a name every bucket is searched. The first link holding
    // the factory is destroyed (factory released), an emptied bucket erased.
    Genresult DACOM_API CFCOManager::UnregisterComponent(IDAComponent* factory, const char* name)
    {
        ComponentRegistry::iterator first = m_Registry.begin();
        ComponentRegistry::iterator last = m_Registry.end();
        if (name != nullptr)
        {
            first = m_Registry.find(DACOM_CRC::GetCRC32(name));
            if (first == m_Registry.end())
                return GR_INVALID_PARMS;
            last = first;
            ++last;
        }

        for (ComponentRegistry::iterator bucket = first; bucket != last; ++bucket)
        {
            FactoryLinkList& links = bucket->second;
            for (FactoryLinkList::iterator it = links.begin(); it != links.end(); ++it)
            {
                if (static_cast<IDAComponent*>(it->m_Factory) != factory)
                    continue;
                it->Destroy();
                links.erase(it);
                if (links.empty())
                    m_Registry.erase(bucket);
                return GR_OK;
            }
        }
        return GR_INVALID_PARMS;
    }

    // Retail LAB_065b24e0: Callback(factory, name, priority, Context) for every link (of one
    // bucket when a name is given); a zero return stops the walk. Always 0 unless Callback is
    // null.
    Genresult DACOM_API CFCOManager::EnumerateComponents(const char* name, ComponentEnumCallback callback,
                                                        void* context)
    {
        if (callback == nullptr)
            return GR_INVALID_PARMS;

        ComponentRegistry::iterator first = m_Registry.begin();
        ComponentRegistry::iterator last = m_Registry.end();
        if (name != nullptr)
        {
            first = m_Registry.find(DACOM_CRC::GetCRC32(name));
            if (first == m_Registry.end())
                return GR_OK;
            last = first;
            ++last;
        }

        for (ComponentRegistry::iterator bucket = first; bucket != last; ++bucket)
        {
            FactoryLinkList& links = bucket->second;
            for (FactoryLinkList::iterator it = links.begin(); it != links.end(); ++it)
            {
                if (callback(reinterpret_cast<IDAComponent*>(it->m_Factory), it->m_Name,
                             reinterpret_cast<void*>((uintptr_t)(it->m_Priority)), context) == 0)
                    return GR_OK;
            }
        }
        return GR_OK;
    }

    // Retail LAB_065b25b0. SearchPathA over m_DllPath is the only lookup: a name it cannot find
    // is an ERROR dump and -1, there is no fallback directory.
    Genresult DACOM_API CFCOManager::AddLibrary(const char* dllName)
    {
        if (dllName == nullptr)
            return GR_INVALID_PARMS;

        char foundPath[0x104];
        char fileName[0x104];
        char message[0x2000];
        if (SearchPathA(m_DllPath, dllName, nullptr, 0x104, foundPath, nullptr) == 0)
        {
            g_Fdump(FDUMP_ERROR, g_ErrorFormat, g_DacomSourceFile, 0x25a,
                  FormatDumpText(message, "DACOM: AddLibrary: unable to find dll '%s' in path\n", dllName));
            return GR_GENERIC;
        }

        // Components the library registers from its DllMain are tagged with this name.
        _splitpath(foundPath, nullptr, nullptr, fileName, nullptr);
        std::strcpy(m_CurrentLibrary, fileName);

        HMODULE module = LoadLibraryA(foundPath);
        if (module == nullptr)
        {
            g_Fdump(FDUMP_ERROR, g_ErrorFormat, g_DacomSourceFile, 0x264,
                  FormatDumpText(message, "DACOM: AddLibrary: unable to load dll '%s', ignoring...\n", dllName));
            return GR_INVALID_PARMS;
        }

        unsigned int major;
        unsigned int minor;
        unsigned int build;
        DACOM_GetDllVersion(foundPath, &major, &minor, &build);
        g_Fdump(FDUMP_NOTICE, g_NoticeFormat, g_DacomSourceFile, 0x26a,
              FormatDumpText(message, "DACOM: AddLibrary: DLL '%s' [%d.%d.%d]\n", foundPath, major, minor, build));

        FLibraryRecord record;
        record.module = module;
        record.name = DuplicateString(fileName);
        m_Libraries.push_back(record);
        m_CurrentLibrary[0] = '\0';
        return GR_OK;
    }

    // Retail LAB_065b2870.
    Genresult DACOM_API CFCOManager::RemoveLibrary(const char* dllName)
    {
        if (dllName == nullptr)
            return GR_INVALID_PARMS;

        char fileName[0x104];
        _splitpath(dllName, nullptr, nullptr, fileName, nullptr);
        for (std::list<FLibraryRecord>::iterator it = m_Libraries.begin(); it != m_Libraries.end(); ++it)
        {
            if (_stricmp(it->name, fileName) != 0)
                continue;
            UnregisterLibraryComponents(it->name);
            FreeLibrary(it->module);
            FreeString(it->name);
            it->name = nullptr;
            m_Libraries.erase(it);
            return GR_OK;
        }
        return GR_GENERIC;
    }

    // Retail FUN_065b2ff0: every link registered while LibraryName was loading.
    bool CFCOManager::UnregisterLibraryComponents(const char* libraryName)
    {
        ComponentRegistry::iterator bucket = m_Registry.begin();
        while (bucket != m_Registry.end())
        {
            FactoryLinkList& links = bucket->second;
            FactoryLinkList::iterator it = links.begin();
            while (it != links.end())
            {
                if (_stricmp(libraryName, it->m_LibraryName) != 0)
                {
                    ++it;
                    continue;
                }
                it->Destroy();
                it = links.erase(it);
            }
            if (links.empty())
                bucket = m_Registry.erase(bucket);
            else
                ++bucket;
        }
        return true;
    }

    // Retail FUN_065b2940. The parser's inner unknown is released (which deletes the parser)
    // but +0x28 keeps its stale pointer, as retail.
    Genresult DACOM_API CFCOManager::Shutdown()
    {
        if (m_ParserInner != nullptr)
        {
            m_ParserInner->Release();
            m_ParserInner = nullptr;
        }

        while (!m_Registry.empty())
        {
            ComponentRegistry::iterator bucket = m_Registry.begin();
            FactoryLinkList& links = bucket->second;
            while (!links.empty())
            {
                links.front().Destroy();
                links.pop_front();
            }
            m_Registry.erase(bucket);
        }

        while (!m_Libraries.empty())
        {
            FLibraryRecord& record = m_Libraries.front();
            FreeLibrary(record.module);
            FreeString(record.name);
            record.name = nullptr;
            m_Libraries.pop_front();
        }

        FreeString(m_DllPath);
        m_DllPath = nullptr;
        m_Initialized = false;
        return GR_OK;
    }

    // Retail LAB_065b2a30. Flag 2: IniFile is the INI text itself; flag 1: refused by the
    // parser; both: -2. The parser result is returned, LoadConfiguration's is not.
    Genresult DACOM_API CFCOManager::SetINIConfig(const char* iniFile, unsigned int flags)
    {
        unsigned int major;
        unsigned int minor;
        unsigned int build;
        DACOM_GetVersion(&major, &minor, &build);

        Genresult result = GR_INVALID_PARMS;
        if ((flags & 3) == 3)
            return result;

        bool parsed = true;
        if ((flags & 2) != 0)
        {
            IProfileParser2* parser2 = nullptr;
            if (m_Parser->QueryInterface(Iids::g_ProfileParser2, reinterpret_cast<void**>(&parser2)) < 0)
            {
                parsed = false;
            }
            else
            {
                result = parser2->LoadFromMemory(iniFile, (unsigned int)(std::strlen(iniFile)));
                if (parser2 != nullptr)
                    parser2->Release();
            }
        }
        else
        {
            result = m_Parser->LoadFile(iniFile, (flags & 1) != 0 ? 1u : 0u);
        }

        if (parsed && result == GR_OK)
        {
            LoadConfiguration();
            return result;
        }
        g_Fdump(FDUMP_WARNING, g_WarningFormat, g_DacomSourceFile, 0x2e6, "DACOM: SetINIConfig: unable to initialize parser");
        return result;
    }

    // Retail FUN_065b2b20: [DACOM] m_DllPath / IgnoreDACOMEnv, the DACOM environment variable,
    // then [Libraries].
    bool CFCOManager::LoadConfiguration()
    {
        if (m_Initialized)
            return m_Initialized;

        char drive[0x20];
        char basePath[0x104];
        char value[0x400];
        char modulePath[0x104];
        char directory[0x104];
        char message[0x2000];

        bool useEnvironment = true;
        void* section = m_Parser->OpenSection("DACOM", 3);
        if (section != nullptr)
        {
            if (m_Parser->GetString(section, "DllPath", value, 0x400) != 0)
            {
                GetModuleFileNameA(nullptr, modulePath, 0x104);
                _splitpath(modulePath, drive, directory, nullptr, nullptr);
                _makepath(basePath, drive, directory, nullptr, nullptr);

                if (value[0] == '\\' || value[0] == '/' || value[1] == ':')
                {
                    FreeString(m_DllPath);
                    m_DllPath = DuplicateString(value);
                }
                else
                {
                    // Relative to the exe directory: drop its trailing separator, climb one
                    // directory per leading "..\", skip ".\". A value like ".x" never advances
                    // the cursor and loops forever, as retail does.
                    char* tail = basePath + std::strlen(basePath) - 1;
                    if (*tail == '/' || *tail == '\\')
                        *tail = '\0';
                    const char* cursor = value;
                    if (value[0] == '.')
                    {
                        do
                        {
                            if (cursor[1] == '.')
                            {
                                if (tail != basePath)
                                {
                                    for (;;)
                                    {
                                        if (*tail == '/' || *tail == '\\')
                                            break;
                                        --tail;
                                        if (tail == basePath)
                                            break;
                                    }
                                }
                                if (tail == nullptr)
                                {
                                    // Retail keeps this branch although Tail always
                                    // points into BasePath.
                                    g_Fdump(FDUMP_ERROR, g_ErrorFormat, g_DacomSourceFile, 0x328,
                                          "DllPath key in ini file specifies invalid path");
                                    std::strcpy(basePath, "\\");
                                    tail = basePath;
                                    cursor += 3;
                                }
                                else
                                {
                                    *tail = '\0';
                                    cursor += 3;
                                }
                            }
                            else if (cursor[1] == '\\' || cursor[1] == '/')
                            {
                                cursor += 2;
                            }
                        } while (*cursor == '.');
                    }
                    std::strcat(basePath, "\\");
                    std::strcat(basePath, cursor);
                    // Retail does not free the previous m_DllPath here.
                    m_DllPath = DuplicateString(basePath);
                }
            }

            if (m_Parser->GetString(section, "IgnoreDACOMEnv", value, 0x400) != 0)
            {
                if (_strnicmp(value, "true", std::strlen("true")) == 0)
                    useEnvironment = false;
                else if (_strnicmp(value, "false", std::strlen("false")) != 0 && MsvcrtAtoi(value) != 0)
                    useEnvironment = false;
            }
        }

        if (useEnvironment)
        {
            const char* environment = getenv("DACOM");
            if (environment != nullptr)
            {
                FreeString(m_DllPath);
                m_DllPath = DuplicateString(environment);
            }
        }

        g_Fdump(FDUMP_NOTICE, g_NoticeFormat, g_DacomSourceFile, 0x354,
              FormatDumpText(message, "DACOM: initialize: dllpath: '%s'\n", m_DllPath));
        if (!LoadLibraries())
        {
            g_Fdump(FDUMP_WARNING, g_WarningFormat, g_DacomSourceFile, 0x357,
                  "DACOM: initialize: unable to load libraries from [Libraries]");
            return false;
        }
        m_Initialized = true;
        return true;
    }

    // Retail FUN_065b2eb0: one AddLibrary per [Libraries] line (first word of the line).
    bool CFCOManager::LoadLibraries()
    {
        bool loaded = false;
        void* section = m_Parser->OpenSection("Libraries", 3);
        if (section == nullptr)
        {
            g_Fdump(FDUMP_ERROR, g_ErrorFormat, g_DacomSourceFile, 0x369,
                  "DACOM: load_libraries: [Libraries] group not found in INI\n");
            return loaded;
        }
        g_Fdump(FDUMP_NOTICE, g_NoticeFormat, g_DacomSourceFile, 0x370,
              "DACOM: initialize: Loading DLL's from [Libraries] group.\n");

        char line[0x104];
        int lineIndex = 1;
        if (m_Parser->ReadLine(section, 0, line, 0x104) == 0)
            return loaded;
        do
        {
            char* cursor = line;
            char ch = *cursor;
            if (ch != '\0')
            {
                while (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r')
                {
                    ch = *++cursor;
                    if (ch == '\0')
                        break;
                }
            }

            char* start = cursor;
            ch = *cursor;
            if (ch == ';')
                continue;

            if (ch == '"')
            {
                // Retail tests for the closing quote before advancing, so it stops on the
                // opening one and the name becomes the single character '"'.
                for (;;)
                {
                    if (ch == '"')
                        break;
                    ch = *++cursor;
                    if (ch == '\0')
                        break;
                }
                cursor[1] = '\0';
            }
            else
            {
                while (ch != '\0' && ch != ' ' && ch != '\t' && ch != ';' && ch != '\n' && ch != '\r')
                    ch = *++cursor;
                *cursor = '\0';
            }
            if (AddLibrary(start) >= 0)
                loaded = true;
        } while (m_Parser->ReadLine(section, lineIndex++, line, 0x104) != 0);
        return loaded;
    }

    // Retail FUN_065b3210: frees the library records (no FreeLibrary) and destroys every
    // registry link (factories released). The parser and m_DllPath are left alone.
    void CFCOManager::TearDown()
    {
        while (!m_Libraries.empty())
        {
            FreeString(m_Libraries.front().name);
            m_Libraries.front().name = nullptr;
            m_Libraries.pop_front();
        }
        for (ComponentRegistry::iterator bucket = m_Registry.begin(); bucket != m_Registry.end(); ++bucket)
        {
            FactoryLinkList& links = bucket->second;
            while (!links.empty())
            {
                links.front().Destroy();
                links.pop_front();
            }
        }
        m_Registry.clear();
    }

    // Retail DAT_065b8a40 (the manager, constructed in place) and its once-bit DAT_065b8a38.
    // The object is never destroyed; FUN_065b3210 runs at exit instead.
    alignas(CFCOManager) unsigned char g_ManagerStorage[sizeof(CFCOManager)];
    bool g_ManagerConstructed = false;

    CFCOManager* GetManager() { return reinterpret_cast<CFCOManager*>(g_ManagerStorage); }

    void __cdecl TearDownManager() { GetManager()->TearDown(); }
}

// Retail FUN_065b31a0.
BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID /*Reserved*/)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(module);
        g_Fdump = DefaultDump;
        // FUN_065b5c40. This constructs the COManager (DACOM_Acquire) while dacom.dll attaches.
        RegisterRegExpComponent();
    }
    return TRUE;
}

unsigned long __cdecl DACOM_CRC::GetCRC32(const char* str)
{
    // Retail FUN_065b60f0 (export thunk 065b4380).
    if (str == nullptr)
        return 0;
    unsigned int crc = 0xFFFFFFFF;
    for (const char* cursor = str; *cursor != '\0'; ++cursor)
        crc = StepCRC(crc, *cursor);
    return ~crc;
}

unsigned long __cdecl DACOM_CRC::GetCRC32(const char* begin, const char* end)
{
    // Retail FUN_065b60b0 (export thunk 065b4390) answers 0 for an empty range, but its loop
    // (065b60c0..065b60e2) has no end test, so a non-empty range runs until it faults. The port
    // stops at End and returns the complemented CRC like the string overload; the empty range
    // still gives 0 (~0xFFFFFFFF). No module calls it.
    if (begin == end)
        return 0;
    unsigned int crc = 0xFFFFFFFF;
    for (const char* cursor = begin; cursor != end; ++cursor)
        crc = StepCRC(crc, *cursor);
    return ~crc;
}

unsigned long __cdecl DACOM_CRC::GetContinuedCRC32(unsigned long initialCRC, const char* str)
{
    // Retail FUN_065b6140 (export thunk 065b43a0).
    if (str == nullptr)
        return initialCRC;
    unsigned int crc = ~(unsigned int)initialCRC;
    for (const char* cursor = str; *cursor != '\0'; ++cursor)
        crc = StepCRC(crc, *cursor);
    return ~crc;
}

unsigned long __cdecl DACOM_CRC::GetContinuedCRC32(unsigned long initialCRC, char ch)
{
    // Retail FUN_065b6190 (export thunk 065b43b0).
    return ~StepCRC(~(unsigned int)initialCRC, ch);
}

int __cdecl DACOM_CRC::CompareStringsI(const char* a, const char* b)
{
    // Retail 065b43c0: JMP _stricmp.
    return _stricmp(a, b);
}

// Retail 065b5e60, exported as "stricmp": fold table DAT_065b8428 (ASCII only), result -1/0/1.
extern "C" int __cdecl DacomStricmp(const char* a, const char* b)
{
    const unsigned char* left = reinterpret_cast<const unsigned char*>(a);
    const unsigned char* right = reinterpret_cast<const unsigned char*>(b);
    for (;;)
    {
        const unsigned char leftCh = FoldStricmpChar(*left);
        const unsigned char rightCh = FoldStricmpChar(*right);
        if (leftCh != rightCh)
            return leftCh < rightCh ? -1 : 1;
        if (leftCh == 0)
            return 0;
        ++left;
        ++right;
    }
}

namespace LogStream
{
    // Retail 065b43d0 (XOR AL,AL) and 065b43e0 (RET): empty in the shipping build.
    bool __cdecl Startup(const char* /*Path*/)
    {
        return false;
    }

    void __cdecl FlushToDisk()
    {
    }

    void __cdecl LogEvent(const char* /*Name*/, float /*Value*/, unsigned long /*Flags*/)
    {
    }

    void __cdecl LogNamedEvent(const char* /*Name*/, const char* /*Value*/, unsigned long /*Flags*/)
    {
    }

    void __cdecl Update(float /*Dt*/)
    {
    }
}

// Retail 065b31d0: the once-bit is set before the constructor runs; FUN_065b3210 is
// registered with _onexit.
extern "C" ICOManager* DACOM_Acquire()
{
    if (!g_ManagerConstructed)
    {
        g_ManagerConstructed = true;
        new (g_ManagerStorage) CFCOManager();
        atexit(TearDownManager);
    }
    return GetManager();
}

// Retail 065b3320. The outputs are zeroed first; the version reported is the PRODUCT
// version (VS_FIXEDFILEINFO +0x10/+0x14). A failed VerQueryValueA leaks the block, as retail.
extern "C" Genresult __cdecl DACOM_GetDllVersion(const char* module, unsigned int* major,
                                                 unsigned int* minor, unsigned int* build)
{
    *major = 0;
    *minor = 0;
    *build = 0;

    HMODULE moduleHandle = GetModuleHandleA(module);
    if (moduleHandle == nullptr)
        return GR_GENERIC;

    char path[0x104];
    if (GetModuleFileNameA(moduleHandle, path, 0x104) == 0)
        return GR_GENERIC;

    DWORD handle = 0;
    const DWORD size = GetFileVersionInfoSizeA(path, &handle);
    if (size == 0)
        return GR_GENERIC;

    unsigned char* block = new unsigned char[size];
    if (!GetFileVersionInfoA(path, 0, size, block))
    {
        delete[] block;
        return GR_GENERIC;
    }

    VS_FIXEDFILEINFO* info = nullptr;
    UINT infoLength = 0;
    if (!VerQueryValueA(block, "\\", reinterpret_cast<void**>(&info), &infoLength))
        return GR_GENERIC;

    const VS_FIXEDFILEINFO fixed = *info;
    delete[] block;
    *major = HIWORD(fixed.dwProductVersionMS);
    *minor = LOWORD(fixed.dwProductVersionMS);
    *build = LOWORD(fixed.dwProductVersionLS);
    return GR_OK;
}

// Retail 065b3460.
extern "C" Genresult __cdecl DACOM_GetVersion(unsigned int* major, unsigned int* minor,
                                              unsigned int* build)
{
    char message[0x2000];
    const Genresult result = DACOM_GetDllVersion("DACOM.DLL", major, minor, build);
    if (result < 0)
        return result;

    g_Fdump(FDUMP_NOTICE, g_NoticeFormat, g_DacomSourceFile, 0x457,
          FormatDumpText(message, "Current DACOM.DLL version: %d.%d.%d\n", *major, *minor, *build));
    g_Fdump(FDUMP_NOTICE, g_NoticeFormat, g_DacomSourceFile, 0x458,
          FormatDumpText(message, " Compiled against version: %d.%d.%d\n", 1, 0xb, 0xad));
    return result;
}
