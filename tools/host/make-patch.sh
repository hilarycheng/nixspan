# Source from the MSYS2 build host. Extract only pinned tools into a private directory.
# Hashes come from the MSYS2 msys.db package metadata.
host_program(){
    local program=$1 package=$2 digest=$3
    local cache=build/upstream/$package
    [[ ! -L $cache ]]
    if [[ ! -f $cache ]]; then
        curl -fsSL --proto '=https' --retry 2 --remove-on-error \
            "https://repo.msys2.org/msys/x86_64/$package" -o "$cache"
    fi
    echo "$digest  $cache" | sha256sum -c -
    bsdtar -xf "$cache" -C "$work" "usr/bin/$program.exe"
}
host_program make make-4.4.1-3-x86_64.pkg.tar.zst af0bdba17f06fe037f0194069adaa31a8fe45f1a11381501896aea1fae37bd5d
host_program patch patch-2.8.1-1-x86_64.pkg.tar.zst f2cf4b5ad0c87efd42f5c458ec9c1aba573980af4879a485590e153edc4eacf6
