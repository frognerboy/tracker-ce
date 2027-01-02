#!/usr/bin/env python3
"""Usage: stubs.py OUT.S LINK COMMAND...

Links once to see what is missing, and writes empty stand-ins for it: functions that
return 0, and zeroed memory for objects.
"""
import re
import subprocess
import sys

out, command = sys.argv[1], sys.argv[2:]
log = subprocess.run(command + ["-Wl,--no-demangle", "-o", "/dev/null"],
                     capture_output=True, text=True).stderr
names = sorted(set(re.findall(r"undefined reference to [`']([^']+)'", log)))
demangled = subprocess.run(["c++filt"], input="\n".join(names), capture_output=True,
                           text=True).stdout.splitlines()

with open(out, "w") as f:
    f.write('.section .note.GNU-stack,"",@progbits\n')
    for name, plain in zip(names, demangled):
        f.write(f".globl {name}\n")
        if "(" in plain:
            f.write(f".text\n{name}: xorl %eax, %eax\nret\n")
        else:
            f.write(f".bss\n.balign 32\n{name}: .zero 65536\n")
print(f"{len(names)} stand-ins")
