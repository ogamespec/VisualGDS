"""Build UI-ready mask composites from the restored SM83 topology masks.

The source PNGs are transparent line art.  We recolour each layer for the two
UI themes (dark and light) and crop regions that show real routing, standard
cells, diffusion islands and mask labels.
"""

from pathlib import Path

import numpy as np
from PIL import Image


SRC = Path(r"C:\Work\dmgcpu\imgstore\topo")
OUT = Path(r"C:\Work\VisualGDS\assets")
OUT.mkdir(parents=True, exist_ok=True)

CROPS = {
    "a": (1900, 3200, 3400, 4200),   # register file: poly gates, labels, local metal
    "b": (3000, 4200, 4500, 5200),   # regular standard-cell rows
    "c": (4500, 900, 6000, 1900),    # dense ROM / decode matrix
    "d": (2300, 900, 3800, 1900),    # cell blocks + module labels + large islands
    "e": (3800, 1200, 5300, 2200),   # dense control logic
    # Exact aspect ratios of the three main viewports (1500 px wide).
    "a2": (1900, 3270, 3400, 4166),
    "d2": (2300, 1030, 3800, 1759),
    "e2": (3800, 1320, 5300, 2021),
}

THEMES = {
    "dark": {
        "diffusion": (255, 200, 87),
        "pockets": ((109, 98, 255), 0.26),
        "poly": (255, 111, 181),
        "metal": (92, 184, 255),
        "vias": {"red": (255, 104, 124), "green": (64, 226, 156), "neutral": (150, 190, 240)},
        "modules": ((124, 146, 178), 0.20),
        "labels": ((222, 236, 255), 0.90),
    },
    "light": {
        "diffusion": (231, 166, 21),
        "pockets": ((238, 150, 137), 0.42),
        "poly": (207, 43, 136),
        "metal": (42, 94, 210),
        "vias": {"red": (211, 58, 75), "green": (11, 139, 94), "neutral": (60, 92, 133)},
        "modules": ((101, 123, 149), 0.22),
        "labels": ((27, 35, 51), 0.85),
    },
}

ORDER = ["pockets", "diffusion", "poly", "metal", "vias", "modules", "labels"]


def open_crop(layer: str, crop: tuple[int, int, int, int]) -> Image.Image:
    return Image.open(SRC / f"sm83_{layer}.png").convert("RGBA").crop(crop)


def multiply_alpha(im: Image.Image, factor: float) -> Image.Image:
    alpha = im.getchannel("A").point(lambda value: int(value * factor))
    rgb = Image.new("RGB", im.size, im.getpixel((0, 0))[:3])
    return Image.merge("RGBA", (*rgb.split(), alpha))


def solid_layer(im: Image.Image, colour: tuple[int, int, int], alpha: float = 1.0) -> Image.Image:
    alpha_channel = im.getchannel("A")
    if alpha != 1.0:
        alpha_channel = alpha_channel.point(lambda value: int(value * alpha))
    layer = Image.new("RGBA", im.size, (*colour, 0))
    layer.putalpha(alpha_channel)
    return layer


def via_layer(im: Image.Image, palette: dict[str, tuple[int, int, int]]) -> Image.Image:
    data = np.asarray(im).astype(np.int16)
    r, g, b, a = (data[..., i] for i in range(4))
    out = np.zeros_like(data, dtype=np.uint8)
    red = (r > g + 45) & (r > b + 45)
    green = (g > r + 45) & (g > b + 45)
    neutral = ~(red | green)
    for mask, key in ((red, "red"), (green, "green"), (neutral, "neutral")):
        out[mask, 0] = palette[key][0]
        out[mask, 1] = palette[key][1]
        out[mask, 2] = palette[key][2]
        out[mask, 3] = a[mask]
    return Image.fromarray(out, "RGBA")


def make_composite(crop_key: str, theme: str) -> Image.Image:
    crop = CROPS[crop_key]
    t = THEMES[theme]
    base = Image.new("RGBA", (crop[2] - crop[0], crop[3] - crop[1]), (0, 0, 0, 0))
    for name in ORDER:
        layer = open_crop(name, crop)
        if name == "vias":
            styled = via_layer(layer, t["vias"])
        else:
            value = t[name]
            if isinstance(value, tuple) and isinstance(value[0], tuple):
                colour, opacity = value
                styled = solid_layer(layer, colour, opacity)
            else:
                styled = solid_layer(layer, value)
        base = Image.alpha_composite(base, styled)
    return base.resize((base.width * 2, base.height * 2), Image.Resampling.LANCZOS)


def save_composite(name: str, crop_key: str, theme: str) -> None:
    image = make_composite(crop_key, theme)
    image.save(OUT / name, optimize=True)
    print("composite", name, image.size)


def make_layer_thumb(layer: str, theme: str) -> Image.Image:
    crop = CROPS["a"]
    im = open_crop(layer, crop)
    t = THEMES[theme]
    if layer == "vias":
        styled = via_layer(im, t["vias"])
    else:
        value = t[layer]
        if isinstance(value, tuple) and isinstance(value[0], tuple):
            colour, opacity = value
            styled = solid_layer(im, colour, opacity)
        else:
            styled = solid_layer(im, value)
    out = Image.new("RGBA", styled.size, (0, 0, 0, 0))
    out = Image.alpha_composite(out, styled)
    return out.resize((640, 427), Image.Resampling.LANCZOS)


def main() -> None:
    save_composite("chip-v1-main.png", "a2", "dark")
    save_composite("chip-v2-main.png", "d2", "light")
    save_composite("chip-v3-main.png", "e2", "dark")
    save_composite("chip-v1-c.png", "c", "dark")
    save_composite("chip-v2-c.png", "c", "light")
    save_composite("chip-v3-c.png", "c", "dark")
    for layer in ORDER:
        for theme in THEMES:
            thumb = make_layer_thumb(layer, theme)
            thumb.save(OUT / f"layer-{theme}-{layer}.png", optimize=True)
    print("done")


if __name__ == "__main__":
    main()
