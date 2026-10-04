#version 450
layout(location = 0) in vec3 litColor;
layout(location = 1) in vec2 textureUV;
layout(set = 0, binding = 0) uniform sampler2D baseColor;
layout(location = 0) out vec4 color;
void main() {
    color = vec4(litColor, 1.0) * texture(baseColor, textureUV);
}
