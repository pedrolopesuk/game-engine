#version 450
// Exact 1:1 copy of the offscreen scene color. texelFetch avoids filtering; sampling an sRGB
// image decodes to linear and writing an sRGB attachment re-encodes, so 8-bit values round-trip.
layout(set = 0, binding = 0) uniform sampler2D sceneColor;
layout(location = 0) out vec4 color;
void main() {
    color = texelFetch(sceneColor, ivec2(gl_FragCoord.xy), 0);
}
