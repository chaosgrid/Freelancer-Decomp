// The render pipeline's QueryDeviceAbility indices and pipeline state ids, as named constants.
//
// Indices without a known name stay DEVICE_ABILITY_SLOTn.

#pragma once

namespace Render
{
    // QueryDeviceAbility indices. 0-3, 19 and 20 have no name string.
    enum DeviceAbility
    {
        DEVICE_ABILITY_SLOT0 = 0,
        // The gamma calls require 1, SetGammaEnable / GetGammaEnable 1 and 2. They hold the bits
        // of D3DCAPS2_FULLSCREENGAMMA and D3DCAPS2_CANCALIBRATEGAMMA, but RP9 tests them in
        // RasterCaps (where they are D3DPRASTERCAPS_ANISOTROPY and D3DPRASTERCAPS_WFOG), as the
        // original does.
        DEVICE_ABILITY_FULLSCREEN_GAMMA = 1,
        DEVICE_ABILITY_CALIBRATE_GAMMA = 2,
        DEVICE_ABILITY_VIDEO_MEMORY = 3,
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
        DEVICE_ABILITY_NO_PARALLELISM = 19, // set by the MGSDB flag NoParallelism
        DEVICE_ABILITY_SLOT20 = 20,
    };

    // IRenderPipeline::SetPipelineState / GetPipelineState ids, named after the INI keys of the
    // property map (the keys are read from the [RenderPipeline] section).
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
