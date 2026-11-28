// Freelancer Decomp: a reimplementation of the Freelancer (2003) game client and engine,
// faithful to the behaviour of the original game.
// This file was reconstructed by reverse engineering the binaries of Freelancer 1.1,
// developed by Digital Anvil.
// Author: Giperion.

#pragma once

// A colour as three floats: red, green, blue. The retail code keeps colours as three consecutive
// floats and has left no name for a type; this one is the port's, laid out the same way
// (12 bytes), so that the code can say Color.r instead of Color[0]. Channels are 0..1 where the
// colour goes to the renderer; some intermediate values (ini input, sums of lights) are not.
struct FColorRGB
{
    float r;
    float g;
    float b;
};
