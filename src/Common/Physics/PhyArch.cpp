// PhyArch::LoadSurfaces: loads the collision surfaces of an archetype from its .sur file into
// the map of PhyArch::Part records, one per part.
//
// Called from Archetype::Root::load after the mesh is bound. The Part type and GetDefaultPart
// are declared in common_phyarch.h.
//
// Retail: Common.dll, Common\PhyArch.cpp.

#include "Common/PhyArch.h"

#include "Common/INIReader.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "ReadFile/ReadFile.h"
#include "DACOM/CallDacomStricmp.h"

#include <map>
#include <new>
#include <stdio.h>
#include <string.h>
#include <utility>
#include <vector>

// IVP's 16-byte aligned block allocator (FUN_06343fc0(size, align)) and its release
// (FUN_06343ff0): ivp_malloc_aligned / ivp_free_aligned.
#include "ivp_utility/ivp_malloc.h"
#include "ivp_collision/ivp_compact_surface.h" // max_deviation_and_size (+0x1c)

namespace
{
    // .rdata:0639b81c
    const char g_PhyArchSource[] = "E:\\FL\\Scratch\\Source\\Common\\PhyArch.cpp";
    // .rdata:0639b6f4: the only .sur version LoadSurfaces accepts.
    const float SUR_VERSION = 2.0f;

    typedef std::map<unsigned, PhyArch::Part> PartMap;

    // A compact surface's byte size: the dword at +0x1c, arithmetic shift right by 8.
    unsigned PhyArch_SurfaceByteSize(IVP_Compact_Surface const* surface)
    {
        int const sizeAndFlags = (int)surface->max_deviation_and_size;   // +0x1c
        return (unsigned)(sizeAndFlags >> 8);
    }

    // IFileSystem slot +0x14 with handle 0 and no position: Read(0, Buffer, Size, &Got, 0).
    int PhyArch_Read(IFileSystem* filesys, void* buffer, unsigned long size, unsigned long* got)
    {
        return filesys->Read(0, buffer, size, got, 0);
    }

    // The inline release every LoadSurfaces exit performs: `if (fs) fs->vtbl[2]()`.
    void PhyArch_Release(IFileSystem* filesys)
    {
        if (filesys != nullptr)
            filesys->Release();
    }
}

// FUN_0627f9b0
PhyArch::Part::Part()
    : m_NotFixed(1)
    , m_Surface(nullptr)
{
    // Retail quirk kept: both extents are left unwritten, so a part without an 'exts' chunk
    // keeps whatever the storage held.
}

// FUN_0626c600: the surface pointer is copied shallow; the hardpoint ids get a fresh vector.
PhyArch::Part::Part(Part const& other)
    : m_NotFixed(other.m_NotFixed)
    , m_Surface(other.m_Surface)
    , m_ExtentsMin(other.m_ExtentsMin)
    , m_ExtentsMax(other.m_ExtentsMax)
    , m_HardpointIDs(other.m_HardpointIDs)
{
}

// FUN_0627f9d0
PhyArch::Part::~Part()
{
    if (m_Surface != nullptr)
        ivp_free_aligned(m_Surface); // FUN_06343ff0
}

// FUN_0627fa90
PhyArch::Part& PhyArch::Part::operator=(Part const& other)
{
    // Retail quirk kept: no self-assignment test, so `a = a` frees the own surface and then
    // copies from the freed block. The pointer is not cleared here.
    if (m_Surface != nullptr)
        ivp_free_aligned(m_Surface); // FUN_06343ff0

    m_NotFixed = other.m_NotFixed;
    m_ExtentsMin = other.m_ExtentsMin;
    m_ExtentsMax = other.m_ExtentsMax;

    m_HardpointIDs = other.m_HardpointIDs;

    // A source surface is duplicated into a new 16-byte aligned block of its own size.
    if (other.m_Surface != nullptr)
    {
        unsigned const size = PhyArch_SurfaceByteSize(other.m_Surface);
        IVP_Compact_Surface* const copy = static_cast<IVP_Compact_Surface*>(ivp_malloc_aligned(size, 0x10)); // FUN_06343fc0
        memcpy(copy, other.m_Surface, size);
        m_Surface = copy;
    }
    // Retail quirk kept: without a source surface, Surface keeps the pointer just freed, so a
    // later destructor or clear() frees it again.
    return *this;
}

// FUN_0627fa30
void PhyArch::Part::Clear()
{
    m_NotFixed = 1;
    if (m_Surface != nullptr)
    {
        ivp_free_aligned(m_Surface); // FUN_06343ff0
        m_Surface = nullptr;
    }
    m_ExtentsMin.x = 0.0f;
    m_ExtentsMin.y = 0.0f;
    m_ExtentsMin.z = 0.0f;
    m_ExtentsMax.x = 0.0f;
    m_ExtentsMax.y = 0.0f;
    m_ExtentsMax.z = 0.0f;
    m_HardpointIDs.clear();
}

// FUN_0627fc80
bool __cdecl PhyArch::LoadSurfaces(char const* surPath, std::map<unsigned int, Part>& parts)
{
    // A "DOS" FileSystem over SurPath through DALib::g_Data's CreateInstance.
    FileSystemDesc desc;
    memset(&desc, 0, sizeof(desc));
    desc.m_Size = offsetof(FileSystemDesc, m_MemBuffer);
    desc.m_ComponentName = "FileSystem";
    desc.m_Implementation = "DOS";
    desc.m_Path = surPath;
    desc.m_Access = GENERIC_READ;
    desc.m_ShareMode = FILE_SHARE_READ;
    desc.m_Creation = OPEN_EXISTING;
    desc.m_Flags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN;
    desc.m_FindHandle = 0xFFFFFFFF;
    IFileSystem* filesys = nullptr;
    // FileSystemDesc begins with AGGDESC's {size, interface name} (readfile.h).
    if (DALib::g_Data->CreateInstance(reinterpret_cast<Aggdesc*>(&desc), reinterpret_cast<void**>(&filesys)) != 0)
    {
        PhyArch_Release(filesys);
        return false;
    }

    // A failed or short read fails silently. The version is preset to 1.0f and read only
    // after a "vers" tag.
    unsigned long got = 0;
    char tag[5];
    float version = 1.0f;
    int readResult = PhyArch_Read(filesys, tag, 4, &got);
    if (readResult == 0 || got != 4)
    {
        PhyArch_Release(filesys);
        return false;
    }
    tag[4] = '\0';
    if (CallDacomStricmp(tag, "vers") == 0)
    {
        readResult = PhyArch_Read(filesys, &version, 4, &got);
        if (readResult == 0 || got != 4)
        {
            PhyArch_Release(filesys);
            return false;
        }
    }

    // Only an exact 2.0f continues (NaN fails).
    if (!(version == SUR_VERSION))
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s uses old format, must be rebuilt to version %f.  Non-ignorable.",
              g_PhyArchSource, 0xb1, surPath, (double)SUR_VERSION);
        PhyArch_Release(filesys);
        return false;
    }

    // The unchecked reads below land in variables retail never re-initialises, so a failed
    // read keeps the previous part's or chunk's value. Retail leaves them uninitialised before
    // the first read; the port starts them at 0.
    unsigned partID = 0;
    int chunkCount = 0;
    unsigned surfaceSize = 0;
    int hardpointCount = 0;
    char chunkTag[5] = {};

    for (;;)
    {
        // A failed or short read of the next part id ends the file successfully.
        readResult = PhyArch_Read(filesys, &partID, 4, &got);
        if (readResult == 0 || got != 4)
        {
            PhyArch_Release(filesys);
            return true;
        }

        std::pair<PartMap::iterator, bool> const inserted = parts.insert(PartMap::value_type(partID, Part()));
        Part& current = inserted.first->second;
        if (!inserted.second)
        {
            // A duplicate id is reported and the existing part cleared.
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Error reading %s. Duplicate part ids: %u. Second used.",
                  g_PhyArchSource, 0xc6, surPath, partID);
            current.Clear();
        }

        // Read without a result test; the compare is signed.
        PhyArch_Read(filesys, &chunkCount, 4, &got);
        for (int chunk = 0; chunk < chunkCount; ++chunk)
        {
            PhyArch_Read(filesys, chunkTag, 4, &got);
            chunkTag[4] = '\0';

            if (CallDacomStricmp(chunkTag, "surf") == 0)
            {
                // A previous surface is not freed (leak, as retail). Neither read is tested.
                unsigned long surfGot = 0;
                PhyArch_Read(filesys, &surfaceSize, 4, &surfGot);
                IVP_Compact_Surface* const surfaceBlock =
                    static_cast<IVP_Compact_Surface*>(ivp_malloc_aligned(surfaceSize, 0x10)); // FUN_06343fc0
                PhyArch_Read(filesys, surfaceBlock, surfaceSize, &surfGot);
                current.m_Surface = surfaceBlock;
            }
            else if (CallDacomStricmp(chunkTag, "exts") == 0)
            {
                PhyArch_Read(filesys, &current.m_ExtentsMin, 0xc, &got);
                PhyArch_Read(filesys, &current.m_ExtentsMax, 0xc, &got);
            }
            else if (CallDacomStricmp(chunkTag, "!fxd") == 0)
            {
                current.m_NotFixed = 0;
            }
            else if (CallDacomStricmp(chunkTag, "hpid") == 0)
            {
                // A count, then each id appended unless present.
                PhyArch_Read(filesys, &hardpointCount, 4, &got);
                for (int index = 0; index < hardpointCount; ++index)
                {
                    unsigned hardpointID = 0;  // zeroed before every read
                    PhyArch_Read(filesys, &hardpointID, 4, &got);
                    std::vector<unsigned>::iterator found = current.m_HardpointIDs.begin();
                    for (; found != current.m_HardpointIDs.end(); ++found)
                    {
                        if (*found == hardpointID)
                            break;
                    }
                    if (found == current.m_HardpointIDs.end())
                        current.m_HardpointIDs.insert(current.m_HardpointIDs.end(), hardpointID);
                }
            }
            else
            {
                // An unknown chunk aborts the file.
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: File(%s) Part(%u) contains unrecognized info type. Aborting.",
                      g_PhyArchSource, 0xfe, surPath, partID);
                PhyArch_Release(filesys);
                return false;
            }
        }
    }
}
