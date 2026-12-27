#version 440

layout(location = 0) in vec2 v_uv;
layout(location = 1) in vec4 v_color;
layout(location = 2) in float v_colorMode;

layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;      // offset 0  (64 bytes)
    vec2 viewportSize;   // offset 64 (8 bytes)
    float qt_Opacity;    // offset 72 (4 bytes)
    float snapToPixels;  // offset 76 (4 bytes)
};

layout(binding = 1) uniform sampler2D atlasTex;

void main() {
    vec4 s = texture(atlasTex, v_uv);
    float fgA = max(v_color.a, 1e-4);
    vec3 rgb = v_color.rgb / fgA;
    float luma = dot(rgb, vec3(0.2126, 0.7152, 0.0722));
    float gamma = 1.38 - 0.66 * luma;
    float cov = (s.a > 0.0) ? pow(clamp(s.a, 0.0, 1.0), gamma) : 0.0;
    vec4 col = mix(v_color * cov, s * v_color.a, v_colorMode);
    fragColor = col * qt_Opacity;
}
