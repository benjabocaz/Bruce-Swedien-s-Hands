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
        # Recorta espacio transparente sobrante si existe canal alfa
        bbox = img.getbbox()
        if bbox:
            img = img.crop(bbox)
        img.save(path, "PNG", optimize=True)
        print(f"{filename} recortado y optimizado.")
