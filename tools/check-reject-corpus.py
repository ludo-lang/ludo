#!/usr/bin/env python3
"""Hold the reject corpus, its index and the spec together.

    python3 tools/check-reject-corpus.py            # spec <-> index <-> files
    python3 tools/check-reject-corpus.py build/ludo # and replay every case

How to add a case is written once, at the top of
src/frontend/tests/reject/INDEX. Three things are findings:

  * a spec clause whose wording says a program is an error, with no index line;
  * an index line, a case file and a `rejects:` header that disagree, or a line
    still waiting for a band that has landed;
  * a case whose diagnostics are not exactly the ones its header expects.

The clause scan reads wording (CUES), so a clause that rejects by silence
("There is no `X`.") is not found by it. Such a clause may still be indexed,
and must be to have a case.
"""

import json
import pathlib
import re
import subprocess
import sys
from collections import Counter

ROOT = pathlib.Path(__file__).resolve().parent.parent
SPEC = ROOT / "docs/spec"
CORPUS = ROOT / "src/frontend/tests/reject"
INDEX = CORPUS / "INDEX"

CUES = re.compile(
    r"compile errors?|(?:parse|syntax) error|MUST reject|MUST be rejected"
    r"|(?:is|are) (?:\*\*)?(?:itself )?an error"
    r"|(?:is|are)\*{0,2} \*{0,2}not\*{0,2} (?:itself )?legal|legal only|illegal"
    r"|MUST NOT|MAY NOT|may not be|(?:is|are) \*{0,2}(?:rejected|refused)"
)
CLAUSE = re.compile(r"(?:#{2,4} |\*\*)(\d+(?:\.\d+[a-z]?)*)\b")
# The keys ch7 owes on a compile message; `entity` is owed by the checker's.
OWED = ("version", "producer", "severity", "code", "primary", "message")
PLACE = r"(?:(\S+):)?(\d+):(\d+)-(\d+):(\d+)"
EXPECT = re.compile(rf"^-- expect: (\S+) {PLACE}(?: (.+))?$")
SECOND = re.compile(rf"^-- second: {PLACE}$")
WAITING = ("band1", "band2", "band3", "band4", "band5", "band6")
STATUSES = ("case", "none", "unscheduled") + WAITING

findings = []


def finding(text):
    findings.append(text)


def spec_clauses():
    """{(chapter, clause): says a program is an error}, one entry per clause."""
    clauses = {}
    for path in sorted(SPEC.glob("0[1-8]-*.md")):
        chapter = "ch" + path.name[1]
        current = None
        for line in path.read_text(encoding="utf-8").splitlines():
            m = CLAUSE.match(line)
            if m:
                current = (chapter, m.group(1))
                clauses.setdefault(current, [])
            if current:
                clauses[current].append(line)
    # Each chapter's 0.2 defines the RFC 2119 words; it uses none of them.
    return {k: k[1] != "0.2" and bool(CUES.search(" ".join(v))) for k, v in clauses.items()}


def read_index():
    """({clause: [(status, rest)]}, the bands that have landed)."""
    index, landed = {}, set()
    for number, line in enumerate(INDEX.read_text(encoding="utf-8").splitlines(), 1):
        fields = line.split(None, 3)
        if not fields or line.startswith("#"):
            continue
        if fields[0] == "landed":
            landed.update(line.split()[1:])
        elif len(fields) == 4 and fields[2] in STATUSES:
            index.setdefault((fields[0], fields[1]), []).append((fields[2], fields[3]))
        else:
            finding(f"INDEX:{number}: want `<chapter> <clause> <status> <files or reason>`: {line}")
    return index, landed


def entry_of(name):
    """The file a case is run on: itself, or the main.ludo of its directory."""
    path = CORPUS / name
    return path / "main.ludo" if path.is_dir() else path


def place(entry, fields):
    """(file relative to the entry's directory, l1, c1, l2, c2)."""
    return (fields[0] or entry.name, *map(int, fields[1:]))


def read_case(name):
    """(clauses it rejects, expected diagnostics, whether recovery may add more)."""
    path = entry_of(name)
    clauses, expected, cascade = [], [], False
    for raw in path.read_bytes().split(b"\n"):
        line = raw.decode("utf-8", "replace")
        if not line.startswith("--"):
            break
        if line.startswith("-- rejects: "):
            clauses = [tuple(c.split(" §")) for c in line[len("-- rejects: "):].split(", ")]
        elif line.startswith("-- cascade"):
            cascade = True
        elif line.startswith("-- expect"):
            m = EXPECT.match(line)
            if m:
                expected.append((m[1], place(path, m.group(2, 3, 4, 5, 6)), m[7], ()))
            else:
                finding(f"{name}: want `-- expect: CODE [FILE:]L:C-L:C [ENTITY]`: {line}")
        elif line.startswith("-- second"):
            m = SECOND.match(line)
            if m and expected:
                code, where, entity, others = expected.pop()
                expected.append((code, where, entity, (*others, place(path, m.groups()))))
            else:
                finding(f"{name}: want `-- second: [FILE:]L:C-L:C` after an `expect`: {line}")
    if not clauses or not expected:
        finding(f"{name}: a case opens with `-- rejects:` and `-- expect:` lines")
    return clauses, expected, cascade


def check_index(cases):
    spec = spec_clauses()
    index, landed = read_index()
    for clause, rejects in spec.items():
        if rejects and clause not in index:
            finding(f"{' §'.join(clause)} says a program is an error and has no INDEX line")
    indexed = set()
    for clause, lines in index.items():
        name = " §".join(clause)
        if clause not in spec:
            finding(f"INDEX: {name} is not a clause of the spec")
        for status, rest in lines:
            if status == "case":
                indexed.update((clause, file) for file in rest.split())
            elif status in landed:
                finding(f"INDEX: {name} still waits for {status}, which has landed: {rest}")
    headers = {(clause, name) for name, case in cases.items() for clause in case[0]}
    for clause, file in sorted(indexed - headers):
        finding(f"INDEX: {' §'.join(clause)} names {file}, whose `rejects:` header does not")
    for clause, file in sorted(headers - indexed):
        finding(f"{file} rejects {' §'.join(clause)}, whose INDEX line does not name it")
    return index


def line_column(source, offset):
    """1-based line and byte column: what a header writes for a byte offset."""
    before = source[:offset]
    return before.count(b"\n") + 1, offset - (before.rfind(b"\n") + 1) + 1


def written(entry, location):
    """A JSON location the way a header writes it."""
    path = pathlib.Path(location["name"])
    source = path.read_bytes()
    start, end = location["offset"], location["offset"] + location["length"]
    file = path.relative_to(entry.parent).as_posix()
    return (file, *line_column(source, start), *line_column(source, end))


def shown(where):
    file, l1, c1, l2, c2 = where
    return f"{file}:{l1}:{c1}-{l2}:{c2}"


def replay(ludo, name, case):
    """Compare the driver's own stderr, so ch7's rendering is what is tested."""
    _, expected, cascade = case
    entry = entry_of(name)
    run = subprocess.run([ludo, "check", str(entry)], capture_output=True, timeout=60)
    if run.returncode != 1:
        finding(f"{name}: exit status {run.returncode}, want 1: {run.stderr[-400:]!r}")
        return
    got = []
    for line in run.stderr.splitlines():
        try:
            message = json.loads(line.decode("utf-8"))
        except ValueError as error:
            finding(f"{name}: not a UTF-8 JSON line ({error}): {line!r}")
            continue
        code = message.get("code", "")
        missing = [key for key in OWED if not message.get(key)]
        if ":check-" in code and not message.get("entity"):
            missing.append("entity")
        if missing:
            finding(f"{name}: {code} carries no {', '.join(missing)}: {line!r}")
            continue
        others = message.get("secondary", [])
        if not all(other.get("note") for other in others):
            finding(f"{name}: {code} has a second location with no note: {line!r}")
        got.append((code, written(entry, message["primary"]), message.get("entity"),
                    tuple(written(entry, other) for other in others)))
    # ch7 1.2: order is not owed, so a case compares sets, with repeats.
    missed, extra = Counter(expected) - Counter(got), Counter(got) - Counter(expected)
    for what, diagnostics in (("not reported", missed), ("unexpected", {} if cascade else extra)):
        for code, where, entity, others in diagnostics:
            seconds = "".join(f", second: {shown(other)}" for other in others)
            finding(f"{name}: {what}: {code} {shown(where)} {entity or ''}".rstrip() + seconds)
    if missed and cascade:
        finding(f"{name}: reported instead: {sorted(got, key=str)}")


def main():
    names = sorted(p.name for p in CORPUS.iterdir() if p.is_dir() or p.suffix == ".ludo")
    cases = {name: read_case(name) for name in names}
    index = check_index(cases)
    if len(sys.argv) > 1:
        for name, case in cases.items():
            replay(sys.argv[1], name, case)
    for text in findings:
        print("FINDING ", text)
    if findings:
        sys.exit(1)
    statuses = Counter(status for lines in index.values() for status, _ in lines)
    waiting = sum(statuses[band] for band in WAITING)
    replayed = "replayed" if len(sys.argv) > 1 else "indexed"
    print(
        f"Reject corpus: {len(cases)} cases {replayed}; {statuses['case']} clauses covered, "
        f"{waiting} waiting for a band, {statuses['unscheduled']} unscheduled, "
        f"{statuses['none']} that reject no program."
    )


if __name__ == "__main__":
    main()
