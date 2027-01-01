#!/usr/bin/env python3
"""Assembles the web flasher in _site/: the page of site/, the firmware and esp-web-tools. Needs npm.

    tools/build_site.py                         with the boards packaged in dist/, to try the page
    tools/build_site.py --github lstux/EspOS    with what GitHub holds (needs gh and GH_TOKEN)

From GitHub, the page offers several versions:
  - stable: the latest release;
  - main: the last validated builds of main, when they are newer than the release;
  - pr-<number>: the last validated builds of each open pull request of the repository.
The site is always built whole, because a deployment of GitHub Pages replaces everything.
"""
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path
from urllib.parse import quote

ROOT = Path(__file__).resolve().parent.parent
SITE = ROOT / "_site"
RUNS = 20       # validations looked at for a branch: a board built by hand stays available for a while


def gh(path):
    return subprocess.run(["gh", "api", path], check=True, stdout=subprocess.PIPE).stdout


def gh_json(path):
    return json.loads(gh(path))


def unpack(archive, version):
    """Adds the boards of a zip file, one directory each, to a version of the site."""
    with tempfile.TemporaryDirectory() as tmp:
        file = Path(tmp) / "boards.zip"
        file.write_bytes(archive)
        with zipfile.ZipFile(file) as z:
            z.extractall(Path(tmp) / "boards")
        for board in (Path(tmp) / "boards").iterdir():
            if re.fullmatch(r"\w+", board.name) and (board / "manifest.json").is_file():
                shutil.copytree(board, SITE / version / board.name)


def release(repo):
    """Fetches the latest release. Returns None when there is none."""
    # Not releases/latest: its "not found" could not be told from a failure, which must not remove the stable version
    releases = [r for r in gh_json(f"repos/{repo}/releases?per_page=50") if not r["draft"] and not r["prerelease"]]
    if not releases:
        return None
    latest = gh_json(f"repos/{repo}/releases/latest")
    for asset in latest["assets"]:
        if re.fullmatch(r"espos-\w+\.zip", asset["name"]):
            url = f"repos/{repo}/releases/assets/{asset['id']}"
            unpack(subprocess.run(["gh", "api", "-H", "Accept: application/octet-stream", url],
                                  check=True, stdout=subprocess.PIPE).stdout, "stable")
    if not (SITE / "stable").exists():
        sys.exit(f"The release {latest['tag_name']} holds no firmware")
    return latest


def builds(repo, branch, version, since=""):
    """Fetches the most recent validated build of each board of a branch."""
    runs = gh_json(f"repos/{repo}/actions/workflows/validation.yml/runs?branch={quote(branch, safe='')}&status=success&per_page={RUNS}")
    for run in runs["workflow_runs"]:
        # A fork can use the same branch name, and its firmware must not be offered here
        if (run["head_repository"] or {}).get("full_name") != repo or run["created_at"] < since:
            continue
        for artifact in gh_json(f"repos/{repo}/actions/runs/{run['id']}/artifacts?per_page=100")["artifacts"]:
            board = re.fullmatch(r"espos-(\w+)", artifact["name"])
            if board and not artifact["expired"] and not (SITE / version / board[1]).exists():
                unpack(gh(f"repos/{repo}/actions/artifacts/{artifact['id']}/zip"), version)


def describe(version, **about):
    """The entry of a version in versions.json, or None without any board."""
    order = [d["id"] for d in json.loads((ROOT / "site/devices.json").read_text())["devices"]]
    boards = [json.loads(f.read_text()) for f in (SITE / version).glob("*/device.json")]
    boards.sort(key=lambda d: (order.index(d["id"]) if d["id"] in order else len(order), d["id"]))
    return {"id": version, **about, "devices": boards} if boards else None


def drop_removed(version):
    """Removes the boards that site/devices.json no longer lists, still held by a release or an older validation."""
    known = {d["id"] for d in json.loads((ROOT / "site/devices.json").read_text())["devices"]}
    for board in list((SITE / version).glob("*")):
        if board.name not in known:
            shutil.rmtree(board)


def same_as_stable(board):
    stable = SITE / "stable" / board.name / "manifest.json"
    return stable.exists() and json.loads(stable.read_text())["version"] == json.loads((board / "manifest.json").read_text())["version"]


def from_github(repo):
    latest = release(repo)
    if not latest:
        return []
    drop_removed("stable")
    versions = [describe("stable", name=f"{latest['name']} (stable)", url=latest["html_url"])]
    builds(repo, "main", "main", since=latest["published_at"])
    drop_removed("main")
    for board in list((SITE / "main").glob("*")):
        if same_as_stable(board):
            shutil.rmtree(board)
    versions.append(describe("main", name="Test: main, not published yet", url=f"https://github.com/{repo}/commits/main", test=True))
    for pr in gh_json(f"repos/{repo}/pulls?state=open&per_page=100"):
        if (pr["head"]["repo"] or {}).get("full_name") != repo:
            continue
        version = f"pr-{pr['number']}"
        builds(repo, pr["head"]["ref"], version)
        versions.append(describe(version, name=f"Test: PR {pr['number']}, {pr['title']}", url=pr["html_url"], test=True))
    return [v for v in versions if v]


def from_dist():
    shutil.copytree(ROOT / "dist", SITE / "local")
    return [describe("local", name="Local build", test=True)]


def main():
    shutil.rmtree(SITE, ignore_errors=True)
    shutil.copytree(ROOT / "site", SITE, ignore=shutil.ignore_patterns("devices.json"))
    if len(sys.argv) == 3 and sys.argv[1] == "--github":
        versions = from_github(sys.argv[2])
    elif len(sys.argv) == 1:
        versions = from_dist()
    else:
        sys.exit(__doc__)

    if output := os.environ.get("GITHUB_OUTPUT"):
        with open(output, "a") as f:
            f.write(f"ready={'true' if versions else 'false'}\n")
    if not versions:
        print("::notice::No release yet, so the page is left as it is: run the Publication workflow first.")
        return
    (SITE / "versions.json").write_text(json.dumps({"versions": versions}, indent=2) + "\n")

    with tempfile.TemporaryDirectory() as tmp:
        subprocess.run(["npm", "install", "--prefix", tmp, "--no-save", "--ignore-scripts", "esp-web-tools@10.5.2"],
                       check=True, stdout=subprocess.DEVNULL)
        package = Path(tmp) / "node_modules/esp-web-tools"
        shutil.copytree(package / "dist/web", SITE / "esp-web-tools")
        if (package / "LICENSE").exists():
            shutil.copy(package / "LICENSE", SITE / "esp-web-tools")
    for v in versions:
        print(f"{v['id']}: {', '.join(d['id'] for d in v['devices'])}")
    print("Ready in _site/")


if __name__ == "__main__":
    main()
