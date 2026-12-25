#!/usr/bin/env python3
"""Install editable MM3 variants without moving any original ZIP local headers.

Only the user's extracted game data is modified. The first successful install
backs up both archives; subsequent edits rebuild from those originals. A dry run
is the default. The original meshes are reused with equal-length path aliases.
"""

from __future__ import annotations

import argparse
import copy
import hashlib
import importlib.util
import io
import json
import math
import os
from pathlib import Path
import re
import struct
import sys
import tempfile
import time
import zipfile
import zlib

ROOT = Path(__file__).resolve().parents[2]
_factory_spec = importlib.util.spec_from_file_location(
    "mm3_factory_specs", Path(__file__).with_name("factory_specs.py"))
factory_specs = importlib.util.module_from_spec(_factory_spec)
_factory_spec.loader.exec_module(factory_specs)
# Read-only tweak parser and the retail alias table for base stats cars.
_original_spec = importlib.util.spec_from_file_location(
    "mm3_prepare_original_stats", Path(__file__).with_name("original_stats.py"))
original_stats = importlib.util.module_from_spec(_original_spec)
_original_spec.loader.exec_module(original_stats)
_native_spec = importlib.util.spec_from_file_location(
    "mm3_native_overrides", Path(__file__).with_name("native_overrides.py"))
native_overrides = importlib.util.module_from_spec(_native_spec)
_native_spec.loader.exec_module(native_overrides)


def _load_circuits():
    """tools/races/circuits.py (the circuit races), when present beside this tool."""
    path = Path(__file__).resolve().parent.parent / "races" / "circuits.py"
    if not path.is_file():
        return None
    spec = importlib.util.spec_from_file_location("mm3_circuits", path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


circuits = _load_circuits()


def default_config_path(directory: Path | None = None) -> Path:
    """Prefer machine-local settings without shipping model asset paths."""
    folder = Path(directory) if directory is not None else Path(__file__).resolve().parent
    local = folder / "cars.local.json"
    return local if local.is_file() else folder / "cars.json"


ARCHIVES = ("Data/Data_hd.zip", "Data/Data_dvd.zip")
# The 14 cars of the official downloadable packs (TDATA 4d53002a00000001/4/5/6).
DLC_CAR_IDS = (201, 202, 203, 204, 205, 206, 207, 208, 210, 211, 212, 213, 214, 215)
STATE_DIR = ".mm3-car-mods"
EDITS_DIR = f"{STATE_DIR}/player-edits"        # copies of files of the player's that could not stay in the game
RATINGS = {"TOPSPEED", "ACCELERATION", "MASS", "HANDLING", "DURABILITY"}
CATALOG_RATINGS = ("TOPSPEED", "ACCELERATION", "HANDLING", "DURABILITY")
# Pristine PAL retail IDs, including hidden bonus cars. Native menu ordering
# uses the same IDs in src/mm3_car_order.c; DLC and other IDs are extras.
ORIGINAL_CAR_IDS = (
    106, 115, 103, 101, 105, 102, 6, 7, 50, 113, 104, 19, 111,
    108, 110, 107, 109, 10, 21, 14, 23, 12, 1, 24, 9, 2, 16,
    3, 8, 25, 18, 11, 15, 666, 667,
)
SPEEDOMETER = {"max_kmh": (100, 1200), "max_mph": (60, 750)}
SPEEDOMETER_FILE = "Data/mm3_speedometers.ini"
FACTORY_PHYSICS_FILE = "Data/mm3_factory_physics.ini"
CIRCUITS_FILE = "Data/mm3_circuits.ini"
DLC_ICONS_FILE = "Data/mm3_dlc_icons.ini"
DLC_LOADING_FILE = "Data/mm3_dlc_loading.ini"
ORIGINAL_SPEEDOMETERS = {
    "AudiTT": "Audi TT", "Avalanche": "Chevrolet Avalanche", "Avant": "Audi RS 6 Avant",
    "ChevySSR": "Chevrolet SSR", "Corvette": "Chevrolet Corvette", "Crossfire": "Chrysler Crossfire",
    "Koenigsegg": "Koenigsegg", "Lotus": "Lotus", "MFastBack": "Mustang Fastback",
    "NewBeetle": "Volkswagen New Beetle", "Saab93": "Saab 9-3",
    "SerpentMk2": "Serpent Mk II", "Viper": "Dodge Viper",
}
PHYSICS = {
    "Mass": (100, 10000), "TorqueScale": (1, 5000),
    "TorqueScaleFactor": (0.1, 5), "TurboSize": (0, 5), "WheelDrive": (0, 2),
    "BrakeTorque": (100, 30000), "HandBrakeTorque": (100, 30000),
    "LatFrictionFactor": (0.1, 5), "AirKZZ": (0.001, 10),
    "AirKZY": (0.001, 10), "MaxTorqueRPM": (500, 20000),
    "MaxRPM": (500, 20000), "CutRPM": (500, 20000),
    "MinRPM": (100, 10000), "TimeChangeGear": (0.05, 5),
    "TimeChangeGearFR": (0.05, 5), "WheelRatio": (0.5, 10),
    "MinRPMGearChange": (500, 20000), "MaxTurboTorqueRPM": (500, 20000),
    "GearStatusDownGearFactor": (0.1, 0.95),
    "SteeringEndSpeed": (20, 1000), "WheelRadius": (0.1, 2),
}
# Every retail and DLC car uses these RPMs; blank manifest values inherit them.
DONOR_RPM = {"MinRPM": 1000, "MinRPMGearChange": 4000, "CutRPM": 8000, "MaxRPM": 10000,
             "MaxTorqueRPM": 6500, "MaxTurboTorqueRPM": 6750}
AUTOMATIC_PEAK_LIMIT = 8000
# Driving values a base stats car ("driving_base") supplies. WheelRadius stays
# with the body donor: the loaded wheel model sets the real rolling radius.
# NGears travels with the gearbox and TurboSpinup with TurboSize, which are
# equal in every retail car.
BASE_KEYS = tuple(key for key in PHYSICS if key != "WheelRadius") + ("NGears", "GearRatioVector", "TurboSpinup")
# Some retail cars omit these and run on the native default. A base car that
# omits one removes the donor's line, so the variant drives like the base.
BASE_OPTIONAL = frozenset({"LatFrictionFactor", "SteeringEndSpeed"})
_BASE_ALIASES = {alias.casefold(): alias for alias in original_stats.ORIGINAL_ALIASES.values()}
_DECIMAL = re.compile(r"[+-]?(?:\d+(?:\.\d*)?|\.\d+)(?:[eE][+-]?\d+)?")
PAINT_MATERIALS = {
    "mini": ({"body1", "texture_gloss", "minitexturMatt"}, {"Skin_Blank"}),
    "mfastback": ({"Color", "Color_tex_logo", "Color_tex_mply"}, {"Lodtexture"}),
    "viper": ({"Body1", "ViperTextureAlpha", "ViperTextureMulti"}, {"Texture_Gloss"}),
    "koenigsegg": ({"Lack", "Lack_textur"}, {"Lod_texture"}),
    "lotus": ({"Lacken", "Lacktexturh"}, {"TextureBlank"}),
}
IDENTITIES = {
    9004: ("Panoz", "Viper", "Panoz GTR-1"),
    9005: ("McLaren_F1", "Koenigsegg", "McLaren F1"),
    9006: ("Form1", "Lotus", "Formula 1"),
    9009: ("Ford_GTcar", "Koenigsegg", "Ford GT"),
    9010: ("Senna_Road", "Koenigsegg", "McLaren Senna"),
    9011: ("Senna_GTR1", "Koenigsegg", "McLaren Senna GTR"),
    9012: ("FXXK_Racer", "Koenigsegg", "Ferrari FXX K"),
    9013: ("Regera_GT1", "Koenigsegg", "Koenigsegg Regera"),
    9014: ("AventadorX", "Koenigsegg", "Lamborghini Aventador"),
}


def digest(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def exact_keys(obj: dict, allowed: set[str], description: str) -> None:
    if not isinstance(obj, dict):
        raise ValueError(f"{description} must be an object")
    unknown = set(obj) - allowed
    if unknown:
        raise ValueError(f"Unknown {description} fields: {', '.join(sorted(unknown))}")


def load_config(path: Path) -> dict:
    return validate_config(json.loads(path.read_text(encoding="utf-8")))


def _original_car_alias(name, field: str, description: str) -> str:
    """Resolve a manifest reference to one of the pristine retail tweaks."""
    if not isinstance(name, str):
        raise ValueError(f"{field} must name an original car, for example Viper")
    alias = _BASE_ALIASES.get(name.casefold())
    if alias is None:
        raise ValueError(f"Unknown {description} {name!r}: {field} must name one of the "
                         "35 original cars, for example Viper or Lotus")
    return alias


def driving_base_alias(name) -> str:
    """Exact retail tweak stem for a base stats car named in any letter case."""
    return _original_car_alias(name, "driving_base", "base stats car")


def hud_style_alias(name) -> str:
    """Exact retail tweak stem for an independently selected native HUD style."""
    return _original_car_alias(name, "hud_style", "HUD style car")


def validate_rpm(values: dict) -> None:
    """Native automatic-gearbox RPM rules; keys left out use DONOR_RPM.

    sub_001CF7B4 builds road-speed upshift thresholds from peak RPM - 50;
    sub_001CB7E8 samples the supported stock curve, which ends near 8500 RPM
    (and has a hard 9500-RPM limit). Lowering only CutRPM must not leave an
    automatic shift threshold beyond the usable engine.
    """
    idle, shift, cutoff, redline = (values.get(key, DONOR_RPM[key])
                                    for key in ("MinRPM", "MinRPMGearChange", "CutRPM", "MaxRPM"))
    if not idle < shift < cutoff <= redline:
        raise ValueError("RPM settings require MinRPM < MinRPMGearChange < CutRPM <= MaxRPM")
    for key in ("MaxTorqueRPM", "MaxTurboTorqueRPM"):
        if not idle < values.get(key, DONOR_RPM[key]) < cutoff:
            raise ValueError(f"{key} must be above MinRPM and below CutRPM for automatic gear changes")


def validate_config(config: dict) -> dict:
    """Validate a manifest held in memory and return it unchanged.

    The editor validates drafts with this directly; it reads no files and no
    game data. Base stats values are checked again when installing, once the
    base car's retail tweak is available.
    """
    exact_keys(config, {"version", "cars", "original_speedometers"}, "manifest")
    if config.get("version") != 1 or not isinstance(config.get("cars"), list):
        raise ValueError("Manifest requires version 1 and a cars array")
    originals = config.get("original_speedometers", {})
    exact_keys(originals, set(ORIGINAL_SPEEDOMETERS), "original speedometer")
    for settings in originals.values():
        validate_speedometer(settings)
    seen_ids, seen_aliases = set(), set()
    for car in config["cars"]:
        required = {"id", "alias", "donor", "display_name", "ratings", "physics", "colors"}
        exact_keys(car, required | {"speedometer", "model_package", "engine_profile", "driving_base", "hud_style", "native_overrides"}, "car")
        if not required <= set(car):
            raise ValueError("Each car requires id, alias, donor, display_name, ratings, physics, colors")
        ident = car["id"]
        if type(ident) is not int or not 1 <= ident <= 32767 or ident in seen_ids:
            raise ValueError("Car IDs must be unique integers from 1 to 32767")
        seen_ids.add(ident)
        if IDENTITIES.get(ident) != (car["alias"], car["donor"], car["display_name"]):
            raise ValueError("Car id, alias, donor and display_name are fixed identities; edit ratings, physics, colors, speedometer, model_package, driving_base and hud_style")
        for key in ("alias", "donor"):
            if not isinstance(car[key], str) or not re.fullmatch(r"[A-Za-z][A-Za-z0-9_]{1,31}", car[key]):
                raise ValueError(f"Invalid car {key}")
        if len(car["alias"]) != len(car["donor"]):
            raise ValueError("Alias and donor must have equal lengths to preserve compiled mesh layouts")
        if car["alias"].lower() == car["donor"].lower() or car["alias"].lower() in seen_aliases:
            raise ValueError("Car aliases must be unique and different from their donors")
        seen_aliases.add(car["alias"].lower())
        if car["donor"].lower() not in PAINT_MATERIALS:
            raise ValueError("Supported donors: " + ", ".join(sorted(PAINT_MATERIALS)))
        if not isinstance(car["display_name"], str) or not re.fullmatch(r"[ -~]{1,50}", car["display_name"]):
            raise ValueError("Display names must contain 1 to 50 printable ASCII characters")
        exact_keys(car["ratings"], RATINGS, "rating")
        if set(car["ratings"]) != RATINGS or any(type(v) is not int or not 0 <= v <= 9 for v in car["ratings"].values()):
            raise ValueError("All five ratings must be integers from 0 to 9")
        profile = factory_specs.profile_for(car)
        if "hud_style" in car:
            hud_style_alias(car["hud_style"])
        if "driving_base" in car:
            base = driving_base_alias(car["driving_base"])
            if base.casefold() == car["donor"].casefold():
                raise ValueError(f"{car['display_name']}: its {car['donor']} body donor already supplies the "
                                 "driving values; remove driving_base or choose another car")
            if profile is not None:
                raise ValueError(f"{car['display_name']}: the factory engine profile cannot be combined "
                                 "with a base stats car (driving_base)")
        exact_keys(car["physics"], set(PHYSICS) | {"GearRatioVector"}, "physics")
        for key, value in car["physics"].items():
            if key == "GearRatioVector":
                if not isinstance(value, list) or not 2 <= len(value) <= 8:
                    raise ValueError("GearRatioVector requires a reverse ratio followed by 1 to 7 forward gears")
                if any(type(ratio) not in (int, float) or not math.isfinite(ratio) for ratio in value):
                    raise ValueError("Gear ratios must be finite numbers")
                if not -10 <= value[0] <= -0.1 or any(not 0.1 <= ratio <= 10 for ratio in value[1:]):
                    raise ValueError("Reverse ratio must be negative and forward ratios positive, with magnitudes 0.1 to 10")
                if any(a <= b for a, b in zip(value[1:], value[2:])):
                    raise ValueError("Forward gear ratios must decrease as gears increase")
                continue
            low, high = PHYSICS[key]
            if profile is None and key in {"MaxTorqueRPM", "MaxTurboTorqueRPM"} and type(value) in (int, float) and math.isfinite(value) and value > AUTOMATIC_PEAK_LIMIT:
                raise ValueError("Supported stock torque curve ends near 8500 RPM; automatic peak must be <= 8000 RPM")
            if type(value) not in (int, float) or not math.isfinite(value) or not low <= value <= high:
                raise ValueError(f"{key} must be a finite number from {low} to {high}")
            if key == "WheelDrive" and type(value) is not int:
                raise ValueError("WheelDrive must be 0 (front), 1 (rear), or 2 (all wheels)")
        # Every donor and base car shares DONOR_RPM, so blank keys are exact here.
        physics = car["physics"]
        validate_rpm(physics)
        if profile is not None:
            validate_factory_profile(profile, physics)
        if not isinstance(car["colors"], list) or not 1 <= len(car["colors"]) <= 3 or any(not isinstance(c, str) or not re.fullmatch(r"#[0-9a-fA-F]{6}", c) for c in car["colors"]):
            raise ValueError("Each car requires 1 to 3 colors in #rrggbb form")
        if "speedometer" in car:
            validate_speedometer(car["speedometer"])
        if "native_overrides" in car:
            native_overrides.validate_overrides(car["native_overrides"])
        if "model_package" in car:
            value = car["model_package"]
            if not isinstance(value, str) or "\x00" in value or len(value) > 4096:
                raise ValueError("model_package must be a prepared model folder path, or blank to reuse the donor")
    if not config["cars"]:
        raise ValueError("At least one car is required; use --restore to remove installed variants")
    return config


def validate_factory_profile(profile: dict, physics: dict) -> None:
    """Keep the sidecar inside the native parser's bounded curve contract."""
    shift = profile["shift_rpm"]
    radius = profile["reference_wheel_radius_m"]
    curve = profile["torque_curve"]
    if type(shift) not in (int, float) or not math.isfinite(shift) or not 100 <= shift <= 22000:
        raise ValueError("Factory shift RPM must be a finite number from 100 to 22000")
    if not physics.get("MinRPM", 1000) < shift < physics.get("CutRPM", 8000):
        raise ValueError("Factory shift RPM must remain between MinRPM and CutRPM; restore the preset or disable its engine profile")
    if type(radius) not in (int, float) or not math.isfinite(radius) or not 0.1 <= radius <= 2:
        raise ValueError("Factory reference wheel radius must be from 0.1 to 2 metres")
    if not isinstance(curve, list) or not 2 <= len(curve) <= 16:
        raise ValueError("Factory torque curve requires 2 to 16 points")
    previous = -1
    for point in curve:
        if not isinstance(point, list) or len(point) != 2:
            raise ValueError("Factory torque points require RPM and normalized torque")
        rpm, fraction = point
        if any(type(value) not in (int, float) or not math.isfinite(value) for value in point):
            raise ValueError("Factory torque points must be finite numbers")
        if previous == -1 and rpm != 0:
            raise ValueError("Factory torque curve must begin at zero RPM")
        if not previous < rpm <= 22000 or not 0 <= fraction <= 1:
            raise ValueError("Factory torque RPM must increase within 0..22000 and torque fractions must be in 0..1")
        previous = rpm
    if max(point[1] for point in curve) != 1:
        raise ValueError("Factory torque curve must contain its normalized peak of 1")


def validate_speedometer(settings: dict) -> None:
    exact_keys(settings, set(SPEEDOMETER), "speedometer")
    if set(settings) != set(SPEEDOMETER):
        raise ValueError("Speedometer requires both max_kmh and max_mph")
    for key, (low, high) in SPEEDOMETER.items():
        value = settings[key]
        if type(value) not in (int, float) or not math.isfinite(value) or not low <= value <= high:
            raise ValueError(f"Speedometer {key} must be a finite number from {low} to {high}")


def speedometer_settings(config: dict) -> bytes:
    """Publish original overrides and explicitly tagged added-car HUD ranges.

    The ``added`` marker opts into the configured HUD maximum. Old untagged
    added-car entries are not this contract, so a stale sidecar cannot silently
    change a car that should use its native dial. The same per-car settings
    also calibrate the interior needle through tweak_variant.
    """
    lines = ["# MM3 speedometer maxima: alias max_kmh max_mph"]
    entries = list(config.get("original_speedometers", {}).items())
    for alias, limits in entries:
        lines.append(f"{alias} {limits['max_kmh']:g} {limits['max_mph']:g}")
    for car in config.get("cars", []):
        if "speedometer" in car:
            limits = car["speedometer"]
            lines.append(f"added {car['alias']} {limits['max_kmh']:g} {limits['max_mph']:g}")
    return ("\n".join(lines) + "\n").encode("ascii")


def package_source(root: Path, relative: str) -> Path:
    """Accept only ordinary files below the selected package, without links."""
    if not isinstance(relative, str) or not relative or "\\" in relative or ":" in relative:
        raise ValueError("Model source must be a relative path using forward slashes")
    parts = relative.split("/")
    if any(part in ("", ".", "..") for part in parts):
        raise ValueError("Model source must remain inside its package folder")
    current = root
    for part in (None, *parts):
        if part is not None:
            current /= part
        info = current.lstat()
        # Junctions and other Windows reparse points are links too.
        if current.is_symlink() or getattr(info, "st_file_attributes", 0) & 0x400:
            raise ValueError("Model packages cannot contain symbolic links or junctions")
    if not current.is_file() or not current.resolve().is_relative_to(root.resolve()):
        raise ValueError("Model source must be a file inside its package folder")
    return current


def load_model_package(car: dict, config_dir: Path) -> list[tuple[str, str, bytes]]:
    """Read prepared MM3 visual assets; raw MM2 archives are not model packages."""
    folder = car.get("model_package", "")
    if not isinstance(folder, str):
        raise ValueError("model_package must be a prepared model folder path")
    folder = folder.strip()
    if not folder:
        return []
    root = Path(folder)
    if not root.is_absolute():
        root = config_dir / root
    for ancestor in (root, *root.parents):
        info = ancestor.lstat()
        if ancestor.is_symlink() or getattr(info, "st_file_attributes", 0) & 0x400:
            raise ValueError("Model package folder cannot be reached through symbolic links or junctions")
    manifest = package_source(root, "package.json")
    package = json.loads(manifest.read_text(encoding="utf-8"))
    exact_keys(package, {"format", "alias", "car_id", "files"}, "model package")
    if package.get("format") != "mm3-car-model-v1":
        raise ValueError("Expected a prepared mm3-car-model-v1 package")
    if "alias" not in package and "car_id" not in package:
        raise ValueError("Model package requires its target alias or car_id")
    if "alias" in package and package["alias"] != car["alias"]:
        raise ValueError("Model package alias does not match the selected car")
    if "car_id" in package and (type(package["car_id"]) is not int or package["car_id"] != car["id"]):
        raise ValueError("Model package car_id does not match the selected car")
    files = package.get("files")
    if not isinstance(files, list) or not files:
        raise ValueError("Model package requires a nonempty files array")
    assets, seen = [], set()
    alias = re.escape(car["alias"])
    for item in files:
        exact_keys(item, {"archive", "path", "source"}, "model package file")
        if set(item) != {"archive", "path", "source"}:
            raise ValueError("Each model package file requires archive, path and source")
        archive, target = item["archive"], item["path"]
        if archive not in ("loose", "Data_hd.zip", "Data_dvd.zip") or not isinstance(target, str):
            raise ValueError("Model package archive must be loose, Data_hd.zip or Data_dvd.zip")
        prefix = "Data/Shared/" if archive == "loose" else ""
        pattern = prefix + r"Cars/" + alias + r"(?:_lod[1-9][0-9]*)?/(?:[A-Za-z0-9_-]+/)*[A-Za-z0-9_-]+\.(cmp|omb|cdds)"
        match = re.fullmatch(pattern, target)
        thumbnail = archive != "loose" and re.fullmatch(r"Menu/Gfx/Vehicles/" + alias + r"(?:_Small)?\.cdds", target)
        loading = archive != "loose" and re.fullmatch(r"LoadingScreens/Default_" + alias + r"\.tga", target)
        # The vehicle-selection backdrop is a loose texture, unlike the
        # archived body textures. Permit exactly this car's native UI path.
        background = archive == "loose" and target == f"Data/Shared/Cars/{car['alias']}/bg.cdds"
        if not (match or thumbnail or loading):
            raise ValueError("Model destination must be a visual asset in this car's own folder, thumbnail or loading screen")
        extension = match.group(1) if match else ("cdds" if thumbnail else "tga")
        if not background and (archive == "loose") != (extension == "cmp"):
            raise ValueError("Model CMP files must be loose; OMB materials and CDDS textures must be archived")
        destination = (archive, target.casefold())
        if destination in seen:
            raise ValueError("Duplicate model package destination")
        seen.add(destination)
        source = package_source(root, item["source"])
        assets.append((archive, target, source.read_bytes()))
    return assets


def update_section(text: str, section: str, values: dict, remove: set[str] = frozenset()) -> str:
    pattern = re.compile(r"(Begin\(" + re.escape(section) + r"\)\r?\n)(.*?)(End\(" + re.escape(section) + r"\))", re.S)
    match = pattern.search(text)
    if not match:
        raise ValueError(f"Missing {section} in donor tweak")
    body = match.group(2)
    for key in remove | set(values):
        body = re.sub(r"^[ \t]*" + re.escape(key) + r"(?:[ \t]+[^\r\n]*)?\r?\n", "", body, flags=re.M)
    body += "".join(f"\t{key}\t\t{value}\r\n" for key, value in values.items())
    return text[:match.start(2)] + body + text[match.end(2):]


def base_driving_values(text: str, name: str) -> dict[str, str]:
    """Scoped CarBody values of a base stats car: raw, whitespace-normalised."""
    try:
        sections = original_stats.parse_sections(text)
    except ValueError as error:
        raise ValueError(f"Base stats car {name}: {error}") from error
    bodies = [section for section in sections if section["name"].casefold() == "carbody"]
    if len(bodies) != 1:
        raise ValueError(f"Base stats car {name} needs exactly one CarBody section")
    values = {}
    for key, raw in bodies[0]["entries"]:
        if key not in BASE_KEYS:
            continue
        if key in values:
            raise ValueError(f"Base stats car {name} repeats {key}")
        tokens = re.split(r"\s+(?://|#|;)", raw.strip(), maxsplit=1)[0].split()
        if (not tokens or (key != "GearRatioVector" and len(tokens) != 1)
                or any(not _DECIMAL.fullmatch(token) or not math.isfinite(float(token)) for token in tokens)):
            raise ValueError(f"Base stats car {name} has an unusable {key} value: {raw.strip()!r}")
        values[key] = " ".join(tokens)
    return values


def based_physics(car: dict, base: str) -> tuple[dict, set]:
    """Merged CarBody values for a car with a base stats car, plus donor keys to drop.

    Base values fill every scoped key the manifest leaves blank; overrides win.
    A base without an optional key drops the donor's line (native default).
    """
    name = car["driving_base"]
    inherited = base_driving_values(base, name)
    overrides = car["physics"]
    missing = set(BASE_KEYS) - BASE_OPTIONAL - set(inherited) - set(overrides)
    if "GearRatioVector" in overrides:
        missing.discard("NGears")
    if missing:
        raise ValueError(f"Base stats car {name} lacks {', '.join(sorted(missing))}")
    merged = {key: value for key, value in inherited.items() if key not in ("NGears", "GearRatioVector")}
    merged.update((key, value) for key, value in overrides.items() if key != "GearRatioVector")
    # NGears precedes GearRatioVector, as in retail tweaks and override output.
    if "GearRatioVector" in overrides:
        ratios = overrides["GearRatioVector"]
        merged["NGears"] = len(ratios) - 1
        merged["GearRatioVector"] = " ".join(format(ratio, ".9g") for ratio in ratios)
    else:
        gears = inherited["GearRatioVector"]
        if float(inherited["NGears"]) != len(gears.split()) - 1:
            raise ValueError(f"Base stats car {name} has NGears {inherited['NGears']} "
                             f"for {len(gears.split()) - 1} forward gears")
        merged["NGears"] = inherited["NGears"]
        merged["GearRatioVector"] = gears
    return merged, set(BASE_KEYS) - set(merged)


def check_installed_driving(text: str, label: str) -> None:
    """Re-check the native RPM rules on the merged CarBody a car will load."""
    bodies = [section for section in original_stats.parse_sections(text) if section["name"].casefold() == "carbody"]
    numbers = {}
    for key, raw in (bodies[0]["entries"] if bodies else []):
        value = original_stats.typed_value(raw)
        if key in DONOR_RPM and type(value) in (int, float):
            numbers[key] = value
    try:
        validate_rpm(numbers)
        for key in ("MaxTorqueRPM", "MaxTurboTorqueRPM"):
            if numbers.get(key, DONOR_RPM[key]) > AUTOMATIC_PEAK_LIMIT:
                raise ValueError("Supported stock torque curve ends near 8500 RPM; automatic peak must be <= 8000 RPM")
    except ValueError as error:
        raise ValueError(f"{label}: {error}") from error


def hud_speedometer_type(text: str, name: str) -> int:
    """Read one supported native gauge type from an original car's CarInfo."""
    sections = original_stats.parse_sections(text)
    info = [section for section in sections if section["name"].casefold() == "carinfo"]
    if len(info) != 1:
        raise ValueError(f"HUD style {name} needs exactly one CarInfo section")
    values = [raw for key, raw in info[0]["entries"] if key.casefold() == "speedometertype"]
    if len(values) == 1:
        value = re.split(r"\s+(?://|#|;)", values[0].strip(), maxsplit=1)[0]
        if re.fullmatch(r"[0-4]", value):
            return int(value)
    raise ValueError(f"HUD style {name} needs exactly one SPEEDOMETERTYPE from 0 to 4")


def tweak_variant(original: bytes, car: dict, base: str | None = None,
                  hud: str | None = None) -> bytes:
    """Clone a donor tweak for ``car``.

    ``base`` is the retail tweak text of the car's base stats car and must be
    given exactly when the car sets driving_base. ``hud`` is the selected
    original HUD car's retail tweak and is supplied exactly when hud_style is
    set. It changes only CarInfo.SPEEDOMETERTYPE; the donor still supplies the
    interior and every other retained field. Cars without either selection
    keep the byte-identical output of earlier releases.
    """
    if ("driving_base" in car) != (base is not None):
        raise ValueError(f"{car.get('display_name', car.get('alias'))}: base stats tweak text must be "
                         "supplied exactly when driving_base is set")
    if ("hud_style" in car) != (hud is not None):
        raise ValueError(f"{car.get('display_name', car.get('alias'))}: HUD style tweak text must be "
                         "supplied exactly when hud_style is set")
    text = original.decode("ascii")
    info = {"ID": car["id"], **car["ratings"], "PAINTJOBNAME": car["alias"]}
    if hud is not None:
        info["SPEEDOMETERTYPE"] = hud_speedometer_type(hud, hud_style_alias(car["hud_style"]))
    text = update_section(text, "CarInfo", info, {"LOCKED", "HIDDEN", "ADMITTANCE", "SKIN", "COLOR"})
    colors = "".join(f"\tCOLOR\t\t{i} 0x{c[1:]} 0x{c[1:]}\r\n" for i, c in enumerate(car["colors"]))
    text = text.replace("End(CarInfo)", colors + "End(CarInfo)", 1)
    if base is None:
        physics = dict(car["physics"])
        if "GearRatioVector" in physics:
            ratios = physics["GearRatioVector"]
            physics = {"NGears": len(ratios) - 1, **physics}
            physics["GearRatioVector"] = " ".join(format(ratio, ".9g") for ratio in ratios)
        text = update_section(text, "CarBody", physics)
    else:
        merged, remove = based_physics(car, base)
        text = update_section(text, "CarBody", merged, remove)
        check_installed_driving(text, car.get("display_name", car["alias"]))
    if "speedometer" in car:
        gauges = {"SpeedometerMaxKmh": car["speedometer"]["max_kmh"],
                  "SpeedometerMaxMph": car["speedometer"]["max_mph"]}
        text = update_section(text, "CarCamera", gauges)
        if "Begin(CarCameraSS)" in text:
            text = update_section(text, "CarCameraSS", gauges)
    text = native_overrides.apply_overrides(text, car.get("native_overrides", []))
    return text.encode("ascii")


def alias_paths(data: bytes, donor: str, alias: str) -> bytes:
    """Change only a Cars/<donor> component, never similarly named textures."""
    pattern = re.compile(rb"(Cars[\\/])" + re.escape(donor.encode()) + rb"(?=([\\/]|_lod1[\\/]))", re.I)
    result = pattern.sub(lambda m: m.group(1) + alias.encode(), data)
    if len(result) != len(data):
        raise ValueError("Compiled asset length changed")
    return result


def recolor_material(data: bytes, names: set[str], color: str) -> bytes:
    if len(data) < 5 or data[0] != 0:
        raise ValueError("Unsupported OMB header")
    out, pos, changed = bytearray(data), 5, set()
    for _ in range(struct.unpack_from("<I", data, 1)[0]):
        end = data.index(0, pos)
        name = data[pos:end].decode("ascii")
        pos = data.index(0, end + 1) + 1
        if pos + 9 > len(data) or data[pos] != 0xCC:
            raise ValueError("Unsupported OMB material record")
        if name in names:
            rgb = bytes.fromhex(color[1:])
            out[pos + 1:pos + 4] = rgb[::-1]
            changed.add(name)
        pos += 9
    if pos != len(data) or changed != names:
        raise ValueError(f"Expected paint materials missing: {sorted(names - changed)}")
    return bytes(out)


def append_zip(original: bytes, updates: dict[str, tuple[bytes, zipfile.ZipInfo]]) -> bytes:
    """Keep the entire original archive, append locals and one authoritative CD.

    Original local header offsets and payload bytes never change. Replaced names
    occur once in the final directory, even though old bytes remain in the file.
    """
    if not updates:
        return original
    with zipfile.ZipFile(io.BytesIO(original)) as stock:
        original_infos = stock.infolist()
        cd_start = stock.start_dir
    records, pos = [], cd_start
    for info in original_infos:
        if original[pos:pos + 4] != b"PK\x01\x02":
            raise ValueError("Unsupported ZIP central directory")
        size = 46 + sum(struct.unpack_from("<HHH", original, pos + 28))
        if info.filename not in updates:
            records.append(original[pos:pos + size])
        pos += size
    scratch = io.BytesIO()
    with zipfile.ZipFile(scratch, "w", allowZip64=False) as additions:
        for name, (data, template) in updates.items():
            info = copy.copy(template)
            info.filename = name
            info.orig_filename = name
            # Stored unless asked otherwise (deflate only where retail deflates
            # the same kind of file).
            if info.compress_type != zipfile.ZIP_DEFLATED:
                info.compress_type = zipfile.ZIP_STORED
            info.flag_bits = 0
            # Retail has NTFS metadata only in the central directory. Its asset
            # reader at 0x001BCD7E computes payload = local offset + 30 +
            # central filename length, without reading the local extra length;
            # putting that central-only metadata in a local header shifts every
            # binary resource by 36 bytes even though standard ZIP readers pass.
            info.extra = b""
            additions.writestr(info, data)
    added = scratch.getvalue()
    with zipfile.ZipFile(io.BytesIO(added)) as archive:
        new_cd = archive.start_dir
        infos = archive.infolist()
    pos = new_cd
    for _ in infos:
        size = 46 + sum(struct.unpack_from("<HHH", added, pos + 28))
        record = bytearray(added[pos:pos + size])
        offset = struct.unpack_from("<I", record, 42)[0] + len(original)
        struct.pack_into("<I", record, 42, offset)
        records.append(bytes(record))
        pos += size
    central = b"".join(records)
    count = len(records)
    offset = len(original) + new_cd
    if count > 65535 or offset + len(central) >= 0xFFFFFFFF:
        raise ValueError("ZIP64 archives are not supported by this installer")
    eocd = struct.pack("<4s4H2IH", b"PK\x05\x06", 0, 0, count, count, len(central), offset, 0)
    return original + added[:new_cd] + central + eocd


def _read_original_references(archive: zipfile.ZipFile, config: dict, field: str,
                              description: str, resolve_alias) -> dict[int, str]:
    """Read selected reference tweaks from the pristine archive, keyed by ID."""
    texts = {}
    for car in config["cars"]:
        if field not in car:
            continue
        stem = resolve_alias(car[field])
        target = f"cars/tweak/{stem}.txt".casefold()
        matches = [info for info in archive.infolist() if info.filename.replace("\\", "/").casefold() == target]
        if len(matches) != 1:
            raise ValueError(f"{car['display_name']}: {description} {car[field]} was not found "
                             "in the original game data")
        texts[car["id"]] = original_stats.decode_text(archive.read(matches[0]))
    return texts


def read_driving_bases(archive: zipfile.ZipFile, config: dict) -> dict[int, str]:
    """Retail tweak text of each car's base stats car, keyed by car ID."""
    return _read_original_references(archive, config, "driving_base", "base stats car", driving_base_alias)


def read_hud_styles(archive: zipfile.ZipFile, config: dict) -> dict[int, str]:
    """Retail tweak text of each explicitly selected HUD car, keyed by car ID."""
    return _read_original_references(archive, config, "hud_style", "HUD style car", hud_style_alias)


def find_info(archive: zipfile.ZipFile, name: str) -> zipfile.ZipInfo:
    matches = [i for i in archive.infolist() if i.filename.lower() == name.lower()]
    if len(matches) != 1:
        raise ValueError(f"Expected one donor asset: {name}")
    return matches[0]


def catalog_ranking(archive: zipfile.ZipFile, config: dict) -> list[dict]:
    """Keep original cars first, then order extras from slowest to fastest.

    Originals retain pristine SortOrder; unlisted originals follow listed ones.
    DLC and custom entries use native TOPSPEED ratings, with ID as a deterministic
    tiebreaker. Other ratings, physics and dial ranges do not affect this order.
    """
    stock = {}
    for info in archive.infolist():
        if not re.fullmatch(r"Cars/Tweak/[^/]+\.txt", info.filename, re.I):
            continue
        text = archive.read(info).decode("ascii")
        section = re.search(r"Begin\(CarInfo\)(.*?)End\(CarInfo\)", text, re.S)
        if not section:
            raise ValueError(f"Missing CarInfo in catalog tweak: {info.filename}")
        values = {}
        for key in ("ID", *CATALOG_RATINGS):
            matches = re.findall(r"^[ \t]*" + key + r"[ \t]+(\d+)[ \t]*\r?$", section[1], re.M)
            if len(matches) != 1:
                raise ValueError(f"Expected one numeric {key} in {info.filename}")
            values[key] = int(matches[0])
        ident = values.pop("ID")
        if ident in stock or any(not 0 <= value <= 9 for value in values.values()):
            raise ValueError(f"Duplicate ID or invalid catalog rating in {info.filename}")
        stock[ident] = {"id": ident, "alias": Path(info.filename).stem,
                        "ratings": values}
    order = [int(line) for line in archive.read(find_info(archive, "Cars/Tweak/SortOrder")).splitlines() if line.strip()]
    if len(order) != len(set(order)) or any(ident not in stock for ident in order):
        raise ValueError("Original SortOrder contains duplicate or unknown car IDs")
    listed = set(order)
    ranked = [stock[ident] for ident in order]
    ranked.extend(car for ident, car in stock.items() if ident not in listed)
    for car in config["cars"]:
        if car["id"] in stock:
            raise ValueError(f"Car ID already exists: {car['id']}")
        values = {key: car["ratings"][key] for key in CATALOG_RATINGS}
        ranked.append({"id": car["id"], "alias": car["alias"],
                       "display_name": car["display_name"], "ratings": values})
    original_ids = set(ORIGINAL_CAR_IDS)
    originals = [car for car in ranked if car["id"] in original_ids]
    extras = [car for car in ranked if car["id"] not in original_ids]
    return originals + sorted(extras, key=lambda car: (car["ratings"]["TOPSPEED"], car["id"]))


def traffic_reflections(archive: bytes) -> dict[str, tuple[bytes, zipfile.ZipInfo]]:
    """Same-length traffic body.cmp entries with uniform reflections.

    MM3-Setup.exe carries only tools/car-mods, not the model tools (which need
    numpy): its installs keep the retail traffic reflections."""
    models = ROOT / "tools/car-models"
    if not (models / "normalize_reflections.py").is_file():
        return {}
    if str(models) not in sys.path:
        sys.path.insert(0, str(models))
    import normalize_reflections
    return normalize_reflections.normalized_zip_entries(archive)


def build_plan(game_dir: Path, originals: dict[str, bytes], config: dict,
               config_dir: Path | None = None) -> tuple[dict[str, bytes], dict[str, int]]:
    output, counts = {}, {"cars": len(config["cars"]), "archive_entries": 0, "loose_files": 0}
    packages = [asset for car in config["cars"]
                for asset in load_model_package(car, config_dir or Path(__file__).parent)]
    hd = zipfile.ZipFile(io.BytesIO(originals[ARCHIVES[0]]))
    ranking = catalog_ranking(hd, config)
    # Base stats always come from the pristine retail archive, never the install.
    bases = read_driving_bases(hd, config)
    hud_styles = read_hud_styles(hd, config)
    installed_ids = set()
    for info in hd.infolist():
        if re.fullmatch(r"Cars/Tweak/[^/]+\.txt", info.filename, re.I):
            m = re.search(rb"\bID\s+(\d+)", hd.read(info))
            if m:
                installed_ids.add(int(m.group(1)))
    for car in config["cars"]:
        if car["id"] in installed_ids:
            raise ValueError(f"Car ID already exists: {car['id']}")
    # Circuit races (tools/races) are added with or without extra cars. They
    # read only the pristine archives, never the installed ones.
    race_files = {}
    if circuits:
        with zipfile.ZipFile(io.BytesIO(originals[ARCHIVES[1]])) as dvd:
            # Opponents drive original cars only (retail AI handles no others).
            race_files = circuits.race_entries(hd, dvd, sorted(original_stats.ORIGINAL_ALIASES.values()))
    counts["races"] = sum(name.endswith("Config") for name in race_files.get("Data_hd.zip", {}))
    for relative, baseline in originals.items():
        archive = zipfile.ZipFile(io.BytesIO(baseline))
        updates = {}
        for car in config["cars"]:
            donor, alias = car["donor"], car["alias"]
            for info in archive.infolist():
                parts = info.filename.split("/")
                base = parts[1] if len(parts) > 2 and parts[0].lower() == "cars" else ""
                if base.lower() in (donor.lower(), donor.lower() + "_lod1"):
                    target_base = alias + ("_lod1" if base.lower().endswith("_lod1") else "")
                    target = "/".join([parts[0], target_base, *parts[2:]])
                    if info.filename.lower().endswith(".omb"):
                        # Build each chosen paint from the donor's first material set.
                        if parts[-1].lower() != "materialset00.omb":
                            continue
                        names = PAINT_MATERIALS[donor.lower()][int(base.lower().endswith("_lod1"))]
                        for index, color in enumerate(car["colors"]):
                            name = "/".join([parts[0], target_base, f"materialSet{index:02d}.omb"])
                            updates[name] = (recolor_material(alias_paths(archive.read(info), donor, alias), names, color), info)
                    else:
                        updates[target] = (alias_paths(archive.read(info), donor, alias), info)
                elif re.fullmatch(r"SoundScripts/(Cars|RaceAi)/" + re.escape(donor) + r"/Vehicle\.mcs", info.filename, re.I):
                    target = "/".join([*parts[:2], alias, *parts[3:]])
                    updates[target] = (archive.read(info), info)
                elif re.fullmatch(r"Menu/Gfx/Vehicles/" + re.escape(donor) + r"(_Small)?\.cdds", info.filename, re.I):
                    suffix = "_Small" if "_small." in info.filename.lower() else ""
                    target = f"Menu/Gfx/Vehicles/{alias}{suffix}.cdds"
                    updates[target] = (archive.read(info), info)
                elif re.fullmatch(r"LoadingScreens/Default_" + re.escape(donor) + r"\.tga", info.filename, re.I):
                    target = f"LoadingScreens/Default_{alias}.tga"
                    updates[target] = (archive.read(info), info)
            if relative == ARCHIVES[0]:
                info = find_info(archive, f"Cars/Tweak/{donor}.txt")
                updates[f"Cars/Tweak/{alias}.txt"] = (tweak_variant(archive.read(info), car,
                                                                  bases.get(car["id"]), hud_styles.get(car["id"])), info)
        if relative == ARCHIVES[0]:
            info = find_info(archive, "Cars/Tweak/SortOrder")
            order = b"\r\n".join(str(car["id"]).encode() for car in ranking) + b"\r\n"
            updates[info.filename] = (order, info)
        # Prepared visuals win after donor cloning on every apply. Physics,
        # collision, sounds and the catalog continue to come from the donor.
        for destination, name, data in packages:
            if destination != Path(relative).name:
                continue
            old = next((key for key in updates if key.casefold() == name.casefold()), None)
            template = updates.pop(old)[1] if old else zipfile.ZipInfo(name)
            updates[name] = (data, template)
        # Traffic models are read from this archive, never from the loose
        # copies: give them the same uniform paint/window/chrome reflections
        # as the retail cars (tools/car-models/normalize_reflections.py).
        reflections = {}
        if relative == ARCHIVES[0]:
            reflections = traffic_reflections(baseline)
            for name, entry in reflections.items():
                if not any(key.casefold() == name.casefold() for key in updates):
                    updates[name] = entry
        existing = {i.filename.lower() for i in archive.infolist()}
        for name in updates:
            if (name.lower() in existing and name.lower() != "cars/tweak/sortorder" and
                    name not in reflections):
                raise ValueError(f"Alias would overwrite an installed asset: {name}")
        for name, data in race_files.get(Path(relative).name, {}).items():
            if name.lower() in existing or any(key.casefold() == name.casefold() for key in updates):
                raise ValueError(f"A circuit race would overwrite an existing asset: {name}")
            info = zipfile.ZipInfo(name, (2026, 10, 22, 0, 0, 0))
            if name.lower().endswith(".tga"):
                # Loading screens, deflated as all 655 retail ones are (0.9 MB -> 0.4 MB).
                info.compress_type = zipfile.ZIP_DEFLATED
            updates[name] = (data, info)
        if Path(relative).name == "Data_dvd.zip" and "loadingscreens/default.tga" in existing:
            # The official DLC cars brought no loading picture (LoadingScreens/Default_<car>.tga),
            # so a race with one, and the way back to the menu, showed a black loading screen
            # with only the LOADING animation. They get the game's generic one.
            generic = archive.read(find_info(archive, "LoadingScreens/Default.TGA"))
            for car_id in DLC_CAR_IDS:
                name = f"LoadingScreens/Default_car{car_id}.tga"
                if name.lower() in existing or any(key.casefold() == name.casefold() for key in updates):
                    continue
                info = zipfile.ZipInfo(name, (2026, 11, 20, 0, 0, 0))
                info.compress_type = zipfile.ZIP_DEFLATED
                updates[name] = (generic, info)
        result = append_zip(baseline, updates)
        with zipfile.ZipFile(io.BytesIO(result)) as check:
            if len(check.namelist()) != len(set(n.lower() for n in check.namelist())) or check.testzip():
                raise ValueError(f"Generated archive failed integrity check: {relative}")
        output[relative] = result
        counts["archive_entries"] += len(updates)
    hd.close()
    cars_dir = game_dir / "Data/Shared/Cars"
    for car in config["cars"]:
        for suffix in ("", "_lod1"):
            candidates = [p for p in cars_dir.iterdir() if p.is_dir() and p.name.lower() == (car["donor"] + suffix).lower()]
            if len(candidates) != 1:
                raise ValueError(f"Missing loose donor directory: {car['donor']}{suffix}")
            for source in candidates[0].iterdir():
                if source.is_file():
                    relative = f"Data/Shared/Cars/{car['alias']}{suffix}/{source.name}"
                    output[relative] = alias_paths(source.read_bytes(), car["donor"], car["alias"])
                    counts["loose_files"] += 1
    for destination, relative, data in packages:
        if destination == "loose":
            old = next((key for key in output if key.casefold() == relative.casefold()), None)
            if old is None:
                counts["loose_files"] += 1
            elif old != relative:
                output.pop(old)
            output[relative] = data
    output[SPEEDOMETER_FILE] = speedometer_settings(config)
    counts["loose_files"] += 1
    # An empty profile file deliberately clears a previous opt-in on reapply.
    # It participates in the same backup/ownership/rollback path as gauges.
    output[FACTORY_PHYSICS_FILE] = factory_specs.factory_physics_settings(config)
    counts["loose_files"] += 1
    if circuits and race_files.get("Data_hd.zip"):
        # The circuit names for the race list (src/mm3_circuit_races.c).
        output[CIRCUITS_FILE] = circuits.names_ini()
        counts["loose_files"] += 1
        # The downloadable races' own route pictures (src/mm3_dlc_races.c).
        if hasattr(circuits, "dlc_icons_ini"):
            output[DLC_ICONS_FILE] = circuits.dlc_icons_ini()
            counts["loose_files"] += 1
        # And the loading screens race_entries made for them (none without Pillow).
        if hasattr(circuits, "dlc_loading_ini"):
            output[DLC_LOADING_FILE] = circuits.dlc_loading_ini(race_files.get("Data_dvd.zip", {}))
            counts["loose_files"] += 1
    return output, counts


def replace_file(source, target, patience: float = 20.0) -> None:
    """os.replace that outlasts a virus scanner: Windows' own holds a freshly written archive for about 5 seconds."""
    end = time.monotonic() + patience
    while True:
        try:
            return os.replace(source, target)
        except PermissionError:
            if os.name != "nt" or time.monotonic() >= end:
                raise
            time.sleep(0.1)


def atomic_write(path: Path, data: bytes) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    fd, temporary = tempfile.mkstemp(prefix=".mm3-cars-", dir=path.parent)
    try:
        with os.fdopen(fd, "wb") as stream:
            stream.write(data)
        replace_file(temporary, path)
    finally:
        if os.path.exists(temporary):
            os.unlink(temporary)


def read_install(game_dir: Path) -> tuple[dict | None, dict[str, bytes]]:
    state_path = game_dir / STATE_DIR / "state.json"
    state = json.loads(state_path.read_text()) if state_path.exists() else None
    if state:
        for relative, expected in state["installed"].items():
            path = game_dir / relative
            if not path.is_file() or digest(path.read_bytes()) != expected:
                raise ValueError(f"Installed file changed outside this tool: {relative}; preserve that edit before reapplying or restoring")
        originals = {}
        for relative in ARCHIVES:
            backup = game_dir / STATE_DIR / Path(relative).name
            data = backup.read_bytes()
            if digest(data) != state["originals"][relative]:
                raise ValueError(f"Original archive backup failed integrity check: {backup}")
            originals[relative] = data
    else:
        originals = {relative: (game_dir / relative).read_bytes() for relative in ARCHIVES}
    return state, originals


def members(data: bytes) -> dict[str, tuple[str, int]]:
    """An archive's files by lower-case name: (name, CRC)."""
    with zipfile.ZipFile(io.BytesIO(data)) as archive:
        return {i.filename.lower(): (i.filename, i.CRC) for i in archive.infolist() if not i.is_dir()}


def set_aside(game_dir: Path, relative: str, data: bytes) -> str:
    """Keep a copy of a player's file outside the game's data; never over another one."""
    name = Path(relative)
    for number in range(1, 1000):
        target = f"{EDITS_DIR}/{name.stem}{'' if number == 1 else f'-{number}'}{name.suffix}"
        path = game_dir / target
        if not path.exists():
            atomic_write(path, data)
            return target
        if path.read_bytes() == data:
            return target
    raise ValueError(f"Too many copies in {EDITS_DIR}")


def read_changed_install(game_dir: Path) -> tuple[dict | None, dict[str, bytes], dict[str, bytes]]:
    """read_install for an installation whose files the player may have changed since.

    Returns the state, the original archives and the player's present copies of the files that hold (or may hold)
    changes: the ones that differ from what was installed, and the ones known to hold changes from before."""
    state_path = game_dir / STATE_DIR / "state.json"
    if not state_path.exists():
        return *read_install(game_dir), {}
    state = json.loads(state_path.read_text())
    present = {}
    for relative, expected in state["installed"].items():
        path = game_dir / relative
        if path.is_file():
            data = path.read_bytes()
            if digest(data) != expected or relative in state.get("edits", {}):
                present[relative] = data
    originals = {}
    for relative in ARCHIVES:
        backup = game_dir / STATE_DIR / Path(relative).name
        data = backup.read_bytes()
        if digest(data) != state["originals"][relative]:
            raise ValueError(f"Original archive backup failed integrity check: {backup}")
        originals[relative] = data
    return state, originals, present


def archive_edits(state: dict, relative: str, original: bytes, present: bytes, output: bytes) -> tuple[dict[str, bytes], dict[str, bytes]]:
    """The player's own files in an installed archive: the ones to keep, and the ones that cannot be told apart.

    A file is the player's when it is neither the game's own nor what this tool installed. Installations made before
    the tool recorded its files (state "members") only show that a file differs: it is the player's when this tool
    leaves it alone; otherwise it may just as well be an earlier version's, so the new one wins and a copy is kept."""
    stock, new, old = members(original), members(output), state.get("members", {}).get(relative)
    aliases = [str(car.get("alias", "")).lower() for car in state.get("config", {}).get("cars", [])]
    keep, unclear = {}, {}
    with zipfile.ZipFile(io.BytesIO(present)) as archive:
        for info in archive.infolist():
            name = info.filename.lower()
            if info.is_dir() or name == "cars/tweak/sortorder":
                continue
            stock_crc, new_crc = stock.get(name, (None, None))[1], new.get(name, (None, None))[1]
            if info.CRC in (stock_crc, new_crc):
                continue
            if old is not None:
                if old.get(name) != info.CRC:
                    keep[info.filename] = archive.read(info)
            elif new_crc != stock_crc:
                unclear[info.filename] = archive.read(info)
            elif stock_crc is not None or not any(alias and alias in name for alias in aliases):
                keep[info.filename] = archive.read(info)
    return keep, unclear


def overlay(output: bytes, edits: dict[str, bytes]) -> bytes:
    """The built archive with the player's files in place of (or next to) its own."""
    with zipfile.ZipFile(io.BytesIO(output)) as archive:
        present = {i.filename.lower(): i for i in archive.infolist()}
        deflated = {Path(i.filename).suffix.lower() for i in archive.infolist() if i.compress_type == zipfile.ZIP_DEFLATED}
    updates = {}
    for name, data in edits.items():
        template = present.get(name.lower())
        if template is None:
            template = zipfile.ZipInfo(name)
            if Path(name).suffix.lower() in deflated:
                template.compress_type = zipfile.ZIP_DEFLATED
        updates[template.filename] = (data, template)
    return append_zip(output, updates)


def keep_edits(game_dir: Path, state: dict | None, originals: dict[str, bytes], present: dict[str, bytes],
               output: dict[str, bytes], log=print) -> dict:
    """Carry the player's changed files over into `output`. Returns what apply_plan records with the installation."""
    record = {"members": {}, "edits": {}}
    for relative in ARCHIVES:
        stock = members(originals[relative])
        record["members"][relative] = {name: crc for name, (_, crc) in members(output[relative]).items()
                                       if stock.get(name, (None, None))[1] != crc}
    for relative in list(present):
        data = present.pop(relative)                # an archive is 300 MB: not longer than needed
        if relative in ARCHIVES:
            try:
                keep, unclear = archive_edits(state, relative, originals[relative], data, output[relative])
            except (zipfile.BadZipFile, zlib.error, EOFError, NotImplementedError, RuntimeError) as error:
                log(f"{relative} cannot be read ({error}); it is made again, yours is kept as {set_aside(game_dir, relative, data)}.")
                continue
            if keep:
                output[relative] = overlay(output[relative], keep)
                record["edits"][relative] = sorted(keep)
                log(f"Kept your changes in {Path(relative).name}: " + ", ".join(sorted(keep)[:8]) +
                    (f" and {len(keep) - 8} more" if len(keep) > 8 else ""))
            if unclear:
                bundle = io.BytesIO()
                with zipfile.ZipFile(bundle, "w", zipfile.ZIP_DEFLATED) as archive:
                    for name, content in sorted(unclear.items()):
                        archive.writestr(zipfile.ZipInfo(name), content, zipfile.ZIP_DEFLATED)
                log(f"{len(unclear)} files in {Path(relative).name} differ from the ones made now, by an earlier version or by you; "
                    f"the old ones are kept in {set_aside(game_dir, relative, bundle.getvalue())}.")
        elif relative in output and data != output[relative]:
            if relative.lower().startswith("data/shared/cars/"):
                output[relative] = data
                record["edits"][relative] = []
                log(f"Kept your changed {relative}")
            else:
                log(f"{relative} is made again; yours is kept as {set_aside(game_dir, relative, data)}.")
        elif relative not in output:
            log(f"{relative} is no longer used; yours is kept as {set_aside(game_dir, relative, data)}.")
    return record


def apply_plan(game_dir: Path, state: dict | None, originals: dict[str, bytes], output: dict[str, bytes], config: dict,
               record: dict | None = None) -> int:
    owned = set(state["installed"]) if state else set()
    for relative in output:
        if relative not in ARCHIVES and relative not in owned and (game_dir / relative).exists():
            raise ValueError(f"New asset path already exists: {relative}")
    if not state:
        for relative, data in originals.items():
            backup = game_dir / STATE_DIR / Path(relative).name
            if backup.exists() and digest(backup.read_bytes()) != digest(data):
                raise ValueError(f"An unrelated backup already exists: {backup}")
            atomic_write(backup, data)
    changed, rollback = 0, {}
    try:
        for relative, data in output.items():
            target = game_dir / relative
            previous = target.read_bytes() if target.exists() else None
            if previous is None or digest(previous) != digest(data):
                rollback[relative] = previous
                atomic_write(target, data)
                changed += 1
        for relative in owned - set(output):
            if relative not in ARCHIVES and (game_dir / relative).exists():
                rollback[relative] = (game_dir / relative).read_bytes()
                (game_dir / relative).unlink()
        next_state = {"version": 1, "originals": {k: digest(v) for k, v in originals.items()}, "installed": {k: digest(v) for k, v in output.items()}, "config": config, **(record or {})}
        state_relative = f"{STATE_DIR}/state.json"
        state_path = game_dir / state_relative
        rollback[state_relative] = state_path.read_bytes() if state_path.exists() else None
        atomic_write(state_path, (json.dumps(next_state, indent=2) + "\n").encode())
        return changed
    except (OSError, KeyboardInterrupt):
        for relative, previous in rollback.items():
            if previous is None:
                (game_dir / relative).unlink(missing_ok=True)
            else:
                atomic_write(game_dir / relative, previous)
        raise


def restore(game_dir: Path, state: dict | None, originals: dict[str, bytes]) -> None:
    if not state:
        raise ValueError("No car-mod installation exists")
    rollback = {}
    try:
        for relative, data in originals.items():
            rollback[relative] = (game_dir / relative).read_bytes() if (game_dir / relative).is_file() else data
            atomic_write(game_dir / relative, data)
        for relative in state["installed"]:
            if relative not in ARCHIVES and (game_dir / relative).is_file():
                rollback[relative] = (game_dir / relative).read_bytes()
                (game_dir / relative).unlink()
        state_relative = f"{STATE_DIR}/state.json"
        state_path = game_dir / state_relative
        rollback[state_relative] = state_path.read_bytes()
        state_path.unlink()
    except (OSError, KeyboardInterrupt):
        for relative, previous in rollback.items():
            atomic_write(game_dir / relative, previous)
        raise
    # Backups remain available after restoration; user profiles are never read.


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game-dir", type=Path, default=ROOT / "game_files")
    parser.add_argument("--config", type=Path, default=default_config_path(),
                        help="Manifest path (default: cars.local.json when present, otherwise cars.json)")
    actions = parser.add_mutually_exclusive_group()
    actions.add_argument("--apply", action="store_true")
    actions.add_argument("--restore", action="store_true")
    return parser.parse_args(argv)


def main() -> int:
    args = parse_args()
    try:
        game_dir = args.game_dir.resolve()
        state, originals, present = read_changed_install(game_dir)
        if args.restore:
            for relative, data in present.items():
                print(f"Your changed {relative} is kept as {set_aside(game_dir, relative, data)}")
            restore(game_dir, state, originals)
            print("Restored both original archives and removed installed variant assets. Backups retained.")
            return 0
        config = load_config(args.config)
        output, counts = build_plan(game_dir, originals, config, args.config.resolve().parent)
        for car in config["cars"]:
            body = "prepared custom model" if car.get("model_package", "").strip() else car["donor"] + " model"
            driving = f", driving values from {car['driving_base']}" if "driving_base" in car else ""
            hud = f", HUD style from {car['hud_style']}" if "hud_style" in car else ""
            print(f"{car['id']}: {car['display_name']} ({body}{driving}{hud}), ratings {car['ratings']}")
        with zipfile.ZipFile(io.BytesIO(originals[ARCHIVES[0]])) as archive:
            ranking = catalog_ranking(archive, config)
        print("Menu order: original cars first; extras slow-to-fast by TOPSPEED (0-9), then ID.")
        for place, car in enumerate(ranking, 1):
            print(f"{place:2}. {car['display_name'] if 'display_name' in car else car['alias']} "
                  f"[{car['id']}] speed {car['ratings']['TOPSPEED']}/9")
        print(f"Prepared {counts['archive_entries']} archive entries ({counts['races']} circuit races) "
              f"and {counts['loose_files']} loose assets.")
        if args.apply:
            record = keep_edits(game_dir, state, originals, present, output)
            changed = apply_plan(game_dir, state, originals, output, config, record)
            print(f"Installed; {changed} files changed. Restart the game to load the catalog.")
        else:
            print(f"Preview only. Use --apply to install, then edit {args.config} and --apply again to change stats.")
        return 0
    except (ValueError, OSError, KeyError, zipfile.BadZipFile, UnicodeError) as error:
        print(f"Car mods: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
