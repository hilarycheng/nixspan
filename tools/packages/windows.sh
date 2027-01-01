# Sourced by llvm.cmd packages inside the Windows build environment.
# Each invocation gets fresh host tools, a new installation and new ZIPs.
# MINI reads the failed stage after Bash exits, before the controller removes the workspace.
record_failure(){
    if [[ -s $stage_dir/current && ! -s $stage_dir/command ]]; then
        printf '%s:%s %s\n' "${1##*/}" "$2" "${3%% *}" > "$stage_dir/command"
    fi
}
sdk_component(){
    printf 'SDK/%s\n' "$1" > "$stage_dir/current"
}

build_step(){
    local step=$1
    shift
    printf '%s\n' "$step" > "$stage_dir/current"
    printf 'NX-ACCEPT ["BUILD","%s",""]\n' "$step"
    case $1 in
        bash|source) printf '%s %s\n' "$1" "$2" ;;
        python.exe) printf '%s %s\n' "$1" "${3:-}" ;;
        *) printf '%s\n' "$1" ;;
    esac > "$stage_dir/entry"
    "$@" > "$stage_dir/output" 2>&1
    rm -f -- "$stage_dir/output" "$stage_dir/current" "$stage_dir/command" "$stage_dir/entry"
    printf 'NX-ACCEPT ["SUCCESS","%s",""]\n' "$step"
}

package_sdk()(
    build_step SDK/runtime runtime
    source tools/utility-shells.sh
    build_step SDK/fish-abi fish_sdk
    sha256sum "$out/pool/"{nxpool,nxworker}.exe > "$host/pool.sha256"
    unset NX_UTILS
    source ports/utils/build.sh
    build_step SDK/utilities utils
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
        zsh/5.9.2 libevent/2.1.13 tmux/3.8a \
        groff/1.25.0 gdbm/1.26 libpipeline/1.5.8 man-db/2.13.3; do
        if [[ $recipe == bash/* ]]; then
            NIXSPAN_SHELL_MODULES=1 build_step "${recipe%%/*}" bash "ports/$recipe/build.sh"
        else
            build_step "${recipe%%/*}" bash "ports/$recipe/build.sh"
        fi
    done
    build_step vim-native bash ports/vim/9.1.1230/native.sh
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
    stage_dir=$PWD/build/stages
    mkdir "$stage_dir"
    set -E
    trap 'record_failure "${BASH_SOURCE[0]}" "$LINENO" "$BASH_COMMAND"' ERR
    trap 'rm -rf -- "$host"' EXIT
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
    package_sdk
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
