#!/usr/bin/env python3
"""
Create a module definition (.def) file for a MinGW DLL that exports all
external symbols of its object files except template/inline instantiations
of third-party header libraries (std, boost, ...).

Only COMDAT symbols (sections ".text$<sym>", ".rdata$...", ...) in the
excluded namespaces are dropped. Symbols in ordinary sections are real
out-of-line definitions of this library and are always exported, also when
they live in namespace std or boost (e.g. std::observer_ptr_base,
boost::filesystem::startsWith, boost::hash<arma::Mat<double>>
specializations); consumers cannot instantiate them from headers.

Background: a PE DLL can export at most 65535 symbols. With
--export-all-symbols, every COMDAT instantiation of std/boost templates is
exported too, which makes large libraries (libtoolkit) exceed this limit.
These instantiations do not need to be exported: every consumer creates
its own copy from the headers.

usage: win32_filtered_def.py NM CXXFILT OUTPUT_DEF DLL_NAME OBJECT_LIST_FILE
"""

import re
import subprocess
import sys

# top-level namespaces whose symbols are not exported
EXCLUDED_NAMESPACES = (
    "std::",
    "__gnu_cxx::",
    "__cxxabiv1::",
    "boost::",
    "arma::",
    "Eigen::",
)

MAX_EXPORTS = 65535

# nm symbol types that are exported: code, data, bss, read-only, weak
CODE_TYPES = set("TW")
DATA_TYPES = set("DBRV")

_SPECIAL_PREFIX = re.compile(
    r"^(typeinfo name for |typeinfo for |vtable for |VTT for |"
    r"construction vtable for |guard variable for |"
    r"non-virtual thunk to |virtual thunk to |covariant return thunk to |"
    r"reference temporary #\d+ for |TLS init function for |"
    r"TLS wrapper function for )"
)


def strip_return_type(name):
    """Drop a leading return type ("int foo<..>(..)" -> "foo<..>(..)").

    A return type precedes the qualified name, separated by a space at
    template nesting/parenthesis depth 0 before the first '('.
    """
    depth = 0
    last_split = -1
    for i, c in enumerate(name):
        if c in "<":
            depth += 1
        elif c in ">":
            depth -= 1
        elif c == "(":
            if depth == 0:
                break
            depth += 1
        elif c == ")":
            depth -= 1
        elif c == " " and depth == 0:
            # don't split inside "operator new" etc.
            if name[:i].endswith("operator"):
                continue
            last_split = i
    return name[last_split + 1:] if last_split >= 0 else name


def is_excluded(demangled):
    d = demangled
    while True:
        m = _SPECIAL_PREFIX.match(d)
        if not m:
            break
        d = d[m.end():]
    d = strip_return_type(d)
    return d.startswith(EXCLUDED_NAMESPACES)


def main():
    if len(sys.argv) != 6:
        sys.exit(__doc__)
    nm, cxxfilt, out_def, dll_name, objlist = sys.argv[1:]

    with open(objlist) as f:
        # TARGET_OBJECTS may contain non-object files, e.g. the precompiled
        # header (cmake_pch.hxx.gch) with the Makefile generator
        objects = [l.strip() for l in f
                   if l.strip().lower().endswith((".obj", ".o"))]

    symbols = {}  # name -> [is_data, is_comdat]
    # call nm in chunks to stay below command line limits
    for i in range(0, len(objects), 200):
        # sysv format: name|value|class|type|size|line|section
        out = subprocess.run(
            [nm, "-g", "--defined-only", "--no-sort", "-f", "sysv"]
            + objects[i:i + 200],
            check=True, stdout=subprocess.PIPE, universal_newlines=True
        ).stdout
        for line in out.splitlines():
            parts = line.split("|")
            if len(parts) != 7:
                continue
            name = parts[0].strip()
            t = parts[2].strip()
            section = parts[6].strip()
            if t not in CODE_TYPES and t not in DATA_TYPES:
                continue
            is_comdat = "$" in section or t == "W"
            e = symbols.setdefault(name, [False, True])
            if t in DATA_TYPES:
                e[0] = True
            # one strong (non-COMDAT) definition anywhere makes it ours
            e[1] = e[1] and is_comdat

    # x86_64 has no leading underscore; i686 does (pass it through as is,
    # c++filt -_ strips it for demangling)
    names = sorted(symbols)
    leading_us = bool(names) and all(n.startswith("_") for n in names[:50]) \
        and not any(n.startswith("_Z") for n in names[:50])
    demangled = subprocess.run(
        [cxxfilt] + (["-_"] if leading_us else []),
        input="\n".join(names) + "\n",
        check=True, stdout=subprocess.PIPE, universal_newlines=True
    ).stdout.splitlines()
    if len(demangled) != len(names):
        sys.exit("win32_filtered_def.py: c++filt output does not match input")

    kept = []
    n_strong_excl_ns = 0
    for name, dname in zip(names, demangled):
        if name.startswith((".", "__imp_", "_imp__", ".refptr.")):
            continue
        is_data, is_comdat = symbols[name]
        if is_excluded(dname):
            if is_comdat:
                continue
            n_strong_excl_ns += 1
        kept.append((name[1:] if leading_us else name, is_data))

    if len(kept) > MAX_EXPORTS:
        sys.exit("win32_filtered_def.py: %s would export %d symbols, more than the "
                 "PE limit of %d. Extend EXCLUDED_NAMESPACES or annotate exports."
                 % (dll_name, len(kept), MAX_EXPORTS))

    with open(out_def, "w") as f:
        f.write("LIBRARY \"%s\"\nEXPORTS\n" % dll_name)
        for name, is_data in kept:
            f.write("  %s%s\n" % (name, " DATA" if is_data else ""))

    print("%s: exporting %d of %d symbols (%d std/boost/... COMDAT instantiations "
          "omitted, %d own definitions in std/boost/... namespaces kept)"
          % (dll_name, len(kept), len(names), len(names) - len(kept),
             n_strong_excl_ns))


if __name__ == "__main__":
    main()
