# Source in an isolated Windows build shell. Only the build tools use MSYS2.
package_host_tools(){
    local host=$1
    local extra=$PWD/build/win-tools-src
    mkdir -p "$host"
    (
        cd "$extra"
        sha256sum -c <<'SUM'
7439ca784a9909e0730a513d3aff15852c3b292ac85053fa2dd7a2a19c1ce04c  bison-3.8.2-5-x86_64.pkg.tar.zst
b561e8871c7599502d9fae7196ee965b3fed3d7af09154eb8d2f5e4d9e5e5106  m4-1.4.21-1-x86_64.pkg.tar.zst
7902c8ce3d4dd69a0f5e98dc9d5c83c17b23314ba486169db57ef6e2835ce3b6  diffutils-3.12-1-x86_64.pkg.tar.zst
ac867944ae3ba31d50893acf8e77d03584cd8756a61d89778b8c8db8835e420b  perl-5.44.0-1-x86_64.pkg.tar.zst
SUM
        bsdtar -xf bison-3.8.2-5-x86_64.pkg.tar.zst -C "$host" usr/bin/bison.exe usr/share/bison
        bsdtar -xf m4-1.4.21-1-x86_64.pkg.tar.zst -C "$host" usr/bin/m4.exe
        bsdtar -xf diffutils-3.12-1-x86_64.pkg.tar.zst -C "$host" usr/bin
        bsdtar -xf perl-5.44.0-1-x86_64.pkg.tar.zst -C "$host" usr/bin usr/lib/perl5 usr/share/perl5
    )
    (local work="$host"; source tools/host/make-patch.sh)
    local perl=$host/usr
    export PATH="$host/usr/bin:$PATH"
    export PERL5LIB="$perl/lib/perl5/core_perl:$perl/share/perl5/core_perl:$perl/lib/perl5/vendor_perl:$perl/share/perl5/vendor_perl"
    export BISON_PKGDATADIR="$host/usr/share/bison" M4="$host/usr/bin/m4.exe"
    # Package recipes also run Python via a portable Windows interpreter.
    printf '%s\n' '#!/usr/bin/bash' 'exec python.exe "$@"' > "$host/usr/bin/python3"
    perl -MFile::Spec -e 'print "Perl $^V\n"'
    bison --version
    python.exe -B -c 'import sys; assert sys.platform=="win32" and sys.version_info>=(3,12)'
}
