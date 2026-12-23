#!/usr/bin/env python3
"""docs/bugs.md must list every fix in src/fixes/fixes.c, and nothing that is not there.

- every fix is named by exactly one row of the summary table, and every --fix ID in the table exists;
- a row with a fix is not also "planned" or "left alone", and every row says one of the three;
- every row links to an entry that exists, and every D and Q entry has a row;
- every address a fix hooks appears in the page;
- the number of fixes in the text is the real one.
"""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
bugs = (ROOT / "docs" / "bugs.md").read_text(encoding="utf-8")
source = (ROOT / "src" / "fixes" / "fixes.c").read_text(encoding="utf-8")
errors = []

fix_table = source[source.index("FIXES[] = {"):]
fixes = re.findall(r'^\s*\{ "(\w+)",\s*"', fix_table[:fix_table.index("\n};")], re.M)
hooks = re.findall(r'\{ "(\w+)", "([\w.]+)", \w+, (0x[0-9A-F]+), (0x[0-9A-F]+), \w+,', source)
summary = bugs[bugs.index("## Summary"):bugs.index("## The confirmed and reported defects")]
rows = re.findall(r"^\| \[([^\]]+)\]\(#([^)]+)\) \| (.*?) \| (.*?) \| (.*) \| (.*?) \|$", summary, re.M)


def slug(title):
    title = re.sub(r"[*`]", "", title.strip().lower())
    return re.sub(r"[^\w\- ]", "", title).replace(" ", "-")


if len(rows) != len(re.findall(r"^\| ", summary, re.M)) - 1:      # the header row
    errors.append("a summary row is not in the form | [ID](#entry) | status | program | defect | fix |")
named = [f for row in rows for f in re.findall(r"--fix (\w+)", row[5])]
for fix in fixes:
    if fix not in named:
        errors.append(f"fix {fix} has no row in the summary table")
for fix in sorted(set(named) - set(fixes)):
    errors.append(f"the table names --fix {fix}, which fixes.c does not have")
for ident, _, _, _, _, fix in rows:
    kinds = ("--fix " in fix) + fix.startswith("planned") + fix.startswith(("left alone", "none", "open"))
    if kinds != 1:
        errors.append(f"{ident}: the last column must be a fix, 'planned: ...' or 'left alone', not '{fix}'")
    if ident in fixes and "--fix " not in fix:
        errors.append(f"{ident} has a fix, but its row says '{fix}'")

headings = re.findall(r"^#{2,4} (.*)$", bugs, re.M)
slugs = {slug(h) for h in headings}
for ident, link, *_ in rows:
    if link not in slugs:
        errors.append(f"{ident}: no entry #{link}")
listed = {row[0] for row in rows}
for h in headings:
    m = re.match(r"([DQ]\d+[A-Za-z]*)(?: to [DQ]\d+)?\. ", h)
    if m and m[1] not in listed:
        errors.append(f"the entry '{h}' has no row in the summary table")

text = bugs.lower()
for fix, program, seg, ip in hooks:
    seg, ip = int(seg, 16), int(ip, 16)
    forms = {f"{ip:04x}", f"{ip:05x}", f"{seg * 16 + ip:04x}", f"{seg * 16 + ip:05x}"}
    if not any(re.search(rf"(?<![0-9a-f]){f}(?![0-9a-f])", text) for f in forms):
        errors.append(f"fix {fix} hooks {program} {seg:04X}:{ip:04X}, which the page never mentions")

options = re.findall(r'"(\w+)"', re.search(r"static int is_option.*", source)[0])       # off unless named
on = len(fixes) - len(set(options) & set(fixes))
count = re.search(r"^(\d+) fixes \((\d+) registered", bugs, re.M)
if not count or (int(count[1]), int(count[2])) != (on, len(fixes)):
    errors.append(f"the page should say {on} fixes ({len(fixes)} registered")

for e in errors:
    print("FAIL", e)
print(f"{len(fixes)} fixes, {len(hooks)} hooks, {len(rows)} rows, {len(errors)} errors")
raise SystemExit(bool(errors))
