#!/usr/bin/env bash
# GNU Bash 5.3.20. The build host runs the generators. Native runs the shell.
set -euo pipefail
cd "$(dirname "$0")/../../.."
root=$PWD
recipe=$root/ports/bash/5.3.20
out=$root/build/bash
cache=$out/upstream
lib=${NIXSPAN_LIBDIR:?Set NIXSPAN_LIBDIR to your private Native SDK}
[[ $lib == /* && -f $lib/probe.exe && ! -L $out && ! -L $cache ]]
mkdir -p "$cache"
work=$(mktemp -d "$out/package.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
export LC_ALL=C
echo "33a97d9e2fa006125ad9fbc670786da162887f4690bacbd7dea274a77e97c0cb  $recipe/upstream.sha256" | sha256sum -c -
while read -r sum file; do
    if [[ ! -f $cache/$file ]]; then
        case "$file" in
            bash-5.3.tar.gz) rel=$file ;;
            bash53-0[0-9][0-9]) rel=bash-5.3-patches/$file ;;
            *) exit 1 ;;
        esac
        curl --proto '=https' --proto-redir '=https' -fsSL --retry 2 \
            "https://ftp.gnu.org/gnu/bash/$rel" -o "$work/$file"
        (cd "$work"; printf '%s  %s\n' "$sum" "$file" | sha256sum -c -)
        mv "$work/$file" "$cache/$file"
    fi
    [[ ! -L $cache/$file ]]
done < "$recipe/upstream.sha256"
(cd "$cache"; sha256sum -c "$recipe/upstream.sha256")
tar xzf "$cache/bash-5.3.tar.gz" -C "$work"
cd "$work/bash-5.3"
for n in {001..020}; do
    patch --batch --forward --fuzz=0 -s -p0 < "$cache/bash53-$n"
done
patch --batch --forward --fuzz=0 -s -p0 < "$recipe/drive-root.patch"
# Check that building never rewrites the upstream shell or Readline sources.
sha256sum shell.c execute_cmd.c parse.y jobs.c nojobs.c lib/readline/{readline,rltty,complete,display}.c > "$work/pristine"

unset CPP CXX LDFLAGS LIBS MAKEFLAGS MAKEFILES C_INCLUDE_PATH CPATH
export CC=$root/tools/cross/nixspan-cc CC_FOR_BUILD=${CC_FOR_BUILD:-gcc}
export AR=${AR:-llvm-ar} RANLIB=${RANLIB:-llvm-ranlib} NM=${NM:-llvm-nm} STRIP=${STRIP:-llvm-strip}
export CFLAGS_FOR_BUILD='-O1 -std=gnu17' CFLAGS='-Os -fno-strict-aliasing'
if [[ $(uname -s) == MSYS_NT* ]]; then
    # Bash runs POSIX generators, including a pipe size probe, on the host.
    CC_FOR_BUILD=/usr/bin/gcc
fi
export CONFIG_SITE=/dev/null

# Nixspan's startup code requires its own environment implementation.
# Check the linker diagnostic rather than inheriting the cross default.
if "$CC" "$root/tests/bash-getenv-probe.c" -o "$work/redefine.exe" > "$work/link.log" 2>&1 ||
   ! grep -Fq 'duplicate symbol: getenv' "$work/link.log"; then
    cat "$work/link.log" >&2
    exit 1
fi
export bash_cv_getenv_redef=no
# Verified by tests/cross-sdk.c on the matching Windows runtime.
export bash_cv_dev_stdin=absent bash_cv_dev_fd=absent bash_cv_func_sigsetjmp=present
export bash_cv_getcwd_malloc=yes bash_cv_wexitstatus_offset=8
# Select integer wait status, termios and the bundled termcap definitions.
export CPPFLAGS='-D_POSIX_VERSION=0 -D_POSIX_SOURCE=1 -DNEED_EXTERN_PC=1'
./configure --host=x86_64-pc-windows-msvc --build="$(sh support/config.guess)" --prefix=/usr \
    --enable-minimal-config --enable-readline --enable-history --enable-prompt-string-decoding \
    --enable-alias --enable-array-variables --enable-multibyte --without-bash-malloc \
    --enable-arith-for-command --enable-dparen-arithmetic --enable-cond-command --enable-cond-regexp \
    --enable-brace-expansion --enable-directory-stack --enable-extended-glob --enable-casemod-expansions \
    --enable-progcomp --enable-select --enable-job-control --disable-nls --disable-threads --disable-rpath --disable-function-import
grep -qx '#define HAVE_WCSWIDTH 1' config.h
grep -qx '#define JOB_CONTROL 1' config.h
if grep -q '^#define JOB_CONTROL_MISSING' config.h; then exit 1; fi
grep -Eq '^JOBS_O[[:space:]]*=[[:space:]]*jobs[.]o$' Makefile

# MSVC's linker driver maps -lfoo to foo.lib. GNU Make already built libfoo.a.
checks='-Werror=implicit-function-declaration -Werror=int-conversion -Werror=incompatible-pointer-types'
checks+=' -Werror=pointer-to-int-cast -Werror=int-to-pointer-cast -Werror=pointer-integer-compare'
checks+=' -Wno-error=incompatible-pointer-types-discards-qualifiers -Wno-parentheses'
make -j"${NUMBER_OF_PROCESSORS:-1}" -s bash.exe MAKEFILES="$recipe/rules.mk" CFLAGS="$CFLAGS $checks" \
    BUILTINS_LIB=./builtins/libbuiltins.a GLOB_LIB=./lib/glob/libglob.a SHLIB_LIB=./lib/sh/libsh.a \
    READLINE_LIB=./lib/readline/libreadline.a HISTORY_LIB=./lib/readline/libhistory.a \
    TILDE_LIB=./lib/tilde/libtilde.a
sha256sum -c "$work/pristine"
"${READOBJ:-llvm-readobj}" --file-headers --coff-imports --coff-load-config bash.exe |
    awk '$1 == "Subsystem:" && $2 == "IMAGE_SUBSYSTEM_NATIVE" { native=1 }
         $1 == "Name:" { count++; print; if(tolower($2) != "ntdll.dll") bad=1 }
         $1 == "GuardCFCheckDispatch:" && $2 ~ /^0x[1-9a-fA-F]/ { cfg=1 }
         $1 == "SecurityCookie:" && $2 ~ /^0x[1-9a-fA-F]/ { cookie=1 }
         END { exit !native || !cfg || !cookie || count!=1 || bad }'
image=bash.exe
if [[ ${NIXSPAN_SHELL_MODULES:-0} == 1 ]]; then image=bash.nx.dll; fi
mv bash.exe "$out/$image"
echo "Built $out/$image"
