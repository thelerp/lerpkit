#version 440

layout(location = 0) in vec2 v_uv;
layout(location = 1) in vec4 v_color;
layout(location = 2) in float v_colorMode;

layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
};

layout(binding = 1) uniform sampler2D atlasTex;

void main() {
    vec4 s = texture(atlasTex, v_uv);
    vec4 col = mix(v_color * s.a, s * v_color.a, v_colorMode);
    fragColor = col * qt_Opacity;
}
