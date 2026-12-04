import os
from PIL import Image

ASSETS_DIR = "Assets"
ELEMENTS_TO_CLEAN = ["fader_cap.png", "knob.png", "btn_on.png", "btn_off.png"]

bg_path = os.path.join(ASSETS_DIR, "background.png")
if os.path.exists(bg_path):
    bg = Image.open(bg_path).convert("RGB")
    bg = bg.resize((1600, 900), Image.Resampling.LANCZOS)
    bg.save(bg_path, "PNG", optimize=True)
    print("background.png optimizado a 1600x900.")

for filename in ELEMENTS_TO_CLEAN:
    path = os.path.join(ASSETS_DIR, filename)
    if os.path.exists(path):
        img = Image.open(path).convert("RGBA")
        pixels = img.load()
        w, h = img.size

        # Si el píxel de la esquina superior izquierda es gris neutro tipo cuadrícula (R≈G≈B)
        # hacemos transparentes los píxeles grises neutros claros/medios de fondo
        for y in range(h):
            for x in range(w):
                r, g, b, a = pixels[x, y]
                max_rg = abs(r - g)
                max_gb = abs(g - b)
                if max_rg <= 10 and max_gb <= 10 and r >= 110:
                    pixels[x, y] = (r, g, b, 0)

        bbox = img.getbbox()
        if bbox:
            img = img.crop(bbox)
        img.save(path, "PNG", optimize=True)
        print(f"{filename} procesado y recortado.")
