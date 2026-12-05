// The costume database: bodypart, accessory and costume records read from the character INIs.
//
// CostumeDescriptions loads the body parts (with their animations and detail switch tables), the
// accessories and the costumes, and finds them by nickname id or name; DetailSwitchTable maps a
// distance to a level of detail.
//
// Retail: Common.dll, Common\CharDescrip.cpp.

#include "Common/Reputation.h"
#include "Common/Costume.h"
#include "ReputationInternal.h"
#include "Port/MsvcrtCompat.h" // MsvcrtAtoi: retail MSVCRT.DLL wraps mod 2^32, the UCRT saturates

#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

#include "Math/X87Trig.h" // X87Tan (DetailSwitchTable::adjust_distance FPTAN)

// Helpers local to this file.
namespace
{
    const char g_CharDescripSource[] = "E:\\FL\\Scratch\\Source\\Common\\CharDescrip.cpp";
    const unsigned BODYPART_TYPE_COUNT = 4;
    const unsigned MAX_ACCESSORIES = 8;

    char const* const g_BodypartTypeNames[BODYPART_TYPE_COUNT] = {
        "Body",
        "Head",
        "LeftHand",
        "RightHand",
    };

    CostumeDescriptions* g_CostumeDescriptions = nullptr;

    // FUN_062feba0 and its inlined copies (062ff83a, 062ff91b, 062ff9fb, 062ffa79, 06300d01,
    // 06300d3d, 06300e8c): atol(Name), CreateID(Name) when that is 0. No null test.
    unsigned NicknameToCreateID(char const* name)
    {
        long parsed = MsvcrtAtoi(name);
        if (parsed == 0)
            return CreateID(name);
        return (unsigned)parsed;
    }

    // The case-insensitive scan retail inlines three times in load_bodyparts ([Animations]
    // anim / preload, [m_PetalAnimations] anim), as DACOM stricmp(value, entry). A hit means
    // "already present, skip".
    bool ListContainsI(std::list<std::string> const& list, char const* name)
    {
        std::list<std::string>::const_iterator it = list.begin();
        for (; it != list.end(); ++it)
        {
            if (CallDacomStricmp(name, it->c_str()) == 0)
                return true;
        }
        return false;
    }

    // The {int Id; char Name[0x100]} table at .data:063ecd68, scanned with DACOM
    // stricmp(entry, Name). Id == index, so retail's `Id == -1` tests never fire; -1 here means
    // "no entry matched".
    int BodypartTypeFromName(char const* name)
    {
        unsigned index = 0;
        for (; index < BODYPART_TYPE_COUNT; ++index)
        {
            if (CallDacomStricmp(g_BodypartTypeNames[index], name) == 0)
                return (int)index;
        }
        return -1;
    }

    CostumeDescriptions* EnsureCostumeDescriptions()
    {
        if (g_CostumeDescriptions == nullptr)
            g_CostumeDescriptions = new (std::nothrow) CostumeDescriptions();
        return g_CostumeDescriptions;
    }

    void FillCostume(CostumeEntry const* desc, Costume& out)
    {
        // Costume order is head/body/left/right; the record order is body/head/left/right.
        const unsigned typeIDs[4] = {1, 0, 2, 3};
        unsigned index = 0;
        for (; index < 4; ++index)
        {
            Bodypart const* const part = desc != nullptr ? desc->parts[typeIDs[index]] : nullptr;
            out.m_PartIDs[index] = part != nullptr ? part->m_ID : 0;
        }

        out.m_AccessoryCount = desc != nullptr ? desc->accessoryCount : 0;
        // Retail leaves the unused accessory slots untouched, including on a missing costume.
        for (index = 0; index < out.m_AccessoryCount; ++index)
            out.m_AccessoryIDs[index] = desc->accessories[index]->m_ID;
    }

    // .data:063fcb48: the one scratch buffer bodypart::get_name and accessory::get_name (a single
    // ICF-folded body) format the id into.
    char g_CostumeNameBuffer[0x100];
} // namespace

Bodypart::Bodypart()
    : m_ID(0)
    , m_Sex(0)
    , m_Switch(nullptr)
    , m_PetalAnimations(nullptr)
{
    // FUN_062ff030
}

void Bodypart::Init(char const* nickname, char const* inMesh, int inSex,
                    std::list<std::string>* inPetalAnimations, DetailSwitchTable* inSwitch)
{
    // FUN_062ff060. No null checks.
    m_ID = (unsigned long)MsvcrtAtoi(nickname);
    if (m_ID == 0)
        m_ID = CreateID(nickname);
    m_Mesh = inMesh;
    m_Sex = inSex;
    m_PetalAnimations = inPetalAnimations;
    m_Switch = inSwitch;
}

unsigned long Bodypart::GetNameCRC() const
{
    // FUN_06261d90
    return m_ID;
}

char const* Bodypart::GetName() const
{
    // FUN_062ff140
    _ultoa(m_ID, g_CostumeNameBuffer, 10);
    return g_CostumeNameBuffer;
}

char const* Bodypart::GetMesh() const
{
    // FUN_062b68f0
    return m_Mesh.c_str();
}

int Bodypart::GetGender() const
{
    // FUN_06263bb0 (+0x14)
    return m_Sex;
}

DetailSwitchTable* Bodypart::GetSwitchTable() const
{
    // FUN_062a0160 (+0x18)
    return m_Switch;
}

std::list<std::string>* Bodypart::GetPetalAnims() const
{
    // FUN_062629e0 (+0x1c)
    return m_PetalAnimations;
}

Accessory::Accessory()
    : m_ID(0)
{
    // FUN_062ff160
}

void Accessory::Init(char const* nickname, char const* inMesh, char const* inAccessoryHardpoint,
                     char const* inCharacterHardpoint, std::list<std::string> const& inMaterials)
{
    // FUN_062ff2f0
    m_ID = (unsigned long)MsvcrtAtoi(nickname);
    if (m_ID == 0)
        m_ID = CreateID(nickname);
    m_Mesh = inMesh;
    m_AccessoryHardpoint = inAccessoryHardpoint;
    m_CharacterHardpoint = inCharacterHardpoint;
    if (&m_Materials != &inMaterials)
        m_Materials = inMaterials;
}

unsigned long Accessory::GetNameCRC() const
{
    // FUN_06261d90
    return m_ID;
}

char const* Accessory::GetName() const
{
    // FUN_062ff140 (shared with bodypart::get_name)
    _ultoa(m_ID, g_CostumeNameBuffer, 10);
    return g_CostumeNameBuffer;
}

char const* Accessory::GetMesh() const
{
    // FUN_062b68f0 (+0x08)
    return m_Mesh.c_str();
}

char const* Accessory::GetAccessoryHardpoint() const
{
    // FUN_062b6900 (+0x18)
    return m_AccessoryHardpoint.c_str();
}

char const* Accessory::GetCharacterHardpoint() const
{
    // FUN_062b6910 (+0x28)
    return m_CharacterHardpoint.c_str();
}

std::list<std::string> const& Accessory::GetMaterials() const
{
    // FUN_06295a30 (+0x34)
    return m_Materials;
}

CostumeDescriptions::CostumeDescriptions()
{
}

void CostumeDescriptions::Warn(INIReader* reader)
{
    // FUN_062ed730, an empty body ICF-shared with many others.
    (void)reader;
}

CostumeDescriptions::~CostumeDescriptions()
{
    // FUN_062ff600: only the member destructors (costume map +0x94, accessory map +0x80, the
    // four bodypart maps +0x30, the lists at +0x24 / +0x18 / +0x0c / +0x00).
}

void DetailSwitchTable::AddTableEntry(float key, float value)
{
    m_Table.emplace_back(key, value);
}

// FUN_063011b0, vector<pair<float,float>>::reserve (unexported; a friend, not a member).
void DetailSwitchTableReserve(DetailSwitchTable& target, std::size_t count)
{
    target.m_Table.reserve(count);
}

// FUN_062fecb0. Keys run in descending order. Retail quirk kept: no empty-table test, so an
// empty table faults on its null begin pointer (data() avoids debug-iterator checks). Returns
// double because retail leaves the result unrounded in ST0 and freelancer.exe (004450d3)
// compares it before any store.
double DetailSwitchTable::GetSwitchDistance(float x) const
{
    std::pair<float, float> const* const rows = m_Table.data();
    int const count = (int)m_Table.size();

    // All compares are ordered: NaN falls through to the default.
    if (x >= rows[0].first)
        return rows[0].second;

    if (x <= rows[count - 1].first)
        return rows[count - 1].second;

    for (int index = 0; index < count - 1; ++index)
    {
        if (!(rows[index].first >= x))
            continue;
        if (!(rows[index + 1].first <= x))
            continue;

        double const keyA = rows[index].first;
        double const valueB = rows[index].second;
        double const valueC = rows[index + 1].second;
        double const keyD = rows[index + 1].first;
        return (((double)x - keyA) * (valueC - valueB)) / (keyD - keyA) + valueB;
    }
    // The 1.0f (DAT_0639a1d0) loaded first is still in ST0.
    return 1.0;
}

float DetailSwitchTable::AdjustDistance(float distance, float angleDeg, float /*Unused*/) const
{
    // FUN_062fed60. All on the x87 stack; DegToRad is DAT_063a22fc, m_FovXHalf +0x10. The only
    // caller (freelancer.exe 00445078) stores the result as a float at once.
    double const degToRad = (double)0.017453277f;
    double const tanAngle = X87Tan((double)angleDeg * degToRad);
    double const tanFov = X87Tan((double)m_FovXHalf * degToRad);
    return (float)((tanAngle / tanFov) * (double)distance);
}

void DetailSwitchTable::ReadFromINI(INIReader* reader)
{
    while (reader->ReadValue())
    {
        if (reader->IsValue("switch"))
        {
            float key = reader->GetValueFloat(0);
            float value = reader->GetValueFloat(1);
            AddTableEntry(key, value);
        }
        else if (reader->IsValue("fovx"))
        {
            m_FovXHalf = reader->GetValueFloat(0) * 0.5f;
        }
        else if (reader->IsValue("sizex"))
        {
            m_SizeX = reader->GetValueFloat(0);
        }
    }
}

// FUN_062ffc50 (signature from the mangled export).
void CostumeDescriptions::LoadBodypart(int typeID, int sex, DetailSwitchTable* detailSwitchTable,
                                        INIReader* reader)
{
    std::string nickname;
    std::string mesh;

    while (reader->ReadValue())
    {
        if (reader->IsValue("nickname"))
        {
            nickname = reader->GetValueString();
        }
        else if (reader->IsValue("mesh"))
        {
            mesh = reader->GetValueString();
        }
        else if (reader->IsValue("multilevel"))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_CharDescripSource, 0x2c9,
                  "multilevel is obsolete");
        }
    }

    if (nickname.empty() || mesh.empty())
        return;

    unsigned id = NicknameToCreateID(nickname.c_str());

    // The petal-animation list is the most recently registered one (+0x18 list), not a
    // parameter.
    std::list<std::string>* petalAnims = nullptr;
    if (!m_PetalAnimations.empty())
        petalAnims = &m_PetalAnimations.back();

    // map::insert (FUN_06301430) keeps an existing entry with the same id.
    Bodypart part;
    part.Init(nickname.c_str(), mesh.c_str(), sex, petalAnims, detailSwitchTable);
    m_Bodyparts[typeID].insert(std::map<unsigned, Bodypart>::value_type(id, part));
}

void CostumeDescriptions::LoadAccessory(INIReader* reader)
{
    std::string nickname;
    std::string mesh;
    std::string hardpoint;
    std::string bodyHardpoint;
    std::list<std::string> materialLibrary;

    while (reader->ReadValue())
    {
        if (reader->IsValue("nickname"))
            nickname = reader->GetValueString();
        else if (reader->IsValue("mesh"))
            mesh = reader->GetValueString();
        else if (reader->IsValue("hardpoint"))
            hardpoint = reader->GetValueString();
        else if (reader->IsValue("body_hardpoint"))
            bodyHardpoint = reader->GetValueString();
        else if (reader->IsValue("material_library"))
            // Repeated lines accumulate.
            materialLibrary.push_back(std::string(reader->GetValueString()));
    }

    // Retail quirk kept: no nickname test; such an accessory goes in under CreateID("").
    unsigned id = NicknameToCreateID(nickname.c_str());

    // Retail fills a local field by field rather than through init; map::insert (+0x80) keeps
    // an existing entry with that id.
    Accessory acc;
    acc.m_ID = id;
    acc.m_Mesh = mesh;
    acc.m_AccessoryHardpoint = hardpoint;
    acc.m_CharacterHardpoint = bodyHardpoint;
    acc.m_Materials = std::move(materialLibrary);
    m_Accessories.insert(std::map<unsigned, Accessory>::value_type(id, acc));
}

void CostumeDescriptions::LoadBodyparts(char const* path)
{
    // No null test on Path.
    INIReader reader;
    if (!reader.Open(path, false))
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Cannot open bodyparts ini file: %s",
              g_CharDescripSource, 0x3b0, path);
        return;
    }

    // The [DetailSwitchTable] pointer is sticky across sections; the sex is too, except that
    // every [Skeleton] header resets it to 0 first.
    int currentSex = 0;
    DetailSwitchTable* currentSwitch = nullptr;

    while (reader.ReadHeader())
    {
        if (reader.IsHeader("Skeleton"))
        {
            currentSex = 0;
            while (reader.ReadValue())
            {
                if (reader.IsValue("nomotion"))
                {
                    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_CharDescripSource, 0x33b,
                          "nomotion is obsolete");
                }
                else if (reader.IsValue("sex"))
                {
                    char const* sex = reader.GetValueString();
                    if (CallDacomStricmp(sex, "none") == 0)
                        currentSex = 0;
                    else if (CallDacomStricmp(sex, "male") == 0)
                        currentSex = 1;
                    else if (CallDacomStricmp(sex, "female") == 0)
                        currentSex = 2;
                }
            }
        }
        else if (reader.IsHeader("Animations"))
        {
            // Two persistent, de-duplicated name lists.
            while (reader.ReadValue())
            {
                if (reader.IsValue("anim"))
                {
                    char const* name = reader.GetValueString();
                    if (!ListContainsI(m_AnimationNames, name))
                        m_AnimationNames.push_back(std::string(name));
                }
                else if (reader.IsValue("preload"))
                {
                    char const* name = reader.GetValueString();
                    if (!ListContainsI(m_PreloadNames, name))
                        m_PreloadNames.push_back(std::string(name));
                }
            }
        }
        else if (reader.IsHeader("PetalAnimations"))
        {
            // One de-duplicated list per section, appended to the registry at +0x18
            // (FUN_06301370). Only "anim" is recognised here, not "preload".
            std::list<std::string> names;
            while (reader.ReadValue())
            {
                if (reader.IsValue("anim"))
                {
                    char const* name = reader.GetValueString();
                    if (!ListContainsI(names, name))
                        names.push_back(std::string(name));
                }
            }
            m_PetalAnimations.push_back(names);
        }
        else if (reader.IsHeader("DetailSwitchTable"))
        {
            // Appended to the registry at +0x24 (FUN_063013d0); the sticky pointer is the list
            // element's address, not the stack temporary's.
            DetailSwitchTable table;
            DetailSwitchTableReserve(table, 0x10);
            table.ReadFromINI(&reader);
            m_DetailSwitchTables.push_back(table);
            currentSwitch = &m_DetailSwitchTables.back();
        }
        else if (reader.IsHeader("Accessory"))
        {
            LoadAccessory(&reader);
        }
        else
        {
            int typeID = BodypartTypeFromName(reader.GetHeaderPtr());
            if (typeID >= 0)
            {
                LoadBodypart(typeID, currentSex, currentSwitch, &reader);
            }
            else
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Unknown header %s in bodyparts.ini\n",
                      g_CharDescripSource, 0x3a8, reader.GetHeaderPtr());
            }
        }
    }

    reader.Close();
}

void CostumeDescriptions::LoadCostumes(char const* path)
{
    // No null test on Path.
    INIReader reader;
    if (!reader.Open(path, false))
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Cannot open costume ini file: %s",
              g_CharDescripSource, 0x415, path);
        return;
    }

    // The costume's name as the warnings print it.
    char nicknameText[0x400];

    while (reader.ReadHeader())
    {
        if (!reader.IsHeader("Costume"))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Unknown header %s in costumes.ini\n",
                  g_CharDescripSource, 0x40e, reader.GetHeaderPtr());
            continue;
        }

        // Deviation: retail leaves Accessories[] as stack garbage (only the first Count entries
        // are read); the port zeroes the whole record.
        CostumeEntry scratch;
        std::memset(&scratch, 0, sizeof(scratch));

        while (reader.ReadValue())
        {
            // Retail quirk kept: the name buffer is cleared on every value line and only the
            // nickname branch fills it, so the warnings below always print an empty name.
            memset(nicknameText, 0, sizeof(nicknameText));

            if (reader.IsValue("nickname"))
            {
                char const* value = reader.GetValueString();
                unsigned index = 0;
                do
                {
                    nicknameText[index] = value[index];
                } while (value[index++] != '\0');
                scratch.id = NicknameToCreateID(value);
            }
            else if (reader.IsValue("accessory"))
            {
                char const* accName = reader.GetValueString();
                Accessory const* acc = FindAccessory((unsigned long)NicknameToCreateID(accName));
                if (acc != nullptr)
                {
                    // Deviation: retail stores with no bound, so a 9th line overwrites Count
                    // (+0x38); the port drops accessories past 8.
                    if (scratch.accessoryCount < MAX_ACCESSORIES)
                    {
                        scratch.accessories[scratch.accessoryCount] = acc;
                        scratch.accessoryCount += 1;
                    }
                }
                else
                {
                    g_Fdump(FDUMP_WARNING,
                          "%s(%d) : *** WARNING: Cannot find accessory %s for costume %s\n",
                          g_CharDescripSource, 0x3e4, accName, nicknameText);
                }
            }
            else
            {
                char const* keyName = reader.GetNamePtr();
                int typeID = BodypartTypeFromName(keyName);
                if (typeID < 0)
                {
                    g_Fdump(FDUMP_WARNING,
                          "%s(%d) : *** WARNING: Invalid part type %s for costume %s\n",
                          g_CharDescripSource, 0x404, keyName, nicknameText);
                    continue;
                }

                // The first non-zero part sex becomes the gender.
                char const* partName = reader.GetValueString();
                Bodypart const* part =
                    FindBodypart(typeID, (unsigned long)NicknameToCreateID(partName));
                if (part != nullptr)
                {
                    scratch.parts[typeID] = part;
                    if (part->m_Sex != 0 && scratch.gender == 0)
                        scratch.gender = part->m_Sex;
                }
                else
                {
                    g_Fdump(FDUMP_WARNING,
                          "%s(%d) : *** WARNING: Cannot find bodypart %s (type %s) for costume %s\n",
                          g_CharDescripSource, 0x3fc, partName, keyName, nicknameText);
                }
            }
        }

        // Inserted (+0x94, FUN_06301980) whether or not a nickname line was seen; an existing
        // id keeps its record.
        m_Costumes.insert(std::map<unsigned, CostumeEntry>::value_type(scratch.id, scratch));
    }

    reader.Close();
}

Bodypart const* CostumeDescriptions::FindBodypart(int typeID, unsigned long nicknameID) const
{
    // FUN_062ff7d0. No range check on TypeId.
    std::map<unsigned, Bodypart>::const_iterator it =
        m_Bodyparts[typeID].find((unsigned)nicknameID);
    if (it == m_Bodyparts[typeID].end())
        return nullptr;
    return &it->second;
}

Bodypart const* CostumeDescriptions::FindBodypart(int typeID, char const* name) const
{
    return FindBodypart(typeID, NicknameToCreateID(name));
}

Accessory const* CostumeDescriptions::FindAccessory(unsigned long nicknameID) const
{
    // FUN_062ff8b0
    std::map<unsigned, Accessory>::const_iterator it =
        m_Accessories.find((unsigned)nicknameID);
    if (it == m_Accessories.end())
        return nullptr;
    return &it->second;
}

Accessory const* CostumeDescriptions::FindAccessory(char const* name) const
{
    return FindAccessory(NicknameToCreateID(name));
}

CostumeEntry const* CostumeDescriptions::FindCostume(unsigned long nicknameID) const
{
    // FUN_062ff990
    std::map<unsigned, CostumeEntry>::const_iterator it =
        m_Costumes.find((unsigned)nicknameID);
    if (it == m_Costumes.end())
        return nullptr;
    return &it->second;
}

CostumeEntry const* CostumeDescriptions::FindCostume(char const* name) const
{
    return FindCostume(NicknameToCreateID(name));
}

unsigned long CostumeDescriptions::FindCostumeID(char const* name) const
{
    CostumeEntry const* desc = FindCostume(name);
    if (desc == nullptr)
        return 0;
    return desc->id;
}

unsigned long CostumeDescriptions::FindPartID(int typeID, char const* name) const
{
    Bodypart const* part = FindBodypart(typeID, name);
    if (part == nullptr)
        return 0;
    return part->m_ID;
}

char const* CostumeDescriptions::GetPartName(int typeID, unsigned long nicknameID) const
{
    Bodypart const* part = FindBodypart(typeID, nicknameID);
    if (part == nullptr)
        return nullptr;
    // Not the nickname text (bodypart keeps none): the Id formatted in decimal into the shared,
    // non-reentrant static buffer. Retail calls the ICF-folded accessory::get_name.
    return part->GetName();
}

char const* CostumeDescriptions::GetPartMesh(int typeID, unsigned long nicknameID) const
{
    Bodypart const* part = FindBodypart(typeID, nicknameID);
    if (part == nullptr)
        return nullptr;
    return part->GetMesh();
}

unsigned long CostumeDescriptions::FindAccessoryID(char const* name) const
{
    Accessory const* acc = FindAccessory(name);
    if (acc == nullptr)
        return 0;
    return acc->m_ID;
}

void CostumeDescriptions::GetCostume(char const* name, Costume& out) const
{
    GetCostume((int)NicknameToCreateID(name), out);
}

void CostumeDescriptions::GetCostume(int nicknameID, Costume& out) const
{
    CostumeEntry const* desc = FindCostume((unsigned long)nicknameID);
    if (desc == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Costume id %x does not exist\n",
              g_CharDescripSource, 0x27b, nicknameID);
        FillCostume(nullptr, out);
        return;
    }
    FillCostume(desc, out);
}

int CostumeDescriptions::GetCostumeGender(Costume const& cost) const
{
    // Costume is head/body/left/right; the maps are body/head/left/right.
    const unsigned partIDs[4] = {
        cost.m_PartIDs[1], cost.m_PartIDs[0], cost.m_PartIDs[2], cost.m_PartIDs[3],
    };
    int gender = 0;
    int slot = 0;
    for (; slot < 4; ++slot)
    {
        unsigned const partID = partIDs[slot];
        if (partID == 0)
            continue;

        // Retail dereferences the found part without a null test.
        Bodypart const* const part = FindBodypart(slot, partID);
        if (part->m_Sex == 0)
            continue;

        if (gender == 0)
        {
            gender = part->m_Sex;
            continue;
        }
        if (gender == part->m_Sex)
            continue;

        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Costume body/head/lhand/rhand values %u/%u/%u/%u have "
              "inconsistent gender\n",
              g_CharDescripSource, 0x2a1, cost.m_PartIDs[1], cost.m_PartIDs[0], cost.m_PartIDs[2],
              cost.m_PartIDs[3]);
    }
    return gender;
}

int CostumeDescriptions::GetCostumeGender(unsigned long nicknameID) const
{
    CostumeEntry const* desc = FindCostume(nicknameID);
    if (desc == nullptr)
        return 0;
    return desc->gender;
}

void __cdecl LoadBodypartDescriptions(char const* path)
{
    // FUN_06301090. DAT_063fcc54 is created on first use (operator new(0xa8)); no null test.
    EnsureCostumeDescriptions()->LoadBodyparts(path);
}

bool __cdecl CostumeIsEqual(Costume const& a, Costume const& b)
{
    // FUN_06301030. Retail quirks: a part mismatch does not return early, and only the first
    // AccessoryCount entries are compared.
    bool equal = true;
    unsigned part = 0;
    for (; part < 4; ++part)
    {
        if (a.m_PartIDs[part] != b.m_PartIDs[part])
        {
            equal = false;
            break;
        }
    }

    if (a.m_AccessoryCount != b.m_AccessoryCount)
        return false;

    // A signed count with no upper bound; the costume loader keeps it in range.
    int const used = (int)a.m_AccessoryCount;
    int slot = 0;
    for (; slot < used; ++slot)
    {
        if (a.m_AccessoryIDs[slot] != b.m_AccessoryIDs[slot])
            equal = false;
    }
    return equal;
}

void __cdecl LoadCostumeDescriptions(char const* path)
{
    // FUN_06301100
    EnsureCostumeDescriptions()->LoadCostumes(path);
}

void __cdecl FreeCostumeDescriptions()
{
    delete g_CostumeDescriptions;
    g_CostumeDescriptions = nullptr;
}

CostumeDescriptions const* __cdecl GetCostumeDescriptions()
{
    return g_CostumeDescriptions;
}

bool __cdecl CostumeGenderAdjust(int* gender, int adjustment)
{
    // FUN_062febc0
    if (adjustment == 0)
        return true;
    if (*gender == 0) {
        *gender = adjustment;
        return true;
    }
    if (*gender != adjustment) {
        return false;
    }
    return true;
}
