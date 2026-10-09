#version 450
// Depth-only pass for Point/Spot light shadow maps (ADR 0051): one draw per caster per shadow
// layer. `viewProjection` is the layer's perspective matrix (renderer::spotShadowMatrix or
// renderer::pointShadowMatrix), so no descriptors are needed.
layout(location = 0) in vec3 position;
layout(push_constant) uniform Draw {
    mat4 model;
    mat4 viewProjection;
} draw;
void main() {
    gl_Position = draw.viewProjection * draw.model * vec4(position, 1.0);
}
