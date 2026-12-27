#!/usr/bin/env python3
"""Show the machine code of a program with its instructions named (#241).

    tools/disassemble.py build/ludo examples/rectangle/rectangle.ludo

`ludo code FILE.ludo` prints the compiler's instruction list with the bytes of each
instruction below it. This passes the bytes to objdump, of GNU binutils, and prints what each
one is. Its status is 1 where objdump reads "(bad)", or reads across the end of one of the
list's instructions: the bytes there are encoded wrong.
"""

import re
import subprocess
import sys
import tempfile

BYTES = re.compile(r"^    ([0-9a-f]{6})  ((?:[0-9a-f]{2} ?)+)$")
CODE = re.compile(r"^ *([0-9a-f]+):\t([0-9a-f ]+?) *\t(.*)$")


def disassembled(code):
    """Each machine instruction's offset, with its length and its text."""
    with tempfile.NamedTemporaryFile(suffix=".bin") as file:
        file.write(code)
        file.flush()
        shown = subprocess.run(["objdump", "-D", "-w", "-b", "binary", "-m", "i386:x86-64",
                                "-M", "intel", file.name],
                               capture_output=True, encoding="utf-8", check=True).stdout
    found = {}
    for line in shown.splitlines():
        match = CODE.match(line)
        if match:
            found[int(match[1], 16)] = (len(match[2].split()), match[3])
    return found


def main():
    if len(sys.argv) != 3:
        print("usage: disassemble.py LUDO FILE.ludo", file=sys.stderr)
        return 2
    listed = subprocess.run([sys.argv[1], "code", sys.argv[2]], capture_output=True,
                            encoding="utf-8")
    if listed.returncode != 0:
        sys.stderr.write(listed.stderr)
        return listed.returncode
    parts = []  # the text above some bytes, and the bytes
    for line in listed.stdout.splitlines():
        match = BYTES.match(line)
        if not match:
            parts.append([line, b""])
        else:
            parts[-1][1] += bytes.fromhex(match[2])
    machine = disassembled(b"".join(code for _, code in parts))
    offset = 0
    wrong = 0
    for text, code in parts:
        print(text)
        end = offset + len(code)
        while offset < end:
            length, shown = machine.get(offset, (1, "(bad): inside another instruction"))
            wrong += "(bad)" in shown or offset + length > end
            print(f"    {offset:06x}  {shown}")
            offset += length
        offset = end
    if wrong:
        print(f"disassemble: {wrong} instruction(s) are wrong", file=sys.stderr)
    return 1 if wrong else 0


if __name__ == "__main__":
    sys.exit(main())
