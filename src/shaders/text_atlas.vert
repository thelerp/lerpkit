#version 440

layout(location = 0) in vec2 qt_VertexPosition;
layout(location = 1) in vec2 aUv;
layout(location = 2) in vec4 aColor;     // premultiplied RGBA
layout(location = 3) in float aColorMode; // 0.0 = alpha mask * aColor, 1.0 = RGBA emoji * aColor.a

layout(location = 0) out vec2 v_uv;
layout(location = 1) out vec4 v_color;
layout(location = 2) out float v_colorMode;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;      // offset 0  (64 bytes)
    vec2 viewportSize;   // offset 64 (8 bytes)
    float qt_Opacity;    // offset 72 (4 bytes)
    float snapToPixels;  // offset 76 (4 bytes)
};

void main() {
    v_uv = aUv;
    v_color = aColor;
    v_colorMode = aColorMode;
    vec4 clip = qt_Matrix * vec4(qt_VertexPosition, 0.0, 1.0);
    if (snapToPixels > 0.5 && viewportSize.x > 0.0 && viewportSize.y > 0.0 && abs(clip.w) > 1e-6) {
        vec2 ndc = clip.xy / clip.w;
        vec2 px = floor((ndc * 0.5 + 0.5) * viewportSize + 0.5);
        clip.xy = ((px / viewportSize) * 2.0 - 1.0) * clip.w;
    }
    gl_Position = clip;
}
