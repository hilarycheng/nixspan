# Sourced by llvm.cmd packages inside the Windows build environment.
# Each invocation gets fresh host tools, a new installation and new ZIPs.
# Keep errexit active inside sourced recipes. The outer EXIT trap reports failures.
build_step(){
    local step=$1
    shift
    printf '%s\n' "$step" > "$stage_dir/current"
    "$@" > "$stage_dir/output" 2>&1
    rm -f -- "$stage_dir/output" "$stage_dir/current"
    printf 'NX-ACCEPT ["SUCCESS","%s",""]\n' "$step"
}

finish_build(){
    local rc=$1
    trap - EXIT
    if ((rc)) && [[ -s $stage_dir/current ]]; then
        local name
        read -r name < "$stage_dir/current"
        python.exe -B tools/packages/build_error.py "$name" "$rc" < "$stage_dir/output" ||
            printf 'NX-ACCEPT ["FAILED","%s","exit %d"]\n' "$name" "$rc"
    fi
    rm -rf -- "$host" "$stage_dir"
    exit "$rc"
}

package_sdk()(
    runtime
    source tools/utility-shells.sh
    fish_sdk
    sha256sum "$out/pool/"{nxpool,nxworker}.exe > "$host/pool.sha256"
    unset NX_UTILS
    source ports/utils/build.sh
    utils
)

package_native()(
    export MSYS2_ARG_CONV_EXCL='-Wl,;/subsystem:;/entry:;/nologo;/dll;/guard:;/noentry;/nodefaultlib;/out:;-D'
    export NIXSPAN_LIBDIR="$PWD/$sys/lib" NIXSPAN_CLANG=clang
    export NIXSPAN_RESOURCE_DIR=$(clang -print-resource-dir)
    export CC_FOR_BUILD=/usr/bin/gcc
    local recipe
    for recipe in libm/1.2.6 libarchive/3.8.11 openssl/3.6.3 libcurl/8.24.0 pacman/7.1.0 \
        bash/5.3.20 openssh/10.6p2 ncurses/6.6 nano/9.3 make/4.4.1 gawk/5.3.2 jq/1.8.2 \
        bzip2/1.0.8 pkgconf/2.5.1 bc/1.07.1 pngcrush/1.8.13 popt/1.19 rsync/3.5.2 \
        zsh/5.9.2 libevent/2.1.13 tmux/3.8a sqlite/3.55.0 slang/2.3.3 newt/0.52.25 \
        groff/1.25.0 gdbm/1.26 libpipeline/1.5.8 man-db/2.13.3; do
        if [[ $recipe == bash/* ]]; then
            NIXSPAN_SHELL_MODULES=1 build_step "${recipe%%/*}" bash "ports/$recipe/build.sh"
        else
            build_step "${recipe%%/*}" bash "ports/$recipe/build.sh"
        fi
    done
    build_step vim-native bash ports/vim/9.1.1230/native.sh
    build_step openssl-socket bash ports/openssl/3.6.3/build.sh socket
    build_step python bash ports/python/3.14.11/build.sh
    build_step git bash ports/git/2.56.1/windows.sh
)

package_shells()(
    build_step manuals bash ports/manuals/build.sh
    source tools/utility-shells.sh
    build_step fish fish_module
    native=$out/utility-shells build_step bash-module shell_module bash build/bash/bash.nx.dll
)

package_console()(
    mkdir -p "$out/ports"
    build_step info-zip source ports/info-zip/3.0/build.sh
    build_step less source ports/less/668/build.sh
    build_step ripgrep python.exe -B ports/ripgrep/16.0.0/build.py
    build_step fd python.exe -B ports/fd/10.5.2/build.py
    build_step fzf python.exe -B ports/fzf/0.74.5/build.py
    build_step compression python.exe -B ports/compression/build.py
    build_step neovim python.exe -B ports/neovim/0.12.7/build.py
    unset MSYS2_ARG_CONV_EXCL
    local recipe
    for recipe in htop/3.5.3 downloads 7zip/26.06 dos2unix/7.5.7 vim/9.1.1230; do
        build_step "${recipe%%/*}" bash "ports/$recipe/build.sh"
    done
    source tools/network-clients.sh
    build_step network-clients network_clients "$out/ports"
    build_step nc-loopback python.exe -B tests/nc-loopback.py "$out/ports/nc.exe"
    build_step telnet-pipe python.exe -B tests/telnet-pipe.py "$out/ports/telnet.exe"
    build_step busybox bash ports/busybox-w32/FRP-6354-g5f09fb446/build.sh utilities
    cp --remove-destination build/clients/stage/{diff,patch,gzip,gunzip,unzip,ttysize}.exe \
        build/clients/stage/busybox-utilities-LICENSE "$out/ports/"
)

package_windows()(
    local tag=${NIXSPAN_RELEASE_TAG:?Run tools/release.py build through MINI}
    [[ -f build/identity.json && ! -e build/runtime-hashes.json ]]
    python.exe -B tools/packages/rules.py preflight
    local prefix=build/pooltest-base-$tag release=build/releases-$tag
    local split=$release-split
    [[ ! -e $prefix && ! -L $prefix && ! -e $release && ! -L $release && ! -e $split && ! -L $split ]] ||
        { echo "Use a new NIXSPAN_RELEASE_TAG" >&2; exit 1; }
    export NIXSPAN_LLVM_HOST=${NIXSPAN_LLVM_HOST:-build/llvm-host}
    export RUSTUP_NO_UPDATE_CHECK=1 CARGO_NET_OFFLINE=true PYTHONDONTWRITEBYTECODE=1 LC_ALL=C
    export PATH="$PWD/$tools:$PATH"
    host=$(mktemp -d "$PWD/build/host.XXXXXXXX")
    stage_dir=$(mktemp -d "$PWD/build/stages.XXXXXXXX")
    trap 'finish_build "$?"' EXIT
    source tools/host/packages.sh
    build_step host-tools package_host_tools "$host"
    # Rust's Windows host tools need the PE linker before MSYS /usr/bin/link.
    local vcbin
    vcbin=$(cygpath -au "${VCToolsInstallDir:?Run llvm.cmd from a VS x64 build environment}/bin/Hostx64/x64")
    [[ -x $vcbin/link.exe ]]
    export PATH="$vcbin:$PATH"
    local signing
    signing=$(cygpath -au "${NIXSPAN_SIGNING:?Missing MINI signing directory}")
    [[ -f $signing/repository.pem ]] || { echo 'Missing original MINI signing key' >&2; exit 1; }
    build_step signing python.exe -B tools/packages/sign.py --key-dir "$NIXSPAN_SIGNING" --public-dir build/signing \
        --config ports/pacman/7.1.0/pacman.conf
    # Parallelize within individual recipes. Keep compilers out of release tests.
    build_step sdk package_sdk
    package_native
    package_shells
    package_console
    build_step pool-integrity sha256sum -c "$host/pool.sha256"
    build_step runtime-hashes python.exe -B tools/packages/rules.py capture
    build_step release python.exe -B tools/packages/release.py "$prefix" --output "$release"
    local failed=0
    echo 'NX-ACCEPT ["START","Runtime",""]'
    python.exe -B tests/lifecycle/release.py "$release" || failed=1
    if ((failed)); then
        echo 'NX-ACCEPT ["ERROR","Runtime","installation checks failed"]'
    else
        echo 'NX-ACCEPT ["DONE","Runtime",""]'
    fi
    build_step split python.exe -B tools/packages/split.py "$release" "$split"
    echo 'NX-ACCEPT ["START","Split packages and SDK",""]'
    python.exe -B tests/lifecycle/acceptance.py tests/lifecycle/split_packages.py "$split" || {
        echo 'NX-ACCEPT ["ERROR","Split packages","validation failed"]'
        failed=1
    }
    python.exe -B tests/lifecycle/acceptance.py tests/lifecycle/sdk_session.py "$split" || {
        echo 'NX-ACCEPT ["ERROR","SDK","session checks failed"]'
        failed=1
    }
    if ((failed)); then
        [[ ${NIXSPAN_ACCEPTANCE:-} == 1 ]] || exit 1
        touch build/runtime-failed
    else
        echo 'NX-ACCEPT ["DONE","Split packages and SDK",""]'
    fi
)

package_windows
