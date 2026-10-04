#version 450
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec2 uv;
layout(location = 0) out vec3 litColor;
layout(location = 1) out vec2 textureUV;
layout(push_constant) uniform Draw {
    mat4 mvp;
    vec4 tint;
    vec4 uvScale;
} draw;
void main() {
    gl_Position = draw.mvp * vec4(position, 1.0);
    float light = 0.25 + 0.75 * max(dot(normal, normalize(vec3(0.4, 0.8, 0.5))), 0.0);
    litColor = draw.tint.rgb * light;
    textureUV = uv * draw.uvScale.xy;
}
