#version 450
layout(set = 1, binding = 0, std140) uniform Lighting {
    mat4 viewProjection;
    vec4 sunDirectionIntensity;
    vec4 sunColorShadow;
    vec4 skyAmbient;
    vec4 groundAmbient;
    vec4 qualityParameters;
    vec4 horizonColor;
    vec4 zenithColor;
    vec4 cameraForward;
    vec4 cameraRight;
    vec4 cameraUp;
    vec4 cameraParameters;
    vec4 viewportOrigin;
} lighting;
layout(location = 0) out vec4 color;
void main() {
    vec2 local = (gl_FragCoord.xy - lighting.viewportOrigin.xy) / lighting.cameraParameters.zw;
    vec2 ndc = local * 2.0 - 1.0;
    ndc.y = -ndc.y;
    vec3 ray = normalize(lighting.cameraForward.xyz +
                         lighting.cameraRight.xyz * ndc.x * lighting.cameraParameters.x *
                             lighting.cameraParameters.y +
                         lighting.cameraUp.xyz * ndc.y * lighting.cameraParameters.y);
    // Orthographic view: every view ray is the forward axis, so the sky is one flat colour.
    if (lighting.cameraForward.w > 0.5)
        ray = normalize(lighting.cameraForward.xyz);
    float elevation = ray.y;
    if (elevation < 0.0) {
        float horizon = smoothstep(-0.28, 0.0, elevation);
        // Below the horizon: a light ground haze, never a dark void under the level.
        vec3 haze = lighting.horizonColor.rgb * 0.82;
        color = vec4(mix(haze, lighting.horizonColor.rgb, horizon), 1.0);
    } else {
        float zenith = smoothstep(0.02, 0.78, elevation);
        color = vec4(mix(lighting.horizonColor.rgb, lighting.zenithColor.rgb, zenith), 1.0);
    }
}
