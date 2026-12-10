// The ButtonMontage tile atlas behind every 2D HUD and NeuroNet icon: interface\ButtonMontage.ini
// names square tiles on the ButtonTextures.ini shapes, and a tile is drawn through the
// screen-quad batcher under the "buttons" material key (NNMontageDrawTileAt).
//
// Retail: freelancer.exe, ButtonMontage.

#pragma once

#include "Common/Graphics/ShapeDB.h"

#include <string>
#include <vector>

// One montage tile as LoadButtonMontage appends it: its ini key and its square on a
// ButtonTextures shape.
struct ButtonMontageTile
{
    std::string Name;   // the ini key
    float u;            // upper-left u on the shape
    float v;            // upper-left v
    float Step;         // tile size in uv (1 / (256 / size), or 0.5 for texture = 3)
    TexShape* Shape;   // the ButtonTextures shape the tile sits on (may be null)
    float Scale;        // the key's optional second value (the button body draw reads it), else 0
};

extern unsigned long g_ButtonsMaterialKey;
extern ShapeDB g_ButtonShapeDB;
extern std::vector<ButtonMontageTile> g_ButtonMontageTiles;
extern bool g_ButtonMontageLoaded;

// Once (g_ButtonMontageLoaded): loads Interface\ButtonTextures.ini into g_ButtonShapeDB, finds
// the four shapes, then reads every [Montage] section of interface\ButtonMontage.ini ("size",
// "texture", "num_pages" and one key per tile).
void LoadButtonMontage();

// Loads on first use, then returns the first tile whose name _stricmp-equals name, or null.
ButtonMontageTile* FindButtonMontageTile(std::string name);

// Empties the tile vector, then the ShapeDB. The loaded flag stays set. Called at client
// teardown.
void ClearButtonMontage();

// NNMontageDrawTileAt's mode: how the tile's UV rect is mirrored.
enum MontageMirror
{
    MONTAGE_MIRROR_NONE = 0,
    MONTAGE_MIRROR_HORIZONTAL = 1,     // U swapped
    MONTAGE_MIRROR_VERTICAL = 2,       // V swapped
    MONTAGE_MIRROR_BOTH = 3,
};

// False without a tile or without its shape. Otherwise takes frame 0 of the shape's texture,
// replaces its UV rect by the tile's square inset by 1/256 and mirrored per mode (other values
// keep the frame's rect), selects the "buttons" material key and the batch node for the frame
// (alpha blend), and enqueues one icon of size at position through the Win3D camera, rotated by
// angle, in the colour of the RGBA bytes; returns true. Callers: the HUD targetable-object list
// draws and the button body draw (mode MONTAGE_MIRROR_NONE, angle 0).
bool NNMontageDrawTileAt(ButtonMontageTile const* tile, float const* position,
                         unsigned char const* rgba, float size, MontageMirror mode, float angle);

// LoadButtonMontage unless the montage is loaded.
void ButtonMontageEnsure();

// Flushes the "buttons" material batch (ScreenQuadFlush).
void NNMontageFlushButtons();
