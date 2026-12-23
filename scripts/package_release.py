#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Create deterministic source and optional ESP32-C3 release artifacts."""

from __future__ import annotations

import argparse
import hashlib
import re
import shutil
import zipfile
from pathlib import Path
from typing import Iterable

ROOT = Path(__file__).resolve().parents[1]
SOURCE_PATHS = (
    ".github",
    "docs",
    "examples",
    "pio",
    "scripts",
    "src",
    "test",
    "tools",
    ".gitattributes",
    ".gitignore",
    "CHANGELOG.md",
    "CMakeLists.txt",
    "CONTRIBUTING.md",
    "LICENSE",
    "README.md",
    "library.json",
    "library.properties",
    "platformio.ini",
)
VERSION_PATTERN = re.compile(r"^[0-9]+\.[0-9]+\.[0-9]+(?:-[0-9A-Za-z.-]+)?$")
IGNORED_SOURCE_NAMES = {".DS_Store"}


def files(paths: Iterable[str]) -> list[Path]:
    result: list[Path] = []
    for relative in paths:
        path = ROOT / relative
        if not path.exists():
            raise FileNotFoundError(f"required release path is missing: {relative}")
        if path.is_file():
            result.append(path)
        else:
            result.extend(
                child
                for child in sorted(path.rglob("*"))
                if child.is_file()
                and "__pycache__" not in child.parts
                and child.name not in IGNORED_SOURCE_NAMES
            )
    return sorted(set(result), key=lambda value: value.as_posix())


def write_zip(output: Path, version: str) -> None:
    prefix = f"OpenForceGaugeBLE-{version}/"
    with zipfile.ZipFile(output, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
        for path in files(SOURCE_PATHS):
            info = zipfile.ZipInfo(prefix + path.relative_to(ROOT).as_posix())
            info.date_time = (2026, 12, 10, 0, 0, 0)
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = (0o755 if path.suffix == ".py" else 0o644) << 16
            archive.writestr(info, path.read_bytes())


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--version", required=True)
    parser.add_argument("--include-firmware", action="store_true")
    args = parser.parse_args()
    if not VERSION_PATTERN.fullmatch(args.version):
        parser.error("version must resemble 0.1.0 or 0.1.0-alpha.1")

    output_dir = ROOT / "dist"
    output_dir.mkdir(exist_ok=True)
    artifacts = []
    source_zip = output_dir / f"OpenForceGaugeBLE-{args.version}.zip"
    write_zip(source_zip, args.version)
    artifacts.append(source_zip)

    if args.include_firmware:
        for environment in (
            "esp32c3_simulated",
            "esp32c3_hx711",
            "esp32c3_hx711_standalone",
        ):
            source = ROOT / ".pio" / "build" / environment / "firmware.bin"
            if not source.is_file():
                raise FileNotFoundError(f"build first; missing {source.relative_to(ROOT)}")
            destination = output_dir / f"{environment}-{args.version}.bin"
            shutil.copyfile(source, destination)
            artifacts.append(destination)

    checksums = output_dir / "SHA256SUMS"
    checksums.write_text(
        "".join(f"{sha256(path)}  {path.name}\n" for path in artifacts),
        encoding="utf-8",
    )
    for artifact in artifacts:
        print(f"{artifact.relative_to(ROOT)}  sha256={sha256(artifact)}")
    print(checksums.relative_to(ROOT))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
