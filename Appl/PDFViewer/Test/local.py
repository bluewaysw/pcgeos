#!/usr/bin/env python3
"""Run local font selection tests with Watcom. Author: Codex/MeyerK."""
import os
from pathlib import Path
import subprocess
import tempfile

component = Path(__file__).resolve().parent.parent
repo = component.parents[1]
watcom = Path(os.environ.get("WATCOM", str(Path.home() / "watcom")))
with tempfile.TemporaryDirectory(prefix="Tmp", dir=component / "Test") as tmp:
    tmp = Path(tmp)
    source = (component / "main/gfxFont.goc").read_text(encoding="ascii")
    (tmp / "localcode.inc").write_text(source[source.index("/* Local font selection."):] + "\n", encoding="ascii")
    subprocess.run([str(watcom / "binl/wcl386"), "-q", "-bt=linux",
        "-dPDF_LOCAL_FONT_TEST", "-w4", "-we", "-i=" + str(watcom / "lh"),
        "-i=" + str(repo / "CInclude"), "-i=" + str(tmp), "-fe=local", str(component / "Test/local.c")],
        cwd=tmp, check=True)
    subprocess.run([str(tmp / "local")], cwd=tmp, check=True)
