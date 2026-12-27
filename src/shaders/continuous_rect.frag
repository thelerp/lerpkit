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

// G2 continuous supercircle lead-in ratio (1.528665).
const float kContinuousLeadRatio = 1.528665;
const float kContinuousSmoothing = 0.528665;
const float kInvLeadRatio   = 0.65416556; // 1.0 / 1.528665
const float kSmoothOverLead = 0.34583444; // 0.528665 / 1.528665
const float kTaperBias      = 2.8915570;  // 1.528665 / 0.528665
const float kTaperSlope     = 1.8915570;  // 1.0 / 0.528665

vec2 cornerArg2(float r, vec2 avail, float continuousFlag) {
    float maxR = min(avail.x, avail.y);
    if (continuousFlag <= 0.5 || r <= 1e-4 || r >= maxR * 0.995) {
        return vec2(1.0);
    }
    return clamp(vec2(kTaperBias) - kTaperSlope * avail / r, vec2(0.0), vec2(1.0));
}

// Rational degree-4 G2 continuous supercircle SDF (1.528665 lead-in ratio) for a single
// corner quarter-plane, where qBox = (-u, -v) with (u, v) inward from the corner's two edges.
float continuousCornerSdf(vec2 qBox, float r, vec2 arg2) {
    if (r <= 1e-4) {
        return length(max(qBox, vec2(0.0))) + min(max(qBox.x, qBox.y), 0.0);
    }

    // Exact circular arc fast path (CornerCurve::Circular or full-height pill fallback).
    if (arg2.x >= 0.9999 && arg2.y >= 0.9999) {
        vec2 q = qBox + vec2(r);
        return length(max(q, vec2(0.0))) + min(max(q.x, q.y), 0.0) - r;
    }

    float rLead = r * kContinuousLeadRatio;
    vec2 qLead = qBox + vec2(rLead);

    // Exact algebraic fast path outside the corner's lead-in square (~90% of pixels).
    if (qLead.x <= 0.0 || qLead.y <= 0.0) {
        return max(qBox.x, qBox.y);
    }

    float rEff = mix(rLead, r, max(arg2.x, arg2.y));
    vec2 qEff = qBox + vec2(rEff);
    vec2 qNorm = qLead / max(rLead, 1e-5);

    float L = length(qNorm);
    float mx = max(qNorm.x, qNorm.y);
    float mn = min(qNorm.x, qNorm.y);
    float t = mx > 0.0 ? clamp(mn / mx, 0.0, 1.0) : 0.0;

    float poly = (((-0.926054 * t + 3.15601) * t - 3.64122) * t + 1.26803) * t + 0.268531;
    float dSuper = (L + 1.0) - 1.0 / max(1.0 - t * t * clamp(L, 0.0, 1.0) * poly, 1e-4);

    vec2 qCirc = max(qNorm * kContinuousLeadRatio - vec2(kContinuousSmoothing), vec2(0.0));
    float dCirc = length(qCirc) * kInvLeadRatio + kSmoothOverLead;

    float mX = mix(dSuper, dCirc, arg2.x);
    float mY = mix(dSuper, dCirc, arg2.y);
    float s = qNorm.y > qNorm.x ? 1.0 : -1.0;
    float dBlend = mix(mX, mY, clamp(0.5 - s + s * t, 0.0, 1.0)) - 1.0;

    return min(max(qEff.x, qEff.y), 0.0) + rLead * dBlend;
}

void main() {
    vec2 halfSz = v_half;
    float minH = min(halfSz.x, halfSz.y);

    float rMax = max(max(v_radii.x, v_radii.y), max(v_radii.z, v_radii.w));
    float rMin = min(min(v_radii.x, v_radii.y), min(v_radii.z, v_radii.w));

    float sd;
    if (rMax - rMin <= 1e-4) {
        // Uniform-radii fast path (cards, buttons, pills, circles).
        vec2 pAbs = abs(v_p);
        float r = clamp(v_radii.x, 0.0, minH);
        if (abs(halfSz.x - halfSz.y) < 1e-3 && r >= minH - 1e-3) {
            sd = length(pAbs) - minH;
        } else {
            vec2 arg2 = cornerArg2(r, halfSz, v_params.z);
            sd = continuousCornerSdf(pAbs - halfSz, r, arg2);
        }
    } else {
        // Asymmetric per-corner radii: evaluate each corner with its proportional edge share
        // (matching CPU buildContour) so a corner's lead-in never hard-chops across the midline.
        vec2 sz = 2.0 * halfSz;
        vec2 dTL = v_p + halfSz;
        vec2 dBR = halfSz - v_p;

        float rTL = max(v_radii.x, 0.0);
        float rTR = max(v_radii.y, 0.0);
        float rBR = max(v_radii.z, 0.0);
        float rBL = max(v_radii.w, 0.0);

        float topTL = (rTL + rTR > 1e-4) ? sz.x * (rTL / (rTL + rTR)) : halfSz.x;
        float topTR = sz.x - topTL;
        float botBL = (rBL + rBR > 1e-4) ? sz.x * (rBL / (rBL + rBR)) : halfSz.x;
        float botBR = sz.x - botBL;
        float leftTL = (rTL + rBL > 1e-4) ? sz.y * (rTL / (rTL + rBL)) : halfSz.y;
        float leftBL = sz.y - leftTL;
        float rightTR = (rTR + rBR > 1e-4) ? sz.y * (rTR / (rTR + rBR)) : halfSz.y;
        float rightBR = sz.y - rightTR;

        rTL = min(rTL, min(topTL, leftTL));
        rTR = min(rTR, min(topTR, rightTR));
        rBR = min(rBR, min(botBR, rightBR));
        rBL = min(rBL, min(botBL, leftBL));

        float sdTL = continuousCornerSdf(vec2(-dTL.x, -dTL.y), rTL, cornerArg2(rTL, vec2(topTL, leftTL), v_params.z));
        float sdTR = continuousCornerSdf(vec2(-dBR.x, -dTL.y), rTR, cornerArg2(rTR, vec2(topTR, rightTR), v_params.z));
        float sdBR = continuousCornerSdf(vec2(-dBR.x, -dBR.y), rBR, cornerArg2(rBR, vec2(botBR, rightBR), v_params.z));
        float sdBL = continuousCornerSdf(vec2(-dTL.x, -dBR.y), rBL, cornerArg2(rBL, vec2(botBL, leftBL), v_params.z));
        sd = max(max(sdTL, sdTR), max(sdBR, sdBL));
    }

    // Euclidean SDF gradient AA: crisp on 45-degree rotations and non-uniform scales,
    // bounded by screen-space axis gradients to prevent 2x2 corner spikes and thin-bar underflow.
    float gradSd = length(vec2(dFdx(sd), dFdy(sd)));
    float gradX = length(vec2(dFdx(v_p.x), dFdy(v_p.x)));
    float gradY = length(vec2(dFdx(v_p.y), dFdy(v_p.y)));
    float minAxisGrad = min(gradX, gradY);
    float maxAxisGrad = max(gradX, gradY);
    float fw = 0.5 * clamp(gradSd, minAxisGrad, maxAxisGrad);
    float aa = max(fw > 1e-4 ? fw : v_params.y, 1e-4);
    float inv2Aa = 0.5 / aa;

    float outerCov = clamp(0.5 - sd * inv2Aa, 0.0, 1.0);
    if (outerCov <= 0.0) {
        discard;
    }

    // Exact 1D box-filter strip coverage for both thick and subpixel hairline borders.
    vec4 outColor;
    float bw = min(v_params.x, minH);
    if (bw > 1e-4 && v_border.a > 1e-4) {
        float fillCov = clamp(0.5 - (sd + bw) * inv2Aa, 0.0, 1.0);
        float borderCov = max(outerCov - fillCov, 0.0);
        outColor = v_border * borderCov + v_fill * (outerCov - borderCov * v_border.a);
        if (outColor.a <= 0.0) {
            discard;
        }
    } else {
        outColor = v_fill * outerCov;
    }

    fragColor = outColor * qt_Opacity;
}
