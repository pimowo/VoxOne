#!/usr/bin/env python3
"""Compile the production SSD1322 LIVE renderer with a bounded framebuffer."""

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
renderer = (root / "src/displays/ssd1322_live_v5.h").read_text(
    encoding="utf-8"
)
widget_start = display.index("class Ssd1322StatusWidget : public Widget {")
widget_end = display.index("\n};", widget_start)
widget = display[widget_start:widget_end]
assert "capturePlayerDisplayView" in widget
assert "renderer_.render(dsp, frame)" in widget
assert "voxone_oled_lab_m0::render(dsp, frame)" in widget
assert "player." not in widget
assert "sourceManager" not in widget
assert "strftime" not in widget
assert "if (!ssd1322Active()) pages[PG_PLAYER]->addWidget(_clock);" in display
assert "scrollOffset" in renderer
assert "ssd1322AudioBadge(view.audioInfo)" in widget
assert "sourceVuValueKnown(view.vu.state)" in widget
assert "if (!smallOledActive() && !ssd1322Active()) {\n    if(_vuwidget)" in display
assert "void onDeactivated() override" in widget
assert "renderer_.invalidate();" in widget
assert "if (wasActive && !_active) onDeactivated();" in (
    root / "src/displays/widgets/widgets.h"
).read_text(encoding="utf-8")

with tempfile.TemporaryDirectory(prefix="voxone-ssd1322-render-") as temp:
    executable = Path(temp) / "ssd1322_live_native"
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
            str(root / "test/ssd1322_live_native.cpp"),
            "-o",
            str(executable),
        ]
        + flags,
        cwd=root,
        check=True,
    )
    subprocess.run([str(executable)], cwd=root, check=True)

print("SSD1322 production LIVE renderer, framebuffer bounds and states: PASS")
