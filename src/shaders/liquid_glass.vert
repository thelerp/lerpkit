#version 440

layout(location = 0) in vec2 qt_VertexPosition;
layout(location = 1) in vec2 qt_VertexTexCoord;

layout(location = 0) out vec2 v_uv;
layout(location = 1) out vec2 v_localDp;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float dpr;
    float hasBackdrop;
    float dark;

    vec4 sizeAndParams;    // xy = item size (dp), z = bezelWidth (dp), w = thickness (dp)
    vec4 radii;            // TL, TR, BR, BL (dp)
    vec4 optical;          // x = strength, y = rim, z = splay, w = dispersion
    vec4 tintColor;        // rgb = tint color, a = body alpha
    vec4 tintParams;       // x = tintMix (backdrop), y = saturation, z = grain, w = cornerCurve (1=continuous, 0=circular)
    vec4 lightAndPointer;  // xy = normalized lightDir, zw = pointerPos (dp)
    vec4 pointerAndState;  // x = pointerActive, y = hoverFactor, z = pressFactor, w = backdropFlipY
    vec4 backdropRect;     // xy = UV origin in backdropTex, zw = UV size in backdropTex
    vec4 neighborMeta;     // x = neighborCount (0..6), y = bleedStrength, z = blurRadius (dp), w = styleMode
    vec4 neighborGeom[6];  // xy = center (local dp), zw = halfSize (dp)
    vec4 neighborColor[6]; // rgb = neighbor color, a = emission weight
};

void main() {
    v_uv = qt_VertexTexCoord;
    // Derive local dp position from UVs so Qt SceneGraph root-space vertex batching never shifts the SDF.
    v_localDp = qt_VertexTexCoord * sizeAndParams.xy;
    gl_Position = qt_Matrix * vec4(qt_VertexPosition, 0.0, 1.0);
}
