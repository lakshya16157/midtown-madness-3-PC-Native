#!/usr/bin/env python3
"""Windows: fetch the clang that compiles the recompiled code (MM3_GAME_CLANG in CMakeLists.txt). Optional.

  . .\\scripts\\enter-env.ps1; python -I scripts\\get_clang.py [--to tools\\bin\\llvm]

The official LLVM release, checked against the checksum below; only the compiler and its own headers are kept
(about 150 MB). Without it MSVC compiles everything, and the game's code runs slower. Needs Python 3.14 (zstd).
"""
import argparse, hashlib, shutil, sys, tarfile, tempfile, urllib.request
from pathlib import Path

VERSION = "23.1.7"
NAME = f"clang+llvm-{VERSION}-x86_64-pc-windows-msvc"
URL = f"https://github.com/llvm/llvm-project/releases/download/llvmorg-{VERSION}/{NAME.replace('+', '%2B')}.tar.zst"
SHA256 = "525654af41500b4ead89a02f1657d23fc1351ffb3950a936155fd19bf77c5322"


def wanted(path):
    return path == "bin/clang.exe" or path.startswith("lib/clang/") and "/include/" in path


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--to", type=Path, default=Path(__file__).resolve().parents[1] / "tools" / "bin" / "llvm")
    to = p.parse_args().to.resolve()
    if sys.version_info < (3, 14):
        sys.exit("Python 3.14 or newer is needed to unpack it")
    from compression import zstd
    if to.exists():
        sys.exit(f"{to} is there already")
    to.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=to.parent) as work:
        archive, out = Path(work) / "llvm.tar.zst", Path(work) / "llvm"
        out.mkdir()
        digest = hashlib.sha256()
        print(f"Downloading clang {VERSION} (276 MB)", flush=True)
        with urllib.request.urlopen(urllib.request.Request(URL, headers={"User-Agent": "python"}), timeout=60) as r, open(archive, "wb") as f:
            while block := r.read(1 << 20):
                digest.update(block)
                f.write(block)
        if digest.hexdigest() != SHA256:
            sys.exit(f"Wrong checksum: {digest.hexdigest()}")
        print("Checksum right, unpacking", flush=True)
        kept = 0
        # packed with a window of up to 2 GB, more than is accepted unasked
        window = {zstd.DecompressionParameter.window_log_max: 31}
        with zstd.open(archive, "rb", options=window) as unpacked, tarfile.open(fileobj=unpacked, mode="r|") as tar:
            for member in tar:
                path = member.name.partition("/")[2]
                if not wanted(path) or ".." in Path(path).parts:
                    continue
                # clang.exe can be a link to another name of the same program
                if member.issym() or member.islnk():
                    sys.exit(f"{member.name} is a link to {member.linkname}")
                if member.isfile():
                    target = out / path
                    target.parent.mkdir(parents=True, exist_ok=True)
                    with open(target, "wb") as f:
                        shutil.copyfileobj(tar.extractfile(member), f)
                    kept += 1
        if not (out / "bin" / "clang.exe").is_file():
            sys.exit("No clang.exe in the package")
        out.rename(to)
    print(f"{kept} files in {to}")


if __name__ == "__main__":
    main()
