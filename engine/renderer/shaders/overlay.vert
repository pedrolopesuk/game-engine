#version 450
layout(push_constant) uniform Rect {
    vec4 centerSize; // xy = NDC center, zw = NDC half-size
    vec4 color;
} rect;
layout(location = 0) out vec4 fillColor;
void main() {
    const vec2 corners[6] = vec2[](vec2(-1.0, -1.0), vec2(1.0, -1.0), vec2(1.0, 1.0),
                                   vec2(-1.0, -1.0), vec2(1.0, 1.0), vec2(-1.0, 1.0));
    gl_Position = vec4(rect.centerSize.xy + corners[gl_VertexIndex] * rect.centerSize.zw, 0.0, 1.0);
    fillColor = rect.color;
}
