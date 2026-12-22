"""Windows host test and framebuffer preview. Requires ziglang 0.14.1 and Pillow."""
from pathlib import Path
import os
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "tools/sim/build"
OUT.mkdir(parents=True, exist_ok=True)
os.chdir(ROOT)
os.environ["ZIG_GLOBAL_CACHE_DIR"] = str(OUT / "cache")
os.environ["ZIG_LOCAL_CACHE_DIR"] = str(OUT / "local")
zig = ROOT / ".venv/Lib/site-packages/ziglang/zig.exe"
includes = ["-Itools/sim", "-Ifirmware/PULSE_Deck", "-Ifirmware/libraries/lvgl",
            "-Ifirmware/libraries/ArduinoJson/src", "-DLV_CONF_INCLUDE_SIMPLE", "-O1"]
library = OUT / "lvgl.lib"
if not library.exists() or "--rebuild" in sys.argv:
    files = list(Path("firmware/libraries/lvgl/src").rglob("*.c"))
    args = OUT / "lvgl.rsp"
    args.write_text("\n".join(p.as_posix() for p in files))
    subprocess.run([zig, "build-lib", "-lc", "-O", "ReleaseFast", *includes[:-1],
                    "-femit-bin=" + str(library), "@" + str(args)], check=True)
if "--lib-only" in sys.argv:
    sys.exit()

exe = OUT / "test.exe"
subprocess.run([zig, "c++", *includes, "tools/sim/test.cpp",
                "firmware/PULSE_Deck/pulse_ui.cpp", "firmware/PULSE_Deck/pulse_protocol.cpp",
                "firmware/PULSE_Deck/deck_icons.cpp", "firmware/PULSE_Deck/deck_fonts.cpp",
                library, "-o", exe], check=True)
subprocess.run([exe], cwd=OUT, check=True)

from PIL import Image
pages = []
for name in ("codex", "history", "desktop", "weekly", "low", "status", "apps", "more", "context", "offline",
             "activity", "notice", "question", "error", "home", "home-light", "light", "equipment",
             "silent", "limits-light", "diagnostics", "apps-light"):
    page = Image.open(OUT / (name + ".ppm"))
    pages.append(page)
    page.save(OUT / (name + ".png"))
preview = Image.new("RGB", (664, 8 + 248*(len(pages)//2)), "#222635")
for i, page in enumerate(pages):
    preview.paste(page, (8 + 328*(i % 2), 8 + 248*(i // 2)))
preview.resize((1328, preview.height*2), Image.Resampling.NEAREST).save(OUT / "preview.png")
preview.crop((0, 0, 664, 504)).resize((1328, 1008), Image.Resampling.NEAREST).save(OUT / "codex-deck.png")
preview.crop((0, 1240, 664, 1744)).resize((1328, 1008), Image.Resampling.NEAREST).save(OUT / "notifications.png")
preview.crop((0, 1736, 664, 2488)).resize((1328, 1504), Image.Resampling.NEAREST).save(OUT / "settings.png")
