"""C compiler selection shared by the contract tests.

The implementation lives with the runtime in tools/xboxrecomp/tests/cc.py so
the runtime's own contract tests share it. This module re-exports it.
"""
import atexit
import importlib.util
import os
import re
import shutil
import subprocess
import tempfile
from pathlib import Path

_path = Path(__file__).resolve().parents[1] / "tools/xboxrecomp/tests/cc.py"
_spec = importlib.util.spec_from_file_location("xboxrecomp_cc", _path)
_module = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_module)
globals().update({k: v for k, v in vars(_module).items() if not k.startswith("__")})


ROOT = Path(__file__).resolve().parents[1]
RUNTIME_SRC = ROOT / "tools/xboxrecomp/src"
COMPAT = ROOT / "src/compat/posix"      # <windows.h> for the port's sources off Windows, as CMakeLists.txt
TEST_COMPAT = ROOT / "tests/posix"      # what only the tests take from MSVC and Win32
FORCED = ["-include", str(COMPAT / "windows.h"), "-include", str(TEST_COMPAT / "mm3_test_win32.h")]
_win32_archive = None


def _win32_library():
    """The runtime's POSIX Win32 layer as an archive, built once per test run.

    An archive, so only what a contract leaves undefined comes from it: a
    contract's own stand-ins win."""
    global _win32_archive
    if _win32_archive is None:
        folder = Path(tempfile.mkdtemp(prefix="mm3-win32-layer-"))
        atexit.register(shutil.rmtree, folder, ignore_errors=True)
        objects = []
        for name in ("win32_compat", "host_time", "recomp_exit_hook"):
            objects.append(str(folder / f"{name}.o"))
            subprocess.run(_module.compile_command([RUNTIME_SRC / f"platform/{name}.c"], objects[-1],
                                                   includes=[RUNTIME_SRC, RUNTIME_SRC / "platform"],
                                                   defines=["_GNU_SOURCE="], std="gnu11",
                                                   warnings="none", compile_only=True), check=True)
        _win32_archive = folder / "libwin32.a"
        subprocess.run(["ar", "rcs", str(_win32_archive), *objects], check=True)
    return str(_win32_archive)


def compile_command(sources, output, *, includes=(), **kwargs):
    """The runtime's compile_command, with the runtime's helper directories on
    the include path, so a fixture can include a helper's source by name, and
    off Windows the Win32 layer the game itself is built with."""
    posix = os.name != "nt"
    if posix and kwargs.get("std", "c11") == "c11":
        # The game's own C is compiled as gnu11 with this header first (CMakeLists.txt).
        kwargs["std"] = "gnu11"
        kwargs["gcc_extra"] = [*kwargs.get("gcc_extra", ()), *FORCED]
    if posix and not str(kwargs.get("std")).startswith("c++"):      # g++ and clang++ define it themselves
        kwargs["defines"] = [*kwargs.get("defines", ()), "_GNU_SOURCE="]
    command = _module.compile_command(sources, output,
                                      includes=[*includes, *([COMPAT, TEST_COMPAT, RUNTIME_SRC] if posix else []), ROOT / "src",
                                                ROOT / "src/geometry", RUNTIME_SRC / "kernel", RUNTIME_SRC / "nv2a"],
                                      **kwargs)
    if posix and not kwargs.get("compile_only"):
        command += [_win32_library(), "-pthread", "-lm"]
    return command


def translate_cl(arguments, windows_h=True):
    """A cl command line (without "cl") as one for GCC or Clang.

    /WX is dropped: these contracts are kept clean for MSVC's warnings, and the
    other compilers warn about different things in the generated code. Libraries
    and linker options are Windows' own. Off Windows the C sources get the port's
    <windows.h> first, as the game's do; windows_h=False is for a contract that
    has its own stand-ins for those names."""
    posix = os.name != "nt"
    command, inputs, output, compile_only = [], [], None, False
    cxx = any(a.endswith((".cpp", ".cc")) for a in arguments)
    for argument in arguments:
        if argument == "/link":
            break
        if not re.match(r"[/-][A-Za-z]", argument) or os.path.exists(argument):
            if not argument.endswith(".lib"):
                inputs.append(argument)
        elif argument[1:3] == "Fe":
            output = argument[3:].lstrip(":")
        elif argument[1:3] == "Fo":
            object_file = argument[3:].lstrip(":")
            if "/c" in arguments:
                output = object_file
        elif argument[1] in "ID":
            command.append("-" + argument[1:])
        elif argument.startswith("/std:"):
            command.append("-std=" + argument[5:].replace("c11", "gnu11"))
        elif argument == "/c":
            compile_only = True
            command.append("-c")
        elif argument == "/LD":
            command += ["-shared", "-fPIC"]
        elif argument in ("/Od", "/O1", "/O2"):
            command.append({"/Od": "-O0", "/O1": "-O1", "/O2": "-O2"}[argument])
        elif argument in ("/w", "/W3", "/W4"):
            command += {"/w": ["-w"], "/W3": ["-Wall"], "/W4": ["-Wall", "-Wextra"]}[argument]
        elif argument == "/fp:strict":
            command += ["-frounding-math", "-ffp-contract=off"]
        elif argument == "/fp:precise":
            command.append("-ffp-contract=off")
        elif not re.match(r"/(nologo|WX|wd\d+|MDd?|Ob\d|EHsc|bigobj|utf-8|GS-?|Zi|TC)$", argument):
            raise ValueError(f"no GCC/Clang equivalent known for cl option {argument}")
    if output is None and compile_only:
        output = str(Path(inputs[0]).with_suffix(".obj"))
    if posix:
        # src: a copied mm3_recomp_types.h finds ../tools/xboxrecomp/templates from there.
        command += ["-I" + str(path) for path in (COMPAT, TEST_COMPAT, RUNTIME_SRC, ROOT / "src")]
        if windows_h and not cxx:
            command += FORCED
    command = [_module._driver(require_compiler(), cxx), "-Wno-unknown-pragmas", *command, *inputs]
    if output:
        command += ["-o", output]
    if not compile_only and posix:
        command += [_win32_library(), "-pthread", "-lm"]
    return command


def run(command, windows_h=True, **kwargs):
    """subprocess.run for a "cl" command line, translated when the compiler is not MSVC."""
    if command[0] == "cl" and require_compiler() != "msvc":
        command = translate_cl([str(a) for a in command[1:]], windows_h)
    return subprocess.run(command, **kwargs)


def cmake_program():
    """Return a CMake that accepts Windows drive paths in -D and script args.

    MSYS2's cmake rewrites drive-letter paths relative to its working
    directory, so skip it. CMAKE in the environment overrides the search.
    """
    override = os.environ.get("CMAKE")
    if override:
        return override
    name = "cmake.exe" if os.name == "nt" else "cmake"
    for entry in os.environ.get("PATH", "").split(os.pathsep):
        candidate = Path(entry) / name
        if candidate.is_file() and "msys" not in str(candidate).lower():
            return str(candidate)
    return "cmake"
