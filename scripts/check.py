"""Offline checks for a source checkout or extracted release. No USB or network."""
import hashlib
from pathlib import Path
import re
import subprocess
from urllib.parse import unquote
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
BASE = "b76a14a213b7e0ec2b9244f556be1680fc9c2b76"


def check(condition, message):
    if not condition:
        raise SystemExit(message)


def doc(file):
    return (ROOT / file).read_text(encoding="utf-8-sig")


def main():
    if (ROOT / ".git").exists():
        names = subprocess.check_output(["git", "ls-files", "-z"], cwd=ROOT).decode().split("\0")
        for name in filter(bool, names):
            p = Path(name)
            check(not set(p.parts).intersection({"build","target","vendor","node_modules"}), name)
            check(p.suffix.lower() in {"",".md",".patch",".ps1",".rs",".py",".inf",".h",".c",
                  ".csv",".txt",".svg",".yml",".yaml"}, "Unexpected tracked file: " + name)
            check(not (ROOT / p).is_symlink(), name)
    for file in [ROOT / "README.md", ROOT / "README.en.md", ROOT / "NOTICE.md",
                 ROOT / "CONTRIBUTING.md", ROOT / "SECURITY.md", *ROOT.glob("docs/**/*.md")]:
        for link in re.findall(r"\]\(([^)]+)\)", doc(file)):
            if link.startswith(("https://", "#")):
                continue
            target = (file.parent / unquote(link.split("#")[0])).resolve()
            check(target.is_relative_to(ROOT) and target.is_file(), f"{file.name}: {link}")
    for file in ROOT.glob("docs/*.md"):
        check((file.parent / "en" / file.name).is_file(), f"Missing translation: {file.name}")
    for svg in ROOT.glob("assets/*.svg"):
        ET.parse(svg)
    check("](README.en.md)" in doc("README.md") and "](README.md)" in doc("README.en.md"), "Language links")
    for file in ["README.md", "README.en.md", "docs/build.md", "docs/en/build.md"]:
        check("368B" in doc(file) if "README" in file else BASE in doc(file), file)
    inf=doc("aicradio/driver/aic-lab.inf")
    ids=re.findall(r"USB\\VID_[^\s,;]+",inf,re.I)
    check(ids==[r"USB\VID_368B&PID_8D81&REV_0100&MI_02"], "Wi-Fi binding must remain exact")
    digest=hashlib.sha256(("\r\n".join(inf.splitlines())+"\r\n").encode("ascii")).hexdigest()
    for f in ["aicradio/build.ps1","aicradio/tools/restore.ps1"]:
        check(digest in doc(f).lower(), f"INF digest drift: {f}")
    patch=doc("patches/nekodrop-aic.patch")
    paths=re.findall(r"^diff --git a/(.*?) b/(.*?)$",patch,re.MULTILINE)
    check(any(a.endswith("/src/aic.rs") for a,b in paths),"Missing AIC UI")
    for a,b in paths:
        check(a==b and a.startswith(("rust/crates/","sdk/radio/")) and ".." not in a, a)
    print(f"OK: docs, SVG, exact Wi-Fi interface, INF digest and {len(paths)} patch paths")


if __name__ == "__main__":
    main()
