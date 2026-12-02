# SPDX-License-Identifier: GPL-3.0-only
from functools import reduce
import importlib.util
from operator import xor
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import unittest
from unittest.mock import patch


ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location("package_installer", ROOT / "scripts/package-installer.py")
pkg = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(pkg)
COMMIT = "a" * 40
ELF = "c" * 64


def image(target, body):
    _, chip, _, _, frequency = pkg.BUILD_PROFILES[target]
    header = bytearray(24)
    header[:4] = bytes((0xE9, 1, 2, 0x20 | frequency))
    struct.pack_into("<H", header, 12, chip)
    header[23] = 1
    data = bytes(header) + struct.pack("<II", 0x3F400020, len(body)) + body
    data += b"\0" * ((-len(data) - 1) % 16) + bytes((reduce(xor, body, 0xEF),))
    return data + bytes.fromhex(pkg.sha(data))


class CandidateTest(unittest.TestCase):
    def setUp(self):
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        self.inputs = Path(work.name) / "inputs"
        self.output = Path(work.name) / "installer"
        self.pin, self.version = pkg.package_policy(ROOT)
        self.regions, self.partition = pkg.partition_layout(ROOT)
        mocked_commit = patch.object(pkg, "clean_commit", return_value=COMMIT)
        mocked_commit.start()
        self.addCleanup(mocked_commit.stop)
        self.write_fixtures()

    def write_fixtures(self):
        for target in pkg.TARGETS:
            folder = self.inputs / target
            shutil.rmtree(folder, ignore_errors=True)
            body = bytearray(256)
            body[:4] = b"\x32\x54\xcd\xab"
            for offset, field in ((16, self.version), (48, "skac"), (112, self.pin["version"])):
                body[offset:offset + len(field)] = field.encode()
            body[144:176] = bytes.fromhex(ELF)
            parts = {pkg.APPLICATION: image(target, body), pkg.BOOTLOADER: image(target, b"boot"),
                     pkg.PART_TABLE: self.partition, pkg.OTA_DATA: b"\xff" * self.regions["otadata"][1]}
            for name, data in parts.items():
                path = folder / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(data)
            pkg.write_json(folder / "flasher_args.json", {
                "flash_files": {hex(offset): name for offset, name in pkg.flash_map(target, self.regions).items()},
                "extra_esptool_args": {"chip": target},
                "flash_settings": {"flash_mode": "dio", "flash_size": "4MB",
                                   "flash_freq": pkg.TARGETS[target][3]},
            })
            pkg.write_json(folder / "build.json", {
                "schema": 1, "source_commit": COMMIT, "target": target, "version": self.version,
                "layout": pkg.LAYOUT, "sdk_commit": self.pin["commit"], "sdk_version": self.pin["version"],
                "app_elf_sha256": ELF,
                "dependency_lock_sha256": pkg.sha((ROOT / "config/locks" / f"{target}.lock").read_bytes()),
                "files": {name: pkg.sha((folder / name).read_bytes()) for name in pkg.INPUT_FILES},
            })

    def assemble(self):
        return pkg.assemble(ROOT, self.inputs, self.output)

    def update_json(self, path, key, value):
        data = pkg.read_json(path)
        data[key] = value
        pkg.write_json(path, data)

    def reseal(self, folder, name):
        record = pkg.read_json(folder / "build.json")
        record["files"][name] = pkg.sha((folder / name).read_bytes())
        pkg.write_json(folder / "build.json", record)

    def test_build_both_targets_and_replace_old_files(self):
        self.output.mkdir()
        (self.output / "obsolete.bin").touch()
        metadata = self.assemble()
        self.assertEqual(metadata, pkg.verify_bundle(self.output, commit=COMMIT))
        self.assertFalse((self.output / "obsolete.bin").exists())
        manifest = pkg.read_json(self.output / "manifest.json")
        self.assertEqual(len(manifest["builds"]), len(pkg.TARGETS))
        self.assertEqual({build["chipFamily"] for build in manifest["builds"]},
                         {pkg.TARGETS[target][0] for target in pkg.TARGETS})
        for build, target in zip(manifest["builds"], pkg.TARGETS):
            self.assertEqual(build["chipFamily"], pkg.TARGETS[target][0])
            self.assertEqual({part["offset"] for part in build["parts"]}, set(pkg.flash_map(target, self.regions)))
            for part in build["parts"]:
                self.assertTrue((self.output / part["path"]).is_file())
            self.assertEqual((self.output / metadata["targets"][target]["ota_image"]).read_bytes(),
                             (self.inputs / target / pkg.APPLICATION).read_bytes())

    def write_qualification_fixture(self, target):
        folder = self.inputs / target
        body = bytearray(256)
        body[:4] = b"\x32\x54\xcd\xab"
        for offset, field in ((16, self.version), (48, "skac"), (112, self.pin["version"])):
            body[offset:offset + len(field)] = field.encode()
        body[144:176] = bytes.fromhex(ELF)
        parts = {pkg.APPLICATION: image(target, body), pkg.BOOTLOADER: image(target, b"boot"),
                 pkg.PART_TABLE: self.partition,
                 pkg.OTA_DATA: b"\xff" * self.regions["otadata"][1]}
        for name, data in parts.items():
            path = folder / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
        pkg.write_json(folder / "flasher_args.json", {
            "flash_files": {hex(offset): name for offset, name in pkg.flash_map(target, self.regions).items()},
            "extra_esptool_args": {"chip": target},
            "flash_settings": {"flash_mode": "dio", "flash_size": "4MB",
                               "flash_freq": pkg.BUILD_PROFILES[target][3]},
        })
        pkg.write_json(folder / "build.json", {
            "schema": 1, "source_commit": COMMIT, "target": target, "version": self.version,
            "layout": pkg.LAYOUT, "sdk_commit": self.pin["commit"], "sdk_version": self.pin["version"],
            "app_elf_sha256": ELF,
            "dependency_lock_sha256": pkg.sha((ROOT / "config/locks" / f"{target}.lock").read_bytes()),
            "files": {name: pkg.sha((folder / name).read_bytes()) for name in pkg.INPUT_FILES},
        })

    def test_qualification_targets_verify_without_entering_candidate(self):
        for target in pkg.QUALIFICATION_TARGETS:
            with self.subTest(target=target):
                self.write_qualification_fixture(target)
                report = pkg.verify_qualification_build(target, self.inputs / target, commit=COMMIT)
                self.assertEqual(report["target"], target)
                self.assertEqual(report["application_bytes"],
                                 len((self.inputs / target / pkg.APPLICATION).read_bytes()))
                self.assertEqual(report["ota_slot_bytes"], self.regions["ota_0"][1])
                if target == "esp32c5":
                    flasher = pkg.read_json(self.inputs / target / "flasher_args.json")
                    self.assertEqual(flasher["flash_files"]["0x2000"], pkg.BOOTLOADER)
                self.assertNotIn(target, pkg.TARGETS)
                release_families = {
                    build["chipFamily"] for build in pkg.manifest_for(self.version, self.regions)["builds"]
                }
                self.assertEqual(release_families,
                                 {pkg.TARGETS[name][0] for name in pkg.TARGETS})
        self.assertEqual(set(self.assemble()["targets"]), {"esp32", "esp32c3"})

    def test_qualification_targets_reject_wrong_image_target_and_offsets(self):
        for target in pkg.QUALIFICATION_TARGETS:
            with self.subTest(target=target):
                self.write_qualification_fixture(target)
                folder = self.inputs / target
                (folder / pkg.APPLICATION).write_bytes(image("esp32c3", bytes(256)))
                self.reseal(folder, pkg.APPLICATION)
                with self.assertRaisesRegex(ValueError, "image header"):
                    pkg.verify_qualification_build(target, folder, commit=COMMIT)
                self.write_qualification_fixture(target)
                wrong_boot_offset = "0x0" if target == "esp32c5" else "0x1000"
                self.update_json(folder / "flasher_args.json", "flash_files", {
                    wrong_boot_offset: pkg.BOOTLOADER, "0x8000": pkg.PART_TABLE,
                    "0x30000": pkg.OTA_DATA, "0x40000": pkg.APPLICATION,
                })
                self.reseal(folder, "flasher_args.json")
                with self.assertRaisesRegex(ValueError, "offsets"):
                    pkg.verify_qualification_build(target, folder, commit=COMMIT)

    def test_c6_rejects_s3_flash_frequency_encoding(self):
        target = "esp32c6"
        self.write_qualification_fixture(target)
        folder = self.inputs / target
        path = folder / pkg.APPLICATION
        app = bytearray(path.read_bytes())
        app[3] = (app[3] & 0xF0) | 0x0F
        app[-32:] = bytes.fromhex(pkg.sha(app[:-32]))
        path.write_bytes(app)
        self.reseal(folder, pkg.APPLICATION)
        with self.assertRaisesRegex(ValueError, "image header"):
            pkg.verify_qualification_build(target, folder, commit=COMMIT)

    def test_reject_stale_mixed_revision_or_unpinned_build(self):
        for key in ("source_commit", "target", "layout", "version", "sdk_commit", "dependency_lock_sha256"):
            with self.subTest(key=key):
                self.write_fixtures()
                self.update_json(self.inputs / "esp32c3/build.json", key, "wrong")
                with self.assertRaisesRegex(ValueError, key):
                    self.assemble()
                self.assertFalse(self.output.exists())

    def test_reject_extra_missing_or_corrupted_inputs(self):
        folder = self.inputs / "esp32"
        for change in (lambda: (folder / "stale.bin").touch(),
                       lambda: (folder / pkg.OTA_DATA).unlink(),
                       lambda: (folder / pkg.APPLICATION).write_bytes(b"corrupted")):
            self.write_fixtures()
            change()
            with self.assertRaises(ValueError):
                self.assemble()

    def test_reject_invalid_images_even_with_fresh_seals(self):
        folder = self.inputs / "esp32"
        for name, payload, reason in (
            (pkg.APPLICATION, image("esp32c3", bytes(256)), "image header"),
            (pkg.APPLICATION, image("esp32", bytes(256)), "application descriptor"),
            (pkg.APPLICATION, image("esp32", bytes(self.regions["ota_0"][1])), "exceeds an OTA slot"),
            (pkg.BOOTLOADER, (folder / pkg.BOOTLOADER).read_bytes()[:-1] + b"\x00", "checksum or digest"),
            (pkg.PART_TABLE, bytes(len(self.partition)), "partition table differs"),
        ):
            with self.subTest(reason=reason):
                self.write_fixtures()
                (folder / name).write_bytes(payload)
                self.reseal(folder, name)
                with self.assertRaisesRegex(ValueError, reason):
                    self.assemble()

    def test_reject_wrong_flash_map(self):
        folder = self.inputs / "esp32"
        self.update_json(folder / "flasher_args.json", "flash_files", {"0x1000": pkg.APPLICATION})
        self.reseal(folder, "flasher_args.json")
        with self.assertRaisesRegex(ValueError, "offsets"):
            self.assemble()

    def test_verify_rejects_bad_manifest_and_mismatched_ota(self):
        metadata = self.assemble()
        manifest_path = self.output / "manifest.json"
        manifest = pkg.read_json(manifest_path)
        manifest["builds"][0]["parts"][0]["offset"] += 1
        pkg.write_json(manifest_path, manifest)
        self.update_json(self.output / "sha256.json", "manifest.json", pkg.sha(manifest_path.read_bytes()))
        with self.assertRaisesRegex(ValueError, "manifest paths"):
            pkg.verify_bundle(self.output, commit=COMMIT)
        self.assemble()
        ota = metadata["targets"]["esp32"]["ota_image"]
        (self.output / ota).write_bytes((self.inputs / "esp32c3" / pkg.APPLICATION).read_bytes())
        self.update_json(self.output / "sha256.json", ota, pkg.sha((self.output / ota).read_bytes()))
        with self.assertRaisesRegex(ValueError, "OTA differs"):
            pkg.verify_bundle(self.output, commit=COMMIT)

    def test_failed_assembly_preserves_previous_candidate(self):
        metadata = self.assemble()
        (self.inputs / "esp32" / pkg.APPLICATION).unlink()
        with self.assertRaises(ValueError):
            self.assemble()
        self.assertEqual(metadata, pkg.verify_bundle(self.output, commit=COMMIT))

    def test_verify_rejects_bundle_from_different_checkout(self):
        self.assemble()
        with self.assertRaisesRegex(ValueError, "source commit differs"):
            pkg.verify_bundle(self.output, commit="b" * 40)


class RevisionTest(unittest.TestCase):
    def test_dirty_source_is_rejected(self):
        with tempfile.TemporaryDirectory() as work:
            root = Path(work)
            args = ["git", "-C", work]
            subprocess.run([*args, "init", "-q"], check=True)
            subprocess.run([*args, "-c", "user.name=Fixture", "-c", "user.email=fixture@example.invalid",
                            "-c", "commit.gpgsign=false", "commit", "-qm", "Fixture", "--allow-empty"], check=True)
            self.assertRegex(pkg.clean_commit(root), "^[0-9a-f]{40}$")
            (root / "untracked").touch()
            with self.assertRaisesRegex(ValueError, "clean Git checkout"):
                pkg.clean_commit(root)


if __name__ == "__main__":
    unittest.main()
