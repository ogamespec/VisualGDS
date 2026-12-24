"""Build resources for the native VisualGDS application.

Per-layer images are used by the SDL3/ImGui viewer so that layer checkboxes
really compose the visible scene.  The source masks are also bundled so the
PNG -> GDS wizard can trace them without the original 8k masks.
"""

from pathlib import Path

from PIL import Image, ImageDraw

import make_assets as m


ROOT = Path(r"C:\Work\VisualGDS")
OUT = ROOT / "assets" / "app"
SOURCE = Path(r"C:\Work\dmgcpu\imgstore\topo")

SCENES = {
    1: ("a2", "dark", (7, 12, 19)),
    2: ("d2", "light", (251, 248, 242)),
    3: ("e2", "dark", (6, 15, 26)),
}


def styled_layer(layer: str, crop: tuple[int, int, int, int], theme: str) -> Image.Image:
    im = m.open_crop(layer, crop)
    t = m.THEMES[theme]
    if layer == "vias":
        return m.via_layer(im, t["vias"])
    value = t[layer]
    if isinstance(value, tuple) and isinstance(value[0], tuple):
        colour, opacity = value
        return m.solid_layer(im, colour, opacity)
    return m.solid_layer(im, value)


def build_scene(index: int) -> None:
    crop_key, theme, bg = SCENES[index]
    crop = m.CROPS[crop_key]
    destination = OUT / f"scene{index}"
    destination.mkdir(parents=True, exist_ok=True)
    composite = Image.new("RGBA", (crop[2] - crop[0], crop[3] - crop[1]), (0, 0, 0, 0))
    for layer in m.ORDER:
        image = styled_layer(layer, crop, theme)
        image.save(destination / f"layer-{layer}.png", optimize=True)
        composite = Image.alpha_composite(composite, image)
    background = Image.new("RGBA", composite.size, (*bg, 255))
    preview = Image.alpha_composite(background, composite)
    preview.save(destination / "preview.png", optimize=True)
    print("scene", index, composite.size)


def build_sources() -> None:
    destination = OUT / "sources"
    destination.mkdir(parents=True, exist_ok=True)
    crop = m.CROPS["a2"]
    for layer in ["diffusion", "pockets", "poly", "metal", "vias", "labels", "modules"]:
        image = Image.open(SOURCE / f"sm83_{layer}.png").convert("RGBA").crop(crop)
        image.save(destination / f"sm83_{layer}.png", optimize=True)
    print("sources", len(list(destination.glob("*.png"))))


def build_icon() -> None:
    size = 256
    image = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    draw = ImageDraw.Draw(image)
    draw.rounded_rectangle((8, 8, 248, 248), radius=56, fill=(11, 17, 26, 255), outline=(62, 224, 161, 255), width=7)
    draw.rounded_rectangle((72, 72, 184, 184), radius=20, outline=(62, 224, 161, 255), width=10)
    draw.rounded_rectangle((101, 101, 155, 155), radius=9, fill=(62, 224, 161, 255))
    for offset in (100, 128, 156):
        draw.line((offset, 48, offset, 72), fill=(62, 224, 161, 255), width=8)
        draw.line((offset, 184, offset, 208), fill=(62, 224, 161, 255), width=8)
        draw.line((48, offset, 72, offset), fill=(62, 224, 161, 255), width=8)
        draw.line((184, offset, 208, offset), fill=(62, 224, 161, 255), width=8)
    image.resize((64, 64), Image.Resampling.LANCZOS).save(OUT / "icon.png")
    print("icon")


def main() -> None:
    OUT.mkdir(parents=True, exist_ok=True)
    for index in SCENES:
        build_scene(index)
    build_sources()
    build_icon()


if __name__ == "__main__":
    main()
