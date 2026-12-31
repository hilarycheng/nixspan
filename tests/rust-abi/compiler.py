#!/usr/bin/env python3
"""Select the same compiler-builtins flags as the Native rustc build."""
import os
from pathlib import Path
import sys

args = sys.argv[1:]
target = Path(__file__).with_name('x86_64-unknown-nixspan.json').resolve()
if ('--crate-name' in args and args[args.index('--crate-name') + 1] == 'compiler_builtins'
        and '--target' in args and Path(args[args.index('--target') + 1]).resolve() == target):
    # Rust 1.97.1 couples compiler-builtins to unmangled-names. That feature
    # emits an ELF stack probe for Unix. Windows supplies the COFF intrinsics.
    flag = 'feature="unmangled-names"'
    if args.count(flag) != 1 or args[args.index(flag) - 1] != '--cfg':
        raise SystemExit('Unexpected compiler_builtins feature list')
    index = args.index(flag)
    del args[index - 1:index + 1]
os.execvp(args[0], args)
