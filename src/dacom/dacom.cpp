// The DACOM root module: the component manager (COManager), the DACOM.INI driven library loader
// and the default FDUMP diagnostic handler.
//
// The built-in INI parser is in dacom_iniparser.cpp and the RegExp component in dacom_regexp.cpp.
// DllMain installs FDUMP and registers the RegExp factory; the manager is constructed on the
// first DACOM_Acquire. The file also holds the other exports: the CRC-32 helpers of DACOM_CRC
// (DACOM's own table), stricmp and string comparison, and the DLL version queries. The public ABI
// (ICOManager, IProfileParser, IRegExp) is src/include/dacom.h; docs/re/dacom.md describes the
// contracts.
//
// Retail: dacom.dll.

#include "dacom_internal.h"
#include "luaprofile.h"
#include "msvcrt_compat.h"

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
// declaration dacom.h gives every other module.
extern "C" void(__cdecl* FDUMP)(int flags, const char* fmt, ...) = nullptr;

namespace
{
    // Retail dacom.dll DAT_065b8530 (not IEEE 0xEDB88320). VMeshRef+4 / material CRCs
    // are exporter hashes of this table; IEEE GetCRC32 misses every on-disk key.
    static const unsigned int G_Crc32Table[256] = {
        0x00000000u, 0x09073096u, 0x120E612Cu, 0x1B0951BAu, 0xFF6DC419u, 0xF66AF48Fu, 0xED63A535u, 0xE46495A3u,
        0xFEDB8832u, 0xF7DCB8A4u, 0xECD5E91Eu, 0xE5D2D988u, 0x01B64C2Bu, 0x08B17CBDu, 0x13B82D07u, 0x1ABF1D91u,
        0xFDB71064u, 0xF4B020F2u, 0xEFB97148u, 0xE6BE41DEu, 0x02DAD47Du, 0x0BDDE4EBu, 0x10D4B551u, 0x19D385C7u,
        0x036C9856u, 0x0A6BA8C0u, 0x1162F97Au, 0x1865C9ECu, 0xFC015C4Fu, 0xF5066CD9u, 0xEE0F3D63u, 0xE7080DF5u,
        0xFB6E20C8u, 0xF269105Eu, 0xE96041E4u, 0xE0677172u, 0x0403E4D1u, 0x0D04D447u, 0x160D85FDu, 0x1F0AB56Bu,
        0x05B5A8FAu, 0x0CB2986Cu, 0x17BBC9D6u, 0x1EBCF940u, 0xFAD86CE3u, 0xF3DF5C75u, 0xE8D60DCFu, 0xE1D13D59u,
        0x06D930ACu, 0x0FDE003Au, 0x14D75180u, 0x1DD06116u, 0xF9B4F4B5u, 0xF0B3C423u, 0xEBBA9599u, 0xE2BDA50Fu,
        0xF802B89Eu, 0xF1058808u, 0xEA0CD9B2u, 0xE30BE924u, 0x076F7C87u, 0x0E684C11u, 0x15611DABu, 0x1C662D3Du,
        0xF6DC4190u, 0xFFDB7106u, 0xE4D220BCu, 0xEDD5102Au, 0x09B18589u, 0x00B6B51Fu, 0x1BBFE4A5u, 0x12B8D433u,
        0x0807C9A2u, 0x0100F934u, 0x1A09A88Eu, 0x130E9818u, 0xF76A0DBBu, 0xFE6D3D2Du, 0xE5646C97u, 0xEC635C01u,
        0x0B6B51F4u, 0x026C6162u, 0x196530D8u, 0x1062004Eu, 0xF40695EDu, 0xFD01A57Bu, 0xE608F4C1u, 0xEF0FC457u,
        0xF5B0D9C6u, 0xFCB7E950u, 0xE7BEB8EAu, 0xEEB9887Cu, 0x0ADD1DDFu, 0x03DA2D49u, 0x18D37CF3u, 0x11D44C65u,
        0x0DB26158u, 0x04B551CEu, 0x1FBC0074u, 0x16BB30E2u, 0xF2DFA541u, 0xFBD895D7u, 0xE0D1C46Du, 0xE9D6F4FBu,
        0xF369E96Au, 0xFA6ED9FCu, 0xE1678846u, 0xE860B8D0u, 0x0C042D73u, 0x05031DE5u, 0x1E0A4C5Fu, 0x170D7CC9u,
        0xF005713Cu, 0xF90241AAu, 0xE20B1010u, 0xEB0C2086u, 0x0F68B525u, 0x066F85B3u, 0x1D66D409u, 0x1461E49Fu,
        0x0EDEF90Eu, 0x07D9C998u, 0x1CD09822u, 0x15D7A8B4u, 0xF1B33D17u, 0xF8B40D81u, 0xE3BD5C3Bu, 0xEABA6CADu,
        0xEDB88320u, 0xE4BFB3B6u, 0xFFB6E20Cu, 0xF6B1D29Au, 0x12D54739u, 0x1BD277AFu, 0x00DB2615u, 0x09DC1683u,
        0x13630B12u, 0x1A643B84u, 0x016D6A3Eu, 0x086A5AA8u, 0xEC0ECF0Bu, 0xE509FF9Du, 0xFE00AE27u, 0xF7079EB1u,
        0x100F9344u, 0x1908A3D2u, 0x0201F268u, 0x0B06C2FEu, 0xEF62575Du, 0xE66567CBu, 0xFD6C3671u, 0xF46B06E7u,
        0xEED41B76u, 0xE7D32BE0u, 0xFCDA7A5Au, 0xF5DD4ACCu, 0x11B9DF6Fu, 0x18BEEFF9u, 0x03B7BE43u, 0x0AB08ED5u,
        0x16D6A3E8u, 0x1FD1937Eu, 0x04D8C2C4u, 0x0DDFF252u, 0xE9BB67F1u, 0xE0BC5767u, 0xFBB506DDu, 0xF2B2364Bu,
        0xE80D2BDAu, 0xE10A1B4Cu, 0xFA034AF6u, 0xF3047A60u, 0x1760EFC3u, 0x1E67DF55u, 0x056E8EEFu, 0x0C69BE79u,
        0xEB61B38Cu, 0xE266831Au, 0xF96FD2A0u, 0xF068E236u, 0x140C7795u, 0x1D0B4703u, 0x060216B9u, 0x0F05262Fu,
        0x15BA3BBEu, 0x1CBD0B28u, 0x07B45A92u, 0x0EB36A04u, 0xEAD7FFA7u, 0xE3D0CF31u, 0xF8D99E8Bu, 0xF1DEAE1Du,
        0x1B64C2B0u, 0x1263F226u, 0x096AA39Cu, 0x006D930Au, 0xE40906A9u, 0xED0E363Fu, 0xF6076785u, 0xFF005713u,
        0xE5BF4A82u, 0xECB87A14u, 0xF7B12BAEu, 0xFEB61B38u, 0x1AD28E9Bu, 0x13D5BE0Du, 0x08DCEFB7u, 0x01DBDF21u,
        0xE6D3D2D4u, 0xEFD4E242u, 0xF4DDB3F8u, 0xFDDA836Eu, 0x19BE16CDu, 0x10B9265Bu, 0x0BB077E1u, 0x02B74777u,
        0x18085AE6u, 0x110F6A70u, 0x0A063BCAu, 0x03010B5Cu, 0xE7659EFFu, 0xEE62AE69u, 0xF56BFFD3u, 0xFC6CCF45u,
        0xE00AE278u, 0xE90DD2EEu, 0xF2048354u, 0xFB03B3C2u, 0x1F672661u, 0x166016F7u, 0x0D69474Du, 0x046E77DBu,
        0x1ED16A4Au, 0x17D65ADCu, 0x0CDF0B66u, 0x05D83BF0u, 0xE1BCAE53u, 0xE8BB9EC5u, 0xF3B2CF7Fu, 0xFAB5FFE9u,
        0x1DBDF21Cu, 0x14BAC28Au, 0x0FB39330u, 0x06B4A3A6u, 0xE2D03605u, 0xEBD70693u, 0xF0DE5729u, 0xF9D967BFu,
        0xE3667A2Eu, 0xEA614AB8u, 0xF1681B02u, 0xF86F2B94u, 0x1C0BBE37u, 0x150C8EA1u, 0x0E05DF1Bu, 0x0702EF8Du,
    };

    // Signed bytes index the preceding CRC-table bytes as well as the ASCII fold table.
    unsigned int FoldCrcChar(char Ch)
    {
        const int Index = (int)((signed char)Ch);
        if (Index < 0)
        {
            const unsigned int Offset = 0x400u + (unsigned int)Index; // 0x380..0x3FF
            return (G_Crc32Table[Offset >> 2] >> ((Offset & 3u) * 8u)) & 0xFFu;
        }
        if (Index >= 'A' && Index <= 'Z')
            return (unsigned int)(Index + ('a' - 'A'));
        return (unsigned int)Index;
    }

    // One CRC step (as in FUN_065b60f0): crc = table[fold(ch) ^ (crc & 0xff)] ^ (crc >> 8).
    unsigned int StepCrc(unsigned int Crc, char Ch)
    {
        const unsigned int Index = FoldCrcChar(Ch) ^ (Crc & 0xFFu);
        return G_Crc32Table[Index] ^ (Crc >> 8);
    }

    // Retail DAT_065b8428, the fold table of the exported stricmp (unsigned index, ASCII only).
    unsigned char FoldStricmpChar(unsigned char Ch)
    {
        if (Ch >= 'A' && Ch <= 'Z')
            return (unsigned char)(Ch + ('a' - 'A'));
        return Ch;
    }

    // ---------------------------------------------------------------------------------------
    // FDUMP helpers


    const char GDacomSourceFile[] = "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\DACOM\\Dacom.cpp";
    const char GErrorFormat[] = "%s(%d) : ERROR:General:%s";
    const char GWarningFormat[] = "%s(%d) : WARNING:General:%s";
    const char GNoticeFormat[] = "%s(%d) : NOTICE:General:%s";

    // Retail FUN_065b27e0: _vsnprintf into the caller's 0x2000-byte buffer, returns the buffer.
    char* FormatDumpText(char* Buffer, const char* Format, ...)
    {
        va_list Args;
        va_start(Args, Format);
        _vsnprintf(Buffer, 0x2000, Format, Args);
        va_end(Args);
        return Buffer;
    }

    // Retail DAT_065b8a30: set when the user answers Ignore to a warning dialog.
    bool GbIgnoreWarnings = false;

    // Retail LAB_065b30e0, installed into FDUMP by DllMain. Retail returns int (0, or 1 after
    // Retry); the port's FDUMP pointer type (dacom.h) returns void, so the value is dropped.
    void __cdecl DefaultDump(int Flags, const char* Format, ...)
    {
        char Text[0x1000];
        va_list Args;
        va_start(Args, Format);
        vsprintf(Text, Format, Args);
        va_end(Args);
        OutputDebugStringA(Text);

        // SHL ESI,0x1c; SAR ESI,0x1c -- the low nibble, sign-extended.
        const int Severity = (int)((unsigned int)Flags << 28) >> 28;
        if ((unsigned int)Severity < 3u)
            OutputDebugStringA("\n");

        if (Severity == 0 || Severity == 1 || (!GbIgnoreWarnings && Severity == 2))
        {
            const int Answer = MessageBoxA(nullptr, Text, "DACOM::STANDARD_DUMP", MB_ABORTRETRYIGNORE | MB_ICONERROR | MB_TOPMOST);
            if (Answer == IDABORT)
            {
                PostQuitMessage(-1);
                abort();
            }
            if (Answer == IDRETRY)
            {
                __debugbreak();
                return;
            }
            if (Answer == IDIGNORE && Severity == 2)
                GbIgnoreWarnings = true;
        }
    }

    // ---------------------------------------------------------------------------------------
    // COManager

    // Retail registry link, payload of a 0x18-byte list node: {+8 factory, +0xC name,
    // +0x10 priority, +0x14 name of the library that registered it}.
    struct FFactoryLink
    {
        IComponentFactory* Factory;
        char* Name;
        unsigned long Priority;
        char* LibraryName;
    };

    // Retail FUN_065b2490 / FUN_065b4320 / the inline copy in FUN_065b3dc0.
    void DestroyLink(FFactoryLink& Link)
    {
        if (Link.Factory != nullptr)
        {
            Link.Factory->Release();
            Link.Factory = nullptr;
        }
        Link.Priority = 0;
        FreeString(Link.Name);
        Link.Name = nullptr;
        FreeString(Link.LibraryName);
        Link.LibraryName = nullptr;
    }

    // Retail library record (0x10-byte list node): {+8 HMODULE, +0xC name without extension}.
    struct FLibraryRecord
    {
        HMODULE Module;
        char* Name;
    };

    typedef std::list<FFactoryLink> FFactoryLinkList;
    // Retail std::map keyed by DACOM_CRC::GetCRC32(name), ascending (COManager +0x08).
    typedef std::map<unsigned long, FFactoryLinkList> FComponentRegistry;

    class FCOManager final : public ICOManager
    {
    public:
        FCOManager();

        FCOManager(const FCOManager&) = delete;
        FCOManager& operator=(const FCOManager&) = delete;

        // Retail LAB_065b2090: ICOManager here, every other IID through the aggregated
        // parser's inner unknown.
        GENRESULT DACOM_API QueryInterface(const char* Iid, void** Out) override
        {
            *Out = nullptr;
            if (std::strcmp(Iid, Iids::COManager) == 0)
            {
                AddRef();
                *Out = static_cast<ICOManager*>(this);
                return GR_OK;
            }
            if (ParserInner != nullptr)
                return ParserInner->QueryInterface(Iid, Out);
            return GR_INTERFACE_UNSUPPORTED;
        }

        // Retail LAB_065b20f0 (both slots).
        unsigned long DACOM_API AddRef() override { return 1; }
        unsigned long DACOM_API Release() override { return 1; }

        GENRESULT DACOM_API CreateInstance(AGGDESC* Desc, void** Instance) override;
        GENRESULT DACOM_API RegisterComponent(IDAComponent* Factory, const char* Name, void* Priority) override;
        GENRESULT DACOM_API UnregisterComponent(IDAComponent* Factory, const char* Name) override;
        GENRESULT DACOM_API EnumerateComponents(const char* Name, FComponentEnumCallback Callback,
                                                void* Context) override;
        GENRESULT DACOM_API AddLibrary(const char* DllName) override;
        GENRESULT DACOM_API RemoveLibrary(const char* DllName) override;
        GENRESULT DACOM_API Shutdown() override;
        GENRESULT DACOM_API SetINIConfig(const char* IniFile, unsigned int Flags) override;

        // Retail FUN_065b3210, registered with _onexit by DACOM_Acquire.
        void TearDown();

    private:
        bool LoadConfiguration();
        bool LoadLibraries();
        bool UnregisterLibraryComponents(const char* LibraryName);

        bool bInitialized;                   // +0x04
        FComponentRegistry Registry;         // +0x08
        std::list<FLibraryRecord> Libraries; // +0x20 (count +0x24)
        IProfileParser* Parser;              // +0x28
        IDAComponent* ParserInner;           // +0x2c
        char CurrentLibrary[0x104];          // +0x30
        char* DllPath;                       // +0x134
    };

    // Retail FUN_065b1f80.
    FCOManager::FCOManager()
        : bInitialized(false)
        , Parser(nullptr)
        , ParserInner(nullptr)
        , DllPath(nullptr)
    {
        CurrentLibrary[0] = '\0';

        IComponentFactory* Factory = new (std::nothrow) FProfileParserFactory("ProfileParser");
        RegisterComponent(Factory, "ProfileParser", reinterpret_cast<void*>((uintptr_t)0x80000000u));
        Factory->Release();

        Factory = new (std::nothrow) FProfileParserFactory("ProfileParser2");
        RegisterComponent(Factory, "ProfileParser2", reinterpret_cast<void*>((uintptr_t)0x80000000u));

        // {0x14, "ProfileParser2", outer = this, &this+0x2c, 0}: the parser is aggregated, its
        // IProfileParser* lands in +0x28 and its inner unknown in +0x2c.
        FAGGDESC14 Desc = {};
        Desc.Size = sizeof(FAGGDESC14);
        Desc.NameAt4 = "ProfileParser2";
        Desc.OuterUnknown = static_cast<ICOManager*>(this);
        Desc.InnerUnknown = &ParserInner;
        Factory->CreateInstance(reinterpret_cast<AGGDESC*>(&Desc), reinterpret_cast<void**>(&Parser));
        Factory->Release();
    }

    // Retail FUN_065b2100. The lookup name is desc+4; none, or exactly "COManager"
    // (case-sensitive), answers with the manager itself.
    GENRESULT DACOM_API FCOManager::CreateInstance(AGGDESC* Desc, void** Instance)
    {
        *Instance = nullptr;
        if (Desc == nullptr || Desc->interface_name == nullptr || std::strcmp(Desc->interface_name, "COManager") == 0)
        {
            *Instance = static_cast<ICOManager*>(this);
            AddRef();
            return GR_OK;
        }

        FComponentRegistry::iterator Bucket = Registry.find(DACOM_CRC::GetCRC32(Desc->interface_name));
        if (Bucket == Registry.end())
            return GR_INTERFACE_UNSUPPORTED;
        FFactoryLinkList& Links = Bucket->second;
        if (Links.empty())
            return GR_INTERFACE_UNSUPPORTED;

        GENRESULT Result = GR_INTERFACE_UNSUPPORTED;
        for (FFactoryLinkList::iterator It = Links.begin(); It != Links.end(); ++It)
        {
            Result = It->Factory->CreateInstance(Desc, Instance);
            if (Result == GR_OK)
                return GR_OK;
        }
        return Result;
    }

    // Retail FUN_065b21e0. The link goes in front of the first one whose priority is <= the
    // new one (unsigned compare), so among equal priorities the most recent
    // registration wins.
    GENRESULT DACOM_API FCOManager::RegisterComponent(IDAComponent* Factory, const char* Name, void* Priority)
    {
        if (Factory == nullptr || Name == nullptr)
            return GR_INVALID_PARMS;

        FFactoryLinkList& Links = Registry[DACOM_CRC::GetCRC32(Name)];
        const unsigned long NewPriority = (unsigned long)((uintptr_t)Priority);
        FFactoryLinkList::iterator Position = Links.begin();
        while (Position != Links.end() && NewPriority < Position->Priority)
            ++Position;

        FFactoryLink Link;
        Link.Factory = static_cast<IComponentFactory*>(Factory);
        Link.Name = DuplicateString(Name);
        Link.Priority = NewPriority;
        Link.LibraryName = DuplicateString(CurrentLibrary);
        Factory->AddRef();
        Links.insert(Position, Link);
        return GR_OK;
    }

    // Retail LAB_065b23a0. Without a name every bucket is searched. The first link holding
    // the factory is destroyed (factory released), an emptied bucket erased.
    GENRESULT DACOM_API FCOManager::UnregisterComponent(IDAComponent* Factory, const char* Name)
    {
        FComponentRegistry::iterator First = Registry.begin();
        FComponentRegistry::iterator Last = Registry.end();
        if (Name != nullptr)
        {
            First = Registry.find(DACOM_CRC::GetCRC32(Name));
            if (First == Registry.end())
                return GR_INVALID_PARMS;
            Last = First;
            ++Last;
        }

        for (FComponentRegistry::iterator Bucket = First; Bucket != Last; ++Bucket)
        {
            FFactoryLinkList& Links = Bucket->second;
            for (FFactoryLinkList::iterator It = Links.begin(); It != Links.end(); ++It)
            {
                if (static_cast<IDAComponent*>(It->Factory) != Factory)
                    continue;
                DestroyLink(*It);
                Links.erase(It);
                if (Links.empty())
                    Registry.erase(Bucket);
                return GR_OK;
            }
        }
        return GR_INVALID_PARMS;
    }

    // Retail LAB_065b24e0: Callback(factory, name, priority, Context) for every link (of one
    // bucket when a name is given); a zero return stops the walk. Always 0 unless Callback is
    // null.
    GENRESULT DACOM_API FCOManager::EnumerateComponents(const char* Name, FComponentEnumCallback Callback,
                                                        void* Context)
    {
        if (Callback == nullptr)
            return GR_INVALID_PARMS;

        FComponentRegistry::iterator First = Registry.begin();
        FComponentRegistry::iterator Last = Registry.end();
        if (Name != nullptr)
        {
            First = Registry.find(DACOM_CRC::GetCRC32(Name));
            if (First == Registry.end())
                return GR_OK;
            Last = First;
            ++Last;
        }

        for (FComponentRegistry::iterator Bucket = First; Bucket != Last; ++Bucket)
        {
            FFactoryLinkList& Links = Bucket->second;
            for (FFactoryLinkList::iterator It = Links.begin(); It != Links.end(); ++It)
            {
                if (Callback(reinterpret_cast<IDAComponent*>(It->Factory), It->Name,
                             reinterpret_cast<void*>((uintptr_t)(It->Priority)), Context) == 0)
                    return GR_OK;
            }
        }
        return GR_OK;
    }

    // Retail LAB_065b25b0. SearchPathA over DllPath is the only lookup: a name it cannot find
    // is an ERROR dump and -1, there is no fallback directory.
    GENRESULT DACOM_API FCOManager::AddLibrary(const char* DllName)
    {
        if (DllName == nullptr)
            return GR_INVALID_PARMS;

        char FoundPath[0x104];
        char FileName[0x104];
        char Message[0x2000];
        if (SearchPathA(DllPath, DllName, nullptr, 0x104, FoundPath, nullptr) == 0)
        {
            FDUMP(kFdumpError, GErrorFormat, GDacomSourceFile, 0x25a,
                  FormatDumpText(Message, "DACOM: AddLibrary: unable to find dll '%s' in path\n", DllName));
            return GR_GENERIC;
        }

        // Components the library registers from its DllMain are tagged with this name.
        _splitpath(FoundPath, nullptr, nullptr, FileName, nullptr);
        std::strcpy(CurrentLibrary, FileName);

        HMODULE Module = LoadLibraryA(FoundPath);
        if (Module == nullptr)
        {
            FDUMP(kFdumpError, GErrorFormat, GDacomSourceFile, 0x264,
                  FormatDumpText(Message, "DACOM: AddLibrary: unable to load dll '%s', ignoring...\n", DllName));
            return GR_INVALID_PARMS;
        }

        unsigned int Major;
        unsigned int Minor;
        unsigned int Build;
        DACOM_GetDllVersion(FoundPath, &Major, &Minor, &Build);
        FDUMP(kFdumpNotice, GNoticeFormat, GDacomSourceFile, 0x26a,
              FormatDumpText(Message, "DACOM: AddLibrary: DLL '%s' [%d.%d.%d]\n", FoundPath, Major, Minor, Build));

        FLibraryRecord Record;
        Record.Module = Module;
        Record.Name = DuplicateString(FileName);
        Libraries.push_back(Record);
        CurrentLibrary[0] = '\0';
        return GR_OK;
    }

    // Retail LAB_065b2870.
    GENRESULT DACOM_API FCOManager::RemoveLibrary(const char* DllName)
    {
        if (DllName == nullptr)
            return GR_INVALID_PARMS;

        char FileName[0x104];
        _splitpath(DllName, nullptr, nullptr, FileName, nullptr);
        for (std::list<FLibraryRecord>::iterator It = Libraries.begin(); It != Libraries.end(); ++It)
        {
            if (_stricmp(It->Name, FileName) != 0)
                continue;
            UnregisterLibraryComponents(It->Name);
            FreeLibrary(It->Module);
            FreeString(It->Name);
            It->Name = nullptr;
            Libraries.erase(It);
            return GR_OK;
        }
        return GR_GENERIC;
    }

    // Retail FUN_065b2ff0: every link registered while LibraryName was loading.
    bool FCOManager::UnregisterLibraryComponents(const char* LibraryName)
    {
        FComponentRegistry::iterator Bucket = Registry.begin();
        while (Bucket != Registry.end())
        {
            FFactoryLinkList& Links = Bucket->second;
            FFactoryLinkList::iterator It = Links.begin();
            while (It != Links.end())
            {
                if (_stricmp(LibraryName, It->LibraryName) != 0)
                {
                    ++It;
                    continue;
                }
                DestroyLink(*It);
                It = Links.erase(It);
            }
            if (Links.empty())
                Bucket = Registry.erase(Bucket);
            else
                ++Bucket;
        }
        return true;
    }

    // Retail FUN_065b2940. The parser's inner unknown is released (which deletes the parser)
    // but +0x28 keeps its stale pointer, as retail.
    GENRESULT DACOM_API FCOManager::Shutdown()
    {
        if (ParserInner != nullptr)
        {
            ParserInner->Release();
            ParserInner = nullptr;
        }

        while (!Registry.empty())
        {
            FComponentRegistry::iterator Bucket = Registry.begin();
            FFactoryLinkList& Links = Bucket->second;
            while (!Links.empty())
            {
                DestroyLink(Links.front());
                Links.pop_front();
            }
            Registry.erase(Bucket);
        }

        while (!Libraries.empty())
        {
            FLibraryRecord& Record = Libraries.front();
            FreeLibrary(Record.Module);
            FreeString(Record.Name);
            Record.Name = nullptr;
            Libraries.pop_front();
        }

        FreeString(DllPath);
        DllPath = nullptr;
        bInitialized = false;
        return GR_OK;
    }

    // Retail LAB_065b2a30. Flag 2: IniFile is the INI text itself; flag 1: refused by the
    // parser; both: -2. The parser result is returned, LoadConfiguration's is not.
    GENRESULT DACOM_API FCOManager::SetINIConfig(const char* IniFile, unsigned int Flags)
    {
        unsigned int Major;
        unsigned int Minor;
        unsigned int Build;
        DACOM_GetVersion(&Major, &Minor, &Build);

        GENRESULT Result = GR_INVALID_PARMS;
        if ((Flags & 3) == 3)
            return Result;

        bool bParsed = true;
        if ((Flags & 2) != 0)
        {
            IProfileParser2* Parser2 = nullptr;
            if (Parser->QueryInterface(Iids::ProfileParser2, reinterpret_cast<void**>(&Parser2)) < 0)
            {
                bParsed = false;
            }
            else
            {
                Result = Parser2->LoadFromMemory(IniFile, (unsigned int)(std::strlen(IniFile)));
                if (Parser2 != nullptr)
                    Parser2->Release();
            }
        }
        else
        {
            Result = Parser->LoadFile(IniFile, (Flags & 1) != 0 ? 1u : 0u);
        }

        if (bParsed && Result == GR_OK)
        {
            LoadConfiguration();
            return Result;
        }
        FDUMP(kFdumpWarning, GWarningFormat, GDacomSourceFile, 0x2e6, "DACOM: SetINIConfig: unable to initialize parser");
        return Result;
    }

    // Retail FUN_065b2b20: [DACOM] DllPath / IgnoreDACOMEnv, the DACOM environment variable,
    // then [Libraries].
    bool FCOManager::LoadConfiguration()
    {
        if (bInitialized)
            return bInitialized;

        char Drive[0x20];
        char BasePath[0x104];
        char Value[0x400];
        char ModulePath[0x104];
        char Directory[0x104];
        char Message[0x2000];

        bool bUseEnvironment = true;
        void* Section = Parser->OpenSection("DACOM", 3);
        if (Section != nullptr)
        {
            if (Parser->GetString(Section, "DllPath", Value, 0x400) != 0)
            {
                GetModuleFileNameA(nullptr, ModulePath, 0x104);
                _splitpath(ModulePath, Drive, Directory, nullptr, nullptr);
                _makepath(BasePath, Drive, Directory, nullptr, nullptr);

                if (Value[0] == '\\' || Value[0] == '/' || Value[1] == ':')
                {
                    FreeString(DllPath);
                    DllPath = DuplicateString(Value);
                }
                else
                {
                    // Relative to the exe directory: drop its trailing separator, climb one
                    // directory per leading "..\", skip ".\". A value like ".x" never advances
                    // the cursor and loops forever, as retail does.
                    char* Tail = BasePath + std::strlen(BasePath) - 1;
                    if (*Tail == '/' || *Tail == '\\')
                        *Tail = '\0';
                    const char* Cursor = Value;
                    if (Value[0] == '.')
                    {
                        do
                        {
                            if (Cursor[1] == '.')
                            {
                                if (Tail != BasePath)
                                {
                                    for (;;)
                                    {
                                        if (*Tail == '/' || *Tail == '\\')
                                            break;
                                        --Tail;
                                        if (Tail == BasePath)
                                            break;
                                    }
                                }
                                if (Tail == nullptr)
                                {
                                    // Retail keeps this branch although Tail always
                                    // points into BasePath.
                                    FDUMP(kFdumpError, GErrorFormat, GDacomSourceFile, 0x328,
                                          "DllPath key in ini file specifies invalid path");
                                    std::strcpy(BasePath, "\\");
                                    Tail = BasePath;
                                    Cursor += 3;
                                }
                                else
                                {
                                    *Tail = '\0';
                                    Cursor += 3;
                                }
                            }
                            else if (Cursor[1] == '\\' || Cursor[1] == '/')
                            {
                                Cursor += 2;
                            }
                        } while (*Cursor == '.');
                    }
                    std::strcat(BasePath, "\\");
                    std::strcat(BasePath, Cursor);
                    // Retail does not free the previous DllPath here.
                    DllPath = DuplicateString(BasePath);
                }
            }

            if (Parser->GetString(Section, "IgnoreDACOMEnv", Value, 0x400) != 0)
            {
                if (_strnicmp(Value, "true", std::strlen("true")) == 0)
                    bUseEnvironment = false;
                else if (_strnicmp(Value, "false", std::strlen("false")) != 0 && MsvcrtAtoi(Value) != 0)
                    bUseEnvironment = false;
            }
        }

        if (bUseEnvironment)
        {
            const char* Environment = getenv("DACOM");
            if (Environment != nullptr)
            {
                FreeString(DllPath);
                DllPath = DuplicateString(Environment);
            }
        }

        FDUMP(kFdumpNotice, GNoticeFormat, GDacomSourceFile, 0x354,
              FormatDumpText(Message, "DACOM: initialize: dllpath: '%s'\n", DllPath));
        if (!LoadLibraries())
        {
            FDUMP(kFdumpWarning, GWarningFormat, GDacomSourceFile, 0x357,
                  "DACOM: initialize: unable to load libraries from [Libraries]");
            return false;
        }
        bInitialized = true;
        return true;
    }

    // Retail FUN_065b2eb0: one AddLibrary per [Libraries] line (first word of the line).
    bool FCOManager::LoadLibraries()
    {
        bool bLoaded = false;
        void* Section = Parser->OpenSection("Libraries", 3);
        if (Section == nullptr)
        {
            FDUMP(kFdumpError, GErrorFormat, GDacomSourceFile, 0x369,
                  "DACOM: load_libraries: [Libraries] group not found in INI\n");
            return bLoaded;
        }
        FDUMP(kFdumpNotice, GNoticeFormat, GDacomSourceFile, 0x370,
              "DACOM: initialize: Loading DLL's from [Libraries] group.\n");

        char Line[0x104];
        int LineIndex = 1;
        if (Parser->ReadLine(Section, 0, Line, 0x104) == 0)
            return bLoaded;
        do
        {
            char* Cursor = Line;
            char Ch = *Cursor;
            if (Ch != '\0')
            {
                while (Ch == ' ' || Ch == '\t' || Ch == '\n' || Ch == '\r')
                {
                    Ch = *++Cursor;
                    if (Ch == '\0')
                        break;
                }
            }

            char* Start = Cursor;
            Ch = *Cursor;
            if (Ch != ';')
            {
                if (Ch == '"')
                {
                    // Retail tests for the closing quote before advancing, so it stops on the
                    // opening one and the name becomes the single character '"'.
                    for (;;)
                    {
                        if (Ch == '"')
                            break;
                        Ch = *++Cursor;
                        if (Ch == '\0')
                            break;
                    }
                    Cursor[1] = '\0';
                }
                else
                {
                    while (Ch != '\0' && Ch != ' ' && Ch != '\t' && Ch != ';' && Ch != '\n' && Ch != '\r')
                        Ch = *++Cursor;
                    *Cursor = '\0';
                }
                if (AddLibrary(Start) >= 0)
                    bLoaded = true;
            }
        } while (Parser->ReadLine(Section, LineIndex++, Line, 0x104) != 0);
        return bLoaded;
    }

    // Retail FUN_065b3210: frees the library records (no FreeLibrary) and destroys every
    // registry link (factories released). The parser and DllPath are left alone.
    void FCOManager::TearDown()
    {
        while (!Libraries.empty())
        {
            FreeString(Libraries.front().Name);
            Libraries.front().Name = nullptr;
            Libraries.pop_front();
        }
        for (FComponentRegistry::iterator Bucket = Registry.begin(); Bucket != Registry.end(); ++Bucket)
        {
            FFactoryLinkList& Links = Bucket->second;
            while (!Links.empty())
            {
                DestroyLink(Links.front());
                Links.pop_front();
            }
        }
        Registry.clear();
    }

    // Retail DAT_065b8a40 (the manager, constructed in place) and its once-bit DAT_065b8a38.
    // The object is never destroyed; FUN_065b3210 runs at exit instead.
    alignas(FCOManager) unsigned char GManagerStorage[sizeof(FCOManager)];
    bool GbManagerConstructed = false;

    FCOManager* GetManager() { return reinterpret_cast<FCOManager*>(GManagerStorage); }

    void __cdecl TearDownManager() { GetManager()->TearDown(); }
}

// Retail FUN_065b31a0.
BOOL APIENTRY DllMain(HMODULE Module, DWORD Reason, LPVOID /*Reserved*/)
{
    if (Reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(Module);
        FDUMP = DefaultDump;
        // FUN_065b5c40. This constructs the COManager (DACOM_Acquire) while dacom.dll attaches.
        RegisterRegExpComponent();
    }
    return TRUE;
}

unsigned long __cdecl DACOM_CRC::GetCRC32(const char* Str)
{
    // Retail FUN_065b60f0 (export thunk 065b4380).
    if (Str == nullptr)
        return 0;
    unsigned int Crc = 0xFFFFFFFFu;
    for (const char* Cursor = Str; *Cursor != '\0'; ++Cursor)
        Crc = StepCrc(Crc, *Cursor);
    return ~Crc;
}

unsigned long __cdecl DACOM_CRC::GetCRC32(const char* Begin, const char* End)
{
    // Retail FUN_065b60b0 (export thunk 065b4390) answers 0 for an empty range, but its loop
    // (065b60c0..065b60e2) has no end test, so a non-empty range runs until it faults. The port
    // stops at End and returns the complemented CRC like the string overload; the empty range
    // still gives 0 (~0xFFFFFFFF). No module calls it.
    if (Begin == End)
        return 0;
    unsigned int Crc = 0xFFFFFFFFu;
    for (const char* Cursor = Begin; Cursor != End; ++Cursor)
        Crc = StepCrc(Crc, *Cursor);
    return ~Crc;
}

unsigned long __cdecl DACOM_CRC::GetContinuedCRC32(unsigned long InitialCrc, const char* Str)
{
    // Retail FUN_065b6140 (export thunk 065b43a0).
    if (Str == nullptr)
        return InitialCrc;
    unsigned int Crc = ~(unsigned int)InitialCrc;
    for (const char* Cursor = Str; *Cursor != '\0'; ++Cursor)
        Crc = StepCrc(Crc, *Cursor);
    return ~Crc;
}

unsigned long __cdecl DACOM_CRC::GetContinuedCRC32(unsigned long InitialCrc, char Ch)
{
    // Retail FUN_065b6190 (export thunk 065b43b0).
    return ~StepCrc(~(unsigned int)InitialCrc, Ch);
}

int __cdecl DACOM_CRC::CompareStringsI(const char* A, const char* B)
{
    // Retail 065b43c0: JMP _stricmp.
    return _stricmp(A, B);
}

// Retail 065b5e60, exported as "stricmp": fold table DAT_065b8428 (ASCII only), result -1/0/1.
extern "C" int __cdecl DacomStricmp(const char* A, const char* B)
{
    const unsigned char* Left = reinterpret_cast<const unsigned char*>(A);
    const unsigned char* Right = reinterpret_cast<const unsigned char*>(B);
    for (;;)
    {
        const unsigned char LeftCh = FoldStricmpChar(*Left);
        const unsigned char RightCh = FoldStricmpChar(*Right);
        if (LeftCh != RightCh)
            return LeftCh < RightCh ? -1 : 1;
        if (LeftCh == 0)
            return 0;
        ++Left;
        ++Right;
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
    if (!GbManagerConstructed)
    {
        GbManagerConstructed = true;
        new (GManagerStorage) FCOManager();
        atexit(TearDownManager);
    }
    return GetManager();
}

// Retail 065b3320. The outputs are zeroed first; the version reported is the PRODUCT
// version (VS_FIXEDFILEINFO +0x10/+0x14). A failed VerQueryValueA leaks the block, as retail.
extern "C" GENRESULT __cdecl DACOM_GetDllVersion(const char* Module, unsigned int* Major,
                                                 unsigned int* Minor, unsigned int* Build)
{
    *Major = 0;
    *Minor = 0;
    *Build = 0;

    HMODULE ModuleHandle = GetModuleHandleA(Module);
    if (ModuleHandle == nullptr)
        return GR_GENERIC;

    char Path[0x104];
    if (GetModuleFileNameA(ModuleHandle, Path, 0x104) == 0)
        return GR_GENERIC;

    DWORD Handle = 0;
    const DWORD Size = GetFileVersionInfoSizeA(Path, &Handle);
    if (Size == 0)
        return GR_GENERIC;

    unsigned char* Block = new unsigned char[Size];
    if (!GetFileVersionInfoA(Path, 0, Size, Block))
    {
        delete[] Block;
        return GR_GENERIC;
    }

    VS_FIXEDFILEINFO* Info = nullptr;
    UINT InfoLength = 0;
    if (!VerQueryValueA(Block, "\\", reinterpret_cast<void**>(&Info), &InfoLength))
        return GR_GENERIC;

    const VS_FIXEDFILEINFO Fixed = *Info;
    delete[] Block;
    *Major = HIWORD(Fixed.dwProductVersionMS);
    *Minor = LOWORD(Fixed.dwProductVersionMS);
    *Build = LOWORD(Fixed.dwProductVersionLS);
    return GR_OK;
}

// Retail 065b3460.
extern "C" GENRESULT __cdecl DACOM_GetVersion(unsigned int* Major, unsigned int* Minor,
                                              unsigned int* Build)
{
    char Message[0x2000];
    const GENRESULT Result = DACOM_GetDllVersion("DACOM.DLL", Major, Minor, Build);
    if (Result >= 0)
    {
        FDUMP(kFdumpNotice, GNoticeFormat, GDacomSourceFile, 0x457,
              FormatDumpText(Message, "Current DACOM.DLL version: %d.%d.%d\n", *Major, *Minor, *Build));
        FDUMP(kFdumpNotice, GNoticeFormat, GDacomSourceFile, 0x458,
              FormatDumpText(Message, " Compiled against version: %d.%d.%d\n", 1, 0xb, 0xad));
    }
    return Result;
}
