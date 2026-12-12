#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Publish a SKAC release from the CI artifacts of the main commit (docs/DEVELOPMENT.md).

Usage: release.py vX.Y.Z[-pre] [--publish]

Run from a clean checkout of origin/main whose CI push run succeeded. Without
--publish it only verifies and prepares build/release/<tag>/ (dry run). With
--publish it also tags the commit, creates the GitHub release with the ten
images and waits for the Pages installer to serve the new version.
Board updates stay separate and need their own authorization (ota-update.py).
"""
import json, posixpath, re, shutil, subprocess, sys, time, urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
REPO = "robertoamd90/switchbot-keypad-access-control"
SITE = "https://robertoamd90.github.io/switchbot-keypad-access-control/manifest.json"
CHIPS = ("esp32", "esp32c3", "esp32s3", "esp32c6", "esp32c5")


def run(*args, capture=True):
    result = subprocess.run(args, cwd=ROOT, check=True, text=True, capture_output=capture)
    return result.stdout.strip() if capture else ""


def fail(message):
    sys.exit(f"release: {message}")


def release_body(notes, tag):
    """Relative links of docs/releases/<tag>.md become links to the tagged tree."""
    def absolute(match):
        target = match.group(1)
        if re.match(r"[a-z]+:|#", target):
            return match.group(0)
        path, _, anchor = target.partition("#")
        url = f"https://github.com/{REPO}/blob/{tag}/" + posixpath.normpath(posixpath.join("docs/releases", path))
        return f"]({url}{'#' + anchor if anchor else ''})"
    body = re.sub(r"\]\(([^)\s]+)\)", absolute, notes)
    return body.split("\n", 2)[2] if body.startswith("# ") else body  # the title becomes the release name


def main():
    args = sys.argv[1:]
    if not args or not re.fullmatch(r"v\d+\.\d+\.\d+(-[0-9A-Za-z.]+)?", args[0]):
        fail(__doc__.strip().splitlines()[2])
    tag, publish = args[0], "--publish" in args[1:]
    out = ROOT / "build/release" / tag

    run("git", "fetch", "-q", "origin", "main", "--tags")
    commit = run("git", "rev-parse", "origin/main")
    if run("git", "rev-parse", "HEAD") != commit or run("git", "status", "--porcelain"):
        fail("check out a clean origin/main first (git switch main && git pull --ff-only)")
    if run("git", "tag", "--list", tag):
        fail(f"tag {tag} already exists")
    version = re.search(r'set\(PROJECT_VER "([^"]+)"\)', (ROOT / "CMakeLists.txt").read_text()).group(1)
    if version.split("+")[0] != tag[1:]:
        fail(f"CMakeLists.txt version {version} does not match {tag}")
    notes = ROOT / "docs/releases" / f"{tag}.md"
    if not notes.is_file():
        fail(f"missing release notes {notes.relative_to(ROOT)}")

    runs = json.loads(run("gh", "run", "list", "--workflow", "validate.yml", "--branch", "main", "--event", "push",
                          "--commit", commit, "--json", "databaseId,status,conclusion"))
    if not runs or runs[0]["conclusion"] != "success":
        state = runs[0]["status"] + "/" + (runs[0]["conclusion"] or "-") if runs else "no run"
        fail(f"CI push run on {commit[:7]} is not successful ({state}); wait for it or fix main")
    run_id = str(runs[0]["databaseId"])

    shutil.rmtree(out, ignore_errors=True)
    for name in (f"installer-qualification-{commit}", f"candidate-input-esp32-{commit}", f"candidate-input-esp32c3-{commit}"):
        run("gh", "run", "download", run_id, "-n", name, "-D", str(out / name.rsplit("-", 1)[0]))
    bundle, images = out / "installer-qualification", out / "images"
    images.mkdir()
    for path in sorted((bundle / "firmware").glob("*.bin")) + sorted((bundle / "ota").glob("*.bin")):
        shutil.copy2(path, images / path.name)
    expected = {f"skac-{chip}-{version}-{commit[:12]}-{kind}.bin" for chip in CHIPS for kind in ("full", "ota")}
    if {p.name for p in images.iterdir()} != expected:
        fail("the CI artifact does not contain exactly the ten expected images")
    run(sys.executable, "scripts/package-installer.py", "--qualification", "--verify", str(bundle), capture=False)
    run(sys.executable, "scripts/package-installer.py", "--site", str(images), str(out / "site"), capture=False)
    body = out / "body.md"
    body.write_text(release_body(notes.read_text(), tag))
    print(f"Verified {tag}: {version} at {commit[:12]}, CI run {run_id}, ten images in {images.relative_to(ROOT)}")
    print(f"OTA inputs for the bench boards: {(out / 'candidate-input-esp32c3').relative_to(ROOT)} and candidate-input-esp32")
    if not publish:
        print("Dry run: rerun with --publish to tag and publish.")
        return

    run("git", "tag", "-a", tag, "-m", f"SKAC {tag}", commit)
    run("git", "push", "-q", "origin", tag)
    run("gh", "release", "create", tag, "--verify-tag", "--title", f"SKAC {tag}", "--notes-file", str(body),
        *(["--prerelease"] if "-" in tag else []), *map(str, sorted(images.iterdir())), capture=False)
    for _ in range(60):  # Pages deploys from the release event, usually within two minutes
        time.sleep(10)
        try:
            served = json.load(urllib.request.urlopen(SITE, timeout=10)).get("version")
        except OSError:
            continue
        if served == version:
            print(f"Published {tag}; installer serves {served}")
            return
    fail(f"release created, but the installer does not serve {version} yet; check the 'Publish installer' run")


if __name__ == "__main__":
    main()
