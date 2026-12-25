#version 440

layout(location = 0) in vec2 v_p;
layout(location = 1) flat in vec2 v_half;
layout(location = 2) flat in vec4 v_radii;
layout(location = 3) flat in vec4 v_fill;
layout(location = 4) flat in vec4 v_border;
layout(location = 5) flat in vec4 v_params;

layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
};

// Rational degree-4 Apple continuous supercircle SDF (1.528665 lead ratio) with
// smooth circular capsule/circle fallback and exact algebraic non-corner fast paths.
float continuousRectSdf(vec2 pAbs, vec2 halfSz, float r, vec2 arg2) {
    vec2 qBox = pAbs - halfSz;
    if (r <= 1e-4) {
        return length(max(qBox, vec2(0.0))) + min(max(qBox.x, qBox.y), 0.0);
    }

    // Exact 3-instruction fast path for circles.
    if (abs(halfSz.x - halfSz.y) < 0.5 && r >= min(halfSz.x, halfSz.y) - 0.5) {
        return length(pAbs) - r;
    }

    float rLead = r * 1.528665;
    vec2 qLead = qBox + vec2(rLead);

    // Exact algebraic fast paths for non-corner regions (~90% of pixels).
    if (qLead.x <= 0.0 && qLead.y <= 0.0) {
        return max(qBox.x, qBox.y);
    }
    if (qLead.x <= 0.0 && qBox.y >= -r) {
        return qBox.y;
    }
    if (qLead.y <= 0.0 && qBox.x >= -r) {
        return qBox.x;
    }

    float rEff = mix(rLead, r, max(arg2.x, arg2.y));
    vec2 qEff = qBox + vec2(rEff);
    vec2 qNorm = max(qLead / max(rLead, 1e-5), vec2(0.0));

    float L = length(qNorm);
    float mx = max(qNorm.x, qNorm.y);
    float mn = min(qNorm.x, qNorm.y);
    float t = mx > 0.0 ? clamp(mn / mx, 0.0, 1.0) : 0.0;

    float poly = (((-0.926054 * t + 3.15601) * t - 3.64122) * t + 1.26803) * t + 0.268531;
    float dSuper = (L + 1.0) - 1.0 / max(1.0 - t * t * clamp(L, 0.0, 1.0) * poly, 1e-4);

    vec2 qCirc = max(qNorm * 1.528665 - vec2(0.528665), vec2(0.0));
    float dCirc = length(qCirc) * 0.65416556 + 0.34583443;

    float dBlend;
    if (mx <= 0.0) {
        dBlend = mix(dSuper, dCirc, max(arg2.x, arg2.y)) - 1.0;
    } else {
        float mX = mix(dSuper, dCirc, arg2.x);
        float mY = mix(dSuper, dCirc, arg2.y);
        float s = qNorm.y > qNorm.x ? 1.0 : -1.0;
        dBlend = mix(mX, mY, clamp(0.5 - s + s * t, 0.0, 1.0)) - 1.0;
    }

    return min(max(qEff.x, qEff.y), 0.0) + rLead * dBlend;
}

void main() {
    vec2 halfSz = v_half;
    float minH = min(halfSz.x, halfSz.y);

    // Quadrant corner radius lookup: v_radii = (TL, TR, BR, BL).
    vec2 row = mix(v_radii.xy, v_radii.wz, step(0.0, v_p.y));
    float r = clamp(mix(row.x, row.y, step(0.0, v_p.x)), 0.0, minH);

    // Smoothly taper continuous supercircle to circular arc as radius approaches half-extent.
    vec2 arg2 = (v_params.z > 0.5 && r > 1e-4)
        ? clamp(vec2(2.8915570) - 1.4457785 * (2.0 * halfSz) / (1.528665 * r), vec2(0.0), vec2(1.0))
        : vec2(1.0);

    float sd = continuousRectSdf(abs(v_p), halfSz, r, arg2);

    // 1-physical-pixel analytic antialiasing that adapts to DPR and parent scale transforms.
    float fw = 0.5 * max(fwidth(v_p.x), fwidth(v_p.y));
    float aa = max(fw > 1e-4 ? fw : v_params.y, 1e-4);
    float inv2Aa = 0.5 / aa;

    float outerCov = clamp(0.5 - sd * inv2Aa, 0.0, 1.0);
    if (outerCov <= 0.0) {
        discard;
    }

    vec4 surf = v_fill;
    float bw = min(v_params.x, minH);
    if (bw > 1e-4 && v_border.a > 1e-4) {
        float innerCov = clamp(0.5 + (sd + bw) * inv2Aa, 0.0, 1.0);
        vec4 bc = v_border * innerCov;
        surf = bc + v_fill * (1.0 - bc.a);
    }

    fragColor = surf * (outerCov * qt_Opacity);
}
