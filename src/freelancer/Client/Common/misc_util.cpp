// Client utilities: the FmtStr formatter that expands a mad-lib template against universe, good
// and reputation data, grouped-number text, texture and material library loading, the engine
// instance loader, and a sphere-in-view test.
//
// The formatter is described in misc_util.h.
//
// Retail: freelancer.exe, Client\cmn\MiscUtil.cpp.

#include "Common/misc_util.h"
#include "msvcrt_compat.h" // MsvcrtWtoi: retail MSVCRT.DLL wraps mod 2^32, the UCRT saturates

#include "GameFlow/anim_script_set.h"

#include "DALib.h"
#include "common_archetype.h"
#include "common_csys.h" // Acquire3DMathEngine
#include "common_goods.h"
#include "common_misc.h"
#include "common_reputation.h"
#include "common_universe.h"
#include "dacom.h"
#include "engine/engbase.h"
#include "Common/Fonts/ids_strings.h"
#include "render/shading.h" // ITextureLibrary2 (FUN_0041c7e0 / FUN_0041c830)
#include "x86math.h"
#include "string_ids.h"

#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

namespace
{
    char const* const g_MiscUtilCpp = "E:\\FL\\Scratch\\Source\\Client\\cmn\\MiscUtil.cpp";
    char const* const g_FailedToLoadIDs = "%s(%d) : *** WARNING: Failed to load ids: %u";
}

FmtStr::Val const* FmtStrFindVal(FmtStr const* fmt, unsigned char index, unsigned short code)
{
    // 0041c940.
    for (FmtStr::Val const* node = fmt->m_Head; node != nullptr; node = node->m_Next)
    {
        if (node->m_TypeTag == code && node->m_Flags == index)
            return node;
    }
    return nullptr;
}

wchar_t const* MiscUtilLoadIDsCopy(wchar_t** out, unsigned ids)
{
    // 0041c770.
    wchar_t text[0x400]; // local_800
    if (GetIDsStringWWithRawFallback(ids, text, 0x400) == 0)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Failed to find string resource %d\n", g_MiscUtilCpp,
              0xf1, ids);
    }
    return MallocWstrcpy(out, text);
}

int MiscUtilLoadTextureLibrary(char const* file)
{
    // 0041c7e0. The out slot of TextureLib slot 5 is the local the prologue's PUSH ECX made; it
    // is not initialised first, so a failing load hands back whatever slot 5 left there. The
    // file system is not checked for null.
    IFileSystem* fileSystem = nullptr;
    DAEngineCreateFilesystem(file, &fileSystem, "UTF");
    int group;
    DALib::g_TextureLib->LoadTextureGroup(fileSystem, &group);
    DAEngineReleaseFilesystem(&fileSystem);
    return group;
}

void MiscUtilReleaseTextureLibrary(int group)
{
    // 0041c830: TextureLib slot 7 (+0x1c), the result dropped.
    DALib::g_TextureLib->GarbageCollect(group);
}

int MiscUtilLoadMaterialLibrary(char const* file)
{
    // 0041c850. The file system lands in the argument's own stack slot; the group local is -1
    // before the load. Implementation 0 lets Common pick the file system. None of the results
    // is checked.
    IFileSystem* fileSystem = nullptr;
    unsigned long group = 0xffffffff;
    DAEngineCreateFilesystem(file, &fileSystem, nullptr);
    DALib::g_MaterialLib->LoadFromFileSystem(fileSystem, &group);            // slot 8 (+0x20)
    DALib::g_MaterialLib->ApplyVerifyGroup((int)group, nullptr, // slot 11 (+0x2c)
                                         reinterpret_cast<void*>(0x3f800000));
    DALib::g_MaterialLib->ResolveTexturesGroup((int)group, 0.0f); // slot 12 (+0x30)
    DAEngineReleaseFilesystem(&fileSystem);
    return (int)group;
}

void MiscUtilAppendIDs(wchar_t** cursor, wchar_t* end, unsigned ids)
{
    // 0041d5b0.
    int const copied = (int)(
        GetIDsStringWWithRawFallback(ids, *cursor, (int)(end - *cursor)));
    if (copied == 0)
        g_Fdump(FDUMP_WARNING, g_FailedToLoadIDs, g_MiscUtilCpp, 0x18c, ids);
    *cursor += copied;
    if (end == *cursor)
    {
        *cursor -= 1;
        **cursor = L'\0';
        *cursor += 1;
    }
}

void FormatGroupedNumber(wchar_t* out, int value, int prefixIDs)
{
    // 004779a0.
    if (prefixIDs < 0)
        GetIDsStringWWithRawFallback(IDS_DOLLAR_SIGN, out, 0xff);
    else if (prefixIDs != 0)
        GetIDsStringWWithRawFallback((unsigned)prefixIDs, out, 0xff);
    else
        out[0] = L'\0';

    if (value == 0)
    {
        wcscat(out, L"0"); // DAT_005d0ed8
        return;
    }

    int divisor = 1000000;
    bool started = false;
    do
    {
        if (value >= divisor || started)
        {
            int const group = value / divisor;
            wchar_t text[64];
            // u"%03d" 005d0ecc once a group has been written, u"%d" 005d0ec4 before.
            swprintf(text, 64, started ? L"%03d" : L"%d", group);
            wcscat(out, text);
            if (divisor > 1)
                wcscat(out, L","); // DAT_005d0ec0
            value -= group * divisor;
            started = true;
        }
        divisor /= 1000;
    } while (divisor > 0);
}

void MiscUtilAppendRepInstanceName(int repID, wchar_t** cursor, wchar_t* end)
{
    // 0041d440. End (the third argument) is never read: the copy is an unbounded wcscpy.
    (void)end;

    FmtStr name1;
    FmtStr name2;
    wchar_t rebuilt[0x18];
    // Retail does not initialise this local; on a miss GetName leaves it untouched and retail
    // reads whatever the stack held. Null steers that case into the rebuild branch.
    wchar_t const* displayName = nullptr;

    Reputation::Vibe::GetName(repID, name1, name2, displayName);
    if (displayName == nullptr || displayName[0] == L'\0')
    {
        FmtStrSprintf(&name2, rebuilt, 0x18);
        Reputation::Vibe::SetName(repID, name1, name2, rebuilt);
        displayName = rebuilt;
    }

    size_t const length = wcslen(displayName);
    wcscpy(*cursor, displayName);
    *cursor += length;
}

int FmtStrSprintf(FmtStr const* fmt, wchar_t* dest, int destChars)
{
    // 0041c970.
    wchar_t* const end = dest + destChars;
    if (end == dest)
        return 0;
    *dest = L'\0';
    if (fmt->m_MadLibID == 0)
        return 0;

    bool percent = false;
    wchar_t number[32];
    wchar_t digits[64];
    wchar_t templateObject[0x1000];
    GetIDsStringWWithRawFallback(fmt->m_MadLibID, templateObject, 0x1000); // result unused

    wchar_t* cursor = dest;
    wchar_t const* source = templateObject;
    for (;;)
    {
        if (cursor >= end)
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: FmtStr::sprintf(): mad_lib %u (%S) was too long, please shorten",
                  g_MiscUtilCpp, 0x1d3, fmt->m_MadLibID, dest);
            break;
        }

        wchar_t const code = *source;
        if (code == L'\0')
            break;
        ++source;

        if (code == L'%')
        {
            percent = true;
            continue;
        }

        if (!percent)
        {
            *cursor = code;
            ++cursor;
            if (cursor == end)
                break;
            *cursor = L'\0';
            continue;
        }

        // "%<code><index digits>[v<digit>]".
        percent = false;
        unsigned digitCount = 0;
        wchar_t next = *source;
        if (next >= L'0')
        {
            for (;;)
            {
                if (next > L'9')
                    break;
                digits[digitCount] = next;
                ++digitCount;
                // The 63rd digit is stored but Source is not stepped past it.
                if (digitCount >= 0x3f)
                    break;
                next = source[1];
                ++source;
                if (next < L'0')
                    break;
            }
        }
        digits[digitCount] = L'\0';
        unsigned char const index = (unsigned char)MsvcrtWtoi(digits);

        int variant = -1;
        if (*source == L'v')
        {
            // The low byte of the next character, compared signed.
            signed char const variantChar = (signed char)source[1];
            if (variantChar >= '0' && variantChar <= '9')
            {
                source += 2;
                variant = variantChar - '0';
            }
        }

        switch (code)
        {
        case L's':
        {
            FmtStr::Val const* val = FmtStrFindVal(fmt, index, code);
            if (val == nullptr)
                break;
            unsigned const ids = val->value;
            if (ids == 2)
                break;
            MiscUtilAppendIDs(&cursor, end, ids);
            break;
        }

        case L'd':
        {
            FmtStr::Val const* val = FmtStrFindVal(fmt, index, code);
            if (val == nullptr)
                break;
            FormatGroupedNumber(number, (int)val->value, 0x1f);
            size_t const length = wcslen(number);
            if (cursor + length < end)
            {
                wcscat(cursor, number);
                cursor += length;
            }
            break;
        }

        case L'S':
        {
            FmtStr::Val const* val = FmtStrFindVal(fmt, index, code);
            if (val == nullptr)
                break;
            Universe::ISystem const* system =
                Universe::GetSystem(val->value);
            if (system == nullptr)
                break;
            MiscUtilAppendIDs(&cursor, end, (unsigned)system->GetStridName()); // vtable +0xc
            break;
        }

        case L'B':
        {
            FmtStr::Val const* val = FmtStrFindVal(fmt, index, code);
            if (val == nullptr)
                break;
            Universe::IBase const* base =
                Universe::GetBase(val->value);
            if (base == nullptr)
                break;
            // Retail calls IBase vtable +0x8 (Common 0629fb90, returns strid_name at +0xc); the
            // port's Universe::IBase is a plain record, so the field is read directly.
            MiscUtilAppendIDs(&cursor, end, (unsigned)base->m_StridName);
            break;
        }

        case L'R':
        {
            FmtStr::Val const* val = FmtStrFindVal(fmt, index, code);
            if (val == nullptr)
                break;
            MiscUtilAppendRepInstanceName((int)val->value,
                                          &cursor, end);
            break;
        }

        case L'F':
        {
            FmtStr::Val const* val = FmtStrFindVal(fmt, index, code);
            if (val == nullptr)
                break;
            unsigned const name =
                Reputation::GetName(val->value);
            if (name == 0xffffffff)
                break;
            if (variant < 0)
            {
                MiscUtilAppendIDs(&cursor, end, name);
                break;
            }
            // The faction's variant name table.
            unsigned const offset = name - 0x300ee;
            if (offset >= 100)
                break;
            MiscUtilAppendIDs(&cursor, end, (unsigned)(variant * 100) + offset + 0x503e8);
            break;
        }

        case L'G':
        {
            FmtStr::Val const* val = FmtStrFindVal(fmt, index, code);
            if (val == nullptr)
                break;
            CGoodInfo const* good =
                GoodList::FindByID(val->value);
            if (good == nullptr)
                break;
            MiscUtilAppendIDs(&cursor, end, (unsigned)good->m_IDsName); // [+0x88]
            break;
        }

        case L'N':
        {
            FmtStr::Val const* val = FmtStrFindVal(fmt, index, code);
            if (val == nullptr)
                break;
            FmtStr::NavMarker const* marker = val->marker;
            if (marker == nullptr)
                break;
            MiscUtilAppendIDs(&cursor, end, marker->field04);
            break;
        }

        case L'Z':
        {
            FmtStr::Val const* val = FmtStrFindVal(fmt, index, code);
            if (val == nullptr)
                break;
            unsigned const zoneID = val->value;
            Universe::IZone const* zone = Universe::GetZone(zoneID);
            if (variant < 0)
            {
                if (zone != nullptr)
                {
                    MiscUtilAppendIDs(&cursor, end, (unsigned)zone->GetName()); // +0x84
                    break;
                }
                // No zone -- a grid cell id: ids 0x331b, ids 1, column, row.
                if (zoneID > 0x3f)
                    break;
                MiscUtilAppendIDs(&cursor, end, IDS_SECTOR_PREFIX);
                MiscUtilAppendIDs(&cursor, end, IDS_BLANK);
                MiscUtilAppendIDs(&cursor, end, (zoneID & 7) + 0x514);
                MiscUtilAppendIDs(&cursor, end, ((zoneID >> 3) & 7) + 0x506);
                break;
            }
            if (zone != nullptr)
            {
                unsigned const offset = (unsigned)zone->GetName() - 0x3fc58;
                if (offset >= 0xc7)
                    break;
                MiscUtilAppendIDs(&cursor, end, (unsigned)(variant * 200) + offset + 0x50fa1);
                break;
            }
            // Retail builds the inlined append's FDUMP severity with FUN_00411c50(0x10000, 2),
            // the same 0x100002 every other warning passes.
            if (zoneID > 0x3f)
                break;
            MiscUtilAppendIDs(&cursor, end, (unsigned)(variant * 200) + 0x50fa0);
            MiscUtilAppendIDs(&cursor, end, IDS_BLANK);
            MiscUtilAppendIDs(&cursor, end, (zoneID & 7) + 0x514);
            MiscUtilAppendIDs(&cursor, end, ((zoneID >> 3) & 7) + 0x506);
            break;
        }

        case L'!':
        {
            FmtStr::Val const* val = FmtStrFindVal(fmt, index, code);
            if (val == nullptr || val->subtree == nullptr)
                break;
            int const written = FmtStrSprintf(val->subtree, cursor,
                                              (int)(end - cursor));
            cursor += written;
            break;
        }

        case L'I':
        case L'L':
        {
            FmtStr::Val const* val = FmtStrFindVal(fmt, index, code);
            if (val == nullptr)
                break;
            unsigned const id = val->value;
            if (id >= 100)
                break;
            unsigned const page = variant > 0 ? (unsigned)variant : 0;
            unsigned const base = code == L'I' ? 0x507d0u : 0x50bb8u;
            MiscUtilAppendIDs(&cursor, end, page * 100 + id + base);
            break;
        }

        default: // the escape is consumed, nothing is written
            break;
        }
    }

    if (cursor >= end)
        cursor = end - 1;
    *cursor = L'\0';
    return (int)(cursor - dest);
}

InstanceIndex MiscUtilLoadEngineInstance(char const* file, IFileSystem* /*Data*/, AnimScriptSet* scripts,
                                 void* /*Unused*/,
                                 Archetype::CliVc6Vector<Archetype::CliMaterialPathPair> const*
                                     materialPaths,
                                 std::vector<Archetype::CliMaterialEntry*>* entries,
                                 long* outHandle)
{
    // FUN_0041c540.
    InstanceIndex instance = INVALID_INSTANCE_INDEX;
    EngineName key;
    key.text = file;
    key.crc = DACOM_CRC::GetCRC32(file);
    const ArchetypeIndex found = DALib::g_Engine->FindArchetype(&key);

    if (found != INVALID_ARCHETYPE_INDEX)
    {
        // Already loaded.
        if (outHandle != nullptr)
            *outHandle = reinterpret_cast<long>(found);
        const InstanceIndex created = DALib::g_Engine->CreateInstance(found, nullptr);
        DALib::g_Engine->ReleaseHandle(found);
        if (scripts == nullptr)
            return created;

        // The scripts through a fresh file system, which retail does not test.
        IFileSystem* filesys = nullptr;
        DAEngineCreateFilesystem(file, &filesys, nullptr);
        scripts->Load(reinterpret_cast<unsigned long>(DALib::g_Anim->OpenScript(filesys)));
        DAEngineReleaseFilesystem(&filesys);
        return created;
    }

    IFileSystem* filesys = nullptr;
    DAEngineCreateFilesystem(file, &filesys, nullptr);
    if (filesys == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: file (%s) does not exist.", g_MiscUtilCpp, 0xbe,
              file);
        return instance;
    }

    // The file's own material entry, then at most 5 listed extra files.
    Archetype::CliMaterialEntry* fileEntry =
        Archetype::ResolveMaterialEntryFromFs(filesys, file, true, 0xffffffff);
    Archetype::CliMaterialEntry* extraEntries[5];
    int const extraCount = Archetype::ResolveMaterialEntryList(materialPaths, extraEntries, 5);

    // A failed archetype load leaves the file system and the entries as
    // they are.
    long handle = 0;
    if (!Archetype::LoadMesh(filesys, &handle, nullptr))
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: couldnt load archetype (%s) .", g_MiscUtilCpp,
              0x96, file);
        return instance;
    }

    if (outHandle != nullptr)
        *outHandle = handle;
    instance = DALib::g_Engine->CreateInstance(handle, nullptr);
    DALib::g_Engine->ReleaseHandle(handle);

    if (scripts != nullptr)
        scripts->Load(reinterpret_cast<unsigned long>(DALib::g_Anim->OpenScript(filesys)));
    DAEngineReleaseFilesystem(&filesys);

    // The entries are appended to Entries, the file's own first, or each released
    // (FUN_0041b030).
    if (entries != nullptr)
    {
        entries->push_back(fileEntry);
        for (int index = 0; index < extraCount; ++index)
            entries->push_back(extraEntries[index]);
        return instance;
    }
    Archetype::ReleaseMaterialEntrySlot(&fileEntry);
    for (int index = 0; index < extraCount; ++index)
        Archetype::ReleaseMaterialEntrySlot(&extraEntries[index]);
    return instance;
}

namespace
{
    // DAT_00616720 -- this file's 3DMathEngine, acquired (FUN_005b73e0) by FUN_0041c8d0 on first
    // use.
    CI3DMathEngine* g_MiscUtilMath = nullptr;
}

// FUN_0041c8d0.
bool MiscUtilSphereInView(ICamera* camera, Vector const* center, float radius)
{
    const float* const view = reinterpret_cast<const float*>(camera->GetViewTransform());
    if (g_MiscUtilMath == nullptr)
        g_MiscUtilMath = Acquire3DMathEngine();
    Vector inView;
    g_MiscUtilMath->TransformXform(inView, *reinterpret_cast<Transform const*>(view), *center);
    Vector local;
    local = inView;
    return camera->ClassifySphere(&local, radius) >= SPHERE_STRADDLING;
}
