"""Compile PyInstaller's Windows bootloader from source into this Python's PyInstaller.

Virus scanners flag the stock prebuilt bootloader that many one-file programs share
(issue #57), so MM3-Setup.exe is built with one compiled here. Run once per
PyInstaller install, from a shell where MSVC's cl.exe is set up (scripts/enter-env.ps1
or tools/bin/msvc/setup_x64.bat), with the Python that runs build.py:

    tools\\venv\\Scripts\\python.exe installer\\build_bootloader.py

It downloads the source of the installed PyInstaller version from PyPI into a
temporary folder, builds it with waf against the cl.exe on PATH, and replaces the
four Windows-64bit-intel executables (the stock ones are kept as *.stock).
build.py refuses to build with the stock bootloader.
"""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
import tempfile

import PyInstaller

NAMES = ("run.exe", "runw.exe", "run_d.exe", "runw_d.exe")
# waf looks for Visual Studio installs; take the portable MSVC from the environment instead.
WAF_DETECT = "    compiler, version, path, includes, libdirs, cpu = conf.detect_msvc()"
WAF_FROM_ENV = """    compiler, version, cpu = 'msvc', '14.4', 'amd64'
    path = os.environ['PATH'].split(';')
    includes = [p for p in os.environ['INCLUDE'].split(';') if p]
    libdirs = [p for p in os.environ['LIB'].split(';') if p]"""


def main() -> int:
    if not shutil.which("cl") or "INCLUDE" not in os.environ or "LIB" not in os.environ:
        sys.exit("Set up MSVC first (cl.exe, INCLUDE and LIB): scripts/enter-env.ps1 or tools/bin/msvc/setup_x64.bat.")
    version = PyInstaller.__version__
    target = Path(PyInstaller.__file__).parent / "bootloader" / "Windows-64bit-intel"
    with tempfile.TemporaryDirectory(prefix="pyi-bootloader-") as temporary:
        work = Path(temporary)
        subprocess.run([sys.executable, "-m", "pip", "download", f"pyinstaller=={version}", "--no-binary", ":all:",
                        "--no-deps", "-d", str(work), "-q"], check=True)
        archive = next(work.glob("pyinstaller-*.tar.gz"))
        with tarfile.open(archive) as tar:
            tar.extractall(work, filter="data")
        bootloader = work / f"pyinstaller-{version}" / "bootloader"
        msvc = bootloader / "waflib" / "Tools" / "msvc.py"
        text = msvc.read_text(encoding="utf-8")
        if text.count(WAF_DETECT) != 1:
            sys.exit(f"This PyInstaller's waf changed ({msvc}); update WAF_DETECT in {__file__}.")
        msvc.write_text(text.replace(WAF_DETECT, WAF_FROM_ENV), encoding="utf-8")
        subprocess.run([sys.executable, "./waf", "all", "--target-arch=64bit", "--msvc_targets=x64"],
                       cwd=bootloader, check=True)
        built = bootloader.parent / "PyInstaller" / "bootloader" / "Windows-64bit-intel"
        for name in NAMES:
            stock = target / (name + ".stock")
            if not stock.exists():
                shutil.copy2(target / name, stock)
            shutil.copy2(built / name, target / name)
            print(f"installed {target / name}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
