#version 440

layout(location = 0) in vec2 v_uv;
layout(location = 1) in vec4 v_color;
layout(location = 2) in float v_colorMode;

layout(location = 0, index = 0) out vec4 fragColor;
layout(location = 0, index = 1) out vec4 fragMask;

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

    if (v_colorMode > 1.5) {
        // LCD RGB subpixel mask (Format_A32): per-channel perceptual gamma + dual-source blend
        vec3 m = vec3(
            s.r > 0.0 ? pow(clamp(s.r, 0.0, 1.0), gamma) : 0.0,
            s.g > 0.0 ? pow(clamp(s.g, 0.0, 1.0), gamma) : 0.0,
            s.b > 0.0 ? pow(clamp(s.b, 0.0, 1.0), gamma) : 0.0
        );
        float avgM = dot(m, vec3(0.2126, 0.7152, 0.0722));
        fragColor = vec4(v_color.rgb * m, v_color.a * avgM) * qt_Opacity;
        fragMask  = vec4(m * v_color.a, avgM * v_color.a) * qt_Opacity;
    } else if (v_colorMode > 0.5) {
        // Premultiplied RGBA color emoji
        fragColor = s * v_color.a * qt_Opacity;
        fragMask  = vec4(s.a * v_color.a * qt_Opacity);
    } else {
        // Monochrome grayscale alpha mask (Format_A8)
        float cov = (s.a > 0.0) ? pow(clamp(s.a, 0.0, 1.0), gamma) : 0.0;
        fragColor = v_color * cov * qt_Opacity;
        fragMask  = vec4(v_color.a * cov * qt_Opacity);
    }
}
