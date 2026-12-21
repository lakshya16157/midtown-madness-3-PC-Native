"""Verify the derived taxi shadow against extracted retail game assets."""
import argparse
from pathlib import Path
import subprocess
import tempfile

import cc

ROOT = Path(__file__).resolve().parents[1]


def fingerprint(data):
    result = 0xcbf29ce484222325
    for byte in data:
        result = ((result ^ byte) * 0x100000001b3) & 0xffffffffffffffff
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game-dir", type=Path, default=ROOT / "game_files")
    args = parser.parse_args()
    cars = args.game_dir / "Data/Shared/Cars"
    taxi_path = cars / "Seville.2/body.cmp"
    flame_path = cars / "Seville.1/body.cmp"
    if not taxi_path.is_file() or not flame_path.is_file():
        print("skipped: requires the extracted Seville CMP assets")
        return
    taxi = taxi_path.read_bytes()
    flame = flame_path.read_bytes()
    slot = 319597
    variant = {0xf2c27dea34e5df85: "retail", 0x17ab1c98a79e2f60: "normalized"}.get(fingerprint(taxi))
    assert variant, "Unrecognized taxi CMP; provide a stock extracted game"
    assert taxi[slot] == 0
    shadow = flame[320269:320269 + 25539]
    assert shadow.count(b"seville.1") == 2
    expected_slot = shadow.replace(b"seville.1", b"seville.2")
    expected = taxi[:slot] + expected_slot + taxi[slot + 1:]

    cc.require_compiler()
    with tempfile.TemporaryDirectory(prefix="mm3-seville-shadow-") as directory:
        folder = Path(directory)
        executable = folder / f"contract{cc.exe_suffix()}"
        runtime = ROOT / "tools/xboxrecomp"
        subprocess.run(cc.compile_command(
            [ROOT / "tests/mm3_seville_shadow_contract.c"], executable,
            includes=[runtime / "src", runtime / "include"], std="c11",
            warnings="high", werror=True, obj=folder / "contract.obj"), check=True, cwd=folder)

        (folder / "taxi.cmp").write_bytes(taxi)
        (folder / "flame.cmp").write_bytes(flame)
        output = folder / f"{variant}.cmp"

        def run(mode=variant, cache_mode="other-cache"):
            subprocess.run([str(executable), mode, cache_mode], check=True, cwd=folder)

        run()
        assert output.read_bytes() == expected
        timestamp = output.stat().st_mtime_ns
        run()
        assert output.stat().st_mtime_ns == timestamp
        (folder / "cached_taxi.cmp").write_bytes(taxi)
        run(cache_mode="stock-cache")
        (folder / "cached_taxi.cmp").write_bytes(b"custom cache")
        run()
        assert (folder / "cached_taxi.cmp").read_bytes() == b"custom cache"
        output.write_bytes(b"partially written cache")
        run()
        assert output.read_bytes() == expected
        assert (folder / "taxi.cmp").read_bytes() == taxi
        assert (folder / "flame.cmp").read_bytes() == flame

        # A custom model or bad donor must bypass even a previously valid cache.
        (folder / "taxi.cmp").write_bytes(expected)
        run("skip")
        (folder / "taxi.cmp").write_bytes(taxi)
        (folder / "flame.cmp").write_bytes(flame[:320270] + b"!" + flame[320271:])
        run("skip")
        assert output.read_bytes() == expected
    print(f"Seville taxi shadow {variant} startup regression passed")


if __name__ == "__main__":
    main()
