#!/usr/bin/env bash
if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../tools/quiet-build.sh" "$0" "$@"
fi
# Run upstream documentation generators with the Windows build host's Perl.
set -euo pipefail
cd "$(dirname "$0")/../.."
root=$PWD
work=$(mktemp -d "$root/build/man-render.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
export SOURCE_DATE_EPOCH=1704067200
(
    cd build
    for name in curl-8.24.0.tar.xz wget-1.25.0.tar.gz; do
        digest=$(awk -v path="upstream/$name" '$2 == path { print $1 }' ../ports/manuals/sources.txt)
        echo "$digest  upstream/$name" | sha256sum -c -
    done
    tar -xf upstream/curl-8.24.0.tar.xz -C "$work" curl-8.24.0/{docs/cmdline-opts,include/curl,scripts/managen}
    tar -xf upstream/wget-1.25.0.tar.gz -C "$work" wget-1.25.0/doc
)
(
    cd "$work/curl-8.24.0/docs/cmdline-opts"
    make --no-print-directory -f - <<'MAKE'
include Makefile.inc
all:
	perl ../../scripts/managen -d . -I ../../include mainpage $(DPAGES) > ../../../curl.1
MAKE
)
(
    cd "$work/wget-1.25.0/doc"
    perl texi2pod.pl -D VERSION=1.25.0 wget.texi wget.pod
    perl -MPod::Man -e 'Pod::Man->new(center => "GNU Wget", release => "GNU Wget 1.25.0")->parse_from_file("wget.pod")' > ../../wget.1
)
python.exe -B ports/manuals/pages.py "$(cygpath -aw "$work")"
