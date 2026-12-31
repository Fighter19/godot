#!/usr/bin/env python3
"""Turn a Godot project into a folder that runs on the PSP.

Needs a PSP export template (scons platform=psp, see README.md) and a desktop editor of the
same Godot version, which imports the assets and writes the PCK. The PSP toolchain is not
needed here.

    python platform/psp/package.py path/to/project path/to/godot_editor

creates path/to/project/build/psp/<name>/ with EBOOT.PBP and EBOOT.pck. Copy that folder to
/PSP/GAME/ on the Memory Stick.
"""

import argparse
import re
import struct
import subprocess
import sys
from pathlib import Path

PRESET = """
[preset.{index}]

name="PSP"
platform="Linux"
runnable=false
dedicated_server=false
custom_features="psp"
export_filter="all_resources"
include_filter=""
exclude_filter="build/*"
export_path=""
script_export_mode=1

[preset.{index}.options]

binary_format/embed_pck=false
texture_format/s3tc_bptc=true
texture_format/etc2_astc=false
binary_format/architecture="x86_64"
"""


def ensure_preset(project: Path) -> None:
    presets = project / "export_presets.cfg"
    text = presets.read_text(encoding="utf-8") if presets.exists() else ""
    if re.search(r'^name="PSP"$', text, re.MULTILINE):
        return
    used = [int(i) for i in re.findall(r"^\[preset\.(\d+)\]$", text, re.MULTILINE)]
    with presets.open("a", encoding="utf-8") as f:
        f.write(PRESET.format(index=max(used, default=-1) + 1))
    print(f'Added an export preset named "PSP" to {presets}')


def make_sfo(title: str) -> bytes:
    def text(value: str, size: int):
        # Cut at a whole character: the XMB shows nothing if the UTF-8 is broken.
        data = value.encode("utf-8")[: size - 1].decode("utf-8", "ignore").encode("utf-8") + b"\0"
        return (0x0204, len(data), size, data.ljust(size, b"\0"))

    def number(value: int):
        return (0x0404, 4, 4, struct.pack("<I", value))

    entries = {  # Keys must be sorted.
        "BOOTABLE": number(1),
        "CATEGORY": text("MG", 4),
        "DISC_ID": text("UCJS10041", 16),
        "DISC_VERSION": text("1.00", 8),
        "MEMSIZE": number(1),  # All 52 MiB of a PSP-2000 or later. A PSP-1000 ignores it.
        "PARENTAL_LEVEL": number(1),
        "PSP_SYSTEM_VER": text("1.00", 8),
        "REGION": number(0x8000),
        "TITLE": text(title, 128),
    }
    keys = b""
    data = b""
    index = b""
    for key, (kind, length, size, value) in entries.items():
        index += struct.pack("<HHIII", len(keys), kind, length, size, len(data))
        keys += key.encode() + b"\0"
        data += value
    keys = keys.ljust((len(keys) + 3) & ~3, b"\0")
    key_offset = 20 + len(index)
    header = struct.pack("<4sIIII", b"\0PSF", 0x0101, key_offset, key_offset + len(keys), len(entries))
    return header + index + keys + data


def read_program(eboot: Path) -> bytes:
    """DATA.PSP, the program inside an EBOOT.PBP."""
    pbp = eboot.read_bytes()
    if pbp[:4] != b"\0PBP":
        sys.exit(f"{eboot} is not an EBOOT.PBP")
    offsets = struct.unpack_from("<8I", pbp, 8)
    return pbp[offsets[6] : offsets[7]]


def write_pbp(path: Path, sections: list) -> None:
    offset = 40
    offsets = []
    body = b""
    for section in sections:
        offsets.append(offset + len(body))
        body += section
    path.write_bytes(struct.pack("<4sI8I", b"\0PBP", 0x00010000, *offsets) + body)


def png(path, size) -> bytes:
    if not path:
        return b""
    data = Path(path).read_bytes()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        sys.exit(f"{path} is not a PNG")
    actual = struct.unpack_from(">II", data, 16)
    if actual != size:
        sys.exit(f"{path} is {actual[0]}x{actual[1]}, the PSP needs {size[0]}x{size[1]}")
    return data


def find_template(three_d: bool) -> Path:
    bin_dir = Path(__file__).resolve().parents[2] / "bin"
    # Release first, then the shortest name: the one without an extra_suffix.
    found = [p for p in bin_dir.glob("godot.psp.template_*.EBOOT.PBP") if (".3d." in p.name) == three_d]
    found.sort(key=lambda p: ("release" not in p.name, len(p.name)))
    if not found:
        kind = "3D" if three_d else "2D"
        sys.exit(f"No PSP template for {kind} games in {bin_dir}, build one or pass --template")
    return found[0]


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("project", type=Path, help="folder with the project.godot")
    parser.add_argument("editor", type=Path, help="desktop Godot editor of the same version")
    parser.add_argument("-o", "--output", type=Path, help="folder to create")
    parser.add_argument("--template", type=Path, help="EBOOT.PBP made by scons (default: the one in bin/)")
    parser.add_argument("--3d", dest="three_d", action="store_true", help="use the template for 3D games")
    parser.add_argument("--title", help="title in the XMB (default: the project's name)")
    parser.add_argument("--icon", help="144x80 PNG for the XMB")
    parser.add_argument("--background", help="480x272 PNG for the XMB")
    parser.add_argument("--single-file", action="store_true", help="put the PCK inside of EBOOT.PBP")
    args = parser.parse_args()

    project = args.project.resolve()
    settings = project / "project.godot"
    if not settings.exists():
        sys.exit(f"No project.godot in {project}")
    title = args.title
    if not title:
        match = re.search(r'^config/name="(.*)"$', settings.read_text(encoding="utf-8"), re.MULTILINE)
        title = match.group(1) if match else project.name

    template = args.template or find_template(args.three_d)
    folder = re.sub(r"[^A-Za-z0-9_-]+", "_", title).strip("_") or "godot_game"
    output = (args.output or project / "build" / "psp" / folder).resolve()
    output.mkdir(parents=True, exist_ok=True)
    build_dir = project / "build"
    if build_dir in output.parents and not (build_dir / ".gdignore").exists():
        (build_dir / ".gdignore").touch()  # Keeps the editor from importing the output.
    ensure_preset(project)

    pck = output / "EBOOT.pck"
    if pck.exists():
        pck.unlink()
    editor = str(args.editor.resolve())
    # A project that was never opened has no imported assets yet.
    subprocess.run([editor, "--headless", "--path", str(project), "--import"], check=True)
    subprocess.run([editor, "--headless", "--path", str(project), "--export-pack", "PSP", str(pck)], check=True)
    if not pck.exists():
        sys.exit("The editor did not write a PCK, see its messages above")

    archive = b""
    if args.single_file:
        data = pck.read_bytes()
        data = data.ljust((len(data) + 7) & ~7, b"\0")
        archive = data + struct.pack("<Q4s", len(data), b"GDPC")
        pck.unlink()

    icon = png(args.icon, (144, 80))
    background = png(args.background, (480, 272))
    # PARAM.SFO, ICON0.PNG, ICON1.PMF, PIC0.PNG, PIC1.PNG, SND0.AT3, DATA.PSP, DATA.PSAR
    write_pbp(
        output / "EBOOT.PBP", [make_sfo(title), icon, b"", b"", background, b"", read_program(template), archive]
    )
    total = sum(f.stat().st_size for f in output.iterdir() if f.is_file())
    print(f"\nCreated {output} ({total / 1024 / 1024:.1f} MiB) from {template.name}")
    print("Copy the folder to /PSP/GAME/ on the Memory Stick, or open its EBOOT.PBP in PPSSPP.")


if __name__ == "__main__":
    main()
