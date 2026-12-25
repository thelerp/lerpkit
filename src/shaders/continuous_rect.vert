#version 440

layout(location = 0) in vec2 qt_VertexPosition;
layout(location = 1) in vec4 aLocalAndHalf; // xy = local pos from center (dp), zw = halfSize (dp)
layout(location = 2) in vec4 aRadii;        // TL, TR, BR, BL (dp)
layout(location = 3) in vec4 aFill;         // premultiplied RGBA
layout(location = 4) in vec4 aBorder;       // premultiplied RGBA
layout(location = 5) in vec4 aParams;       // x = borderWidth (dp), y = aaHalf (dp), z = continuousCurve (1/0), w = unused

layout(location = 0) out vec2 v_p;
layout(location = 1) flat out vec2 v_half;
layout(location = 2) flat out vec4 v_radii;
layout(location = 3) flat out vec4 v_fill;
layout(location = 4) flat out vec4 v_border;
layout(location = 5) flat out vec4 v_params;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
};

void main() {
    // aLocalAndHalf.xy is unaffected by Qt SceneGraph root-space vertex batching.
    v_p = aLocalAndHalf.xy;
    v_half = aLocalAndHalf.zw;
    v_radii = aRadii;
    v_fill = aFill;
    v_border = aBorder;
    v_params = aParams;
    gl_Position = qt_Matrix * vec4(qt_VertexPosition, 0.0, 1.0);
}
