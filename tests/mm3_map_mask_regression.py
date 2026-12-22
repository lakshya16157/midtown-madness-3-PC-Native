"""Validate the square alpha mask against independently decoded retail bytes.

Mocks only the D3D11 allocation boundary. Run after scripts/enter-env.ps1.
"""
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile

import cc

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools/car-models"))
from mm3_textures import cdds_to_dds  # noqa: E402


def main():
    cc.require_compiler()
    renderer = (ROOT / "tools/xboxrecomp/src/video/nv2a_d3d11.c").read_text()
    production = re.search(r"^static ID3D11ShaderResourceView \*map_square_mask\(.*?^\}", renderer, re.M | re.S).group()
    assert "s_map_texture_query(st->tex[n].addr) == 1" in renderer
    assert "if (map_base_draw && s_draw_minimap_improved) view = map_square_mask(t);\n            if (!view) view = texture_get_with_levels(t, &levels);" in renderer
    candidates = (ROOT / "game_files/.mm3-car-mods/Data_dvd.zip", ROOT / "game_files/Data/Data_dvd.zip")
    archive = next(path for path in candidates if path.is_file())
    with zipfile.ZipFile(archive) as source:
        compressed = source.read("Menu/Gfx/HUD/MapMask.cdds")
    with tempfile.TemporaryDirectory(prefix="mm3-map-mask-") as temporary:
        folder = Path(temporary)
        decoded = cdds_to_dds(compressed)
        assert decoded[:4] == b"DDS " and len(decoded) == 128 + 16384
        (folder / "native_mask.inc").write_text("static const unsigned char native_mask[16384] = {" +
                                              ",".join(str(byte) for byte in decoded[128:]) + "};\n")
        (folder / "production_mask.inc").write_text(production)
        shutil.copyfile(ROOT / "tools/xboxrecomp/src/video/nv2a_map_mask.h", folder / "nv2a_map_mask.h")
        executable = folder / "contract.exe"
        cc.run(windows_h=False, command=["cl", "/nologo", "/W3", "/WX", "/O2", "/std:c11", "/I" + str(folder),
                        str(ROOT / "tests/mm3_map_mask_contract.c"), "/Fe:" + str(executable),
                        "/Fo:" + str(folder / "contract.obj")], check=True, cwd=folder)
        for mode in ("normal", "allocation", "view"):
            subprocess.run([str(executable), mode], check=True, cwd=folder)


if __name__ == "__main__":
    main()
