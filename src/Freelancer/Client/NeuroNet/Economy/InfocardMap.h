// The InfocardMap: the table loaded from interface\InfocardMap.ini that gives an object's info
// card a second text and decides which base sections (equipment, commodities, ships) it lists.
//
// Retail: freelancer.exe.

#pragma once

// The singleton g_InfocardMap holds the table interface\InfocardMap.ini ([InfocardMapTable],
// `map = key, ids[, a, b, c]`) loads. The key is an object's ids_info; the entry names a second
// ids appended to that object's info card and switches the three base sections of the info
// card's base goods text (read by the NavMap info card and the two CHAR_infowindow builders).

#include <map>

// The value of one `map` line. Each field is ftol of the line's value; values 2..4 default to 1
// when the line leaves them empty.
struct InfocardMapEntry
{
    // Value 1: appended after the info text (visit bit 2).
    int ExtraIDs;
    // Value 2: with visit bit 8, the equipment list (ids 0x66a; NNHelpAppendBaseGoods).
    int ShowEquipment;
    // Value 3: with visit bit 4, the commodity lists (ids 0x668 / 0x667).
    int ShowCommodities;
    // Value 4: with visit bit 0x10, the ships for sale (ids 0x669).
    int ShowShips;
};

struct InfocardMap
{
    // Read interface\InfocardMap.ini into Entries (first line of a key wins).
    void Load();

    std::map<unsigned, InfocardMapEntry> Entries;
};

extern InfocardMap* g_InfocardMap;

// Make and load the singleton when there is none.
void InfocardMapCreate();
// Free the singleton.
void InfocardMapDestroy();
// The entry of key into *outEntry; false without the singleton or the
// key.
bool InfocardMapFind(unsigned key, InfocardMapEntry const** outEntry);
