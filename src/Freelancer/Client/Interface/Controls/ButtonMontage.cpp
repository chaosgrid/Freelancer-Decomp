// Loading the ButtonMontage tiles and drawing one tile through the screen-quad batcher. See
// ButtonMontage.h.
//
// Retail: freelancer.exe, ButtonMontage.

#include "ButtonMontage.h"

#include "Common/Graphics/ScreenQuadState.h"

#include "DALib/DALib.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"   // GetFileSysPath
#include "DACOM/DACOM.h"
#include "Render/IRenderPipeline.h"
#include "Shading/Shading.h"      // ITextureLibrary2 (DALib::g_TextureLib slot 22)
#include "Space/Cameras/SpaceCamera.h"        // AsCamera
#include "Interface/Win3D.h"               // Win3DGetCamera (DAT_0067dbf8)

#include <cstring>

// Static initialisers in retail XC order: LAB_00559830 (0x0060fdb8), LAB_005598b0 (0x0060fdbc),
// LAB_005598e0 (0x0060fdc0).
std::vector<ButtonMontageTile> g_ButtonMontageTiles; // DAT_00679a44
ShapeDB g_ButtonShapeDB;                             // DAT_00679a2c
unsigned long g_ButtonsMaterialKey = DACOM_CRC::GetCRC32("buttons"); // DAT_00679a28
bool g_ButtonMontageLoaded = false;                  // DAT_00679af0

// Variables local to this file.
namespace
{
    TexShape* g_ButtonShapeMontage32 = nullptr;        // DAT_00679af4
    TexShape* g_ButtonShapeMontage64 = nullptr;        // DAT_00679af8
    TexShape* g_ButtonShapeTargetingElement = nullptr; // DAT_00679afc
    TexShape* g_ButtonShapeTalkElement = nullptr;      // DAT_00679b00

} // namespace

void LoadButtonMontage()
{
    // FUN_00559db0.
    if (g_ButtonMontageLoaded)
        return;
    g_ButtonMontageLoaded = true;

    g_ButtonShapeDB.Load("Interface\\ButtonTextures.ini", DALib::g_DataFileSystem); // FUN_00425b30

    // Four inlined ShapeDB finds (cmn\shapedb.h:0xf2 on a miss; the last one through
    // FUN_00512660, the same cached find).
    g_ButtonShapeMontage32 = g_ButtonShapeDB.Find("Montage32", g_ShapeDBHeaderLower);
    g_ButtonShapeMontage64 = g_ButtonShapeDB.Find("Montage64", g_ShapeDBHeaderLower);
    g_ButtonShapeTargetingElement =
        g_ButtonShapeDB.Find("HUD_targetingelement", g_ShapeDBHeaderLower);
    g_ButtonShapeTalkElement = g_ButtonShapeDB.Find("HUD_talkelement", g_ShapeDBHeaderLower);

    char path[0x100];
    GetFileSysPath(path, "interface\\ButtonMontage.ini", DALib::g_DataFileSystem);
    INIReader reader;
    if (!reader.Open(path, false) || !reader.ReadHeader())
        return;

    do
    {
        float step = 0.0f;
        float u = 0.0f;
        float v = 0.0f;
        int textureIndex = 0;
        int size = 0;
        if (!reader.IsHeader("Montage") || !reader.ReadValue())
            continue;

        do
        {
            if (reader.IsValue("size"))
            {
                size = reader.GetValueInt(0);
                int tilesPerRow = 4;
                if (size > 0)
                    tilesPerRow = 0x100 / size;
                step = (float)(1.0 / (double)tilesPerRow);
                u = 0.0f;
                v = 0.0f;
            }
            else if (reader.IsValue("texture"))
            {
                textureIndex = reader.GetValueInt(0);
            }
            else if (reader.IsValue("num_pages"))
            {
                reader.GetValueInt(0);
            }
            else
            {
                TexShape* shape = nullptr;
                if (textureIndex == 2)
                {
                    shape = g_ButtonShapeTargetingElement;
                }
                else if (textureIndex == 3)
                {
                    shape = g_ButtonShapeTalkElement;
                    step = 0.5f;
                }
                else if (size == 32)
                {
                    shape = g_ButtonShapeMontage32;
                }
                else if (size == 64)
                {
                    shape = g_ButtonShapeMontage64;
                }

                float scale = 0.0f;
                if (!reader.IsValueEmpty(1))
                    scale = reader.GetValueFloat(1);

                ButtonMontageTile tile;
                tile.Name = reader.GetNamePtr();
                tile.u = u;
                tile.v = v;
                tile.Step = step;
                tile.Shape = shape;
                tile.Scale = scale;
                g_ButtonMontageTiles.push_back(tile);

                // The rounded sum is stored, the unrounded one tested against 0.99f
                // (DAT_005e1518); only an ordered > moves to the next row.
                double const nextU = (double)step + (double)u;
                u = (float)nextU;
                if (nextU > (double)0.99f)
                {
                    u = 0.0f;
                    double const nextV = (double)step + (double)v;
                    v = (float)nextV;
                    if (nextV > (double)0.99f)
                        v = 0.0f;
                }
            }
        } while (reader.ReadValue());
    } while (reader.ReadHeader());
}

ButtonMontageTile* FindButtonMontageTile(std::string name)
{
    // FUN_0055a360.
    if (!g_ButtonMontageLoaded)
        LoadButtonMontage();

    int const count = (int)g_ButtonMontageTiles.size();
    for (int index = 0; index < count; ++index)
    {
        // DACOM stricmp(entry, Name); a null string buffer reads as "".
        if (_stricmp(g_ButtonMontageTiles[index].Name.c_str(), name.c_str()) == 0)
            return &g_ButtonMontageTiles[index];
    }
    return nullptr;
}

void ClearButtonMontage()
{
    // FUN_00559d20.
    g_ButtonMontageTiles.clear();
    g_ButtonShapeDB.Clear();
}

bool NNMontageDrawTileAt(ButtonMontageTile const* tile, float const* position,
                         unsigned char const* rgba, float size, MontageMirror mode, float angle)
{
    // FUN_00559900.
    if (tile == nullptr)
        return false;
    if (tile->Shape == nullptr)
        return false;

    // Frame 0 of the shape's texture record (handle, u0, v0, u1, v1).
    unsigned long frame[5];
    DALib::g_TextureLib->GetTextureFrame(tile->Shape->Texture, 0, frame);

    double const inset = (double)0.00390625f;   // DAT_005d748c
    float const low0 = (float)((double)tile->u + inset);
    float const low1 = (float)((double)tile->v + inset);
    float const high0 = (float)(
        (double)tile->Step + (double)tile->u - inset);
    float const high1 = (float)(
        (double)tile->Step + (double)tile->v - inset);
    float rect[4];
    bool rectFlag = true;
    switch (mode)
    {
    case MONTAGE_MIRROR_NONE:
        rect[0] = low0;
        rect[1] = low1;
        rect[2] = high0;
        rect[3] = high1;
        break;
    case MONTAGE_MIRROR_HORIZONTAL:
        rect[0] = high0;
        rect[1] = low1;
        rect[2] = low0;
        rect[3] = high1;
        break;
    case MONTAGE_MIRROR_VERTICAL:
        rect[0] = low0;
        rect[1] = high1;
        rect[2] = high0;
        rect[3] = low1;
        break;
    case MONTAGE_MIRROR_BOTH:
        rect[0] = high0;
        rect[1] = high1;
        rect[2] = low0;
        rect[3] = low1;
        break;
    default:
        rectFlag = false;   // the frame's own rect stays
        break;
    }
    if (rectFlag)
        memcpy(&frame[1], rect, sizeof(rect));

    // The RGBA bytes go in as a D3DCOLOR A:R:G:B.
    ScreenQuadSetMaterialKey(g_ButtonsMaterialKey);   // FUN_00402d30(DAT_00679a28)
    ScreenQuadBeginBatchFrame(frame, SCREEN_QUAD_BLEND_SRCALPHA_INVSRCALPHA, true); // FUN_00402e30(&frame, 2, 1)
    unsigned long const argb = (static_cast<unsigned long>(rgba[3]) << 24) |
                               (static_cast<unsigned long>(rgba[0]) << 16) |
                               (static_cast<unsigned long>(rgba[1]) << 8) |
                               static_cast<unsigned long>(rgba[2]);
    ScreenQuadEnqueueIcon(AsCamera(Win3DGetCamera()), position, argb, size, angle, 0);
    return true;
}

void ButtonMontageEnsure()
{
    // FUN_00559c10
    if (!g_ButtonMontageLoaded)
        LoadButtonMontage();
}

void NNMontageFlushButtons()
{
    // FUN_00559c20. Two render-state savers (EH-tracked in retail) around FUN_00403ea0, which
    // finds the "buttons" container by its key; no null check anywhere.
    IRenderPipeline* const pipe17 = DALib::g_Pipeline;
    int saved17 = 0;
    pipe17->GetRenderState(D3DRS_ZFUNC, &saved17);
    pipe17->SetRenderState(D3DRS_ZFUNC, 8);
    IRenderPipeline* const pipe0E = DALib::g_Pipeline;
    int saved0E = 0;
    pipe0E->GetRenderState(D3DRS_ZWRITEENABLE, &saved0E);
    pipe0E->SetRenderState(D3DRS_ZWRITEENABLE, 0);
    ScreenQuadFlush(DALib::g_Pipeline, g_ButtonsMaterialKey);
    pipe0E->SetRenderState(D3DRS_ZWRITEENABLE, saved0E);
    pipe17->SetRenderState(D3DRS_ZFUNC, saved17);
}
