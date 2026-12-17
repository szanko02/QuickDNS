"""Prepare a verified public QuickDNS release. Do not execute downloaded assets."""
import hashlib
import json
import os
import re
import subprocess
from dataclasses import asdict, dataclass
from datetime import datetime, timedelta, timezone
from pathlib import Path

REPO = "szanko02/QuickDNS"
ROOT = f"https://github.com/{REPO}/releases/download/"
EXE = re.compile(r'\[attachment="(\d+):QuickDNS\.exe"\]', re.I)
VERSION = re.compile(r'\[b\]QuickDNS (\d+\.\d+\.\d+)\[/b\] от \d{2}\.\d{2}\.\d{4}')
TAG = re.compile(r"v(\d+\.\d+\.\d+)")


class Stop(Exception):
    pass


def require(condition, reason):
    if not condition:
        raise Stop(reason)


def number(version):
    return tuple(map(int, version.split(".")))


def notes(markdown, version):
    sections = re.split(r"^#{1,4} +", markdown.replace("\r", ""), flags=re.M)
    blocks = [s for s in sections if re.search(rf"\bv{re.escape(version)}\b", s.split("\n")[0])
              and re.search("[А-Яа-яЁё]", s.split("\n")[0])]
    require(len(blocks) == 1, "Expected one Russian release heading with matching version")
    items = []
    for line in blocks[0].splitlines()[1:]:
        if line.startswith(("- ", "* ")):
            value = line[2:].replace("**", "").replace("`", "").strip()
            require(value and not re.search(r"[\[\]<>]|https?://", value), "Expected plain text release bullets")
            items.append("• " + value)
    require(items and len("\n".join(items)) < 6000, "Invalid release bullets")
    return "\n".join(items)


@dataclass(frozen=True)
class Release:
    version: str
    date: str
    changes: str
    digest: str


def command(*args):
    return subprocess.check_output(args, stderr=subprocess.PIPE).decode().strip()


def latest():
    return json.loads(command("gh", "api", f"repos/{REPO}/releases/latest"))


def verify(binary, checksum, digest):
    actual = hashlib.sha256(binary).hexdigest()
    require(binary.startswith(b"MZ") and actual == checksum.strip().lower()
            and digest == "sha256:" + actual, "Invalid EXE or SHA-256 mismatch")


def prepare(data, folder, requested="", commit=""):
    tag = data["tag_name"]
    if data["draft"] or data["prerelease"] or not TAG.fullmatch(tag) or (requested and tag != requested):
        return None
    ref = f"refs/tags/{tag}^{{commit}}"
    sha = command("git", "rev-parse", ref)
    require(not commit or sha == commit, "Tag does not match the successful build")
    command("git", "merge-base", "--is-ancestor", sha, "HEAD")
    version = tag[1:]
    assets = {x["name"]: x for x in data["assets"] if x["state"] == "uploaded"}
    for name in ("QuickDNS.exe", "QuickDNS.exe.sha256", f"QuickDNS-{tag}-Portable.zip"):
        require(name in assets and assets[name]["browser_download_url"] == f"{ROOT}{tag}/{name}",
                "Missing or unexpected release asset")
    changes = notes(data["body"], version)
    command("gh", "release", "download", tag, "-R", REPO, "-D", str(folder),
            "-p", "QuickDNS.exe", "-p", "QuickDNS.exe.sha256")
    binary = (folder / "QuickDNS.exe").read_bytes()
    digest = assets["QuickDNS.exe"]["digest"]
    verify(binary, (folder / "QuickDNS.exe.sha256").read_text("ascii"), digest)
    date = datetime.fromisoformat(data["published_at"]).astimezone(timezone(timedelta(hours=3)))
    return Release(version, date.strftime("%d.%m.%Y"), changes, digest)


def replace_once(text, pattern, replacement):
    result, count = re.subn(pattern, lambda _: replacement, text)
    require(count == 1, "Unexpected or ambiguous QuickDNS template")
    return result


def render(text, release, attachment):
    require(len(VERSION.findall(text)) == len(EXE.findall(text)) == 1, "Ambiguous version or EXE")
    old = VERSION.search(text)[1]
    new = release.version
    require(number(new) >= number(old), "Refusing downgrade")
    require(attachment.isdigit(), "Invalid attachment ID")
    former = re.escape(old)
    text = replace_once(text, VERSION, f"[b]QuickDNS {new}[/b] от {release.date}")
    text = replace_once(text, rf"\[spoiler=Что изменилось в {former}\][^\[]*\[/spoiler\]",
                        f"[spoiler=Что изменилось в {new}]{release.changes}[/spoiler]")
    text = replace_once(text, rf"\[b\]Скачать QuickDNS {former} \(Windows x64\)\[/b\]",
                        f"[b]Скачать QuickDNS {new} (Windows x64)[/b]")
    text = replace_once(text, EXE, f'[attachment="{attachment}:QuickDNS.exe"]')
    for asset in ("QuickDNS.exe", "QuickDNS.exe.sha256", "QuickDNS-v{}-Portable.zip"):
        source = f'{ROOT}v{old}/{asset.format(old)}'
        target = f'{ROOT}v{new}/{asset.format(new)}'
        text = replace_once(text, re.escape(source) + r'(?="?\])', target)
    return text

def current_release(release):
    data = latest()
    return (data["tag_name"] == "v" + release.version
            and not data["prerelease"] and not data["draft"]
            and any(a["name"] == "QuickDNS.exe" and a["digest"] == release.digest
                    for a in data["assets"]))


if __name__ == "__main__":
    folder = Path(os.environ["RUNNER_TEMP"]) / "quickdns-release"
    folder.mkdir()
    result = prepare(latest(), folder, os.getenv("BUILD_TAG"), os.getenv("BUILD_SHA"))
    if result:
        print(f"Verified QuickDNS {result.version} and both published checksums")
        (folder / "release.json").write_text(json.dumps(asdict(result)), encoding="utf-8")
        with open(os.environ["GITHUB_OUTPUT"], "a", encoding="utf-8") as output:
            print(f"tag=v{result.version}", file=output)
            print(f"digest={result.digest}", file=output)
    else:
        print("Not the latest stable release. Skipped.")
