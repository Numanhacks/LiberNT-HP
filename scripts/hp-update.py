#!/usr/bin/env python3
#
# PROJECT:     LiberNT build scripts
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the amd64 Release ISO and publish it as a LiberNT Update on GitHub
# COPYRIGHT:   Copyright 2026 LiberNT
#

import argparse
import datetime
import hashlib
import json
import os
import subprocess
import sys
import tempfile
import zipfile

REPO = "Numanhacks/LiberNT-HP"
ROOT = "C:\\Users\\User\\Documents\\LiberNT"
OUTPUT = ROOT + "\\output-Clang-amd64-release"
ROSBE = "C:\\Users\\User\\AppData\\Local\\RosBE\\pkgs\\20261015"
EPOCH = datetime.datetime(2026, 1, 1, tzinfo=datetime.timezone.utc)


def build_number():
    now = datetime.datetime.now(datetime.timezone.utc)
    return int((now - EPOCH).total_seconds() // 60)


def run_build(number):
    path = ";".join([
        ROSBE + "\\llvm-mingw\\bin",
        ROSBE + "\\llvm\\bin",
        ROSBE + "\\cmake-3.31.6\\bin",
        ROSBE + "\\ninja-1.12.1",
        ROSBE + "\\win_flex_bison-2.5.25",
        os.environ.get("PATH", ""),
    ])
    env = dict(os.environ, PATH=path, CCACHE_DISABLE="1")
    subprocess.run(["cmake", "-DLIBERNT_BUILD_NUMBER=%d" % number, OUTPUT], cwd=ROOT, env=env, check=True,
                   stdout=subprocess.DEVNULL)
    subprocess.run(["ninja", "-C", OUTPUT, "liberntiso"], cwd=ROOT, env=env, check=True)


def sha256(path):
    digest = hashlib.sha256()
    with open(path, "rb") as stream:
        for block in iter(lambda: stream.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def build_delta_zip(current_files, previous_manifest, archive_path):
    changed = 0
    with zipfile.ZipFile(archive_path, "w", zipfile.ZIP_DEFLATED, allowZip64=True) as out:
        for relpath in sorted(current_files.keys()):
            src = current_files[relpath]
            digest = sha256(src)
            if previous_manifest.get(relpath) != digest:
                out.write(src, relpath)
                changed += 1
    return changed


def collect_delta_files(file_specs):
    files = {}
    for spec in file_specs:
        if "=" in spec:
            relpath, src = spec.split("=", 1)
        else:
            src = spec
            relpath = "Windows/System32/" + os.path.basename(src)
        relpath = relpath.replace("\\", "/").lstrip("/")
        if not os.path.isfile(src):
            sys.exit("Delta file not found: %s" % src)
        files[relpath] = src
    return files


def fetch_latest_json(work, pattern):
    dest = os.path.join(work, pattern)
    res = subprocess.run(["gh", "release", "download", "--repo", REPO, "--pattern", pattern, "--dir", work],
                         capture_output=True, text=True)
    if res.returncode != 0 or not os.path.isfile(dest):
        return None
    with open(dest, "r", encoding="utf-8") as stream:
        return json.load(stream)


def git(*args):
    return subprocess.run(["git", "-C", ROOT] + list(args), check=True, capture_output=True,
                          text=True).stdout.strip()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--notes", default="", help="text shown in LiberNT Update")
    parser.add_argument("--no-build", action="store_true", help="publish the ISO already built")
    parser.add_argument("--build", type=int, help="build number of an ISO built with --no-build")
    parser.add_argument("--delta-from", type=int, help="minimum installed build eligible for delta update")
    parser.add_argument("--delta-file", action="append", default=[],
                        help="file to include in fast delta zip (RELPATH=LOCALPATH or LOCALPATH)")
    parser.add_argument("--fast", action="store_true",
                        help="publish only a fast delta zip referencing the latest full ISO release")
    args = parser.parse_args()

    if args.no_build and args.build is None:
        sys.exit("--no-build needs --build, the LIBERNT_BUILD_NUMBER the ISO was built with")
    if args.fast and not args.delta_file:
        sys.exit("--fast requires at least one --delta-file")
    number = args.build if args.no_build else build_number()
    if not args.no_build and not args.fast:
        run_build(number)

    git("push", "hp", "HEAD")
    commit = git("rev-parse", "--short=7", "HEAD")
    tag = "b%d" % number
    with tempfile.TemporaryDirectory() as work:
        assets = []
        if args.fast:
            prev_info = fetch_latest_json(work, "update.json")
            if not prev_info or not prev_info.get("url") or not prev_info.get("sha256"):
                sys.exit("Cannot publish --fast delta without an existing full release update.json")
            info = {
                "available": True,
                "tag_id": number,
                "build": number,
                "tag_name": "LiberNT HP build %d (%s)" % (number, commit),
                "url": prev_info["url"],
                "size": prev_info["size"],
                "sha256": prev_info["sha256"],
                "notes": args.notes or ("Fast delta built from %s." % commit),
            }
            delta_from = args.delta_from or prev_info.get("build", 0)
        else:
            iso = OUTPUT + "\\LiberNT.iso"
            archive = os.path.join(work, "LiberNT-%s.zip" % tag)
            with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED, allowZip64=True) as out:
                out.write(iso, "LiberNT.iso")
            size = os.path.getsize(archive)
            assets.append(archive)
            info = {
                "available": True,
                "tag_id": number,
                "build": number,
                "tag_name": "LiberNT HP build %d (%s)" % (number, commit),
                "url": "https://github.com/%s/releases/download/%s/%s" % (REPO, tag, os.path.basename(archive)),
                "size": size,
                "sha256": sha256(archive),
                "notes": args.notes or ("Built from %s." % commit),
            }
            delta_from = args.delta_from or 0

        if args.delta_file:
            delta_files = collect_delta_files(args.delta_file)
            prev_manifest = fetch_latest_json(work, "manifest.json") or {}
            delta_archive = os.path.join(work, "LiberNT-delta-%s.zip" % tag)
            changed = build_delta_zip(delta_files, prev_manifest.get("files", {}), delta_archive)
            if changed > 0:
                delta_size = os.path.getsize(delta_archive)
                assets.append(delta_archive)
                info["delta_from_build"] = delta_from or prev_manifest.get("build", 1)
                info["delta_url"] = "https://github.com/%s/releases/download/%s/%s" % (
                    REPO, tag, os.path.basename(delta_archive))
                info["delta_size"] = delta_size
                info["delta_sha256"] = sha256(delta_archive)
            merged = dict(prev_manifest.get("files", {}))
            for relpath, src in delta_files.items():
                merged[relpath] = sha256(src)
            manifest_path = os.path.join(work, "manifest.json")
            with open(manifest_path, "w", encoding="utf-8") as stream:
                json.dump({"build": number, "files": merged}, stream, indent=2)
            assets.append(manifest_path)

        manifest = os.path.join(work, "update.json")
        with open(manifest, "w", encoding="utf-8") as stream:
            json.dump(info, stream, indent=2)
        assets.append(manifest)
        subprocess.run(["gh", "release", "create", tag] + assets + ["--repo", REPO,
                        "--target", git("rev-parse", "HEAD"), "--title", info["tag_name"],
                        "--notes", info["notes"], "--latest"], check=True)
    print("PUBLISHED build %d, size %d bytes, delta %d bytes" % (
        number, info["size"], info.get("delta_size", 0)))


if __name__ == "__main__":
    main()
