#!/usr/bin/env python3
"""Check English Markdown and local links. Compare links with the Git baseline."""

import argparse
import re
import subprocess
from pathlib import Path
from urllib.parse import unquote, urlsplit

HAN = re.compile(r"[\u3400-\u9fff]")
LINK = re.compile(r"!?\[[^\]\n]*\]\(<?([^\s)>]+)>?(?:\s+\"[^\"]*\")?\)")
MARKER = re.compile(r"\b(?:Evidence|Provenance|Source)(?:\*\*)?:", re.I)
ROOT = Path(__file__).resolve().parents[1]


def git(*args):
    return subprocess.check_output(["git", "-C", str(ROOT), *args])


def prose(text):
    fence = ""
    for number, line in enumerate(text.splitlines(), 1):
        match = re.match(r"^\s*(`{3,}|~{3,})(.*)$", line)
        if match:
            if not fence:
                fence = match[1]
                continue
            if match[1].startswith(fence) and not match[2].strip():
                fence = ""
                continue
        if not fence:
            yield number, line


def broken_links(file, text, exists):
    for number, line in prose(text):
        for match in LINK.finditer(line):
            url = urlsplit(match[1])
            if url.scheme or url.netloc or not url.path or url.path.startswith("/"):
                continue
            target = (file.parent / unquote(url.path)).resolve()
            if not exists(target):
                yield number, match[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--base", default="HEAD", help="Ignore links that were already broken at this revision")
    args = parser.parse_args()
    files = git("ls-files", "-z", "--cached", "--others", "--exclude-standard", "--", "*.md").decode().split("\0")
    baseline = set(git("ls-tree", "-r", "-z", "--name-only", args.base).decode().split("\0"))
    baseline |= {str(parent) for path in baseline for parent in Path(path).parents}
    findings = []
    checked = 0
    for name in sorted(set(filter(None, files))):
        file = ROOT / name
        if not file.is_file():
            continue
        checked += 1
        text = file.read_text(encoding="utf-8")
        for number, line in prose(text):
            words = re.sub(r"`[^`]*`", "", line)
            if HAN.search(words):
                findings.append((name, number, "Chinese prose"))
            if MARKER.search(words):
                findings.append((name, number, "provenance marker"))
        broken = list(broken_links(file, text, Path.exists))
        if broken and name in baseline:
            old = git("show", f"{args.base}:{name}").decode("utf-8")
            def present(target):
                return target.is_relative_to(ROOT) and target.relative_to(ROOT).as_posix() in baseline
            original = {link for _, link in broken_links(file, old, present)}
        else:
            original = set()
        findings.extend((name, line, f"broken local link: {link}") for line, link in broken if link not in original)
    for name, line, reason in findings:
        print(f"{name}:{line}: {reason}")
    print(f"Checked {checked} Markdown files. {len(findings)} findings.")
    return bool(findings)


if __name__ == "__main__":
    raise SystemExit(main())
