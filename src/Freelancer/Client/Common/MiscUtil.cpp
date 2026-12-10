// Client utilities: the FmtStr formatter that expands a mad-lib template against universe, good
// and reputation data, grouped-number text, texture and material library loading, the engine
// instance loader, and a sphere-in-view test.
//
// The formatter is described in MiscUtil.h.
//
// Retail: freelancer.exe, Client\cmn\MiscUtil.cpp.

#include "MiscUtil.h"
#include "Port/MsvcrtCompat.h" // MsvcrtWtoi: retail MSVCRT.DLL wraps mod 2^32, the UCRT saturates

#include "GameFlow/AnimScriptSet.h"

#include "DALib/DALib.h"
#include "Common/Archetype.h"
#include "Common/Csys.h"
#include "Common/GoodList.h"
#include "Common/CmnMisc.h"
#include "Common/Reputation.h"
#include "Common/Universe.h"
#include "DACOM/DACOM.h"
#include "EngBase/EngBase.h"
#include "Common/Fonts/IDsStrings.h"
#include "Shading/Shading.h"
#include "X86Math/X86Math.h"
#include "Resources/StringIDs.h"

#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

// Constants local to this file.
namespace
{
    char const* const g_MiscUtilCpp = "E:\\FL\\Scratch\\Source\\Client\\cmn\\MiscUtil.cpp";
    char const* const g_FailedToLoadIDs = "%s(%d) : *** WARNING: Failed to load ids: %u";

    // The string ids MiscUtilSprintf writes for its escapes. A variant table holds one copy of
    // the names per variant digit (the `vN` suffix), STRIDE ids apart.

    // resources.dll's second single-space string: a %s that names it writes nothing.
    const unsigned SKIPPED_SPACE_IDS = 2;

    // %F: the faction names ("Liberty Navy" first) and their variant table.
    const unsigned FACTION_NAME_IDS_FIRST = 0x300ee;
    const unsigned FACTION_NAME_COUNT = 100;
    const unsigned FACTION_VARIANT_IDS_FIRST = 0x503e8;
    const int FACTION_VARIANT_STRIDE = 100;

    // %Z: the zone names ("Badlands" first) and their variant table, which starts with its own
    // "Sector" and has the zone names right after it.
    const unsigned ZONE_NAME_IDS_FIRST = 0x3fc58;
    const unsigned ZONE_NAME_COUNT = 0xc7;
    const unsigned ZONE_VARIANT_IDS_SECTOR = 0x50fa0;
    const unsigned ZONE_VARIANT_IDS_FIRST = 0x50fa1;
    const int ZONE_VARIANT_STRIDE = 200;

    // %Z without a zone: a grid cell id up to GRID_CELL_MAX is written as a digit "0".."7"
    // (IDS_ZERO on) from its low three bits and a letter "A".."H" from the next three.
    const unsigned GRID_CELL_MAX = 0x3f;
    const unsigned IDS_LETTER_A = 0x506;

    // %I and %L: the installation ("Weapons Platform" first) and loot ("Escape Pod" first)
    // names, 100 per variant.
    const unsigned INSTALLATION_NAME_IDS_FIRST = 0x507d0;
    const unsigned LOOT_NAME_IDS_FIRST = 0x50bb8;
    const unsigned TYPE_NAME_COUNT = 100;
} // namespace

// Retail: 0x0041c940
FmtStr::Val const* FmtStr::FindVal(unsigned char index, unsigned short code) const
{
    for (FmtStr::Val const* node = m_Head; node != nullptr; node = node->Next)
    {
        if (node->TypeTag == code && node->Flags == index)
            return node;
    }
    return nullptr;
}

// Retail: 0x0041c770
wchar_t const* MiscUtilLoadIDsCopy(wchar_t** out, unsigned ids)
{
    wchar_t text[0x400];
    if (GetIDsStringWWithRawFallback(ids, text, 0x400) == 0)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Failed to find string resource %d\n", g_MiscUtilCpp,
              0xf1, ids);
    }
    return MallocWstrcpy(out, text);
}

// Retail: 0x0041c7e0
int MiscUtilLoadTextureLibrary(char const* file)
{
    // As in the original, group is not initialised first, so a failing load hands back
    // whatever LoadTextureGroup left there. The file system is not checked for null.
    IFileSystem* fileSystem = nullptr;
    DAEngineCreateFilesystem(file, &fileSystem, "UTF");
    int group;
    DALib::g_TextureLib->LoadTextureGroup(fileSystem, &group);
    DAEngineReleaseFilesystem(&fileSystem);
    return group;
}

// Retail: 0x0041c830
void MiscUtilReleaseTextureLibrary(int group)
{
    // The result is dropped.
    DALib::g_TextureLib->GarbageCollect(group);
}

// Retail: 0x0041c850
int MiscUtilLoadMaterialLibrary(char const* file)
{
    // group is -1 before the load. A null implementation lets Common pick the file system. None
    // of the results is checked.
    IFileSystem* fileSystem = nullptr;
    unsigned long group = 0xffffffff;
    DAEngineCreateFilesystem(file, &fileSystem, nullptr);
    DALib::g_MaterialLib->LoadFromFileSystem(fileSystem, &group);
    // The third argument carries 1.0f as its bit pattern.
    DALib::g_MaterialLib->ApplyVerifyGroup((int)group, nullptr, BitCast<void*>(1.0f));
    DALib::g_MaterialLib->ResolveTexturesGroup((int)group, 0.0f);
    DAEngineReleaseFilesystem(&fileSystem);
    return (int)group;
}

// Retail: 0x0041d5b0
void MiscUtilAppendIDs(wchar_t** cursor, wchar_t* end, unsigned ids)
{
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

// Retail: 0x004779a0
void FormatGroupedNumber(wchar_t* out, int value, int prefixIDs)
{
    if (prefixIDs < 0)
        GetIDsStringWWithRawFallback(IDS_DOLLAR_SIGN, out, 0xff);
    else if (prefixIDs != 0)
        GetIDsStringWWithRawFallback((unsigned)prefixIDs, out, 0xff);
    else
        out[0] = L'\0';

    if (value == 0)
    {
        wcscat(out, L"0");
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
            // "%03d" once a group has been written, "%d" before.
            swprintf(text, 64, started ? L"%03d" : L"%d", group);
            wcscat(out, text);
            if (divisor > 1)
                wcscat(out, L",");
            value -= group * divisor;
            started = true;
        }
        divisor /= 1000;
    } while (divisor > 0);
}

// Retail: 0x0041d440
void MiscUtilAppendRepInstanceName(int repID, wchar_t** cursor, wchar_t* end)
{
    // end is never read: the copy is an unbounded wcscpy, as in the original.
    (void)end;

    FmtStr name1;
    FmtStr name2;
    wchar_t rebuilt[0x18];
    // The original leaves this local unset, so a miss in GetName reads whatever the stack held;
    // here it starts null, which steers that case into the rebuild branch.
    wchar_t const* displayName = nullptr;

    Reputation::Vibe::GetName(repID, name1, name2, displayName);
    if (displayName == nullptr || displayName[0] == L'\0')
    {
        name2.Sprintf(rebuilt, 0x18);
        Reputation::Vibe::SetName(repID, name1, name2, rebuilt);
        displayName = rebuilt;
    }

    size_t const length = wcslen(displayName);
    wcscpy(*cursor, displayName);
    *cursor += length;
}

// Retail: 0x0041c970
int FmtStr::Sprintf(wchar_t* dest, int destChars) const
{
    wchar_t* const end = dest + destChars;
    if (end == dest)
        return 0;
    *dest = L'\0';
    if (m_MadLibID == 0)
        return 0;

    bool percent = false;
    wchar_t number[32];
    wchar_t digits[64];
    wchar_t templateObject[0x1000];
    GetIDsStringWWithRawFallback(m_MadLibID, templateObject, 0x1000); // result unused

    wchar_t* cursor = dest;
    wchar_t const* source = templateObject;
    for (;;)
    {
        if (cursor >= end)
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: FmtStr::sprintf(): mad_lib %u (%S) was too long, please shorten",
                  g_MiscUtilCpp, 0x1d3, m_MadLibID, dest);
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
                // The 63rd digit is stored but source is not stepped past it.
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
            FmtStr::Val const* val = FindVal(index, code);
            if (val == nullptr)
                break;
            unsigned const ids = val->Value;
            if (ids == SKIPPED_SPACE_IDS)
                break;
            MiscUtilAppendIDs(&cursor, end, ids);
            break;
        }

        case L'd':
        {
            FmtStr::Val const* val = FindVal(index, code);
            if (val == nullptr)
                break;
            FormatGroupedNumber(number, (int)val->Value, 0x1f);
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
            FmtStr::Val const* val = FindVal(index, code);
            if (val == nullptr)
                break;
            Universe::ISystem const* system =
                Universe::GetSystem(val->Value);
            if (system == nullptr)
                break;
            MiscUtilAppendIDs(&cursor, end, (unsigned)system->GetStridName());
            break;
        }

        case L'B':
        {
            FmtStr::Val const* val = FindVal(index, code);
            if (val == nullptr)
                break;
            Universe::IBase const* base =
                Universe::GetBase(val->Value);
            if (base == nullptr)
                break;
            // Universe::IBase is a plain record, so StridName is read directly.
            MiscUtilAppendIDs(&cursor, end, (unsigned)base->StridName);
            break;
        }

        case L'R':
        {
            FmtStr::Val const* val = FindVal(index, code);
            if (val == nullptr)
                break;
            MiscUtilAppendRepInstanceName((int)val->Value,
                                          &cursor, end);
            break;
        }

        case L'F':
        {
            FmtStr::Val const* val = FindVal(index, code);
            if (val == nullptr)
                break;
            unsigned const name =
                Reputation::GetName(val->Value);
            if (name == 0xffffffff)
                break;
            if (variant < 0)
            {
                MiscUtilAppendIDs(&cursor, end, name);
                break;
            }
            // The faction's variant name table.
            unsigned const offset = name - FACTION_NAME_IDS_FIRST;
            if (offset >= FACTION_NAME_COUNT)
                break;
            MiscUtilAppendIDs(&cursor, end,
                              (unsigned)(variant * FACTION_VARIANT_STRIDE) + offset +
                                  FACTION_VARIANT_IDS_FIRST);
            break;
        }

        case L'G':
        {
            FmtStr::Val const* val = FindVal(index, code);
            if (val == nullptr)
                break;
            CGoodInfo const* good =
                GoodList::FindByID(val->Value);
            if (good == nullptr)
                break;
            MiscUtilAppendIDs(&cursor, end, (unsigned)good->IDsName);
            break;
        }

        case L'N':
        {
            FmtStr::Val const* val = FindVal(index, code);
            if (val == nullptr)
                break;
            FmtStr::NavMarker const* marker = val->Marker;
            if (marker == nullptr)
                break;
            MiscUtilAppendIDs(&cursor, end, marker->Field04);
            break;
        }

        case L'Z':
        {
            FmtStr::Val const* val = FindVal(index, code);
            if (val == nullptr)
                break;
            unsigned const zoneID = val->Value;
            Universe::IZone const* zone = Universe::GetZone(zoneID);
            if (variant < 0)
            {
                if (zone != nullptr)
                {
                    MiscUtilAppendIDs(&cursor, end, (unsigned)zone->GetName());
                    break;
                }
                // No zone -- a grid cell id: IDS_SECTOR_PREFIX, IDS_BLANK, digit, letter.
                if (zoneID > GRID_CELL_MAX)
                    break;
                MiscUtilAppendIDs(&cursor, end, IDS_SECTOR_PREFIX);
                MiscUtilAppendIDs(&cursor, end, IDS_BLANK);
                MiscUtilAppendIDs(&cursor, end, (zoneID & 7) + IDS_ZERO);
                MiscUtilAppendIDs(&cursor, end, ((zoneID >> 3) & 7) + IDS_LETTER_A);
                break;
            }
            if (zone != nullptr)
            {
                unsigned const offset = (unsigned)zone->GetName() - ZONE_NAME_IDS_FIRST;
                if (offset >= ZONE_NAME_COUNT)
                    break;
                MiscUtilAppendIDs(&cursor, end,
                                  (unsigned)(variant * ZONE_VARIANT_STRIDE) + offset +
                                      ZONE_VARIANT_IDS_FIRST);
                break;
            }
            if (zoneID > GRID_CELL_MAX)
                break;
            MiscUtilAppendIDs(&cursor, end,
                              (unsigned)(variant * ZONE_VARIANT_STRIDE) + ZONE_VARIANT_IDS_SECTOR);
            MiscUtilAppendIDs(&cursor, end, IDS_BLANK);
            MiscUtilAppendIDs(&cursor, end, (zoneID & 7) + IDS_ZERO);
            MiscUtilAppendIDs(&cursor, end, ((zoneID >> 3) & 7) + IDS_LETTER_A);
            break;
        }

        case L'!':
        {
            FmtStr::Val const* val = FindVal(index, code);
            if (val == nullptr || val->Subtree == nullptr)
                break;
            int const written = val->Subtree->Sprintf(cursor, (int)(end - cursor));
            cursor += written;
            break;
        }

        case L'I':
        case L'L':
        {
            FmtStr::Val const* val = FindVal(index, code);
            if (val == nullptr)
                break;
            unsigned const id = val->Value;
            if (id >= TYPE_NAME_COUNT)
                break;
            unsigned const page = variant > 0 ? (unsigned)variant : 0;
            unsigned const base = code == L'I' ? INSTALLATION_NAME_IDS_FIRST : LOOT_NAME_IDS_FIRST;
            MiscUtilAppendIDs(&cursor, end, page * TYPE_NAME_COUNT + id + base);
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

// Retail: 0x0041c540
InstanceIndex MiscUtilLoadEngineInstance(char const* file, IFileSystem* /*Data*/, AnimScriptSet* scripts,
                                 void* /*Unused*/,
                                 Archetype::CliVc6Vector<Archetype::CliMaterialPathPair> const*
                                     materialPaths,
                                 std::vector<Archetype::CliMaterialEntry*>* entries,
                                 long* outHandle)
{
    InstanceIndex instance = INVALID_INSTANCE_INDEX;
    NameKey key;
    key.Name = file;
    key.CRC = DACOM_CRC::GetCRC32(file);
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

        // The scripts through a fresh file system, which is not tested, as in the original.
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

    // The entries are appended to entries, the file's own first, or each released.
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

// Variables local to this file.
namespace
{
    // This file's 3DMathEngine, acquired by MiscUtilSphereInView on first use.
    CI3DMathEngine* g_MiscUtilMath = nullptr;
} // namespace

// Retail: 0x0041c8d0
bool MiscUtilSphereInView(ICamera* camera, Vector const* center, float radius)
{
    Transform const* const view = camera->GetViewTransform();
    if (g_MiscUtilMath == nullptr)
        g_MiscUtilMath = Acquire3DMathEngine();
    Vector inView;
    g_MiscUtilMath->TransformXform(inView, *view, *center);
    Vector local;
    local = inView;
    return camera->ClassifySphere(&local, radius) >= SPHERE_STRADDLING;
}
