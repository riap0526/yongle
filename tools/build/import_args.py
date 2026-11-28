"""Writes the table of how many bytes of stack arguments the functions of some Windows DLLs take, from the
toolchain's 32-bit import libraries (a __stdcall function's symbol there is "_Name@N").

    python -I import_args.py <llvm-nm> <the toolchain's lib folder> <output file> <dll> [<dll> ...]

The output is the body of a C array, one line per function, sorted by name as strcmp sorts:
    {"kernel32!HeapAlloc", 12},
A function whose symbol has no "@N" (a __cdecl one) is left out; one that appears with two different N stops the
build.
"""
import os
import re
import subprocess
import sys


def main():
    nm, lib, out = sys.argv[1:4]
    rows = {}
    for dll in sys.argv[4:]:
        path = os.path.join(lib, 'lib' + dll + '.a')
        if not os.path.isfile(path):
            sys.exit(f'import_args: no import library {path}')
        text = subprocess.run([nm, path], capture_output=True, text=True, check=True).stdout
        for m in re.finditer(r'^[0-9a-fA-F]* T _([A-Za-z_][A-Za-z0-9_]*)@(\d+)$', text, re.M):
            key, n = f'{dll}!{m.group(1)}', int(m.group(2))
            if rows.setdefault(key, n) != n:
                sys.exit(f'import_args: {key} has {rows[key]} and {n} bytes of arguments')
    if not rows:
        sys.exit('import_args: no function found')
    body = ''.join(f'{{"{k}", {rows[k]}}},\n' for k in sorted(rows, key=lambda s: s.encode('ascii')))
    os.makedirs(os.path.dirname(out), exist_ok=True)
    if not os.path.isfile(out) or open(out, encoding='ascii').read() != body:
        open(out, 'w', encoding='ascii', newline='\n').write(body)


main()
