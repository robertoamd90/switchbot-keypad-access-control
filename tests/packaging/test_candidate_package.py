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

    def write_fixtures(self, targets=None):
        for target in pkg.TARGETS if targets is None else targets:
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
                                   "flash_freq": pkg.BUILD_PROFILES[target][3]},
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

    def test_build_each_installer_profile_and_replace_old_files(self):
        self.write_fixtures(pkg.BUILD_PROFILES)
        for qualification, profiles in ((False, pkg.TARGETS), (True, pkg.BUILD_PROFILES)):
            with self.subTest(qualification=qualification):
                self.output.mkdir(exist_ok=True)
                (self.output / "obsolete.bin").touch()
                metadata = pkg.assemble(ROOT, self.inputs, self.output, qualification=qualification)
                self.assertEqual(metadata, pkg.verify_bundle(self.output, commit=COMMIT,
                                                             qualification=qualification))
                self.assertFalse((self.output / "obsolete.bin").exists())
                self.assertEqual(list(metadata["targets"]), list(profiles))
                manifest = pkg.read_json(self.output / "manifest.json")
                self.assertEqual(len(manifest["builds"]), 5 if qualification else 2)
                self.assertEqual([build["chipFamily"] for build in manifest["builds"]],
                                 [profile[0] for profile in profiles.values()])
                for build, target in zip(manifest["builds"], profiles):
                    full_image = pkg.full_path(target, self.version, COMMIT)
                    self.assertEqual(build["parts"], [{"path": full_image, "offset": 0}])
                    full = (self.output / full_image).read_bytes()
                    for offset, name in pkg.flash_map(target, self.regions).items():
                        data = (self.inputs / target / name).read_bytes()
                        self.assertEqual(full[offset:offset + len(data)], data)
                    self.assertEqual(full[0x9000:0x30000], b"\xff" * 0x27000)
                    self.assertEqual((self.output / metadata["targets"][target]["ota_image"]).read_bytes(),
                                     (self.inputs / target / pkg.APPLICATION).read_bytes())
                self.assertEqual(manifest["name"], "SwitchBot Keypad Access Control")
                if qualification:
                    self.assertEqual(metadata["qualification_only"], list(pkg.QUALIFICATION_TARGETS))
                    notes = (self.output / "RELEASE_NOTES.md").read_text(encoding="utf-8")
                    self.assertIn("ESP32-S3, ESP32-C6 and ESP32-C5 are build-qualified", notes)
                    self.assertIn("Physical acceptance is pending", notes)
                else:
                    self.assertNotIn("qualification_only", metadata)

    def write_qualification_fixture(self, target):
        self.write_fixtures((target,))

    def assemble_qualification(self):
        return pkg.assemble(ROOT, self.inputs, self.output, qualification=True)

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
                    self.assertEqual(pkg.flash_map(target, self.regions)[0x2000], pkg.BOOTLOADER)
                self.assertNotIn(target, pkg.TARGETS)
                release_families = {
                    build["chipFamily"] for build in pkg.manifest_for(self.version, COMMIT)["builds"]
                }
                self.assertEqual(release_families,
                                 {pkg.TARGETS[name][0] for name in pkg.TARGETS})
        self.assertEqual(set(self.assemble()["targets"]), {"esp32", "esp32c3"})

    def test_candidate_profiles_reject_each_others_bundles(self):
        self.write_fixtures((*pkg.TARGETS, *pkg.QUALIFICATION_TARGETS))
        self.assemble()
        with self.assertRaises(ValueError):
            pkg.verify_bundle(self.output, commit=COMMIT, qualification=True)
        self.assemble_qualification()
        with self.assertRaises(ValueError):
            pkg.verify_bundle(self.output, commit=COMMIT)

    def test_qualification_assembly_requires_sealed_extra_inputs(self):
        all_targets = (*pkg.TARGETS, *pkg.QUALIFICATION_TARGETS)
        for target, corruption in (
            ("esp32s3", lambda folder: (folder / "build.json").unlink()),
            ("esp32c5", lambda folder: (folder / "build.json").write_text("{malformed", encoding="utf-8")),
        ):
            with self.subTest(target=target):
                self.write_fixtures(all_targets)
                corruption(self.inputs / target)
                with self.assertRaises(ValueError):
                    self.assemble_qualification()
                self.assertFalse(self.output.exists())

    def test_qualification_verifier_rejects_metadata_and_ota_corruption(self):
        all_targets = (*pkg.TARGETS, *pkg.QUALIFICATION_TARGETS)
        self.write_fixtures(all_targets)
        metadata = self.assemble_qualification()

        metadata_path = self.output / "build-metadata.json"
        qualified = pkg.read_json(metadata_path)
        qualified["qualification_only"] = ["esp32c5", "esp32c6", "esp32s3"]
        pkg.write_json(metadata_path, qualified)
        self.update_json(self.output / "sha256.json", "build-metadata.json",
                         pkg.sha(metadata_path.read_bytes()))
        with self.assertRaises(ValueError):
            pkg.verify_bundle(self.output, commit=COMMIT, qualification=True)

        self.assemble_qualification()
        ota = metadata["targets"]["esp32c5"]["ota_image"]
        (self.output / ota).write_bytes((self.inputs / "esp32c6" / pkg.APPLICATION).read_bytes())
        self.update_json(self.output / "sha256.json", ota, pkg.sha((self.output / ota).read_bytes()))
        with self.assertRaisesRegex(ValueError, "OTA differs"):
            pkg.verify_bundle(self.output, commit=COMMIT, qualification=True)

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

    def release_images(self):
        # The ten files a release publishes: one full and one OTA image per chip.
        self.write_fixtures(pkg.BUILD_PROFILES)
        pkg.assemble(ROOT, self.inputs, self.output, qualification=True)
        images = self.output.parent / "release"
        shutil.rmtree(images, ignore_errors=True)
        images.mkdir()
        for path in (*self.output.glob("firmware/*.bin"), *self.output.glob("ota/*.bin")):
            shutil.copy(path, images / path.name)
        return images

    def site(self, images):
        return pkg.site_from_release(ROOT, images, self.output.parent / "site")

    def test_site_from_release_images_matches_the_installer(self):
        images = self.release_images()
        self.assertEqual(len(list(images.iterdir())), 10)
        metadata = self.site(images)
        site = self.output.parent / "site"
        self.assertEqual(metadata, pkg.verify_bundle(site, commit=COMMIT, qualification=True))
        self.assertEqual(pkg.read_json(site / "sha256.json"), pkg.read_json(self.output / "sha256.json"))

    def test_site_rejects_extra_missing_or_altered_release_images(self):
        full = pkg.full_path("esp32c3", self.version, COMMIT).split("/")[1]
        ota = pkg.ota_path("esp32s3", self.version, COMMIT).split("/")[1]
        for change, reason in (
            (lambda images: (images / "extra.bin").touch(), "do not match"),
            (lambda images: (images / ota).unlink(), "do not match"),
            (lambda images: (images / ota).write_bytes(b"\0" + (images / ota).read_bytes()[1:]), "OTA differs"),
            (lambda images: (images / full).write_bytes(
                (images / full).read_bytes()[:0x9000] + b"\0" + (images / full).read_bytes()[0x9001:]), "not erased"),
        ):
            with self.subTest(reason=reason):
                images = self.release_images()
                change(images)
                with self.assertRaisesRegex(ValueError, reason):
                    self.site(images)

    def test_full_image_round_trips_to_its_parts(self):
        self.write_fixtures(pkg.BUILD_PROFILES)
        for target in pkg.BUILD_PROFILES:
            with self.subTest(target=target):
                parts = {name: (self.inputs / target / name).read_bytes()
                         for name in (pkg.BOOTLOADER, pkg.PART_TABLE, pkg.OTA_DATA, pkg.APPLICATION)}
                self.assertEqual(pkg.split_full(pkg.merge_full(parts, target, self.regions), target, self.regions),
                                 parts)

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
