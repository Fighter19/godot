#!/usr/bin/env python3
"""Run the test projects on this PC and in PPSSPP, and compare the results.

    python3 run_tests.py --editor path/to/godot_editor --ppsspp path/to/ppsspp-headless

Every test runs twice: with the desktop editor, and packaged for the PSP in PPSSPP's headless version.
Both save pictures to user://, which the PSP build keeps in `userdata` next to the EBOOT. This is why the
folders in <out>/memstick/PSP/GAME/ also work on a real console: copy one to /PSP/GAME/ and run it.

Needs Python 3.9, Pillow (pip install pillow), the templates in bin/, and for pictures on a PC
without a screen xvfb-run.
"""

import argparse
import difflib
import os
import re
import shutil
import struct
import subprocess
import sys
import threading
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
PLATFORM = HERE.parent.parent

# The limits only notice when something breaks: they come from pictures that were checked by eye.
# Name: 3D template, number of pictures, largest mean difference to the PC (0 to 255), seconds on the PSP.
TESTS = {
    "page2d": (False, 1, 3.0, 20),
    "page3d": (True, 2, 12.0, 30),
    "reflections": (True, 2, 16.0, 30),
    "lightmap": (True, 2, 6.0, 30),
    "clipping": (True, 4, 6.0, 30),
    "script_results": (False, 0, 0, 30),
    "controls": (False, 0, 0, 40),
    "speed": (False, 0, 0, 40),
}


def set_memory(eboot: Path, large: bool) -> None:
    """Sets MEMSIZE in the PARAM.SFO of an EBOOT. Without it, all models give 24 MiB like a PSP-1000."""
    data = bytearray(eboot.read_bytes())
    sfo = struct.unpack_from("<I", data, 8)[0]
    keys, values, count = struct.unpack_from("<III", data, sfo + 8)
    for i in range(count):
        key, _, _, _, value = struct.unpack_from("<HHIII", data, sfo + 20 + i * 16)
        if data[sfo + keys + key :].split(b"\0", 1)[0] == b"MEMSIZE":
            struct.pack_into("<I", data, sfo + values + value, int(large))
    eboot.write_bytes(data)


def run(command, log: Path, seconds: float, env=None) -> str:
    """Runs until the test prints TEST END, the program ends or the time is over. Returns the output."""
    with open(log, "wb") as out:
        process = subprocess.Popen(
            [str(c) for c in command], stdout=out, stderr=subprocess.STDOUT, env=env, start_new_session=True
        )
        end = time.monotonic() + seconds
        while process.poll() is None and time.monotonic() < end:
            time.sleep(0.2)
            if b"TEST END" in log.read_bytes():
                try:
                    process.wait(3)
                except subprocess.TimeoutExpired:
                    pass
                break
        if process.poll() is None:
            os.killpg(process.pid, 15)
            process.wait()
    return log.read_text(errors="replace")


def compare(pc: Path, psp: Path, out: Path) -> float:
    from PIL import Image, ImageChops, ImageStat

    a = Image.open(pc).convert("RGB")
    b = Image.open(psp).convert("RGB")
    sheet = Image.new("RGB", (a.width + b.width + 4, max(a.height, b.height)), "white")
    sheet.paste(a, (0, 0))
    sheet.paste(b, (a.width + 4, 0))
    sheet.save(out)
    if a.size != b.size:
        return 255.0
    return sum(ImageStat.Stat(ImageChops.difference(a, b)).mean) / 3


class Runner:
    def __init__(self, args):
        self.args = args
        self.out = args.out.resolve()
        self.editor = args.editor.resolve()
        self.display = args.xvfb or not os.environ.get("DISPLAY")
        self.lock = threading.Lock()

    def template(self, needs_3d: bool) -> Path:
        given = self.args.template_3d if needs_3d else self.args.template_2d
        suffix = ".3d" if needs_3d else ""
        return given or PLATFORM.parent.parent / f"bin/godot.psp.template_release.mips32.nothreads{suffix}.EBOOT.PBP"

    def test(self, name: str) -> bool:
        needs_3d, pictures, limit, seconds = TESTS[name]
        lines = []
        ok = True
        work = self.out / name
        shutil.rmtree(work, ignore_errors=True)
        project = work / "project"
        shutil.copytree(HERE / "projects" / name, project, ignore=shutil.ignore_patterns(".godot"))

        # Package. This also imports the assets for the PC.
        game = self.out / "memstick/PSP/GAME" / name
        shutil.rmtree(game, ignore_errors=True)
        package = [sys.executable, PLATFORM / "package.py", project, self.editor, "-o", game]
        package += ["--template", self.template(needs_3d)]
        result = subprocess.run([str(c) for c in package], capture_output=True, text=True)
        if result.returncode or not (game / "EBOOT.pck").exists():
            return self.report(name, False, ["packaging failed:", result.stdout[-1500:], result.stderr[-1500:]])
        if self.args.memory == 24:
            set_memory(game / "EBOOT.PBP", False)

        # PC.
        env = {**os.environ, "XDG_DATA_HOME": str(work / "pc_data")}
        command = [self.editor, "--path", project]
        if pictures:
            command += ["--resolution", "480x272", "--rendering-driver", "opengl3"]
            if self.display:
                command = ["xvfb-run", "-a", "-s", "-screen 0 1280x720x24"] + command
        else:
            command += ["--headless"]
        pc_log = run(command, work / "pc.log", 60, env)

        # PSP.
        psp_log = ""
        if self.args.ppsspp:
            command = [self.args.ppsspp, "--graphics=software", f"--memstick={self.out / 'memstick'}"]
            command += [f"--timeout={seconds * 3}", f"--timeout-emulated={seconds}", game / "EBOOT.PBP"]
            psp_log = run(command, work / "psp.log", seconds * 3 + 5)
            if "TEST END" not in psp_log:
                ok = False
                lines.append("did not finish on the PSP, see " + str(work / "psp.log"))
            for line in psp_log.splitlines():
                if "SCRIPT ERROR" in line or "FAILED" in line:
                    ok = False
                    lines.append(line.strip())

        for i in range(pictures):
            pc = work / f"pc_data/godot/app_userdata/{name}/shot{i}.png"
            psp = game / f"userdata/shot{i}.png"
            if not pc.exists():
                ok = False
                lines.append(f"picture {i}: the PC saved none, see {work / 'pc.log'}")
            elif psp.exists():
                difference = compare(pc, psp, self.out / f"{name}{i}.png")
                good = difference <= limit
                ok = ok and good
                lines.append(f"picture {i}: mean difference {difference:.1f} of 255 (at most {limit})")
            elif self.args.ppsspp:
                ok = False
                lines.append(f"picture {i}: the PSP saved none")
        if name == "script_results" and psp_log:
            a, b = [[x for x in log.splitlines() if x.startswith("R ")] for log in (pc_log, psp_log)]
            different = [x for x in difflib.unified_diff(a, b, "PC", "PSP", lineterm="", n=0)]
            ok = ok and not different and len(a) > 60
            lines.append(f"{len(b)} lines, {'all the same' if not different else 'different:'}")
            lines += different[:20]
        if name in ("controls", "speed"):
            lines += [x for x in psp_log.splitlines() if re.match(r"(made|free|100k|.*us per frame)", x)]
        return self.report(name, ok, lines)

    def report(self, name: str, ok: bool, lines) -> bool:
        with self.lock:
            print(f"{'ok    ' if ok else 'FAILED'} {name}")
            for line in lines:
                print("         " + line)
            sys.stdout.flush()
        return ok

    def softfp(self) -> bool:
        program = self.out / "softfp_test"
        source = PLATFORM / "tests/softfp_test.cpp"
        built = subprocess.run(["g++", "-O2", "-std=c++17", "-o", str(program), str(source)])
        if built.returncode:
            return self.report("softfp", False, ["does not compile"])
        result = subprocess.run([str(program)], capture_output=True, text=True)
        return self.report("softfp", result.returncode == 0, result.stdout.splitlines()[-3:])


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("tests", nargs="*", help="only these: softfp " + " ".join(TESTS))
    parser.add_argument("--editor", type=Path, required=True, help="desktop editor of the same commit")
    parser.add_argument("--ppsspp", type=Path, help="ppsspp-headless. Without it, only package the tests")
    parser.add_argument("--template-2d", type=Path)
    parser.add_argument("--template-3d", type=Path)
    parser.add_argument("--memory", type=int, choices=(24, 52), default=52, help="24: as on a PSP-1000")
    parser.add_argument("--out", type=Path, default=Path("psp_test_results"))
    parser.add_argument("--jobs", type=int, default=3)
    parser.add_argument("--xvfb", action="store_true", help="use xvfb-run even if there is a screen")
    args = parser.parse_args()
    unknown = [t for t in args.tests if t not in TESTS and t != "softfp"]
    if unknown:
        parser.error("no such test: " + ", ".join(unknown))

    runner = Runner(args)
    runner.out.mkdir(parents=True, exist_ok=True)
    chosen = args.tests or ["softfp", *TESTS]
    # Alone, as others would disturb its timing on the PC's side.
    last = [t for t in chosen if t == "speed"]
    results = []
    with ThreadPoolExecutor(args.jobs) as pool:
        jobs = [pool.submit(runner.softfp if t == "softfp" else lambda t=t: runner.test(t)) for t in chosen if t != "speed"]
        results += [job.result() for job in jobs]
    results += [runner.test(t) for t in last]
    print(f"{sum(results)} of {len(results)} passed. Pictures (PC left, PSP right): {runner.out}")
    return 0 if all(results) else 1


if __name__ == "__main__":
    sys.exit(main())
