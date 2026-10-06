#version 450
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec2 uv;
layout(location = 0) out vec3 litColor;
layout(location = 1) out vec2 textureUV;
layout(location = 2) flat out float solid;
layout(push_constant) uniform Draw {
    mat4 mvp;
    vec4 tint;
    vec4 uvScale;
} draw;
void main() {
    gl_Position = draw.mvp * vec4(position, 1.0);
    solid = draw.uvScale.z;
    if (solid > 0.5) {
        vec4 center = draw.mvp * vec4(0.0, 0.0, 0.0, 1.0);
        if (center.w > 0.0 && gl_Position.w > 0.0) {
            vec2 offset = gl_Position.xy / gl_Position.w - center.xy / center.w;
            vec2 pixelOffset = offset / draw.uvScale.xy;
            float lengthSquared = dot(pixelOffset, pixelOffset);
            if (lengthSquared > 0.0001)
                gl_Position.xy += pixelOffset * inversesqrt(lengthSquared) * draw.uvScale.xy * gl_Position.w;
        }
        litColor = draw.tint.rgb;
        textureUV = vec2(0.0);
        return;
    }
    float light = 0.25 + 0.75 * max(dot(normal, normalize(vec3(0.4, 0.8, 0.5))), 0.0);
    litColor = draw.tint.rgb * light;
    textureUV = uv * draw.uvScale.xy;
}
