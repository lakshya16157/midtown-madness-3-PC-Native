"""The matrix product and float truncation of src/mm3_gen_fast.h against the title's own code (259982, 1F0399),
bit for bit. usage: mm3_gen_fast_math_regression.py [--arch aarch64]"""
import argparse, os, re, subprocess, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
NDK = os.environ.get("ANDROID_NDK", "/root/android/sdk/ndk/30.0.16248370")
CLANG = NDK + "/toolchains/llvm/prebuilt/linux-x86_64/bin/clang"
QEMU = os.environ.get("QEMU", "/root/android/qemu/usr/bin/qemu-aarch64")
FRONT = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "recomp_types.h"
ptrdiff_t g_xbox_mem_offset;
static RecompGuestFile file;
#ifdef __aarch64__
#define ATTACH() (((void **)__builtin_thread_pointer())[2] = &file)
#else
__thread RecompGuestFile *recomp_guest_slot;
#define ATTACH() (recomp_guest_slot = &file)
#endif
"""
BACK = r"""
static uint32_t s = 1;
static uint32_t rnd(void) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
static float value(void)
{
    uint32_t k = rnd() % 16;
    if (k < 3) return k == 0 ? 0.0f : k == 1 ? 1.0f : -0.0f;
    if (k == 3) { uint32_t u = (rnd() & 0x807FFFFFu) | (40 + rnd() % 170) << 23; float f; memcpy(&f, &u, 4); return f; }
    return ((int)(rnd() % 2000001) - 1000000) / (float)(1 << rnd() % 20);
}
int main(int argc, char **argv)
{
    char *base = mmap(NULL, 1 << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    long i, bad = 0, n = argc > 1 ? atol(argv[1]) : 400000;
    int j;
    ATTACH(); g_xbox_mem_offset = (ptrdiff_t)base; g_mxcsr = 0x1F80;
    for (i = 0; i < n; i++) {
        uint32_t o = 0x20000, l = 0x20100, r = 0x20200, ecx, k = rnd() % 8;
        float keep[32], want[16];
        if (k == 1) o = l; if (k == 2) o = r; if (k == 3) r = l; if (k == 4) o = l = r;
        for (j = 0; j < 16; j++) { float f = value(); memcpy(base + l + j * 4, &f, 4); f = value(); memcpy(base + r + j * 4, &f, 4); }
        memcpy(keep, base + l, 64); memcpy(keep + 16, base + r, 64);
        g_esp = 0x30000; g_ebp = 0x31000; g_fp_control_word = 0x27F;
        MEM32(g_esp) = 1; MEM32(g_esp + 4) = o; MEM32(g_esp + 8) = l; MEM32(g_esp + 12) = r;
        sub_00259982();
        memcpy(want, base + o, 64);
        bad += g_esp != 0x30010 || g_eax != o;
        memcpy(base + l, keep, 64); memcpy(base + r, keep + 16, 64);
        ecx = recomp_fast_matrix(base, o, l, r);
        if (memcmp(want, base + o, 64) || (ecx != g_ecx && k != 4)) if (bad++ < 4) printf("matrix differs, case %u\n", k);
    }
    for (i = 0; i < n * 10; i++) {
        uint32_t u = rnd(); float f; double d;
        if (i & 1) { memcpy(&f, &u, 4); d = f; } else d = (double)(int)u * (1 + rnd() % 5) / 3.0;
        g_fp_top = 3; g_fp_stack[3] = d; g_esp = 0x30000;
        sub_001F0399();
        if ((uint32_t)RECOMP_FTOL(d) != g_eax) if (bad++ < 8) printf("ftol %g: %08X %08X\n", d, RECOMP_FTOL(d), g_eax);
    }
    printf("%s: %ld differ\n", bad ? "FAIL" : "PASS", bad);
    return bad != 0;
}
"""


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--arch", default="x86_64")
    arch = ap.parse_args().arch
    arm = arch == "aarch64"
    h = (ROOT / "src/mm3_gen_fast.h").read_text().replace("\r\n", "\n")
    ours = h[h.index("/* 1F0399:"):h.index("#define RECOMP_MATRIX(")]
    title = ""
    for name in ("sub_00259982", "sub_001F0399"):
        for p in sorted((ROOT / "src/recomp/gen").glob("recomp_0*.c")):
            m = re.search(rf"(?ms)^void {name}\(void\)\n\{{.*?^\}}\n", p.read_text(errors="replace").replace("\r\n", "\n"))
            if m:
                title += m.group(0)
                break
    registers = ("eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi")
    # The generated text names the registers without g_.
    names = "".join(f"#undef {r}\n#define {r} g_{r}\n" for r in registers if r != "ebp"), "".join(f"#undef {r}\n" for r in registers)
    target = (["--target=aarch64-none-linux-android30", "-march=armv8.2-a+dotprod+rcpc", "-DRECOMP_SSE2NEON=1", "-static", f"-I{ROOT}/src/compat/arm64"] if arm
              else ["--target=x86_64-linux-gnu", "--sysroot=/", "-msse4.2", "-mfma", "--ld-path=/usr/bin/ld", "-no-pie", "--rtlib=libgcc", "--unwindlib=libgcc"])
    with tempfile.TemporaryDirectory() as folder:
        source = Path(folder) / "t.c"
        source.write_text(FRONT + ours + names[0] + title + names[1] + BACK)
        subprocess.run([CLANG, *target, "-O2", "-w", "-std=gnu11", "-fwrapv", "-fno-strict-aliasing", "-ffp-contract=off", "-fsigned-char", "-fno-pic",
                        "-DRECOMP_GUEST_SLOT=1", "-DRECOMP_GUEST_SLOT_POINTER=1", f"-I{ROOT}/src", f"-I{ROOT}/src/recomp/gen", f"-I{ROOT}/src/compat/posix",
                        f"-I{ROOT}/tools/xboxrecomp/src/kernel", str(source), "-lm", "-o", folder + "/t"], check=True)
        done = subprocess.run([*([QEMU, "-cpu", "cortex-a76"] if arm else []), folder + "/t", "40000" if arm else "400000"], capture_output=True, text=True)
    print(done.stdout + done.stderr[-500:], end="")
    raise SystemExit(done.returncode)


if __name__ == "__main__":
    main()
