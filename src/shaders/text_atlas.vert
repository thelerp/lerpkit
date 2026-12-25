#version 440

layout(location = 0) in vec2 qt_VertexPosition;
layout(location = 1) in vec2 aUv;
layout(location = 2) in vec4 aColor;     // premultiplied RGBA
layout(location = 3) in float aColorMode; // 0.0 = alpha mask * aColor, 1.0 = RGBA emoji * aColor.a

layout(location = 0) out vec2 v_uv;
layout(location = 1) out vec4 v_color;
layout(location = 2) out float v_colorMode;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
};

void main() {
    v_uv = aUv;
    v_color = aColor;
    v_colorMode = aColorMode;
    gl_Position = qt_Matrix * vec4(qt_VertexPosition, 0.0, 1.0);
}
