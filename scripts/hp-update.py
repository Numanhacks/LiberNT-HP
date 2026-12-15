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


def git(*args):
    return subprocess.run(["git", "-C", ROOT] + list(args), check=True, capture_output=True,
                          text=True).stdout.strip()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--notes", default="", help="text shown in LiberNT Update")
    parser.add_argument("--no-build", action="store_true", help="publish the ISO already built")
    parser.add_argument("--build", type=int, help="build number of an ISO built with --no-build")
    args = parser.parse_args()

    if args.no_build and args.build is None:
        sys.exit("--no-build needs --build, the LIBERNT_BUILD_NUMBER the ISO was built with")
    number = args.build if args.no_build else build_number()
    if not args.no_build:
        run_build(number)

    iso = OUTPUT + "\\LiberNT.iso"
    git("push", "hp", "HEAD")
    commit = git("rev-parse", "--short=7", "HEAD")
    tag = "b%d" % number
    with tempfile.TemporaryDirectory() as work:
        archive = os.path.join(work, "LiberNT-%s.zip" % tag)
        with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED, allowZip64=True) as out:
            out.write(iso, "LiberNT.iso")
        size = os.path.getsize(archive)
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
        manifest = os.path.join(work, "update.json")
        with open(manifest, "w", encoding="utf-8") as stream:
            json.dump(info, stream, indent=2)
        subprocess.run(["gh", "release", "create", tag, archive, manifest, "--repo", REPO,
                        "--target", git("rev-parse", "HEAD"), "--title", info["tag_name"],
                        "--notes", info["notes"], "--latest"], check=True)
    print("PUBLISHED build %d, %d bytes, sha256 %s" % (number, size, info["sha256"]))


if __name__ == "__main__":
    main()
