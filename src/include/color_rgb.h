// FColorRGB: a colour as three floats, red, green and blue.
//
// The retail code keeps colours as three consecutive floats and has left no name for a type; this
// one is laid out the same way (12 bytes), so that the code can say Color.r instead of Color[0].
// Channels are 0..1 where the colour goes to the renderer; some intermediate values (ini input,
// sums of lights) are not.
//
// Port-only: a named type for what retail keeps as three bare floats.

#pragma once

struct FColorRGB
{
    float r;
    float g;
    float b;
};
