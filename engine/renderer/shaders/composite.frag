#version 450
// Copies the HDR scene color into the swapchain and applies the final-image controls. Mirrors
// fps::renderer::applyPostProcess (engine/renderer/post-process.cpp). Identity steps are skipped so
// default settings reproduce the scene color exactly. texelFetch keeps the copy 1:1.
layout(set = 0, binding = 0) uniform sampler2D sceneColor;
layout(push_constant) uniform Post {
    float exposure;
    float contrast;
    float saturation;
    float vignette;
    vec2 inverseExtent;
    int tonemapper;
    int reserved;
} post;
layout(location = 0) out vec4 color;

vec3 acesFitted(vec3 x) {
    const float a = 2.51;
    const float b = 0.03;
    const float c = 2.43;
    const float d = 0.59;
    const float e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

void main() {
    vec3 value = texelFetch(sceneColor, ivec2(gl_FragCoord.xy), 0).rgb;
    if (post.exposure != 1.0)
        value *= post.exposure;
    if (post.tonemapper == 1)
        value = value / (1.0 + value);
    else if (post.tonemapper == 2)
        value = acesFitted(value);
    value = clamp(value, 0.0, 1.0);
    if (post.saturation != 1.0) {
        float luminance = dot(value, vec3(0.2126, 0.7152, 0.0722));
        value = luminance + (value - luminance) * post.saturation;
    }
    if (post.contrast != 1.0)
        value = (value - 0.5) * post.contrast + 0.5;
    if (post.vignette > 0.0) {
        vec2 centered = gl_FragCoord.xy * post.inverseExtent * 2.0 - 1.0;
        value *= 1.0 - post.vignette * clamp(dot(centered, centered) * 0.5, 0.0, 1.0);
    }
    color = vec4(clamp(value, 0.0, 1.0), 1.0);
}
