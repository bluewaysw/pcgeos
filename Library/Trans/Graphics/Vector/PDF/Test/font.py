#!/usr/bin/env python3
"""Check real TTF embedding and bounded failure paths. Author: Codex/MeyerK."""
import os
from pathlib import Path
import re
import struct
import subprocess
import tempfile

component = Path(__file__).resolve().parent.parent
repo = component.parents[4]
watcom = Path(os.environ.get("WATCOM", str(Path.home() / "watcom")))


def run(args, cwd):
    result = subprocess.run(args, cwd=cwd, stdout=subprocess.PIPE,
                            stderr=subprocess.PIPE)
    if result.returncode or result.stderr:
        raise RuntimeError(f"{args}: {result.stdout.decode(errors='replace')}"
                           f"{result.stderr.decode(errors='replace')}")
    return result.stdout


def tables(data):
    result = {}
    for i in range(struct.unpack_from(">H", data, 4)[0]):
        tag, _, offset, size = struct.unpack_from(">4sIII", data, 12 + i * 16)
        result[tag] = (offset, size, 12 + i * 16)
    return result


def family(data, ts):
    offset, _, _ = ts[b"name"]
    _, count, storage = struct.unpack_from(">HHH", data, offset)
    for i in range(count):
        platform, encoding, _, name, size, pos = struct.unpack_from(
            ">HHHHHH", data, offset + 6 + i * 12)
        if name == 1 and platform in (1, 3):
            return data[offset + storage + pos:offset + storage + pos + size].decode(
                "utf-16-be" if platform == 3 else "mac_roman")
    raise AssertionError("Missing family name")


def check_pdf(data, original):
    xref = int(re.search(rb"startxref\n(\d+)\n%%EOF", data)[1])
    lines = data[xref:].split(b"\n")
    assert lines[0] == b"xref"
    first, count = map(int, lines[1].split())
    assert first == 0
    entries = [line.split() for line in lines[2:2 + count]]
    free = {i for i, entry in enumerate(entries) if entry[2] == b"f"}
    seen = {0}
    nxt = int(entries[0][0])
    while nxt:
        assert nxt in free and nxt not in seen
        seen.add(nxt)
        nxt = int(entries[nxt][0])
    assert seen == free
    for i, (offset, _, state) in enumerate(entries):
        if state == b"n":
            assert data[int(offset):].startswith(f"{i} 0 obj\n".encode())
    for obj in (787, 788):
        offset = int(entries[obj][0])
        start = data.index(b"stream\n", offset) + len(b"stream\n")
        size = int(re.search(rb"/Length (\d+)", data[offset:start])[1])
        assert data[start + size:].startswith((b"\nendstream", b"endstream"))
        if obj == 787:
            assert data[start:start + size] == original
    assert data.count(b"/FontFile2 ") == 1
    assert b"/Filter" not in data[:int(entries[787][0])]


with tempfile.TemporaryDirectory(prefix="Tmp", dir=component / "Test") as tmp:
    tmp = Path(tmp)
    run([str(watcom / "binl/wcl386"), "-q", "-bt=linux", "-dPDF_HOST_TEST",
         "-w4", "-we", "-i=" + str(watcom / "lh"),
         "-i=" + str(repo / "CInclude"), "-i=" + str(component),
         "-fe=fontcheck", str(component / "Test/font.c"),
         str(component / "pdfWriter.c")], tmp)
    accepted = rejected = 0
    sizes = []
    for path in sorted((repo / "FontData/Ttf").glob("*.ttf")):
        data = path.read_bytes()
        ts = tables(data)
        name = family(data, ts)
        offset = ts[b"OS/2"][0]
        flags = struct.unpack_from(">H", data, offset + 8)[0]
        allow = flags in (0, 8, 256, 264) and name not in (
            "Dingbats", "MarVoSym", "Standard Symbols PS")
        (tmp / "font.ttf").write_bytes(data)
        run([str(tmp / "fontcheck"), "font.pdf", name, str(int(allow))], tmp)
        if not allow:
            rejected += 1
            continue
        accepted += 1
        pdf = (tmp / "font.pdf").read_bytes()
        check_pdf(pdf, data)
        report = run(["pdffonts", "font.pdf"], tmp).decode()
        assert re.search(r"TrueType\s+Custom\s+yes\s+no\s+yes\s+785\s+0", report)
        text = run(["pdftotext", "font.pdf", "-"], tmp).decode()
        assert "\u00c4" in text and "\u00df" in text
        run(["pdftoppm", "-f", "1", "-singlefile", "-scale-to", "256",
             "-png", "font.pdf", "rendered"], tmp)
        sizes.append(len(pdf))

    data = (repo / "FontData/Ttf/gothicre.ttf").read_bytes()
    ts = tables(data)
    mutations = []
    for flags in (2, 4, 0x200, 0x10, 0x0c):
        changed = bytearray(data)
        struct.pack_into(">H", changed, ts[b"OS/2"][0] + 8, flags)
        mutations.append(changed)
    changed = bytearray(data)
    changed[ts[b"OS/2"][2]:ts[b"OS/2"][2] + 4] = b"XXXX"
    mutations.append(changed)
    mutations.extend((data[:100], data[:len(data) // 2]))
    changed = bytearray(data)
    struct.pack_into(">H", changed, ts[b"head"][0] + 18, 0)
    mutations.append(changed)
    changed = bytearray(data)
    struct.pack_into(">I", changed, ts[b"name"][2] + 8, 0xfffffff0)
    mutations.append(changed)
    for tag, field, value in ((b"maxp", 4, 0), (b"hhea", 34, 65535)):
        changed = bytearray(data)
        struct.pack_into(">H", changed, ts[tag][0] + field, value)
        mutations.append(changed)
    offset = ts[b"cmap"][0]
    count = struct.unpack_from(">H", data, offset + 2)[0]
    for i in range(count):
        platform, encoding, sub = struct.unpack_from(">HHI", data, offset + 4 + 8 * i)
        if (platform, encoding) == (3, 1):
            for field, value in ((0, 6), (2, 8), (6, 65535)):
                changed = bytearray(data)
                struct.pack_into(">H", changed, offset + sub + field, value)
                mutations.append(changed)
            break
    for changed in mutations:
        (tmp / "font.ttf").write_bytes(changed)
        run([str(tmp / "fontcheck"), "unused.pdf", "URW Gothic", "0"], tmp)
    print(f"TrueType: {accepted} bundled faces embedded; {rejected} unsupported/restricted")
    print(f"Malformed/restricted fixtures: {len(mutations)} passed")
    print("Watcom permission, allocation, I/O, reuse and 32-face limit checks passed")
    print("Poppler rendering/extraction, raw font bytes, stream lengths and xref checks passed")
    print(f"Two-page host fixtures: {min(sizes)}..{max(sizes)} bytes; no GEOS size comparison")
