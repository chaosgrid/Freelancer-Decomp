// The DACOM root module: the component manager (COManager), the DACOM.INI driven library loader
// and the default FDUMP diagnostic handler.
//
// The built-in INI parser is in INIParser.cpp and the g_RegExp component in RegExp.cpp.
// DllMain installs FDUMP and registers the g_RegExp factory; the manager is constructed on the
// first DACOM_Acquire. The file also holds the other exports: the CRC-32 helpers of DACOM_CRC
// (DACOM's own table), stricmp and string comparison, the DLL version queries and the port-only
// DACOM_FatalError, which logs an error, shows it and ends the process. The public ABI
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

// Types and helpers local to this file.
namespace
{
    // DACOM's own CRC-32 table, which is not the IEEE one. The mesh and material CRCs in the
    // data files are hashes over this table; an IEEE CRC-32 matches none of them.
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
            const unsigned int offset = 0x400 + (unsigned int)index;
            return (g_CRC32Table[offset >> 2] >> ((offset & 3) * 8u)) & 0xFF;
        }
        if (index >= 'A' && index <= 'Z')
            return (unsigned int)(index + ('a' - 'A'));
        return (unsigned int)index;
    }

    // One CRC step: crc = table[fold(ch) ^ (crc & 0xff)] ^ (crc >> 8).
    unsigned int StepCRC(unsigned int crc, char ch)
    {
        const unsigned int index = FoldCRCChar(ch) ^ (crc & 0xFF);
        return g_CRC32Table[index] ^ (crc >> 8);
    }

    // The fold table of the exported stricmp (unsigned index, ASCII only).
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

    // Set when the user answers Ignore to a warning dialog.
    bool g_IgnoreWarnings = false;

    // Installed into g_Fdump by DllMain. The original returns int (0, or 1 after Retry); the
    // g_Fdump pointer type returns void, so the value is dropped.
    // Retail: 0x065b30e0
    void __cdecl DefaultDump(int flags, const char* format, ...)
    {
        char text[0x1000];
        va_list args;
        va_start(args, format);
        vsprintf(text, format, args);
        va_end(args);
        OutputDebugStringA(text);

        // The low nibble, sign-extended.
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
    // DACOM_FatalError

    // The exit code of a process DACOM_FatalError ends.
    constexpr UINT FATAL_ERROR_EXIT_CODE = 1;
    // The size of the formatted message; a longer one is cut.
    constexpr int FATAL_ERROR_TEXT_CHARS = 0x400;

    // The exe's display (DACOM_SetFatalErrorDisplay); null shows nothing.
    FatalErrorDisplayFn g_FatalErrorDisplay = nullptr;
    // Set by the first DACOM_FatalError call.
    volatile LONG g_FatalErrorEntered = 0;

    // ---------------------------------------------------------------------------------------
    // COManager

    // The registration priority of the built-in profile parser factories.
    constexpr unsigned long PARSER_REGISTER_PRIORITY = 0x80000000;

    // One registration: the factory, its name, its priority and the name of the library that
    // was loading when it registered.
    struct FactoryLink
    {
        IComponentFactory* Factory;
        char* Name;
        unsigned long Priority;
        char* LibraryName;

        // Releases the factory and frees both names. Called before the list node is erased.
        // Retail: 0x065b2490
        void Destroy()
        {
            if (Factory != nullptr)
            {
                Factory->Release();
                Factory = nullptr;
            }
            Priority = 0;
            FreeString(Name);
            Name = nullptr;
            FreeString(LibraryName);
            LibraryName = nullptr;
        }
    };

    // A loaded library: its module handle and its file name without extension.
    struct FLibraryRecord
    {
        HMODULE Module;
        char* Name;
    };

    typedef std::list<FactoryLink> FactoryLinkList;
    // The registrations by DACOM_CRC::GetCRC32 of the name, in ascending order.
    typedef std::map<unsigned long, FactoryLinkList> ComponentRegistry;

    class CFCOManager final : public ICOManager
    {
    public:
        CFCOManager();

        CFCOManager(const CFCOManager&) = delete;
        CFCOManager& operator=(const CFCOManager&) = delete;

        // ICOManager here, every other IID through the aggregated
        // parser's inner unknown.
        // Retail: 0x065b2090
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

        // The manager is never deleted: AddRef and Release both return 1.
        // Retail: 0x065b20f0
        unsigned long DACOM_API AddRef() override { return 1; }
        unsigned long DACOM_API Release() override { return 1; }

        Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) override;
        Genresult DACOM_API RegisterComponent(IDAComponent* factory, const char* name, void* priority) override;
        Genresult DACOM_API UnregisterComponent(IDAComponent* factory, const char* name) override;
        Genresult DACOM_API EnumerateComponents(const char* name, ComponentEnumCallback callback,
                                                void* context) override;
        Genresult DACOM_API AddLibrary(const char* dllName) override;
        Genresult DACOM_API RemoveLibrary(const char* dllName) override;
        Genresult DACOM_API Shutdown() override;
        Genresult DACOM_API SetINIConfig(const char* iniFile, unsigned int flags) override;

        // Runs at exit; DACOM_Acquire registers it.
        void TearDown();

    private:
        bool LoadConfiguration();
        bool LoadLibraries();
        bool UnregisterLibraryComponents(const char* libraryName);

        bool m_Initialized;
        ComponentRegistry m_Registry;
        std::list<FLibraryRecord> m_Libraries;
        IProfileParser* m_Parser;
        IDAComponent* m_ParserInner;
        char m_CurrentLibrary[0x104];
        char* m_DllPath;
    };

    // Retail: 0x065b1f80
    CFCOManager::CFCOManager()
        : m_Initialized(false)
        , m_Parser(nullptr)
        , m_ParserInner(nullptr)
        , m_DllPath(nullptr)
    {
        m_CurrentLibrary[0] = '\0';

        IComponentFactory* factory = new (std::nothrow) CProfileParserFactory("ProfileParser");
        RegisterComponent(factory, "ProfileParser", reinterpret_cast<void*>((uintptr_t)PARSER_REGISTER_PRIORITY));
        factory->Release();

        factory = new (std::nothrow) CProfileParserFactory("ProfileParser2");
        RegisterComponent(factory, "ProfileParser2", reinterpret_cast<void*>((uintptr_t)PARSER_REGISTER_PRIORITY));

        // The parser is aggregated into the manager: its IProfileParser goes to m_Parser and its
        // inner unknown to m_ParserInner.
        AggregatedComponentDesc desc = {};
        desc.Size = sizeof(AggregatedComponentDesc);
        desc.InterfaceName = "ProfileParser2";
        desc.Outer = static_cast<ICOManager*>(this);
        desc.InnerOut = &m_ParserInner;
        factory->CreateInstance(&desc, reinterpret_cast<void**>(&m_Parser));
        factory->Release();
    }

    // The lookup name is desc->InterfaceName; none, or exactly "COManager"
    // (case-sensitive), answers with the manager itself.
    // Retail: 0x065b2100
    Genresult DACOM_API CFCOManager::CreateInstance(ComponentDesc* desc, void** instance)
    {
        *instance = nullptr;
        if (desc == nullptr || desc->InterfaceName == nullptr || std::strcmp(desc->InterfaceName, "COManager") == 0)
        {
            *instance = static_cast<ICOManager*>(this);
            AddRef();
            return GR_OK;
        }

        ComponentRegistry::iterator bucket = m_Registry.find(DACOM_CRC::GetCRC32(desc->InterfaceName));
        if (bucket == m_Registry.end())
            return GR_INTERFACE_UNSUPPORTED;
        FactoryLinkList& links = bucket->second;
        if (links.empty())
            return GR_INTERFACE_UNSUPPORTED;

        Genresult result = GR_INTERFACE_UNSUPPORTED;
        for (FactoryLinkList::iterator it = links.begin(); it != links.end(); ++it)
        {
            result = it->Factory->CreateInstance(desc, instance);
            if (result == GR_OK)
                return GR_OK;
        }
        return result;
    }

    // The link goes in front of the first one whose priority is <= the
    // new one (unsigned compare), so among equal priorities the most recent
    // registration wins.
    // Retail: 0x065b21e0
    Genresult DACOM_API CFCOManager::RegisterComponent(IDAComponent* factory, const char* name, void* priority)
    {
        if (factory == nullptr || name == nullptr)
            return GR_INVALID_PARMS;

        FactoryLinkList& links = m_Registry[DACOM_CRC::GetCRC32(name)];
        const unsigned long newPriority = (unsigned long)((uintptr_t)priority);
        FactoryLinkList::iterator position = links.begin();
        while (position != links.end() && newPriority < position->Priority)
            ++position;

        FactoryLink link;
        link.Factory = static_cast<IComponentFactory*>(factory);
        link.Name = DuplicateString(name);
        link.Priority = newPriority;
        link.LibraryName = DuplicateString(m_CurrentLibrary);
        factory->AddRef();
        links.insert(position, link);
        return GR_OK;
    }

    // Without a name every bucket is searched. The first link holding
    // the factory is destroyed (factory released), an emptied bucket erased.
    // Retail: 0x065b23a0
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
                if (static_cast<IDAComponent*>(it->Factory) != factory)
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

    // callback(factory, name, priority, context) for every link (of one
    // bucket when a name is given); a zero return stops the walk. Always GR_OK unless callback
    // is null.
    // Retail: 0x065b24e0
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
                if (callback(reinterpret_cast<IDAComponent*>(it->Factory), it->Name,
                             reinterpret_cast<void*>((uintptr_t)(it->Priority)), context) == 0)
                    return GR_OK;
            }
        }
        return GR_OK;
    }

    // SearchPathA over m_DllPath is the only lookup: a name it cannot find
    // is an FDUMP_ERROR dump and GR_GENERIC, there is no fallback directory.
    // Retail: 0x065b25b0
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
                  FormatFdumpText(message, "DACOM: AddLibrary: unable to find dll '%s' in path\n", dllName));
            return GR_GENERIC;
        }

        // Components the library registers from its DllMain are tagged with this name.
        _splitpath(foundPath, nullptr, nullptr, fileName, nullptr);
        std::strcpy(m_CurrentLibrary, fileName);

        HMODULE module = LoadLibraryA(foundPath);
        if (module == nullptr)
        {
            g_Fdump(FDUMP_ERROR, g_ErrorFormat, g_DacomSourceFile, 0x264,
                  FormatFdumpText(message, "DACOM: AddLibrary: unable to load dll '%s', ignoring...\n", dllName));
            return GR_INVALID_PARMS;
        }

        unsigned int major;
        unsigned int minor;
        unsigned int build;
        DACOM_GetDllVersion(foundPath, &major, &minor, &build);
        g_Fdump(FDUMP_NOTICE, g_NoticeFormat, g_DacomSourceFile, 0x26a,
              FormatFdumpText(message, "DACOM: AddLibrary: DLL '%s' [%d.%d.%d]\n", foundPath, major, minor, build));

        FLibraryRecord record;
        record.Module = module;
        record.Name = DuplicateString(fileName);
        m_Libraries.push_back(record);
        m_CurrentLibrary[0] = '\0';
        return GR_OK;
    }

    // Retail: 0x065b2870
    Genresult DACOM_API CFCOManager::RemoveLibrary(const char* dllName)
    {
        if (dllName == nullptr)
            return GR_INVALID_PARMS;

        char fileName[0x104];
        _splitpath(dllName, nullptr, nullptr, fileName, nullptr);
        for (std::list<FLibraryRecord>::iterator it = m_Libraries.begin(); it != m_Libraries.end(); ++it)
        {
            if (_stricmp(it->Name, fileName) != 0)
                continue;
            UnregisterLibraryComponents(it->Name);
            FreeLibrary(it->Module);
            FreeString(it->Name);
            it->Name = nullptr;
            m_Libraries.erase(it);
            return GR_OK;
        }
        return GR_GENERIC;
    }

    // Every link registered while libraryName was loading.
    // Retail: 0x065b2ff0
    bool CFCOManager::UnregisterLibraryComponents(const char* libraryName)
    {
        ComponentRegistry::iterator bucket = m_Registry.begin();
        while (bucket != m_Registry.end())
        {
            FactoryLinkList& links = bucket->second;
            FactoryLinkList::iterator it = links.begin();
            while (it != links.end())
            {
                if (_stricmp(libraryName, it->LibraryName) != 0)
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

    // The parser's inner unknown is released (which deletes the parser)
    // but m_Parser keeps its stale pointer, as in the original.
    // Retail: 0x065b2940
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
            FreeLibrary(record.Module);
            FreeString(record.Name);
            record.Name = nullptr;
            m_Libraries.pop_front();
        }

        FreeString(m_DllPath);
        m_DllPath = nullptr;
        m_Initialized = false;
        return GR_OK;
    }

    // Flag 2: iniFile is the INI text itself; flag 1: refused by the parser; both:
    // GR_INVALID_PARMS. The parser result is returned, LoadConfiguration's is not.
    // Retail: 0x065b2a30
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

    // [DACOM] DllPath and IgnoreDACOMEnv, the DACOM environment variable,
    // then [Libraries].
    // Retail: 0x065b2b20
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
        void* section = m_Parser->OpenSection("DACOM", IProfileParser::OPEN_SECTION_FLAGS);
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
                    // the cursor and loops forever, as in the original.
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
                                    // The original keeps this branch although tail
                                    // always points into basePath.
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
                    // The previous m_DllPath is not freed here, as in the original.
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
              FormatFdumpText(message, "DACOM: initialize: dllpath: '%s'\n", m_DllPath));
        if (!LoadLibraries())
        {
            g_Fdump(FDUMP_WARNING, g_WarningFormat, g_DacomSourceFile, 0x357,
                  "DACOM: initialize: unable to load libraries from [Libraries]");
            return false;
        }
        m_Initialized = true;
        return true;
    }

    // One AddLibrary per [Libraries] line (first word of the line).
    // Retail: 0x065b2eb0
    bool CFCOManager::LoadLibraries()
    {
        bool loaded = false;
        void* section = m_Parser->OpenSection("Libraries", IProfileParser::OPEN_SECTION_FLAGS);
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
                // The closing-quote test comes before the advance, as in the original, so it
                // stops on the opening one and the name becomes the single character '"'.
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

    // Frees the library records (no FreeLibrary) and destroys every
    // registry link (factories released). The parser and m_DllPath are left alone.
    // Retail: 0x065b3210
    void CFCOManager::TearDown()
    {
        while (!m_Libraries.empty())
        {
            FreeString(m_Libraries.front().Name);
            m_Libraries.front().Name = nullptr;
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

    // The manager, constructed in place by the first DACOM_Acquire, and its once-flag.
    // The object is never destroyed; TearDownManager runs at exit instead.
    alignas(CFCOManager) unsigned char g_ManagerStorage[sizeof(CFCOManager)];
    bool g_ManagerConstructed = false;

    CFCOManager* GetManager() { return reinterpret_cast<CFCOManager*>(g_ManagerStorage); }

    void __cdecl TearDownManager() { GetManager()->TearDown(); }
} // namespace

// Retail: 0x065b31a0
BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID /*Reserved*/)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(module);
        g_Fdump = DefaultDump;
        // This constructs the manager (through DACOM_Acquire) while dacom.dll attaches.
        RegisterRegExpComponent();
    }
    return TRUE;
}

// Retail: 0x065b60f0
unsigned long __cdecl DACOM_CRC::GetCRC32(const char* str)
{
    if (str == nullptr)
        return 0;
    unsigned int crc = 0xFFFFFFFF;
    for (const char* cursor = str; *cursor != '\0'; ++cursor)
        crc = StepCRC(crc, *cursor);
    return ~crc;
}

// An empty range gives 0. The original loop has no end test, so a non-empty range runs until it
// faults; here the loop stops at end and returns the complemented CRC like the string overload.
// No module calls it.
// Retail: 0x065b60b0
unsigned long __cdecl DACOM_CRC::GetCRC32(const char* begin, const char* end)
{
    if (begin == end)
        return 0;
    unsigned int crc = 0xFFFFFFFF;
    for (const char* cursor = begin; cursor != end; ++cursor)
        crc = StepCRC(crc, *cursor);
    return ~crc;
}

// Retail: 0x065b6140
unsigned long __cdecl DACOM_CRC::GetContinuedCRC32(unsigned long initialCRC, const char* str)
{
    if (str == nullptr)
        return initialCRC;
    unsigned int crc = ~(unsigned int)initialCRC;
    for (const char* cursor = str; *cursor != '\0'; ++cursor)
        crc = StepCRC(crc, *cursor);
    return ~crc;
}

// Retail: 0x065b6190
unsigned long __cdecl DACOM_CRC::GetContinuedCRC32(unsigned long initialCRC, char ch)
{
    return ~StepCRC(~(unsigned int)initialCRC, ch);
}

// Retail: 0x065b43c0
int __cdecl DACOM_CRC::CompareStringsI(const char* a, const char* b)
{
    return _stricmp(a, b);
}

// Exported as "stricmp": ASCII-only case folding, result -1, 0 or 1.
// Retail: 0x065b5e60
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
    // Empty in the shipping build.
    // Retail: 0x065b43d0
    bool __cdecl Startup(const char* /*Path*/)
    {
        return false;
    }

    // Retail: 0x065b43e0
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

// The once-flag is set before the constructor runs; TearDownManager is registered to run at
// exit.
// Retail: 0x065b31d0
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

// The outputs are zeroed first; the version reported is the product version
// (dwProductVersionMS/LS). A failed VerQueryValueA leaks the block, as in the original.
// Retail: 0x065b3320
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

// Retail: 0x065b3460
extern "C" Genresult __cdecl DACOM_GetVersion(unsigned int* major, unsigned int* minor,
                                              unsigned int* build)
{
    char message[0x2000];
    const Genresult result = DACOM_GetDllVersion("DACOM.DLL", major, minor, build);
    if (result < 0)
        return result;

    g_Fdump(FDUMP_NOTICE, g_NoticeFormat, g_DacomSourceFile, 0x457,
          FormatFdumpText(message, "Current DACOM.DLL version: %d.%d.%d\n", *major, *minor, *build));
    g_Fdump(FDUMP_NOTICE, g_NoticeFormat, g_DacomSourceFile, 0x458,
          FormatFdumpText(message, " Compiled against version: %d.%d.%d\n", 1, 0xb, 0xad));
    return result;
}

extern "C" void __cdecl DACOM_SetFatalErrorDisplay(FatalErrorDisplayFn display)
{
    g_FatalErrorDisplay = display;
}

extern "C" void __cdecl DACOM_FatalError(const char* file, int line, const char* format, ...)
{
    // A second call, from the display or from another thread, ends the process at once.
    if (InterlockedExchange(&g_FatalErrorEntered, 1) != 0)
        TerminateProcess(GetCurrentProcess(), FATAL_ERROR_EXIT_CODE);

    char text[FATAL_ERROR_TEXT_CHARS];
    va_list args;
    va_start(args, format);
    _vsnprintf(text, sizeof(text) - 1, format, args);
    va_end(args);
    text[sizeof(text) - 1] = '\0';

    // DefaultDump would ask Abort / Retry / Ignore; until a log hook replaces it the text goes
    // to the debugger output only.
    if (g_Fdump != nullptr && g_Fdump != DefaultDump)
    {
        g_Fdump(FDUMP_FATAL, FdumpFormat(FDUMP_FATAL), file, line, text);
    }
    else
    {
        OutputDebugStringA(text);
        OutputDebugStringA("\n");
    }

    if (g_FatalErrorDisplay != nullptr)
        g_FatalErrorDisplay(text);

    // TerminateProcess skips the atexit handlers and the DLL detach calls, which would run on
    // the state that led here. On the own process it does not return; ExitProcess after it
    // only gives the compiler a no-return end.
    TerminateProcess(GetCurrentProcess(), FATAL_ERROR_EXIT_CODE);
    ExitProcess(FATAL_ERROR_EXIT_CODE);
}
