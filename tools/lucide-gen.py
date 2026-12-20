#!/usr/bin/env python3
"""
lucide-gen.py: Build-time compiler from lerp-look/ui/LucidePaths.js -> LucidePaths.hpp.

Pre-tessellates all Lucide 24x24 SVG path commands (M/m/L/l/H/h/V/v/C/c/S/s/Q/q/A/a/Z/z)
into 4 simple float opcodes (MoveTo, LineTo, CubicTo, Close) so liblerpkit renders
HiDPI Lucide vector icons without Qt6::Svg or runtime SVG parsing.
"""
import argparse
import math
import re


def to_pascal(name: str) -> str:
    parts = re.split(r"[^A-Za-z0-9]+", name)
    out = "".join((p[0].upper() + p[1:]) if p else "" for p in parts)
    if out and out[0].isdigit():
        out = "Icon" + out
    return out


def arc_to_cubics(x1, y1, rx, ry, phi_deg, fa, fs, x2, y2):
    """Exact W3C SVG F.6.5 elliptical arc -> cubic Bezier segments."""
    if abs(x1 - x2) < 1e-9 and abs(y1 - y2) < 1e-9:
        return []
    rx, ry = abs(rx), abs(ry)
    if rx < 1e-9 or ry < 1e-9:
        return [("L", x2, y2)]

    phi = math.radians(phi_deg % 360.0)
    cos_p, sin_p = math.cos(phi), math.sin(phi)
    dx2, dy2 = (x1 - x2) * 0.5, (y1 - y2) * 0.5
    x1p = cos_p * dx2 + sin_p * dy2
    y1p = -sin_p * dx2 + cos_p * dy2

    lam = (x1p * x1p) / (rx * rx) + (y1p * y1p) / (ry * ry)
    if lam > 1.0:
        s = math.sqrt(lam)
        rx *= s
        ry *= s

    rx2, ry2 = rx * rx, ry * ry
    x1p2, y1p2 = x1p * x1p, y1p * y1p
    num = max(0.0, rx2 * ry2 - rx2 * y1p2 - ry2 * x1p2)
    den = rx2 * y1p2 + ry2 * x1p2
    coef = math.sqrt(num / den) if den > 1e-12 else 0.0
    if fa == fs:
        coef = -coef
    cxp = coef * (rx * y1p / ry)
    cyp = coef * (-ry * x1p / rx)

    cx = cos_p * cxp - sin_p * cyp + (x1 + x2) * 0.5
    cy = sin_p * cxp + cos_p * cyp + (y1 + y2) * 0.5

    def vec_angle(ux, uy, vx, vy):
        dot = ux * vx + uy * vy
        mag = math.hypot(ux, uy) * math.hypot(vx, vy)
        c = max(-1.0, min(1.0, dot / mag)) if mag > 1e-12 else 1.0
        ang = math.acos(c)
        if ux * vy - uy * vx < 0:
            ang = -ang
        return ang

    ux, uy = (x1p - cxp) / rx, (y1p - cyp) / ry
    vx, vy = (-x1p - cxp) / rx, (-y1p - cyp) / ry
    theta1 = vec_angle(1.0, 0.0, ux, uy)
    dtheta = vec_angle(ux, uy, vx, vy)
    if not fs and dtheta > 0:
        dtheta -= 2.0 * math.pi
    elif fs and dtheta < 0:
        dtheta += 2.0 * math.pi

    segs = max(1, int(math.ceil(abs(dtheta) / (math.pi * 0.5))))
    delta = dtheta / segs
    alpha = (4.0 / 3.0) * math.tan(delta * 0.25)

    out = []
    for i in range(segs):
        t1 = theta1 + i * delta
        t2 = t1 + delta
        ct1, st1 = math.cos(t1), math.sin(t1)
        ct2, st2 = math.cos(t2), math.sin(t2)

        def pt(px, py):
            return (cos_p * rx * px - sin_p * ry * py + cx,
                    sin_p * rx * px + cos_p * ry * py + cy)

        p1 = pt(ct1 - alpha * st1, st1 + alpha * ct1)
        p2 = pt(ct2 + alpha * st2, st2 - alpha * ct2)
        p3 = pt(ct2, st2)
        out.append(("C", p1[0], p1[1], p2[0], p2[1], p3[0], p3[1]))
    return out


TOKEN_RE = re.compile(r"[MmLlHhVvCcSsQqTtAaZz]|[-+]?(?:\d*\.\d+|\d+\.?)(?:[eE][-+]?\d+)?")


def parse_svg_path(d: str):
    tokens = TOKEN_RE.findall(d)
    ops = []
    i = 0
    cx = cy = sx = sy = 0.0
    last_ctrl_x = last_ctrl_y = 0.0
    last_cmd = ""
    cmd = ""

    def next_f():
        nonlocal i
        v = float(tokens[i])
        i += 1
        return v

    while i < len(tokens):
        if tokens[i].isalpha():
            cmd = tokens[i]
            i += 1
        else:
            if cmd == "M":
                cmd = "L"
            elif cmd == "m":
                cmd = "l"

        if cmd in ("M", "m"):
            x, y = next_f(), next_f()
            if cmd == "m":
                x += cx; y += cy
            cx, cy = x, y
            sx, sy = x, y
            ops.append((0, x, y))  # MoveTo
        elif cmd in ("L", "l"):
            x, y = next_f(), next_f()
            if cmd == "l":
                x += cx; y += cy
            cx, cy = x, y
            ops.append((1, x, y))  # LineTo
        elif cmd in ("H", "h"):
            x = next_f()
            if cmd == "h":
                x += cx
            cx = x
            ops.append((1, cx, cy))
        elif cmd in ("V", "v"):
            y = next_f()
            if cmd == "v":
                y += cy
            cy = y
            ops.append((1, cx, cy))
        elif cmd in ("C", "c"):
            x1, y1, x2, y2, x, y = next_f(), next_f(), next_f(), next_f(), next_f(), next_f()
            if cmd == "c":
                x1 += cx; y1 += cy; x2 += cx; y2 += cy; x += cx; y += cy
            last_ctrl_x, last_ctrl_y = x2, y2
            cx, cy = x, y
            ops.append((2, x1, y1, x2, y2, x, y))  # CubicTo
        elif cmd in ("S", "s"):
            x2, y2, x, y = next_f(), next_f(), next_f(), next_f()
            if cmd == "s":
                x2 += cx; y2 += cy; x += cx; y += cy
            if last_cmd in ("C", "c", "S", "s"):
                x1, y1 = 2 * cx - last_ctrl_x, 2 * cy - last_ctrl_y
            else:
                x1, y1 = cx, cy
            last_ctrl_x, last_ctrl_y = x2, y2
            cx, cy = x, y
            ops.append((2, x1, y1, x2, y2, x, y))
        elif cmd in ("Q", "q"):
            qx, qy, x, y = next_f(), next_f(), next_f(), next_f()
            if cmd == "q":
                qx += cx; qy += cy; x += cx; y += cy
            c1x, c1y = cx + (2.0 / 3.0) * (qx - cx), cy + (2.0 / 3.0) * (qy - cy)
            c2x, c2y = x + (2.0 / 3.0) * (qx - x), y + (2.0 / 3.0) * (qy - y)
            last_ctrl_x, last_ctrl_y = qx, qy
            cx, cy = x, y
            ops.append((2, c1x, c1y, c2x, c2y, x, y))
        elif cmd in ("T", "t"):
            x, y = next_f(), next_f()
            if cmd == "t":
                x += cx; y += cy
            if last_cmd in ("Q", "q", "T", "t"):
                qx, qy = 2 * cx - last_ctrl_x, 2 * cy - last_ctrl_y
            else:
                qx, qy = cx, cy
            c1x, c1y = cx + (2.0 / 3.0) * (qx - cx), cy + (2.0 / 3.0) * (qy - cy)
            c2x, c2y = x + (2.0 / 3.0) * (qx - x), y + (2.0 / 3.0) * (qy - y)
            last_ctrl_x, last_ctrl_y = qx, qy
            cx, cy = x, y
            ops.append((2, c1x, c1y, c2x, c2y, x, y))
        elif cmd in ("A", "a"):
            rx, ry, rot, fa, fs, x, y = next_f(), next_f(), next_f(), int(next_f()), int(next_f()), next_f(), next_f()
            if cmd == "a":
                x += cx; y += cy
            for seg in arc_to_cubics(cx, cy, rx, ry, rot, fa, fs, x, y):
                if seg[0] == "L":
                    ops.append((1, seg[1], seg[2]))
                else:
                    ops.append((2, seg[1], seg[2], seg[3], seg[4], seg[5], seg[6]))
            cx, cy = x, y
        elif cmd in ("Z", "z"):
            ops.append((3,))  # Close
            cx, cy = sx, sy
        last_cmd = cmd
    return ops


def parse_lucide_js(js_path: str) -> list[tuple[str, str]]:
    text = open(js_path, encoding="utf-8").read()
    # Matches:  iconName: "M...",  or  "icon-name": "M..."
    entries = {}
    for m in re.finditer(r'(?:"([^"]+)"|([A-Za-z_][A-Za-z0-9_]*))\s*:\s*"([^"]+)"', text):
        key = m.group(1) or m.group(2)
        d = m.group(3)
        if d.startswith(("M", "m")):
            entries[key] = d
    # Ensure window controls exist even if not present in LucidePaths.js
    entries.setdefault("minus", "M5 12h14")
    entries.setdefault("square", "M5 5h14v14H5z")
    entries.setdefault("x", "M18 6 6 18M6 6l12 12")
    entries.setdefault("sun", "M12 8a4 4 0 1 0 0 8 4 4 0 0 0 0-8zM12 2v2M12 20v2M4.93 4.93l1.41 1.41M17.66 17.66l1.41 1.41M2 12h2M20 12h2M6.34 17.66l-1.41 1.41M19.07 4.93l-1.41 1.41")
    entries.setdefault("moon", "M12 3a6 6 0 0 0 9 9 9 9 0 1 1-9-9Z")
    entries.setdefault("search", "M11 3a8 8 0 1 0 0 16 8 8 0 0 0 0-16zM21 21l-4.3-4.3")
    entries.setdefault("refresh", "M21 12a9 9 0 1 1-9-9c2.52 0 4.93 1 6.74 2.74L21 8M21 3v5h-5")
    entries.setdefault("cpu", "M6 6h12v12H6zM9 9h6v6H9zM9 2v4M15 2v4M9 18v4M15 18v4M2 9h4M2 15h4M18 9h4M18 15h4")
    entries.setdefault("activity", "M22 12h-4l-3 9L9 3l-3 9H2")
    entries.setdefault("trash", "M3 6h18M19 6v14a2 2 0 0 1-2 2H7a2 2 0 0 1-2-2V6M8 6V4a2 2 0 0 1 2-2h4a2 2 0 0 1 2 2v2")
    entries.setdefault("xCircle", "M12 2a10 10 0 1 0 0 20 10 10 0 0 0 0-20zM15 9l-6 6M9 9l6 6")
    return sorted(entries.items(), key=lambda kv: kv[0])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("js_path")
    ap.add_argument("--out-header", required=True)
    ap.add_argument("--out-impl", required=True)
    args = ap.parse_args()

    items = parse_lucide_js(args.js_path)

    # Deduplicate PascalCase enum names cleanly
    used_enums = set()
    records = []
    for key, d in items:
        ename = to_pascal(key)
        if ename in used_enums:
            continue
        used_enums.add(ename)
        records.append((key, ename, parse_svg_path(d)))

    # Append ABI-safe extra icons at the end so existing IconId ordinals never shift.
    extra_icons = [
        ("eject", "M5 18h14 M12 5l7 9H5Z"),
    ]
    for key, d in extra_icons:
        ename = to_pascal(key)
        if ename not in used_enums:
            used_enums.add(ename)
            records.append((key, ename, parse_svg_path(d)))

    # 1. Public header (enum IconId + iconIdFromName)
    enum_lines = ["  None = 0,"] + [f"  {ename}," for _, ename, _ in records]
    hdr = f"""// AUTO-GENERATED by lucide-gen.py from {args.js_path}
#pragma once
#include <cstdint>
#include <string_view>

namespace lerp::kit {{

enum class IconId : std::uint16_t {{
{chr(10).join(enum_lines)}
}};

IconId iconIdFromName(std::string_view name) noexcept;

}} // namespace lerp::kit
"""
    with open(args.out_header, "w", encoding="utf-8") as f:
        f.write(hdr)

    # 2. Private implementation (packed float buffer + opcode stream -> QPainterPath)
    opcodes = []
    coords = []
    spans = []  # (op_off, op_len, coord_off)
    for _, _, ops in records:
        op_off = len(opcodes)
        c_off = len(coords)
        for op in ops:
            opcodes.append(op[0])
            coords.extend(op[1:])
        spans.append((op_off, len(ops), c_off))

    name_rows = [f'  {{"{key}", IconId::{ename}}},' for key, ename, _ in sorted(records, key=lambda r: r[0])]
    span_rows = ["  {0, 0, 0},"] + [f"  {{{a}, {b}, {c}}}," for a, b, c in spans]
    op_str = ", ".join(str(x) for x in opcodes)
    coord_str = ", ".join(f"{x:.3f}f" for x in coords)

    impl = f"""// AUTO-GENERATED by lucide-gen.py from {args.js_path}
#include "lerp/kit/LucideIcons.hpp"
#include <QPainterPath>
#include <algorithm>
#include <array>
#include <cstdint>

namespace lerp::kit {{

namespace {{

struct NameEntry {{
  std::string_view name;
  IconId id;
}};

constexpr std::array<NameEntry, {len(records)}> kIconNames = {{{{
{chr(10).join(name_rows)}
}}}};

struct PathSpan {{
  std::uint32_t opOff;
  std::uint16_t opCount;
  std::uint32_t coordOff;
}};

constexpr std::array<PathSpan, {len(records) + 1}> kPathSpans = {{{{
{chr(10).join(span_rows)}
}}}};

constexpr std::uint8_t kOps[] = {{ {op_str} }};
constexpr float kCoords[] = {{ {coord_str} }};

}} // namespace

IconId iconIdFromName(std::string_view name) noexcept {{
  auto it = std::lower_bound(kIconNames.begin(), kIconNames.end(), name,
                             [](const NameEntry& e, std::string_view k) {{ return e.name < k; }});
  if (it != kIconNames.end() && it->name == name) return it->id;
  return IconId::None;
}}

QPainterPath buildLucidePath(IconId id) {{
  QPainterPath path;
  const auto idx = static_cast<std::size_t>(id);
  if (idx == 0 || idx >= kPathSpans.size()) return path;
  const PathSpan& sp = kPathSpans[idx];
  std::size_t c = sp.coordOff;
  for (std::uint16_t i = 0; i < sp.opCount; ++i) {{
    switch (kOps[sp.opOff + i]) {{
    case 0: // MoveTo
      path.moveTo(kCoords[c], kCoords[c + 1]);
      c += 2;
      break;
    case 1: // LineTo
      path.lineTo(kCoords[c], kCoords[c + 1]);
      c += 2;
      break;
    case 2: // CubicTo
      path.cubicTo(kCoords[c], kCoords[c + 1], kCoords[c + 2], kCoords[c + 3], kCoords[c + 4], kCoords[c + 5]);
      c += 6;
      break;
    case 3: // Close
      path.closeSubpath();
      break;
    }}
  }}
  return path;
}}

}} // namespace lerp::kit
"""
    with open(args.out_impl, "w", encoding="utf-8") as f:
        f.write(impl)
    print(f"lucide-gen: generated {len(records)} vector icons ({len(opcodes)} opcodes, {len(coords)} floats)")


if __name__ == "__main__":
    main()
