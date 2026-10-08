#version 450
layout(location = 0) in vec3 position;
layout(set = 1, binding = 0, std140) uniform Lighting {
    mat4 viewProjection;
    mat4 lightViewProjection;
    vec4 sunDirectionIntensity;
    vec4 sunColorShadow;
    vec4 skyAmbient;
    vec4 groundAmbient;
    vec4 shadowParameters;
    vec4 horizonColor;
    vec4 zenithColor;
    vec4 cameraForward;
    vec4 cameraRight;
    vec4 cameraUp;
    vec4 cameraParameters;
    vec4 viewportOrigin;
} lighting;
layout(push_constant) uniform Draw {
    mat4 model;
} draw;
void main() {
    gl_Position = lighting.lightViewProjection * draw.model * vec4(position, 1.0);
}
