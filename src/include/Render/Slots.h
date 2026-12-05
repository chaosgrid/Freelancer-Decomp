// The render pipeline's query_device_ability indices and pipeline state ids, as named constants.
//
// Names only from FDUMP and the domain docs; unknown indices stay SlotN, and no D3DFMT / D3DRS
// names are guessed. Sources: docs/re/{rp8,render}.md.

#pragma once

namespace Render
{
    // query_device_ability indices (RP8 FUN_06d19530). 0–3, 19, 20 have no strings.
    enum DeviceAbility
    {
        DEVICE_ABILITY_SLOT0 = 0,
        DEVICE_ABILITY_SLOT1 = 1,
        DEVICE_ABILITY_SLOT2 = 2,
        DEVICE_ABILITY_SLOT3 = 3,
        DEVICE_ABILITY_GEOMETRY = 4,
        DEVICE_ABILITY_TEXTURE_SQUARE_ONLY = 5,
        DEVICE_ABILITY_TEXTURE_MAX_WIDTH = 6,
        DEVICE_ABILITY_TEXTURE_MAX_HEIGHT = 7,
        DEVICE_ABILITY_TEXTURE_CUBEMAPS = 8,
        DEVICE_ABILITY_DEPTH_BIAS = 9,
        DEVICE_ABILITY_FOG_VERTEX = 10,
        DEVICE_ABILITY_FOG_PIXEL = 11,
        DEVICE_ABILITY_FOG_RANGE = 12,
        DEVICE_ABILITY_FOG_W = 13,
        DEVICE_ABILITY_RASTER_ANTIALIAS_EDGES = 14,
        DEVICE_ABILITY_SUPPORT_LEVEL = 15,
        DEVICE_ABILITY_TEXTURE_TRILINEAR = 16,
        DEVICE_ABILITY_BAD_MODE = 17,
        DEVICE_ABILITY_BAD4444 = 18,
        DEVICE_ABILITY_SLOT19 = 19,
        DEVICE_ABILITY_SLOT20 = 20,
    };

    // IRenderPipeline::SetPipelineState / GetPipelineState ids, named after the INI keys of the
    // property map (RP8 FUN_06d01c68; the keys are read from the [RenderPipeline] section).
    enum PipelineState
    {
        PIPELINE_STATE_TEXTURE = 0x0,
        PIPELINE_STATE_LIGHTING = 0x1,
        PIPELINE_STATE_TEXTURE_LOD = 0x2,
        PIPELINE_STATE_TEXTURE_ALLOW8_BIT = 0x3,
        PIPELINE_STATE_TEXTURE_ALLOW32_BIT = 0x4,
        PIPELINE_STATE_TEXTURE_ALLOW_DXT = 0x5,
        PIPELINE_STATE_BROKEN_MULTITEXTURE = 0x6,
        PIPELINE_STATE_VIEWSPACE_LIGHTS = 0x7,
        PIPELINE_STATE_CLEAR_COLOR = 0x8,
        PIPELINE_STATE_CLEAR_Z_DEPTH = 0x9,
        PIPELINE_STATE_CLEAR_STENCIL = 0xA,
        PIPELINE_STATE_STATE_CACHE = 0xB,
        PIPELINE_STATE_BROKEN_MOD2X = 0xC,
        PIPELINE_STATE_BROKEN_FLIP = 0xD,
    };

    // IVertexBufferManager, IRPVertexBuffer, IRPIndexBuffer, IRPTexture and IGammaControl
    // are declared as interfaces in Render/IRenderPipeline.h; no slot enums here.
}
