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

#include "Math/X87Trig.h"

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

    // atol(name), CreateID(name) when that is 0. No null test.
    // Retail: 0x062feba0
    unsigned NicknameToCreateID(char const* name)
    {
        long parsed = MsvcrtAtoi(name);
        if (parsed == 0)
            return CreateID(name);
        return (unsigned)parsed;
    }

    // The case-insensitive scan LoadBodyparts runs three times ([Animations] anim / preload,
    // [PetalAnimations] anim), with DACOM stricmp(value, entry). A hit means "already present,
    // skip".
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

    // Scans the bodypart type names with DACOM stricmp(entry, name). The original's table pairs
    // each name with an id equal to its index, so its `id == -1` tests never fire; -1 here means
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
            Bodypart const* const part = desc != nullptr ? desc->Parts[typeIDs[index]] : nullptr;
            out.PartIDs[index] = part != nullptr ? part->ID : 0;
        }

        out.AccessoryCount = desc != nullptr ? desc->AccessoryCount : 0;
        // As in the original, the unused accessory slots are left untouched, also for a missing
        // costume.
        for (index = 0; index < out.AccessoryCount; ++index)
            out.AccessoryIDs[index] = desc->Accessories[index]->ID;
    }

    // The one scratch buffer Bodypart::GetName and Accessory::GetName format the id into.
    char g_CostumeNameBuffer[0x100];
} // namespace

// Retail: 0x062ff030
Bodypart::Bodypart()
    : ID(0)
    , Sex(0)
    , SwitchTable(nullptr)
    , PetalAnimations(nullptr)
{
}

// Retail: 0x062ff060
void Bodypart::Init(char const* nickname, char const* inMesh, int inSex,
                    std::list<std::string>* inPetalAnimations, DetailSwitchTable* inSwitch)
{
    // No null checks.
    ID = (unsigned long)MsvcrtAtoi(nickname);
    if (ID == 0)
        ID = CreateID(nickname);
    Mesh = inMesh;
    Sex = inSex;
    PetalAnimations = inPetalAnimations;
    SwitchTable = inSwitch;
}

// Retail: 0x06261d90
unsigned long Bodypart::GetNameCRC() const
{
    return ID;
}

// Retail: 0x062ff140
char const* Bodypart::GetName() const
{
    _ultoa(ID, g_CostumeNameBuffer, 10);
    return g_CostumeNameBuffer;
}

// Retail: 0x062b68f0
char const* Bodypart::GetMesh() const
{
    return Mesh.c_str();
}

// Retail: 0x06263bb0
int Bodypart::GetGender() const
{
    return Sex;
}

// Retail: 0x062a0160
DetailSwitchTable* Bodypart::GetSwitchTable() const
{
    return SwitchTable;
}

// Retail: 0x062629e0
std::list<std::string>* Bodypart::GetPetalAnims() const
{
    return PetalAnimations;
}

// Retail: 0x062ff160
Accessory::Accessory()
    : ID(0)
{
}

// Retail: 0x062ff2f0
void Accessory::Init(char const* nickname, char const* inMesh, char const* inAccessoryHardpoint,
                     char const* inCharacterHardpoint, std::list<std::string> const& inMaterials)
{
    ID = (unsigned long)MsvcrtAtoi(nickname);
    if (ID == 0)
        ID = CreateID(nickname);
    Mesh = inMesh;
    AccessoryHardpoint = inAccessoryHardpoint;
    CharacterHardpoint = inCharacterHardpoint;
    if (&Materials != &inMaterials)
        Materials = inMaterials;
}

// Retail: 0x06261d90
unsigned long Accessory::GetNameCRC() const
{
    return ID;
}

// The same body as Bodypart::GetName.
// Retail: 0x062ff140
char const* Accessory::GetName() const
{
    _ultoa(ID, g_CostumeNameBuffer, 10);
    return g_CostumeNameBuffer;
}

// Retail: 0x062b68f0
char const* Accessory::GetMesh() const
{
    return Mesh.c_str();
}

// Retail: 0x062b6900
char const* Accessory::GetAccessoryHardpoint() const
{
    return AccessoryHardpoint.c_str();
}

// Retail: 0x062b6910
char const* Accessory::GetCharacterHardpoint() const
{
    return CharacterHardpoint.c_str();
}

// Retail: 0x06295a30
std::list<std::string> const& Accessory::GetMaterials() const
{
    return Materials;
}

CostumeDescriptions::CostumeDescriptions()
{
}

// An empty body.
// Retail: 0x062ed730
void CostumeDescriptions::Warn(INIReader* reader)
{
    (void)reader;
}

// Retail: 0x062ff600
CostumeDescriptions::~CostumeDescriptions()
{
    // Only the member destructors run (the costume, accessory and bodypart maps and the lists).
}

// Retail: 0x062fed90
void DetailSwitchTable::AddTableEntry(float key, float value)
{
    m_Table.emplace_back(key, value);
}

// Vector<pair<float,float>>::reserve (unexported; a friend, not a member).
// Retail: 0x063011b0
void DetailSwitchTableReserve(DetailSwitchTable& target, std::size_t count)
{
    target.m_Table.reserve(count);
}

// Keys run in descending order. As in the original, there is no empty-table test, so an empty
// table faults on its null begin pointer (data() avoids debug-iterator checks). Returns double
// because the original leaves the result unrounded on the x87 stack and its caller in
// freelancer.exe compares it before any store.
// Retail: 0x062fecb0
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
    // The original returns the 1.0f it loaded first.
    return 1.0;
}

// Retail: 0x062fed60
float DetailSwitchTable::AdjustDistance(float distance, float angleDeg, float /*Unused*/) const
{
    // All on the x87 stack. The only caller (in freelancer.exe) stores the result as a float at
    // once.
    double const degToRad = (double)0.017453277f;
    double const tanAngle = X87Tan((double)angleDeg * degToRad);
    double const tanFov = X87Tan((double)m_FovXHalf * degToRad);
    return (float)((tanAngle / tanFov) * (double)distance);
}

// Retail: 0x062fef70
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

// Retail: 0x062ffc50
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

    // The petal-animation list is the last one in m_PetalAnimations, not a parameter.
    std::list<std::string>* petalAnims = nullptr;
    if (!m_PetalAnimations.empty())
        petalAnims = &m_PetalAnimations.back();

    // map::insert keeps an existing entry with the same id.
    Bodypart part;
    part.Init(nickname.c_str(), mesh.c_str(), sex, petalAnims, detailSwitchTable);
    m_Bodyparts[typeID].insert(std::map<unsigned, Bodypart>::value_type(id, part));
}

// Retail: 0x062fff60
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

    // As in the original, there is no nickname test; such an accessory goes in under
    // CreateID("").
    unsigned id = NicknameToCreateID(nickname.c_str());

    // Filled field by field rather than through Accessory::Init; map::insert keeps an existing
    // entry with that id.
    Accessory acc;
    acc.ID = id;
    acc.Mesh = mesh;
    acc.AccessoryHardpoint = hardpoint;
    acc.CharacterHardpoint = bodyHardpoint;
    acc.Materials = std::move(materialLibrary);
    m_Accessories.insert(std::map<unsigned, Accessory>::value_type(id, acc));
}

// Retail: 0x06300570
void CostumeDescriptions::LoadBodyparts(char const* path)
{
    // No null test on path.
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
                    if (!ListContainsI(AnimationNames, name))
                        AnimationNames.push_back(std::string(name));
                }
                else if (reader.IsValue("preload"))
                {
                    char const* name = reader.GetValueString();
                    if (!ListContainsI(PreloadNames, name))
                        PreloadNames.push_back(std::string(name));
                }
            }
        }
        else if (reader.IsHeader("PetalAnimations"))
        {
            // One de-duplicated list per section, appended to m_PetalAnimations. Only "anim" is
            // recognised here, not "preload".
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
            // Appended to m_DetailSwitchTables; the sticky pointer is the list element's
            // address, not the stack temporary's.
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

// Retail: 0x06300bf0
void CostumeDescriptions::LoadCostumes(char const* path)
{
    // No null test on path.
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

        // The original leaves Accessories[] uninitialised (only the first AccessoryCount
        // entries are read); here the whole record starts at zero.
        CostumeEntry scratch;
        std::memset(&scratch, 0, sizeof(scratch));

        while (reader.ReadValue())
        {
            // As in the original, the name buffer is cleared on every value line and only the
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
                scratch.ID = NicknameToCreateID(value);
            }
            else if (reader.IsValue("accessory"))
            {
                char const* accName = reader.GetValueString();
                Accessory const* acc = FindAccessory((unsigned long)NicknameToCreateID(accName));
                if (acc != nullptr)
                {
                    // The original stores with no bound, so a ninth line overwrites
                    // AccessoryCount; here accessories past 8 are dropped.
                    if (scratch.AccessoryCount < MAX_ACCESSORIES)
                    {
                        scratch.Accessories[scratch.AccessoryCount] = acc;
                        scratch.AccessoryCount += 1;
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
                    scratch.Parts[typeID] = part;
                    if (part->Sex != 0 && scratch.Gender == 0)
                        scratch.Gender = part->Sex;
                }
                else
                {
                    g_Fdump(FDUMP_WARNING,
                          "%s(%d) : *** WARNING: Cannot find bodypart %s (type %s) for costume %s\n",
                          g_CharDescripSource, 0x3fc, partName, keyName, nicknameText);
                }
            }
        }

        // Inserted into m_Costumes whether or not a nickname line was seen; an existing id
        // keeps its record.
        m_Costumes.insert(std::map<unsigned, CostumeEntry>::value_type(scratch.ID, scratch));
    }

    reader.Close();
}

// Retail: 0x062ff7d0
Bodypart const* CostumeDescriptions::FindBodypart(int typeID, unsigned long nicknameID) const
{
    // No range check on typeID.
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

// Retail: 0x062ff8b0
Accessory const* CostumeDescriptions::FindAccessory(unsigned long nicknameID) const
{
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

// Retail: 0x062ff990
CostumeEntry const* CostumeDescriptions::FindCostume(unsigned long nicknameID) const
{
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

// Retail: 0x062b6c80
unsigned long CostumeDescriptions::FindCostumeID(char const* name) const
{
    CostumeEntry const* desc = FindCostume(name);
    if (desc == nullptr)
        return 0;
    return desc->ID;
}

// Retail: 0x062b6d20
unsigned long CostumeDescriptions::FindPartID(int typeID, char const* name) const
{
    Bodypart const* part = FindBodypart(typeID, name);
    if (part == nullptr)
        return 0;
    return part->ID;
}

// Retail: 0x062b6cc0
char const* CostumeDescriptions::GetPartName(int typeID, unsigned long nicknameID) const
{
    Bodypart const* part = FindBodypart(typeID, nicknameID);
    if (part == nullptr)
        return nullptr;
    // Not the nickname text (Bodypart keeps none): the ID formatted in decimal into the shared,
    // non-reentrant static buffer.
    return part->GetName();
}

// Retail: 0x062b6cf0
char const* CostumeDescriptions::GetPartMesh(int typeID, unsigned long nicknameID) const
{
    Bodypart const* part = FindBodypart(typeID, nicknameID);
    if (part == nullptr)
        return nullptr;
    return part->GetMesh();
}

// Retail: 0x062b6d50
unsigned long CostumeDescriptions::FindAccessoryID(char const* name) const
{
    Accessory const* acc = FindAccessory(name);
    if (acc == nullptr)
        return 0;
    return acc->ID;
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

// A part id that names no body part counts as a part with no gender.
// Retail: 0x062ffb90
int CostumeDescriptions::GetCostumeGender(Costume const& cost) const
{
    // Costume is head/body/left/right; the maps are body/head/left/right.
    const unsigned partIDs[4] = {
        cost.PartIDs[1], cost.PartIDs[0], cost.PartIDs[2], cost.PartIDs[3],
    };
    static char const* const SLOT_NAMES[4] = { "body", "head", "left hand", "right hand" };
    int gender = 0;
    int slot = 0;
    for (; slot < 4; ++slot)
    {
        unsigned const partID = partIDs[slot];
        if (partID == 0)
            continue;

        Bodypart const* const part = FindBodypart(slot, partID);
        if (part == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Costume %s 0x%08x names no body part of the bodyparts "
                  "file; it counts as a part with no gender\n",
                  g_CharDescripSource, __LINE__, SLOT_NAMES[slot], partID);
            continue;
        }
        if (part->Sex == 0)
            continue;

        if (gender == 0)
        {
            gender = part->Sex;
            continue;
        }
        if (gender == part->Sex)
            continue;

        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Costume body/head/lhand/rhand values %u/%u/%u/%u have "
              "inconsistent gender\n",
              g_CharDescripSource, 0x2a1, cost.PartIDs[1], cost.PartIDs[0], cost.PartIDs[2],
              cost.PartIDs[3]);
    }
    return gender;
}

int CostumeDescriptions::GetCostumeGender(unsigned long nicknameID) const
{
    CostumeEntry const* desc = FindCostume(nicknameID);
    if (desc == nullptr)
        return 0;
    return desc->Gender;
}

// Retail: 0x06301090
void __cdecl LoadBodypartDescriptions(char const* path)
{
    // The CostumeDescriptions instance is created on first use; no null test.
    EnsureCostumeDescriptions()->LoadBodyparts(path);
}

// Retail: 0x06301030
bool __cdecl CostumeIsEqual(Costume const& a, Costume const& b)
{
    // As in the original, a part mismatch does not return early, and only the first
    // AccessoryCount entries are compared.
    bool equal = true;
    unsigned part = 0;
    for (; part < 4; ++part)
    {
        if (a.PartIDs[part] != b.PartIDs[part])
        {
            equal = false;
            break;
        }
    }

    if (a.AccessoryCount != b.AccessoryCount)
        return false;

    // A signed count with no upper bound; the costume loader keeps it in range.
    int const used = (int)a.AccessoryCount;
    int slot = 0;
    for (; slot < used; ++slot)
    {
        if (a.AccessoryIDs[slot] != b.AccessoryIDs[slot])
            equal = false;
    }
    return equal;
}

// Retail: 0x06301100
void __cdecl LoadCostumeDescriptions(char const* path)
{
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

// Retail: 0x062febc0
bool __cdecl CostumeGenderAdjust(int* gender, int adjustment)
{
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
