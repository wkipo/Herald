#!/usr/bin/env python3
"""Convert SVG icons to LVGL 8.x TRUE_COLOR_ALPHA C arrays (RGB565 + alpha)."""

import os
import struct
from io import BytesIO
import cairosvg
from PIL import Image

ICON_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT_DIR = os.path.dirname(ICON_DIR)
SIZE = 50  # 40x40 pixels

# SVG filename -> C identifier mapping
ICONS = {
    "ceiling-light-outline.svg": "icon_ceiling_light",
    "chandelier.svg":            "icon_chandelier",
    "floor-lamp-outline.svg":    "icon_floor_lamp",
    "lamp-outline.svg":          "icon_lamp",
    "desk-lamp.svg":             "icon_desk_lamp",
    "led-strip-variant.svg":     "icon_led_strip",
    "television.svg":            "icon_television",
    "amplifier.svg":             "icon_amplifier",
    "power-socket-de.svg":       "icon_power_socket",
    "ev-station.svg":            "icon_ev_station",
    "garage-variant.svg":        "icon_garage_closed",
    "garage-open-variant.svg":   "icon_garage_open",
}

def rgb888_to_rgb565(r, g, b):
    """Convert 8-bit RGB to RGB565 little-endian bytes."""
    r5 = (r >> 3) & 0x1F
    g6 = (g >> 2) & 0x3F
    b5 = (b >> 3) & 0x1F
    val = (r5 << 11) | (g6 << 5) | b5
    return struct.pack('<H', val)

def svg_to_lvgl_c(svg_path, c_name):
    """Convert an SVG to an LVGL C array file."""
    # Render SVG to PNG in memory
    png_data = cairosvg.svg2png(
        url=svg_path,
        output_width=SIZE,
        output_height=SIZE,
    )

    # Open with Pillow and convert to RGBA
    img = Image.open(BytesIO(png_data)).convert("RGBA")
    pixels = img.load()

    # Build LVGL TRUE_COLOR_ALPHA data (RGB565 LE + alpha byte)
    data_bytes = bytearray()
    for y in range(SIZE):
        for x in range(SIZE):
            r, g, b, a = pixels[x, y]
            # The icon is rendered black-on-transparent from SVG.
            # We want white icon on transparent background (LVGL recolors it).
            # So: set color to white (0xFF,0xFF,0xFF), keep alpha from render.
            data_bytes += rgb888_to_rgb565(0xFF, 0xFF, 0xFF)
            data_bytes.append(a)

    # Generate C file
    data_str = ','.join(f'0x{b:02X}' for b in data_bytes)
    # Break into lines of ~24 bytes (72 hex values) for readability
    chunks = []
    vals = [f'0x{b:02X}' for b in data_bytes]
    line_size = 48  # values per line
    for i in range(0, len(vals), line_size):
        chunks.append(','.join(vals[i:i+line_size]))
    data_lines = ',\n    '.join(chunks)

    c_code = f"""// Auto-generated LVGL icon from {os.path.basename(svg_path)}
// Size: {SIZE}x{SIZE}, Format: LV_IMG_CF_TRUE_COLOR_ALPHA

#include "ui.h"

#ifndef LV_ATTRIBUTE_MEM_ALIGN
#define LV_ATTRIBUTE_MEM_ALIGN
#endif

const LV_ATTRIBUTE_MEM_ALIGN uint8_t {c_name}_data[] = {{
    {data_lines}
}};

const lv_img_dsc_t {c_name} = {{
    .header.always_zero = 0,
    .header.w = {SIZE},
    .header.h = {SIZE},
    .data_size = sizeof({c_name}_data),
    .header.cf = LV_IMG_CF_TRUE_COLOR_ALPHA,
    .data = {c_name}_data
}};
"""
    return c_code

def main():
    for svg_file, c_name in ICONS.items():
        svg_path = os.path.join(ICON_DIR, svg_file)
        if not os.path.exists(svg_path):
            print(f"WARNING: {svg_path} not found, skipping")
            continue

        c_code = svg_to_lvgl_c(svg_path, c_name)
        out_path = os.path.join(OUT_DIR, f"{c_name}.c")
        with open(out_path, 'w') as f:
            f.write(c_code)
        print(f"Generated {out_path}")

    print(f"\nDone! Generated {len(ICONS)} icon files.")

if __name__ == "__main__":
    main()
