#!/usr/bin/env python3
"""Compile the production SSD1322 Hi-Fi renderer with a bounded framebuffer."""

from pathlib import Path
import argparse
import os
import subprocess
import tempfile


root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument("--cxx", default="g++")
args = parser.parse_args()

display = (root / "src/core/display.cpp").read_text(encoding="utf-8")
renderer = (root / "src/displays/ssd1322_hifi_renderer.h").read_text(
    encoding="utf-8"
)
widget_start = display.index("class Ssd1322StatusWidget : public Widget {")
widget_end = display.index("\n#endif", widget_start)
widget = display[widget_start:widget_end]
assert "capturePlayerDisplayView" in widget
assert "ssd1322_hifi::render" in widget
assert "player." not in widget
assert "sourceManager" not in widget
assert "strftime" not in widget
assert "if (!ssd1322Active()) pages[PG_PLAYER]->addWidget(_clock);" in display
assert "displayAudioValueKnown(info.bitrateState)" in renderer
assert "sourceVuValueKnown(view.vu.state)" in renderer

with tempfile.TemporaryDirectory(prefix="voxone-ssd1322-render-") as temp:
    executable = Path(temp) / "ssd1322_hifi_native"
    flags = [] if os.name == "nt" else [
        "-fsanitize=address,undefined",
        "-fno-omit-frame-pointer",
        "-no-pie",
    ]
    subprocess.run(
        [
            args.cxx,
            "-std=c++11",
            "-O1",
            "-g",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-Wno-unused-parameter",
            str(root / "test/ssd1322_hifi_native.cpp"),
            "-o",
            str(executable),
        ]
        + flags,
        cwd=root,
        check=True,
    )
    subprocess.run([str(executable)], cwd=root, check=True)

print("SSD1322 production Hi-Fi renderer, framebuffer bounds and states: PASS")
