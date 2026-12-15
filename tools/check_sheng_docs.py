#!/usr/bin/env python3
"""Check English Markdown, local links and file references. Compare with the Git baseline."""

import argparse
import re
import subprocess
from pathlib import Path
from urllib.parse import unquote, urlsplit

HAN = re.compile(r"[\u3400-\u9fff]")
LINK = re.compile(r"!?\[[^\]\n]*\]\(<?([^\s)>]+)>?(?:\s+\"[^\"]*\")?\)")
MARKER = re.compile(r"\b(?:Evidence|Provenance|Source)(?:\*\*)?:", re.I)
ROOT = Path(__file__).resolve().parents[1]
URL = re.compile(r"\S+://\S+")
PATH = re.compile(r"(?<![\w./~$-])([\w.+-]+(?:/[\w.+*<>{}-]+)+/?)")
SCRIPT = re.compile(r"(?<![\w./~$-])([\w.+-]+\.(?:py|sh|ps1))\b")
SCRIPT_EXT = (".py", ".sh", ".ps1")
CODE = re.compile(r"`[^`]*`")
# Paths of other repositories that share a top-level name with this tree.
EXTERNAL = {
    "docs/BUILD.zh-CN.md",  # kernel repository
    "tools/extract-utils",  # ROM tree
}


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


def sheng_script(name):
    """Return whether a script name belongs to this project, not to AOSP."""
    return "sheng" in name or name.endswith(".ps1")


def known_paths(tracked):
    """Return the tracked files and every directory that holds one."""
    known = set(tracked)
    for path in tracked:
        known.update(str(parent) for parent in Path(path).parents if str(parent) != ".")
    return known


def dangling_refs(text, tracked, top, names, known=None):
    """Yield (line, ref) for references to files of this tree that do not exist.

    A path counts when its first component is a top-level directory of the
    tree and its parent directory exists, so paths in the ROM tree, the kernel
    repo or the workspace are not checked. In prose, a path with one slash and
    no file extension is read as "A or B" and skipped; in a code span it
    counts. A sheng or .ps1 script name with at most one directory counts
    when no tracked file has that name; other names belong to AOSP tools.
    """
    known = known_paths(tracked) if known is None else known
    for number, line in prose(text):
        line = URL.sub(" ", line)
        code = [span.span() for span in CODE.finditer(line)]
        seen = set()
        for match in PATH.finditer(line):
            ref = match[1].rstrip(".,:;)").rstrip("/")
            parts = ref.split("/")
            if any(c in ref for c in "*<>{}") or ref in seen or ref in EXTERNAL:
                continue
            in_code = any(start < match.start() < end for start, end in code)
            if not in_code and len(parts) == 2 and "." not in parts[1]:
                continue
            if parts[0] in top:
                parent = "/".join(parts[:-1])
                if ref not in known and parent in known:
                    seen.add(ref)
                    yield number, ref
            elif len(parts) == 2 and ref.endswith(SCRIPT_EXT) and parts[1] not in names and sheng_script(parts[1]):
                seen.add(ref)
                yield number, ref
        for match in SCRIPT.finditer(PATH.sub(" ", line)):
            ref = match[1]
            if ref not in names and ref not in seen and sheng_script(ref):
                seen.add(ref)
                yield number, ref


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--base", default="HEAD", help="Ignore links that were already broken at this revision")
    args = parser.parse_args()
    files = git("ls-files", "-z", "--cached", "--others", "--exclude-standard", "--", "*.md").decode().split("\0")
    baseline = set(git("ls-tree", "-r", "-z", "--name-only", args.base).decode().split("\0"))
    tracked = set(filter(None, git("ls-files", "-z", "--cached", "--others", "--exclude-standard").decode().split("\0")))
    tracked = {path for path in tracked if (ROOT / path).exists()}
    top = {path.split("/")[0] for path in tracked if "/" in path}
    names = {Path(path).name for path in tracked}
    known = known_paths(tracked)
    base_files = set(filter(None, baseline))
    base_names = {Path(path).name for path in base_files}
    base_known = known_paths(base_files)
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
        dangling = list(dangling_refs(text, tracked, top, names, known))
        if dangling and name in baseline:
            old = git("show", f"{args.base}:{name}").decode("utf-8")
            stale = {ref for _, ref in dangling_refs(old, base_files, top, base_names, base_known)}
        else:
            stale = set()
        findings.extend((name, line, f"missing file reference: {ref}") for line, ref in dangling if ref not in stale)
    for name, line, reason in findings:
        print(f"{name}:{line}: {reason}")
    print(f"Checked {checked} Markdown files. {len(findings)} findings.")
    return bool(findings)


if __name__ == "__main__":
    raise SystemExit(main())
