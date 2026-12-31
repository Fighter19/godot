"""Functions used to turn the linked ELF into a PRX and an EBOOT.PBP."""

import os
import shutil
import subprocess


def _tool(env, name):
    return os.path.join(env["PSPDEV"], "bin", name)


def make_prx(target, source, env):
    dst = str(target[0])
    # psp-fixup-imports edits in place: work on a copy so that SCons' target stays intact.
    fixed = dst + ".fixed.elf"
    shutil.copyfile(str(source[0]), fixed)
    try:
        subprocess.check_call([_tool(env, "psp-fixup-imports"), fixed])
        subprocess.check_call([_tool(env, "psp-prxgen"), fixed, dst])
    finally:
        os.remove(fixed)


def make_eboot(target, source, env):
    dst = str(target[0])
    sfo = dst + ".sfo"
    # MEMSIZE=1 gives the program the whole user partition of a PSP-2000 or later. A PSP-1000 ignores it.
    subprocess.check_call([_tool(env, "mksfoex"), "-d", "MEMSIZE=1", env["psp_title"], sfo])
    try:
        subprocess.check_call(
            [_tool(env, "pack-pbp"), dst, sfo, "NULL", "NULL", "NULL", "NULL", "NULL", str(source[0]), "NULL"],
            stdout=subprocess.DEVNULL,
        )
    finally:
        os.remove(sfo)
