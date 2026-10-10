#version 450
// Applies FXAA and final-image controls to linear scene color before display encoding.
layout(set = 0, binding = 0) uniform sampler2D sceneColor;
layout(push_constant) uniform Post {
    float exposure;
    float contrast;
    float saturation;
    float vignette;
    vec2 inverseExtent;       // 1 / scene target size (FXAA texel)
    vec2 outputInverseExtent; // 1 / swapchain size (output pixel to uv)
    int tonemapper;
    int fxaa;
    int outputIsSrgb;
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

float luma(vec3 colorValue) {
    return dot(colorValue, vec3(0.299, 0.587, 0.114));
}

vec3 fxaa(vec2 uv) {
    vec2 pixel = post.inverseExtent;
    vec3 nw = texture(sceneColor, uv + vec2(-pixel.x, -pixel.y)).rgb;
    vec3 ne = texture(sceneColor, uv + vec2( pixel.x, -pixel.y)).rgb;
    vec3 sw = texture(sceneColor, uv + vec2(-pixel.x,  pixel.y)).rgb;
    vec3 se = texture(sceneColor, uv + vec2( pixel.x,  pixel.y)).rgb;
    vec3 center = texture(sceneColor, uv).rgb;
    float lumaNW = luma(nw);
    float lumaNE = luma(ne);
    float lumaSW = luma(sw);
    float lumaSE = luma(se);
    float lumaCenter = luma(center);
    float minimum = min(lumaCenter, min(min(lumaNW, lumaNE), min(lumaSW, lumaSE)));
    float maximum = max(lumaCenter, max(max(lumaNW, lumaNE), max(lumaSW, lumaSE)));
    if (maximum - minimum < max(0.0312, maximum * 0.125))
        return center;
    vec2 direction;
    direction.x = -((lumaNW + lumaNE) - (lumaSW + lumaSE));
    direction.y =  ((lumaNW + lumaSW) - (lumaNE + lumaSE));
    float reduction = max((lumaNW + lumaNE + lumaSW + lumaSE) * 0.03125, 0.0078125);
    direction = clamp(direction / (min(abs(direction.x), abs(direction.y)) + reduction),
                      vec2(-8.0), vec2(8.0)) * pixel;
    vec3 first = 0.5 * (texture(sceneColor, uv + direction * (1.0 / 3.0 - 0.5)).rgb +
                        texture(sceneColor, uv + direction * (2.0 / 3.0 - 0.5)).rgb);
    vec3 second = first * 0.5 + 0.25 * (texture(sceneColor, uv + direction * -0.5).rgb +
                                       texture(sceneColor, uv + direction *  0.5).rgb);
    float lumaSecond = luma(second);
    return (lumaSecond < minimum || lumaSecond > maximum) ? first : second;
}

vec3 linearToSrgb(vec3 value) {
    bvec3 low = lessThanEqual(value, vec3(0.0031308));
    vec3 lowValues = value * 12.92;
    vec3 highValues = 1.055 * pow(max(value, vec3(0.0)), vec3(1.0 / 2.4)) - 0.055;
    return mix(highValues, lowValues, low);
}

void main() {
    vec2 uv = gl_FragCoord.xy * post.outputInverseExtent;
    vec3 value = post.fxaa != 0 ? fxaa(uv) : texture(sceneColor, uv).rgb;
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
        vec2 centered = uv * 2.0 - 1.0;
        value *= 1.0 - post.vignette * clamp(dot(centered, centered) * 0.5, 0.0, 1.0);
    }
    value = clamp(value, 0.0, 1.0);
    if (post.outputIsSrgb == 0)
        value = linearToSrgb(value);
    color = vec4(value, 1.0);
}
