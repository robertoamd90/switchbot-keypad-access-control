#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Assemble or verify a private SKAC installer from sealed ESP-IDF build inputs."""
import argparse
import csv
from functools import reduce
import hashlib
import json
from operator import xor
import os
from pathlib import Path
import re
import struct
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
LAYOUT = "4m-dev-v2"
TARGETS = {
    # chip family, ESP image chip ID, bootloader offset, flash frequency, header code
    "esp32": ("ESP32", 0, 0x1000, "40m", 0),
    "esp32c3": ("ESP32-C3", 5, 0x0, "80m", 15),
}
# Additional targets belong only in the private qualification installer.
QUALIFICATION_TARGETS = {
    "esp32s3": ("ESP32-S3", 9, 0x0, "80m", 15),
    # ESP32-C6 uses the ROM-compatible 80 MHz header encoding from the pinned
    # ESP-IDF/esptool target definition (0x0, unlike S3's 0xf).
    "esp32c6": ("ESP32-C6", 13, 0x0, "80m", 0),
    "esp32c5": ("ESP32-C5", 23, 0x2000, "80m", 15),
}
BUILD_PROFILES = {**TARGETS, **QUALIFICATION_TARGETS}
PART_TABLE = "partition_table/partition-table.bin"
BOOTLOADER = "bootloader/bootloader.bin"
OTA_DATA = "ota_data_initial.bin"
APPLICATION = "skac.bin"
INPUT_FILES = {"flasher_args.json", BOOTLOADER, PART_TABLE, OTA_DATA, APPLICATION}
SITE_FILES = ("index.html", "styles.css", "app.js")
DOC_FILES = ("LICENSE", "LICENSE_POLICY.md", "THIRD_PARTY_NOTICES.md")


def require(ok, message):
    if not ok:
        raise ValueError(message)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def read_json(path, data=None):
    def unique_object(pairs):
        result = dict(pairs)
        require(len(result) == len(pairs), f"{path.name}: duplicate JSON key")
        return result

    if data is None:
        data = path.read_bytes()
    return json.loads(data, object_pairs_hook=unique_object)


def write_json(path, value):
    path.write_text(json.dumps(value, indent=2) + "\n", encoding="utf-8")


def git(root, *args):
    return subprocess.check_output(["git", "-C", str(root), *args], text=True).strip()


def clean_commit(root):
    commit = git(root, "rev-parse", "HEAD")
    require(not git(root, "status", "--porcelain", "--untracked-files=normal", "--ignore-submodules=none"),
            "Package from a clean Git checkout")
    return commit


def package_policy(root):
    pin = read_json(root / "config/toolchain.json")
    expected_targets = [*TARGETS, *QUALIFICATION_TARGETS]
    require(pin["profile"] == LAYOUT and pin["targets"] == expected_targets,
            "Unsupported candidate/qualification targets or flash profile")
    version = re.search(r'^set\(PROJECT_VER "([^"]+)"\)$',
                        (root / "CMakeLists.txt").read_text(encoding="utf-8"), re.MULTILINE)
    require(version and re.fullmatch(r"[0-9][A-Za-z0-9.\-]*\+" + LAYOUT, version[1]),
            "Invalid layout-tagged firmware version")
    return pin, version[1]


def partition_layout(root):
    # ESP-IDF v6.0.3 partition entries and MD5 marker for the reviewed layout.
    types = {"app": 0, "data": 1}
    subtypes = {"nvs": 2, "nvs_keys": 4, "ota": 0, "phy": 1, "ota_0": 16, "ota_1": 17}
    csv_path = root / "partitions" / f"{LAYOUT}.csv"
    rows = (line for line in csv_path.read_text(encoding="utf-8").splitlines()
            if line.strip() and not line.lstrip().startswith("#"))
    entries = bytearray()
    regions = {}
    for row in csv.reader(rows, skipinitialspace=True):
        name, kind, subtype, offset, size, flags = map(str.strip, row)
        require(flags in ("", "encrypted"), "Unsupported partition flag")
        start, length = int(offset, 0), int(size, 0)
        regions[name] = (start, length)
        entries.extend(struct.pack("<HBBII16sI", 0x50AA, types[kind], subtypes[subtype],
                                   start, length, name.encode("ascii"), int(flags == "encrypted")))
    digest = hashlib.md5(entries, usedforsecurity=False).digest()
    binary = bytes(entries) + b"\xeb\xeb" + b"\xff" * 14 + digest
    return regions, binary.ljust(0xC00, b"\xff")


def flash_map(target, regions):
    require(target in BUILD_PROFILES, f"Unsupported build target: {target}")
    return {
        BUILD_PROFILES[target][2]: BOOTLOADER,
        0x8000: PART_TABLE,
        regions["otadata"][0]: OTA_DATA,
        regions["ota_0"][0]: APPLICATION,
    }


def image_header(data, target, label):
    require(target in BUILD_PROFILES, f"Unsupported image target: {target}")
    _, chip_id, _, _, frequency_code = BUILD_PROFILES[target]
    require(len(data) >= 24 and data[0] == 0xE9 and data[2:4] == bytes((2, 0x20 | frequency_code))
            and int.from_bytes(data[12:14], "little") == chip_id and data[23] == 1,
            f"{target}: {label} image header does not match chip or DIO/4 MB profile")
    require(1 <= data[1] <= 16, f"{target}: invalid {label} segment count")
    cursor, checksum = 24, 0xEF
    for _ in range(data[1]):
        require(cursor + 8 <= len(data) - 32, f"{target}: incomplete {label} segment header")
        length = struct.unpack_from("<I", data, cursor + 4)[0]
        cursor += 8
        end = cursor + length
        require(end <= len(data) - 32, f"{target}: incomplete {label} segment")
        checksum = reduce(xor, data[cursor:end], checksum)
        cursor = end
    padded = (cursor + 16) & ~15
    require(padded + 32 == len(data) and data[padded - 1] == checksum and
            data[-32:] == hashlib.sha256(data[:-32]).digest(),
            f"{target}: {label} image checksum or digest mismatch")
    return struct.unpack_from("<I", data, 28)[0]


def validate_images(parts, target, version, sdk_version, elf, regions, partition_bytes):
    require(parts[PART_TABLE] == partition_bytes, f"{target}: partition table differs from {LAYOUT}")
    require(len(parts[PART_TABLE]) <= regions["nvs"][0] - 0x8000,
            f"{target}: partition table overlaps NVS")
    require(len(parts[BOOTLOADER]) <= 0x8000 - BUILD_PROFILES[target][2],
            f"{target}: bootloader overlaps the partition table")
    require(parts[OTA_DATA] == b"\xff" * regions["otadata"][1],
            f"{target}: invalid initial OTA data")
    require(len(parts[APPLICATION]) <= min(regions["ota_0"][1], regions["ota_1"][1]),
            f"{target}: application exceeds an OTA slot")
    image_header(parts[BOOTLOADER], target, "bootloader")
    app = parts[APPLICATION]
    first_segment = image_header(app, target, "application")
    require(first_segment >= 256 and app[32:36] == b"\x32\x54\xcd\xab",
            f"{target}: missing SKAC application descriptor")

    def field(start, size):
        return app[start:start + size].partition(b"\0")[0]

    require(field(80, 32) == b"skac" and field(48, 32) == version.encode() and
            field(144, 32) == sdk_version.encode() and app[176:208].hex() == elf,
            f"{target}: application descriptor does not match the candidate")


def file_inventory(root):
    files = set()
    for path in root.rglob("*"):
        require(not path.is_symlink() and (path.is_dir() or path.is_file()),
                f"Invalid bundle entry: {path.name}")
        if path.is_file():
            files.add(path.relative_to(root).as_posix())
    return files


def read_target(input_dir, root, target, commit, version, pin, regions, partition_bytes):
    require(not input_dir.is_symlink() and input_dir.is_dir(), f"{target}: missing candidate build")
    require(file_inventory(input_dir) == INPUT_FILES | {"build.json"},
            f"{target}: incomplete or unexpected candidate inputs")
    record = read_json(input_dir / "build.json")
    expected = {"schema": 1, "source_commit": commit, "target": target, "version": version,
                "layout": LAYOUT, "sdk_commit": pin["commit"], "sdk_version": pin["version"],
                "dependency_lock_sha256": sha((root / "config/locks" / f"{target}.lock").read_bytes())}
    for key, value in expected.items():
        require(record.get(key) == value, f"{target}: candidate {key} mismatch")
    require(set(record["files"]) == INPUT_FILES, f"{target}: incomplete build seal")
    parts = {name: (input_dir / name).read_bytes() for name in sorted(INPUT_FILES)}
    for name, data in parts.items():
        require(sha(data) == record["files"][name], f"{target}: {name} checksum mismatch")

    # Read the sealed flasher configuration and reject an unexpected or overlapping map.
    flasher = read_json(input_dir / "flasher_args.json", parts["flasher_args.json"])
    expected_offsets = {hex(offset): name for offset, name in flash_map(target, regions).items()}
    require(flasher["flash_files"] == expected_offsets and flasher["extra_esptool_args"]["chip"] == target
            and flasher["flash_settings"] == {"flash_mode": "dio", "flash_size": "4MB",
                                              "flash_freq": BUILD_PROFILES[target][3]},
            f"{target}: unexpected flasher chip, settings or offsets")
    validate_images(parts, target, version, pin["version"], record["app_elf_sha256"],
                    regions, partition_bytes)
    return record, parts


def verify_qualification_build(target, input_dir, root=ROOT, commit=None):
    """Verify one sealed non-release target without adding it to a candidate."""
    require(target in QUALIFICATION_TARGETS,
            f"{target}: target is not enabled for qualification-only verification")
    pin, version = package_policy(root)
    regions, partition_bytes = partition_layout(root)
    source_commit = commit or clean_commit(root)
    record, parts = read_target(input_dir, root, target, source_commit, version, pin,
                                regions, partition_bytes)
    return {
        "target": target,
        "source_commit": source_commit,
        "version": version,
        "layout": LAYOUT,
        "application_bytes": len(parts[APPLICATION]),
        "ota_slot_bytes": min(regions["ota_0"][1], regions["ota_1"][1]),
        "bootloader_bytes": len(parts[BOOTLOADER]),
        "app_elf_sha256": record["app_elf_sha256"],
    }


def part_path(target, name):
    return f"firmware/{target}/{Path(name).name}"


def ota_path(target, version, commit):
    return f"ota/skac-{target}-{version}-{commit[:12]}-ota.bin"


def manifest_for(version, regions, *, qualification=False):
    profiles = BUILD_PROFILES if qualification else TARGETS
    return {
        "name": "SwitchBot Keypad Access Control" + (" — Qualification" if qualification else ""),
        "version": version,
        "new_install_prompt_erase": True,
        "new_install_improv_wait_time": 0,
        "builds": [
            {"chipFamily": info[0], "improv": False,
             "parts": [{"path": part_path(target, name), "offset": offset}
                       for offset, name in sorted(flash_map(target, regions).items())]}
            for target, info in profiles.items()
        ],
    }


def verify_bundle(bundle, root=ROOT, commit=None, *, qualification=False):
    profiles = BUILD_PROFILES if qualification else TARGETS
    require(bundle.is_dir() and not bundle.is_symlink(), "Candidate bundle directory is missing")
    inventory = file_inventory(bundle)
    checksums = read_json(bundle / "sha256.json")
    require(set(checksums) == inventory - {"sha256.json"}, "Candidate checksum inventory mismatch")
    for path in sorted(checksums):
        require(sha((bundle / path).read_bytes()) == checksums[path], f"{path}: bundle checksum mismatch")

    pin, expected_version = package_policy(root)
    regions, partition_bytes = partition_layout(root)
    metadata = read_json(bundle / "build-metadata.json")
    version, source_commit = metadata["version"], metadata["source_commit"]
    require(metadata["schema"] == 1 and metadata["layout"] == LAYOUT
            and metadata["sdk_commit"] == pin["commit"] and metadata["sdk_version"] == pin["version"]
            and re.fullmatch(r"[0-9a-f]{40}", source_commit) and version == expected_version
            and set(metadata["targets"]) == set(profiles)
            and metadata.get("qualification_only", []) ==
            (list(QUALIFICATION_TARGETS) if qualification else []), "Invalid build metadata")
    require(source_commit == (commit or git(root, "rev-parse", "HEAD")),
            "Candidate source commit differs from the verification checkout")
    require(read_json(bundle / "manifest.json") == manifest_for(version, regions, qualification=qualification),
            "Installer manifest paths, targets or offsets do not match the candidate layout")
    expected = set(SITE_FILES + DOC_FILES + ("manifest.json", "sha256.json", "build-metadata.json", "RELEASE_NOTES.md"))
    for target, target_metadata in metadata["targets"].items():
        paths = {name: part_path(target, name) for name in (BOOTLOADER, PART_TABLE, OTA_DATA, APPLICATION)}
        ota = ota_path(target, version, source_commit)
        expected.update((*paths.values(), ota))
        require(target_metadata["ota_image"] == ota and target_metadata["flash_frequency"] == profiles[target][3]
                and target_metadata["dependency_lock_sha256"] ==
                sha((root / "config/locks" / f"{target}.lock").read_bytes()),
                f"{target}: invalid target metadata")
        parts = {name: (bundle / path).read_bytes() for name, path in paths.items()}
        validate_images(parts, target, version, pin["version"], target_metadata["app_elf_sha256"],
                        regions, partition_bytes)
        require((bundle / ota).read_bytes() == parts[APPLICATION], f"{target}: OTA differs from installer application")
    require(inventory == expected, "Candidate contains missing or unexpected files")
    return metadata


def assemble(root, inputs, output, *, qualification=False):
    profiles = BUILD_PROFILES if qualification else TARGETS
    commit = clean_commit(root)
    pin, version = package_policy(root)
    regions, partition_bytes = partition_layout(root)
    output.parent.mkdir(parents=True, exist_ok=True)
    require(not output.is_symlink() and (not output.exists() or output.is_dir()),
            "Installer output must be a directory")
    with tempfile.TemporaryDirectory(prefix=".installer-", dir=output.parent) as temp:
        bundle = Path(temp) / "bundle"
        bundle.mkdir()

        def write(path, data):
            destination = bundle / path
            destination.parent.mkdir(parents=True, exist_ok=True)
            destination.write_bytes(data)

        metadata = {"schema": 1, "source_commit": commit, "version": version, "layout": LAYOUT,
                    "sdk_commit": pin["commit"], "sdk_version": pin["version"], "targets": {}}
        if qualification:
            metadata["qualification_only"] = list(QUALIFICATION_TARGETS)
        for target, profile in profiles.items():
            record, parts = read_target(inputs / target, root, target, commit, version, pin, regions, partition_bytes)
            for name in flash_map(target, regions).values():
                write(part_path(target, name), parts[name])
            ota = ota_path(target, version, commit)
            write(ota, parts[APPLICATION])
            metadata["targets"][target] = {
                "ota_image": ota, "app_elf_sha256": record["app_elf_sha256"],
                "dependency_lock_sha256": record["dependency_lock_sha256"], "flash_frequency": profile[3],
            }
        for name in SITE_FILES:
            write(name, (root / "site" / name).read_bytes())
        for name in DOC_FILES:
            write(name, (root / name).read_bytes())
        write_json(bundle / "manifest.json", manifest_for(version, regions, qualification=qualification))
        write_json(bundle / "build-metadata.json", metadata)
        if qualification:
            scope = [
                "This installer includes ESP32, ESP32-C3, ESP32-S3, ESP32-C6 and ESP32-C5.",
                "ESP32-S3, ESP32-C6 and ESP32-C5 are build-qualified. Physical acceptance is pending.",
                "Use a spare bench device with at least 4 MB flash.",
            ]
        else:
            scope = ["Use the installer for a fresh ESP32 or ESP32-C3 setup on a spare device with at least 4 MB flash."]
        lines = [
            "# SKAC private qualification installer" if qualification else "# SKAC private beta candidate",
            "",
            f"Firmware `{version}` from source commit `{commit}`.",
            f"ESP-IDF `{pin['version']}` at `{pin['commit']}`. Flash layout `{LAYOUT}`.",
            "",
            *scope,
            "For an existing compatible controller, select its application-only file from `ota/`.",
            "The bundle includes the manual MQTT Test fix and the recent RAM and service stability corrections.",
            "GPIO and board templates are configured on the controller.",
            "",
            "Check `sha256.json` before using the images. See `build-metadata.json` for the expected running ELF digests.",
            "Fresh USB flash, isolated outputs and complete keypad/outage coverage remain beta acceptance work.",
            "Use a trusted local network for HTTP administration. OTA verifies integrity and compatibility.",
            "This bundle is for private acceptance on authorized bench hardware.",
            "",
        ]
        write("RELEASE_NOTES.md", "\n".join(lines).encode())
        write_json(bundle / "sha256.json", {p: sha((bundle / p).read_bytes()) for p in sorted(file_inventory(bundle))})
        verify_bundle(bundle, root, commit, qualification=qualification)
        require(clean_commit(root) == commit, "Source revision changed during packaging")
        # Replace the entire output tree, restoring the old complete bundle if promotion fails.
        previous = Path(temp) / "previous"
        if output.exists():
            output.rename(previous)
        try:
            bundle.rename(output)
        except OSError:
            if previous.exists():
                previous.rename(output)
            raise
    return metadata


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--verify", type=Path, metavar="BUNDLE", help="verify an extracted installer")
    mode.add_argument("--verify-build", nargs=2, metavar=("TARGET", "SEALED_BUILD"),
                      help="verify one qualification-only sealed target build")
    parser.add_argument("--qualification", action="store_true", help="assemble or verify the five-target installer")
    args = parser.parse_args()
    if args.qualification and args.verify_build:
        parser.error("--qualification applies to installer bundles")
    description = "qualification installer" if args.qualification else "candidate"
    try:
        if args.verify_build:
            target, path = args.verify_build
            report = verify_qualification_build(target, Path(path))
            print(json.dumps(report, indent=2, sort_keys=True))
        elif args.verify:
            metadata = verify_bundle(args.verify, qualification=args.qualification)
            print(f"Verified private {description} {metadata['source_commit']} at {args.verify}")
        else:
            input_dir = "build/qualification-inputs" if args.qualification else "build/candidate-inputs"
            output_dir = "build/installer-qualification" if args.qualification else "build/installer"
            inputs = Path(os.environ.get("SKAC_CANDIDATE_DIR", ROOT / input_dir))
            output = ROOT / output_dir
            metadata = assemble(ROOT, inputs, output, qualification=args.qualification)
            print(f"Private {description} {metadata['source_commit']} generated at {output}")
            print(f"Serve locally: python3 -m http.server 8080 --bind 127.0.0.1 --directory {output_dir}")
    except (OSError, ValueError, KeyError, TypeError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"Candidate rejected: {error}\n")


if __name__ == "__main__":
    main()
