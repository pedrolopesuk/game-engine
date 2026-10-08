#version 450
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec2 uv;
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
layout(location = 0) out vec3 worldPosition;
layout(location = 1) out vec3 worldNormal;
layout(location = 2) out vec2 meshUv;
layout(location = 3) flat out float solid;
layout(location = 4) flat out vec2 material;
layout(location = 5) flat out vec4 tint;
layout(location = 6) flat out float textureScale;
layout(location = 7) flat out float useMeshUv;
layout(push_constant) uniform Draw {
    mat4 model;
    vec4 tint;
    vec4 uvScale;
    vec4 material;
} draw;
void main() {
    vec4 world = draw.model * vec4(position, 1.0);
    gl_Position = lighting.viewProjection * world;
    worldPosition = world.xyz;
    worldNormal = normalize(transpose(inverse(mat3(draw.model))) * normal);
    solid = draw.uvScale.z;
    material = draw.material.xy;
    tint = draw.tint;
    textureScale = draw.material.z;
    useMeshUv = draw.material.w;
    meshUv = uv * draw.uvScale.xy;
    if (solid > 0.5 && gl_Position.w > 0.0) {
        vec4 center = lighting.viewProjection * draw.model * vec4(0.0, 0.0, 0.0, 1.0);
        if (center.w > 0.0) {
            vec2 offset = gl_Position.xy / gl_Position.w - center.xy / center.w;
            vec2 pixelOffset = offset / draw.uvScale.xy;
            float lengthSquared = dot(pixelOffset, pixelOffset);
            if (lengthSquared > 0.0001)
                gl_Position.xy += pixelOffset * inversesqrt(lengthSquared) * draw.uvScale.xy * gl_Position.w;
        }
    }
}
