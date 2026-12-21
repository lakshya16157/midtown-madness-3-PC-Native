"""Run the wheel seam and the PAL game's original steering routine offline."""
import re
import struct
import subprocess
import tempfile
from pathlib import Path

import cc

ROOT = Path(__file__).resolve().parents[1]


def generated():
    pattern = re.compile(r"^void (sub_002203E5|sub_001CCA1C)\(void\)\n\{.*?^\}", re.M | re.S)
    found = {}
    for path in (ROOT / "src/recomp/gen").glob("recomp_*.c"):
        for match in pattern.finditer(path.read_text()):
            assert match[1] not in found, match[1]
            found[match[1]] = match.group()
    return found


def native_constants(source):
    xbe = (ROOT / "game_files/default.xbe").read_bytes()
    word = lambda offset: struct.unpack_from("<I", xbe, offset)[0]
    sections = [struct.unpack_from("<4I", xbe, word(0x120) - word(0x104) + i * 56 + 4)
                for i in range(word(0x11C))]
    addresses = set()
    for kind, address in re.findall(r"MEM([FD])\(0x([0-9A-Fa-f]+)\)", source):
        addresses.add(int(address, 16))
        if kind == "D":
            addresses.add(int(address, 16) + 4)
    lines = ["static void native_constants(void) {"]
    for address in sorted(addresses):
        va, _, offset, _ = next(s for s in sections if s[0] <= address <= s[0] + s[3] - 4)
        lines.append(f"    MEM32(0x{address:X}) = 0x{word(offset + address - va):08X}u;")
    return "\n".join(lines + ["}"])


def main():
    cc.require_compiler()
    native = generated()
    player = native["sub_002203E5"].replace("void sub_002203E5(void)",
                                            "void sub_002203E5_original(void)", 1)
    physics = native["sub_001CCA1C"]
    with tempfile.TemporaryDirectory(prefix="mm3-wheel-steering-") as folder_name:
        folder = Path(folder_name)
        original, modified = folder / "original.c", folder / "modified.c"
        script = folder / "seam.cmake"
        script.write_text(f'include("{(ROOT / "scripts/mm3_wheel_layout_seam.cmake").as_posix()}")\n'
                          'file(READ "${INPUT}" content)\n'
                          'mm3_apply_wheel_steering(content)\n'
                          'file(WRITE "${OUTPUT}" "${content}")\n')
        original.write_text(player)
        subprocess.run([cc.cmake_program(), f"-DINPUT={original}", f"-DOUTPUT={modified}",
                        "-P", str(script)], check=True, cwd=folder)
        result = modified.read_text()
        # Execute the actual native condition and both assist assignments, with
        # no unrelated player-update/rendering calls needed for this fixture.
        start = result.index('    _fa = (uint32_t)(MEM32(ebx + 0x488))')
        end = result.index('loc_002204BF: ;', start) + len('loc_002204BF: ;')
        branch = result[start:end].replace('    fp_pop(); /* fstp st(0) */\n', '')
        # The original input/animation work preceding this block has already
        # been captured at the boundary; its stack pop belongs to that work.
        (folder / "native_wheel_steering.inc").write_text(
            "static void select_assist(void) {\n"
            "    uint32_t _fa, _fb; int32_t _fas, _fbs;\n" + branch + "\n}\n" +
            physics + "\n" + native_constants(physics))
        exe = folder / f"contract{cc.exe_suffix()}"
        subprocess.run(cc.compile_command([ROOT / "tests/mm3_wheel_steering_contract.c"], exe,
                                           includes=[folder, ROOT / "src/recomp/gen"], std="c11",
                                           disable_warnings=["4102"], werror=True,
                                           gcc_extra=["-Wno-attributes", "-Wno-unused-but-set-variable",
                                                      "-Wno-unused-variable"],
                                           obj=folder / "contract.obj"), check=True, cwd=folder)
        subprocess.run([str(exe)], check=True, cwd=folder)


if __name__ == "__main__":
    main()
