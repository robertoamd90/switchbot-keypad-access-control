#!/usr/bin/env python3
"""Build an isolated source snapshot; ESP-IDF rejects source paths with spaces."""
import fcntl
import hashlib
import io
import json
import os
import re
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
import tempfile

root = Path(__file__).resolve().parents[1]
pin = json.loads((root / "config/toolchain.json").read_text())
targets = pin["targets"]


def fail(message):
    sys.exit(message)


def run_git(*args, text=True):
    return subprocess.check_output(["git", "-C", str(root), *args], text=text)


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def populate_source(source, commit):
    paths = ["CMakeLists.txt", "main", "components", "configs", "partitions", "config"]
    archive = subprocess.check_output(
        ["git", "-C", str(root), "archive", "--format=tar", commit, "--", *paths]
    )
    source.mkdir(parents=True)
    # The archive is generated from this repository's own committed tree. Extract
    # only its selected top-level paths so no ignored or untracked file can enter.
    with tarfile.open(fileobj=io.BytesIO(archive), mode="r:") as bundle:
        for member in bundle.getmembers():
            first = Path(member.name).parts[0] if Path(member.name).parts else ""
            if first not in paths:
                fail(f"Unexpected source archive path: {member.name}")
            bundle.extract(member, source)


def copy_dependency_lock(source, target):
    pinned_lock = source / "config" / "locks" / (target + ".lock")
    if not pinned_lock.is_file():
        fail(f"Missing pinned dependency lock: {pinned_lock}")
    shutil.copy2(pinned_lock, source / "dependencies.lock")
    return pinned_lock


def run_candidate(target):
    status = run_git("status", "--porcelain", "--untracked-files=all").strip()
    if status:
        fail("Candidate builds require a clean Git worktree (including untracked nonignored files)")
    commit = run_git("rev-parse", "HEAD").strip()
    subprocess.run([sys.executable, str(root / "scripts/check-idf.py")], check=True)

    candidate_root = Path(os.environ.get("SKAC_CANDIDATE_DIR", str(root / "build/candidate-inputs"))).resolve()
    work_root = Path(os.environ.get("SKAC_BUILD_ROOT", tempfile.gettempdir())).resolve()
    if any(ch.isspace() for ch in str(work_root)):
        fail("SKAC_BUILD_ROOT must not contain whitespace (ESP-IDF constraint)")
    work_root.mkdir(parents=True, exist_ok=True)
    candidate_root.mkdir(parents=True, exist_ok=True)
    sealed = candidate_root / target
    locks = candidate_root / ".locks"
    locks.mkdir(exist_ok=True)
    with (locks / (target + ".lock")).open("w") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        # A previous candidate is invalid from the start of every attempt, even
        # if extraction, dependency resolution, compilation, or sealing fails.
        if sealed.exists():
            shutil.rmtree(sealed)
        with tempfile.TemporaryDirectory(prefix=f"skac-{target}-", dir=work_root) as work, \
                tempfile.TemporaryDirectory(prefix=f".{target}-seal-", dir=candidate_root) as stage:
            attempt = Path(work)
            source = attempt / "source"
            populate_source(source, commit)
            dependency_lock = copy_dependency_lock(source, target)
            expected_lock_hash = sha256(dependency_lock)
            build = attempt / "build"
            sdk = Path(os.environ["IDF_PATH"])
            command = [sys.executable, str(sdk / "tools/idf.py"), "-B", str(build),
                       "-D", f"IDF_TARGET={target}", "-D", f"SDKCONFIG={build / 'sdkconfig'}",
                       "-D", f"SDKCONFIG_DEFAULTS={source / 'configs/sdkconfig.defaults'}",
                       "-D", "SKAC_DEVICE_HTTP_TEST=OFF", "-D", "SKAC_DEVICE_BLE_TEST=OFF",
                       "build"]
            print(f"Candidate {target}: commit {commit}\nIsolated source: {source}\nBuild: {build}", flush=True)
            subprocess.run(command, cwd=source, check=True)

            generated_lock = source / "dependencies.lock"
            if not generated_lock.is_file() or sha256(generated_lock) != expected_lock_hash:
                fail("ESP-IDF generated dependencies.lock differs from the committed target pin")
            project = json.loads((build / "project_description.json").read_text())
            if project.get("project_name") != "skac":
                fail(f"Unexpected project in candidate build: {project.get('project_name')!r}")
            cache = (build / "CMakeCache.txt").read_text(errors="replace")
            if f"IDF_TARGET:STRING={target}" not in cache:
                fail("Candidate build target does not match requested target")
            version = project.get("project_version")
            if not isinstance(version, str) or not version:
                fail("Candidate build is missing the firmware version")

            layout = pin["profile"]
            if not version.endswith("+" + layout):
                fail(f"Firmware version {version!r} does not identify layout {layout!r}")
            sdkconfig = (build / "sdkconfig").read_text(errors="replace")
            if f'CONFIG_PARTITION_TABLE_CUSTOM_FILENAME="partitions/{layout}.csv"' not in sdkconfig:
                fail(f"Candidate sdkconfig does not select the pinned {layout} partition layout")
            expected_images = {
                "skac.bin": build / "skac.bin",
                "bootloader/bootloader.bin": build / "bootloader/bootloader.bin",
                "partition_table/partition-table.bin": build / "partition_table/partition-table.bin",
                "flasher_args.json": build / "flasher_args.json",
            }
            # ESP-IDF writes OTA data as an app-adjacent build artifact.
            expected_images["ota_data_initial.bin"] = build / "ota_data_initial.bin"
            for name, path in expected_images.items():
                if not path.is_file():
                    fail(f"Candidate build is missing required image: {path}")
            descriptor = json.loads((build / "flasher_args.json").read_text())
            flash_files = descriptor.get("flash_files", {})
            required_flash_images = {"skac.bin", "bootloader.bin", "partition-table.bin", "ota_data_initial.bin"}
            described = {Path(value).name for value in flash_files.values()} if isinstance(flash_files, dict) else set()
            if not required_flash_images.issubset(described):
                fail("Generated flasher_args.json does not describe the expected SKAC images")

            payload = Path(stage) / "sealed"
            payload.mkdir()
            files = {}
            for relative, path in expected_images.items():
                destination = payload / relative
                destination.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(path, destination)
                files[relative] = sha256(destination)
            app_elf = build / "skac.elf"
            if not app_elf.is_file():
                fail("Candidate build is missing skac.elf")
            build_json = {
                "schema": 1,
                "source_commit": commit,
                "target": target,
                "version": version,
                "layout": layout,
                "sdk_commit": pin["commit"],
                "sdk_version": pin["version"],
                "dependency_lock_sha256": expected_lock_hash,
                "app_elf_sha256": sha256(app_elf),
                "files": files,
            }
            (payload / "build.json").write_text(json.dumps(build_json, sort_keys=True, indent=2) + "\n")
            os.replace(payload, sealed)
            print(f"Sealed candidate: {sealed}", flush=True)


if len(sys.argv) >= 3 and sys.argv[2] == "--candidate":
    if len(sys.argv) != 3 or sys.argv[1] not in targets:
        fail(f"Usage: scripts/build.sh {'|'.join(targets)} --candidate")
    run_candidate(sys.argv[1])
else:
    if len(sys.argv) < 2 or sys.argv[1] not in targets:
        fail(f"Usage: scripts/build.sh {'|'.join(targets)} [idf.py arguments]")
    subprocess.run([sys.executable, str(root / "scripts/check-idf.py")], check=True)
    target = sys.argv[1]
    identity = hashlib.sha256(str(root).encode()).hexdigest()[:16]
    base = Path(os.environ.get("SKAC_BUILD_ROOT", str(Path(tempfile.gettempdir()) / "skac-builds")))
    profile = pin["profile"]
    if not isinstance(profile, str) or not re.fullmatch(r"[a-z0-9_-]+", profile):
        fail("Invalid build profile")
    work = base.resolve() / identity / profile / target
    if any(ch.isspace() for ch in str(work)):
        fail("SKAC_BUILD_ROOT must not contain whitespace (ESP-IDF constraint)")
    work.mkdir(parents=True, exist_ok=True)
    # Serializes the same target; different targets have isolated snapshots/outputs.
    with (work / "build.lock").open("w") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        source = work / "source"
        if source.exists():
            shutil.rmtree(source)
        source.mkdir()
        for name in ["CMakeLists.txt", "main", "components", "configs", "partitions", "config"]:
            src = root / name
            if src.is_dir():
                shutil.copytree(src, source / name, ignore=shutil.ignore_patterns("__pycache__"))
            else:
                shutil.copy2(src, source / name)
        dependency_lock = root / "config" / "locks" / (target + ".lock")
        if dependency_lock.exists():
            shutil.copy2(dependency_lock, source / "dependencies.lock")
        build = work / "build"
        print(f"Isolated {target} source: {source}\nBuild/artifacts: {build}", flush=True)
        sdk = Path(os.environ["IDF_PATH"])
        command = [sys.executable, str(sdk / "tools/idf.py"), "-B", str(build),
                   "-D", f"IDF_TARGET={target}", "-D", f"SDKCONFIG={build / 'sdkconfig'}",
                   "-D", f"SDKCONFIG_DEFAULTS={source / 'configs/sdkconfig.defaults'}"]
        command += sys.argv[2:] or ["build"]
        subprocess.run(command, cwd=source, check=True)
