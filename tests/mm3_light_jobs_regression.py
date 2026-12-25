#!/usr/bin/env python3
"""The night lights built by workers (src/mm3_light_jobs.c) against the same lights built one by one.

Compiles the title's own builder (generated code) with the job layer, sets up the loop of
sub_00230970 for made-up scenes and compares every light's outline, bounds and vertex count.

    python3 tests/mm3_light_jobs_regression.py BUILD_FOLDER default.xbe [--arch aarch64] [--frames N]
"""
import argparse
import glob
import os
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import mm3_gen_x87_locals as x87  # noqa: E402

NDK = os.environ.get("ANDROID_NDK", "/root/android/sdk/ndk/30.0.16248370")
CLANG = NDK + "/toolchains/llvm/prebuilt/linux-x86_64/bin/clang"
QEMU = os.environ.get("QEMU", "/root/android/qemu/usr/bin/qemu-aarch64")

HARNESS = r"""
#define _GNU_SOURCE
#include <math.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <windows.h>
#include "recomp_types.h"
#include "mm3_light_jobs.h"
ptrdiff_t g_xbox_mem_offset;
uint32_t g_xbox_code_lo, g_xbox_code_hi;
static __thread RecompGuestFile t_file;
#ifdef __aarch64__
static void attach(void) { t_file.r_fp_control_word = 0x37F; t_file.r_mxcsr = 0x1F80; ((void **)__builtin_thread_pointer())[2] = &t_file; }
#else
__thread RecompGuestFile *recomp_guest_slot;
static void attach(void) { t_file.r_fp_control_word = 0x37F; t_file.r_mxcsr = 0x1F80; recomp_guest_slot = &t_file; }
#endif
void recomp_icall_not_code_log(uint32_t va) { (void)va; abort(); }
void recomp_icall_fail_log(uint32_t va) { (void)va; abort(); }
/* What the job layer asks of the runtime. */
static uint32_t s_heap = 0x05000000u;
uint32_t xbox_HeapAlloc(uint32_t size, uint32_t alignment) { uint32_t at = (s_heap + alignment - 1u) & ~(alignment - 1u); s_heap = at + size; return at; }
uint32_t xbox_AllocThreadStackSized(uint32_t bytes) { return xbox_HeapAlloc(bytes, 4096) + bytes - 16u; }
DWORD_PTR xbox_GuestCpuMask(void) { return 0; }
struct start { LPTHREAD_START_ROUTINE f; void *a; };
static void *run(void *p) { struct start s = *(struct start *)p; free(p); attach(); s.f(s.a); return NULL; }
HANDLE CreateThread(LPSECURITY_ATTRIBUTES sa, SIZE_T size, LPTHREAD_START_ROUTINE f, LPVOID a, DWORD flags, LPDWORD id)
{ pthread_t t; struct start *s = malloc(sizeof *s); (void)sa; (void)size; (void)flags; (void)id; s->f = f; s->a = a; pthread_create(&t, NULL, run, s); return (HANDLE)1; }
BOOL CloseHandle(HANDLE h) { (void)h; return TRUE; }
void Sleep(DWORD ms) { if (ms) usleep(ms * 1000); else sched_yield(); }
DWORD_PTR SetThreadAffinityMask(HANDLE h, DWORD_PTR m) { (void)h; (void)m; return 1; }
BOOL GetProcessAffinityMask(HANDLE p, DWORD_PTR *a, DWORD_PTR *b) { (void)p; *a = *b = 1; return TRUE; }
HANDLE GetCurrentProcess(void) { return (HANDLE)1; }
HANDLE GetCurrentThread(void) { return (HANDLE)1; }
#define QUEUE 0x04000000u
uint32_t mm3_light_queue_slots(uint32_t queue) { return queue + 0x5410u; }

extern void sub_00013068_original(void);
static uint32_t s_seed = 1;
static uint32_t rnd(void) { s_seed ^= s_seed << 13; s_seed ^= s_seed >> 17; s_seed ^= s_seed << 5; return s_seed; }
static float between(float a, float b) { return a + (b - a) * (float)(rnd() & 0xFFFFFF) / 16777215.0f; }
static void rotation(float m[3][3])
{
    float y = between(-3.1f, 3.1f), p = between(-0.5f, 0.5f), cy = cosf(y), sy = sinf(y), cp = cosf(p), sp = sinf(p);
    float r[3][3] = { { cy, 0, -sy }, { sy * sp, cp, cy * sp }, { sy * cp, -sp, cy * cp } };
    memcpy(m, r, sizeof r);
}
static void scene(uint32_t frame, uint32_t count, uint32_t stack)
{
    /* A camera at the origin's view: world to camera, camera to clip; the near plane. */
    const uint32_t ebp = stack;
    float r[3][3], view[4][4] = { { 0 } }, clip[4][4] = { { 0 } }, eye[3];
    uint32_t i, j, k;
    rotation(r);
    for (i = 0; i != 3; ++i) eye[i] = between(-300.0f, 300.0f);
    for (i = 0; i != 3; ++i) for (j = 0; j != 3; ++j) view[j][i] = r[i][j];
    for (i = 0; i != 3; ++i) view[3][i] = -(eye[0] * r[i][0] + eye[1] * r[i][1] + eye[2] * r[i][2]);
    view[3][3] = 1.0f;
    clip[0][0] = 1.2f; clip[1][1] = 1.6f; clip[2][2] = 1.0005f; clip[2][3] = 1.0f; clip[3][2] = -0.2f;
    /* The locals of sub_00230970 the builder is given. */
    memcpy((void *)XBOX_PTR(ebp - 264u), view, 64);
    for (i = 0; i != 16; ++i) MEMF(ebp - 328u + i * 4u) = i % 5 ? 0.0f : 1.0f;
    memcpy((void *)XBOX_PTR(ebp - 392u), clip, 64);
    MEMF(ebp - 96u) = r[2][0]; MEMF(ebp - 92u) = r[2][1]; MEMF(ebp - 88u) = r[2][2];
    MEMF(ebp - 84u) = -(r[2][0] * eye[0] + r[2][1] * eye[1] + r[2][2] * eye[2]);
    MEM32(ebp - 80u) = 0; MEM32(ebp - 76u) = 0; MEM32(ebp - 72u) = 640; MEM32(ebp - 68u) = 480; MEMF(ebp - 64u) = 0.0f; MEMF(ebp - 60u) = 1.0f;
    for (i = 0; i != 14; ++i) MEM32(ebp - 200u + i * 4u) = 0;
    MEMF(ebp - 200u + 0x20u) = 1.0f / 640.0f; MEMF(ebp - 200u + 0x24u) = 1.0f / 480.0f;
    MEM32(QUEUE + 0xCu) = QUEUE + 0x9000u;
    for (i = 0; i != 0x600u; i += 4u) MEMF(QUEUE + 0x9000u + i) = between(-1.0f, 1.0f);
    for (i = 0; i != 16; ++i) MEMF(QUEUE + 0x9000u + 0x1EE4u + i * 4u) = clip[i / 4][i % 4];
    MEMF(QUEUE + 0x9000u + 0x1FACu) = 0.15f;
    MEM32(0x3B3A40) = 16; MEM32(0x3C5D28) = 640; MEM32(0x3C5D2C) = 480;
    MEM32(QUEUE + 0x5810u) = count;
    for (i = 0; i != count; ++i) {
        uint32_t at = 0x04100000u + i * 0x60u;
        float a[3][3], away = between(1.0f, 160.0f), side = between(-1.0f, 1.0f) * away, up = between(-0.3f, 0.3f) * away;
        rotation(a);
        MEM32(QUEUE + 0x5410u + i * 4u) = at;
        for (j = 0; j != 3; ++j) for (k = 0; k != 4; ++k) MEMF(at + j * 16u + k * 4u) = k < 3 ? a[j][k] : 0.0f;
        for (k = 0; k != 3; ++k) MEMF(at + 0x30 + k * 4u) = eye[k] + r[2][k] * away * (rnd() % 8 ? 1.0f : -1.0f) + r[0][k] * side + r[1][k] * up;
        MEMF(at + 0x3C) = 1.0f;
        MEMF(at + 0x40) = between(1.0f, 20.0f); MEMF(at + 0x44) = between(1.0f, 20.0f); MEMF(at + 0x48) = between(2.0f, 30.0f);
        MEM32(at + 0x4C) = rnd();
        MEM32(at + 0x50) = rnd() & 1u;
    }
    (void)frame;
}

/* The loop's call, as sub_00230970 makes it. */
static uint32_t call(uint32_t ebp, uint32_t light, int jobs)
{
    uint32_t esp = ebp - 18000u, k = 0, record = MEM32(QUEUE + 0x5410u + light * 4u);
    const uint32_t values[22] = { QUEUE, ebp - 1416u, ebp + 0x14, ebp + 0xC, ebp + 0x4C, ebp + 0x1C, ebp, ebp - 96u, 0, ebp - 264u,
        ebp - 328u, ebp - 392u, ebp - 80u, 0, 0, 640, 480, ebp - 200u, 0, 0, 0, 0 };
    MEM32(ebp + 0x64) = light;
    esp -= 92u;
    MEM32(esp) = 0x00230CCEu;
    for (k = 0; k != 22; ++k) MEM32(esp + 4u + k * 4u) = values[k];
    MEMF(esp + 36u) = 0.15f;
    MEMF(esp + 56u) = 1.2f; MEMF(esp + 60u) = 1.33f; MEMF(esp + 64u) = 0.15f; MEMF(esp + 68u) = 1000.0f;
    MEMF(esp + 76u) = 1.0f / 640.0f; MEMF(esp + 80u) = 1.0f / 480.0f; MEMF(esp + 84u) = 1.0f; MEMF(esp + 88u) = 0.5f;
    g_esp = esp; g_ebp = ebp; g_eax = record; g_ebx = 0x11111111u; g_esi = QUEUE; g_edi = record; g_fp_top = 0; g_ecx = QUEUE;
    if (!jobs || !mm3_light_jobs_build()) sub_00013068_original();
    if (g_esp != esp + 92u || g_ebx != 0x11111111u || g_esi != QUEUE || g_edi != record || g_fp_top) {
        printf("FAIL registers: esp %08X for %08X ebx %08X esi %08X edi %08X ebp %08X top %d\n", g_esp, esp + 92u, g_ebx, g_esi, g_edi, g_ebp, g_fp_top);
        exit(1);
    }
    return g_eax;
}
static const uint32_t bound[5] = { 0x14, 0xC, 0x4C, 0x1C, 0 };
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1e3 + (double)t.tv_nsec * 1e-6; }

int main(int argc, char **argv)
{
    const uint32_t ebp = 0x03000000u, frames = argc > 2 ? (uint32_t)atoi(argv[2]) : 2000u;
    static uint8_t want[1024][0x400 + 24];
    static uint32_t vertices[1024];
    double alone = 0, shared = 0;
    unsigned long drawn = 0, lights = 0, most = 0;
    uint32_t frame, i, k;
    FILE *in = fopen(argv[1], "rb");
    static uint8_t image[8 << 20];
    size_t size = in ? fread(image, 1, sizeof image, in) : 0;
    uint8_t *base = mmap(NULL, 0x100010000ull, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (!size || base == MAP_FAILED) { puts("FAIL no image or memory"); return 1; }
    g_xbox_mem_offset = (ptrdiff_t)base;
    attach();
    {
        uint32_t address, count, headers;
        memcpy(&address, image + 0x104, 4); memcpy(&count, image + 0x11C, 4); memcpy(&headers, image + 0x120, 4);
        for (i = 0; i != count; ++i) {
            uint32_t s[9];
            memcpy(s, image + headers - address + i * 56u, sizeof s);
            if (s[3] + (size_t)s[4] <= size) memcpy(base + s[1], image + s[3], s[4]);
        }
    }
    for (frame = 0; frame != frames; ++frame) {
        uint32_t count = frame % 7 ? 1u + rnd() % 256u : rnd() % 12u;
        double t;
        g_fp_control_word = frame & 1 ? 0x27F : 0x37F;
        scene(frame, count, ebp);
        t = now();
        for (i = 0; i != count; ++i) {
            vertices[i] = call(ebp, i, 0);
            memcpy(want[i], (void *)XBOX_PTR(ebp - 1416u), 0x400);
            for (k = 0; k != 5; ++k) memcpy(want[i] + 0x400 + k * 4u, (void *)XBOX_PTR(ebp + bound[k]), 4);
            drawn += vertices[i] != 0; if (vertices[i] > most) most = vertices[i];
        }
        alone += now() - t;
        lights += count;
        t = now();
        for (i = 0; i != count; ++i) {
            uint32_t n = call(ebp, i, 1);
            int wrong = n != vertices[i] || (n && memcmp(want[i], (void *)XBOX_PTR(ebp - 1416u), n * 64u));
            for (k = 0; n && k != 5; ++k)
                wrong |= memcmp(want[i] + 0x400 + k * 4u, (void *)XBOX_PTR(ebp + bound[k]), 4) != 0;
            if (wrong) { printf("FAIL frame %u light %u of %u: %u vertices, %u alone\n", frame, i, count, n, vertices[i]); return 1; }
        }
        shared += now() - t;
    }
    printf("PASS %lu lights in %u frames, %lu drawn, at most %lu vertices; %.2f us a light alone, %.2f with workers\n", lights, frames, drawn, most,
           alone * 1e3 / (double)lights, shared * 1e3 / (double)lights);
    return 0;
}
"""


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("build")
    ap.add_argument("xbe")
    ap.add_argument("--arch", default="x86_64")
    ap.add_argument("--frames", default="3000")
    args = ap.parse_args()
    bodies = {}
    for p in sorted(glob.glob(f"{args.build}/hooked_chunks/recomp_0*.c")):
        text = Path(p).read_text(errors="surrogateescape").replace("\r\n", "\n")
        for m in re.finditer(r"(?ms)^void (sub_\w+)\(void\)\n\{.*?^\}\n", text):
            local = "RECOMP_X87_ENTER" in m.group(0)
            bodies.setdefault(m.group(1), (x87.REDEFINE if local else "") + m.group(0) + (x87.RESTORE if local else ""))
    todo, tree, byhand = ["sub_00013068_original"], [], []
    while todo:
        n = todo.pop()
        if n not in bodies and n + "_original" in bodies:
            byhand.append(n)                                # src/mm3_matrix.c
            n += "_original"
        if n not in tree and n in bodies:
            tree.append(n)
            todo += re.findall(r"\bsub_[0-9A-F]{8}\b", bodies[n])
            todo += [f"sub_{x}" for x in re.findall(r"RECOMP_ICALL_SAFE\(0x([0-9A-F]{8})u", bodies[n])]
    arm = args.arch == "aarch64"
    target = (["--target=aarch64-none-linux-android30", "-march=armv8.2-a+dotprod+rcpc", "-DRECOMP_SSE2NEON=1", "-static", f"-I{ROOT}/src/compat/arm64"] if arm
              else ["--target=x86_64-linux-gnu", "--sysroot=/", "-msse4.2", "-mfma", "-mpopcnt", "--ld-path=/usr/bin/ld", "-no-pie"])
    flags = target + ["-O2", "-w", "-std=gnu11", "-fwrapv", "-fno-strict-aliasing", "-ffp-contract=off", "-fsigned-char", "-fno-pic", "-DRECOMP_GUEST_SLOT=1", "-DRECOMP_GUEST_SLOT_POINTER=1",
                      f"-I{ROOT}/src", f"-I{ROOT}/src/recomp/gen", f"-I{ROOT}/src/compat/posix", f"-I{ROOT}/tools/xboxrecomp/src", f"-I{ROOT}/tools/xboxrecomp/src/kernel"]
    with tempfile.TemporaryDirectory(prefix="mm3-light-") as folder:
        folder = Path(folder)
        (folder / "title.c").write_text('#include "recomp_types.h"\n' + "".join(f"void {n}(void);\n" for n in tree + byhand) + "".join(bodies[n] for n in tree),
                                        errors="surrogateescape")
        table = "".join(f"    if (va == 0x{n[4:12]}u) return {n};\n" for n in sorted({n.replace("_original", "") if n.replace("_original", "") in byhand else n for n in tree}))
        (folder / "harness.c").write_text(HARNESS + "".join(f"void {n}(void);\n" for n in tree + byhand) +
            "recomp_func_t recomp_lookup_manual(uint32_t va)\n{\n" + table + "    printf(\"FAIL call of %08X\\n\", va);\n    exit(1);\n}\n"
            "recomp_func_t recomp_lookup(uint32_t va) { return recomp_lookup_manual(va); }\n"
            "recomp_func_t recomp_lookup_kernel(uint32_t va) { return recomp_lookup_manual(va); }\n")
        objects = []
        for source, extra in ((folder / "title.c", ["-DMM3_GEN_REGISTER_CACHE=1", "-DRECOMP_GENERATED_CODE"]), (folder / "harness.c", []),
                              (ROOT / "src/mm3_light_jobs.c", []), (ROOT / "src/mm3_matrix.c", []), (ROOT / "src/mm3_jobs.c", [])):
            objects.append(str(folder / (source.stem + ".o")))
            subprocess.run([CLANG, *[f for f in flags if f not in ("-static", "-no-pie", "--ld-path=/usr/bin/ld")], *extra, "-c", str(source), "-o", objects[-1]], check=True)
        subprocess.run([CLANG, *target, *objects, "-lm", *([] if arm else ["-lpthread"]), "-o", str(folder / "test")], check=True)
        code = 0
        for setting in ("1", "check"):
            done = subprocess.run([*([QEMU, "-cpu", "cortex-a76"] if arm else []), str(folder / "test"), args.xbe, args.frames],
                                  env={**os.environ, "MM3_LIGHT_JOBS": setting}, capture_output=True, text=True)
            print(setting, done.stdout.strip()[-600:], done.stderr.strip()[-900:], done.returncode, sep="\n")
            code |= done.returncode != 0 or "differs" in done.stderr
        raise SystemExit(code)


if __name__ == "__main__":
    main()
