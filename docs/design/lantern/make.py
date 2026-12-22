#!/usr/bin/env python3
"""Draws the art of Lantern Hollow again: python3 make.py <headless Chromium> <folder of the project>

The pictures and models in the project are the finished result; nothing in the build runs this. It is needed only
to change them.
"""
import pathlib
import subprocess
import sys
import tempfile

import drawings
import models


def render(browser, name, text, target):
    width, height = text.split('width="')[1].split('"')[0], text.split('height="')[1].split('"')[0]
    with tempfile.TemporaryDirectory() as folder:
        page = pathlib.Path(folder) / f"{name}.html"
        page.write_text(f"<!doctype html><style>*{{margin:0}}svg{{display:block}}</style>{text}")
        subprocess.run([browser, f"--screenshot={target}", f"--window-size={width},{height}", "--hide-scrollbars",
                        "--default-background-color=00000000", "--force-color-profile=srgb", page.as_uri()],
                       check=True, capture_output=True)


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    browser, project = sys.argv[1], pathlib.Path(sys.argv[2]).resolve()
    for folder in ("art", "models"):
        (project / folder).mkdir(parents=True, exist_ok=True)
    for name, draw in drawings.PICTURES.items():
        render(browser, name, draw(), project / "art" / f"{name}.png")
    stone = (project / "art" / "stone.png").read_bytes()
    for name, build in models.MODELS.items():
        (project / "models" / f"{name}.glb").write_bytes(build().glb(name, stone))


if __name__ == "__main__":
    main()
