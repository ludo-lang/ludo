#!/usr/bin/env python3
"""Check the ludo skill's diagnostic table against the bootstrap compiler.

The table is .agents/skills/ludo/references/errors.md: one row per (code,
message) the frontend can emit, each with a Write an agent copies. A table an
agent trusts has to move with the compiler, so per ADR-0051 §6 it ships with
this checker.

Without arguments it checks coverage both ways, reading the sources:

  - every (code, message) the frontend emits has a row, so a new diagnostic
    cannot land with no entry;
  - every row names a (code, message) the frontend still emits, so a deleted or
    reworded diagnostic cannot leave a stale row.

With a path to a built `ludo`, it also runs tools/error_table_cases.py: each
case's broken program must produce its row's diagnostic, and its fix must check
clean. `make test` passes the binary it built.

WHAT THIS CANNOT CHECK

That a row's Cause is the right explanation, or that its Write is the best fix
rather than merely one that compiles. Those are the author's judgement. A row
with no case is reported, not failed: some diagnostics need a construct the
bootstrap does not check yet.
"""

import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
TABLE = ROOT / ".agents/skills/ludo/references/errors.md"
FRONTEND = ROOT / "src/frontend"

# parse-syntax also reports an expected token's name; one row covers them all.
TOKEN_NAME_ROW = "a token's name"


def emitted():
    """The (code, message) pairs the frontend can emit."""
    pairs = set()
    check = "".join(path.read_text() for path in sorted(FRONTEND.glob("check*.c")))
    for m in re.finditer(r'ludo_check_report(?:_type|_text)?\(\s*c,\s*[^,]+,\s*"(bootstrap:[^"]+)",\s*((?:"[^"]*"\s*)+)', check):
        pairs.add((m.group(1), "".join(re.findall(r'"([^"]*)"', m.group(2)))))
    modules = (FRONTEND / "modules.c").read_text()
    for m in re.finditer(r'refuse\([^"]*"(bootstrap:[^"]+)",\s*((?:"[^"]*"\s*)+)', modules):
        pairs.add((m.group(1), "".join(re.findall(r'"([^"]*)"', m.group(2)))))
    parser = (FRONTEND / "parser.c").read_text()
    for m in re.finditer(r'diagnostic_at\([^"]*"(bootstrap:[^"]+)",\s*((?:"[^"]*"\s*)+)', parser):
        pairs.add((m.group(1), "".join(re.findall(r'"([^"]*)"', m.group(2)))))
    for m in re.finditer(r'error\(p, "([^"]+)"\)', parser):
        pairs.add(("bootstrap:parse-syntax", m.group(1)))
    if "ludo_token_kind_name(kind)" in parser:
        pairs.add(("bootstrap:parse-syntax", TOKEN_NAME_ROW))
    names = dict(re.findall(r'case LUDO_LEX_([A-Z0-9_]+):\s*return "([^"]+)";',
                            (FRONTEND / "lexer.c").read_text()))
    for kind, code in re.findall(r'case LUDO_LEX_([A-Z0-9_]+):\s*return "(bootstrap:lex-[^"]+)";', parser):
        pairs.add((code, names[kind]))
    return pairs


def rows():
    """The (code, message) pairs the table has rows for."""
    pairs = set()
    for line in TABLE.read_text().splitlines():
        m = re.match(r"\| `(bootstrap:[a-z0-9-]+)` — (.+?) \|", line)
        if m:
            message = m.group(2)
            if message.startswith(TOKEN_NAME_ROW):
                message = TOKEN_NAME_ROW
            pairs.add((m.group(1), message))
    return pairs


def diagnostics(ludo, program):
    """What `ludo check` says of a source, or of {path: source} by its main.ludo."""
    files = program if isinstance(program, dict) else {"main.ludo": program}
    with tempfile.TemporaryDirectory() as directory:
        for name, source in files.items():
            path = Path(directory, name)
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(source)
        out = subprocess.run([ludo, "check", str(Path(directory, "main.ludo"))],
                             capture_output=True, text=True)
    return [json.loads(line) for line in out.stderr.splitlines() if line.startswith("{")]


def run_cases(ludo, table):
    sys.dont_write_bytecode = True  # leave no __pycache__ in tools/
    sys.path.insert(0, str(ROOT / "tools"))
    from error_table_cases import CASES

    findings, covered = [], set()
    for code, message, seen, write in CASES:
        got = diagnostics(ludo, seen)
        if code is None:
            if got:
                findings.append(f"silence now diagnosed ({message}): update the table's note, "
                                f"then move this case to a row: {got[0]['code']}")
        else:
            covered.add((code, message))
            if (code, message) not in table:
                findings.append(f"case has no row: {code} — {message}")
            first = got[0] if got else None
            if code.startswith("bootstrap:lex-"):
                hit = any(d["code"] == code for d in got)
            elif message == TOKEN_NAME_ROW:
                hit = first is not None and first["code"] == code
            else:
                hit = (first is not None and first["code"] == code
                       and first["message"].startswith(message))
            if not hit:
                shown = f"{first['code']} — {first['message']}" if first else "nothing"
                findings.append(f"seen does not raise {code} — {message}; got {shown}")
        fixed = diagnostics(ludo, write)
        if fixed:
            findings.append(f"write for {code or message} is not clean: "
                            f"{fixed[0]['code']} — {fixed[0]['message']}")
    return findings, covered


def main(argv):
    table, source = rows(), emitted()
    findings = [f"no row for {c} — {m}" for c, m in sorted(source - table)]
    findings += [f"stale row: {c} — {m}" for c, m in sorted(table - source)]
    if len(argv) > 1:
        case_findings, covered = run_cases(argv[1], table)
        findings += case_findings
        for code, message in sorted(table - covered):
            print(f"NOTE  no case: {code} — {message}")
    for finding in findings:
        print(f"FINDING  {finding}")
    if findings:
        return 1
    ran = " and every case" if len(argv) > 1 else ""
    print(f"Error table: {len(table)} rows agree with the frontend{ran}.")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
