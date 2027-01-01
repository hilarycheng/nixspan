if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/quiet-build.sh" "$0" "$@"
fi
set -euo pipefail
export PATH=/usr/bin:/bin
cd "$(dirname "$0")/.."
[[ $(uname -s) == MSYS_NT* && $EUID != 0 && ! -L build ]]
mkdir -p build
root=$PWD/build/llvm-host
[[ ! -L $root && ! -L $root/cache && ! -L $root/clang64 ]]
mkdir -p "$root/cache"
: > "$root/cache/SHA256SUMS"
pacman -Sp --print-format '%f' mingw-w64-clang-x86_64-{clang,lld,llvm-tools} > "$root/packages"
while read -r file; do
    [[ $file =~ ^mingw-w64-clang-x86_64-[a-zA-Z0-9.+_-]+-any.pkg.tar.zst$ ]]
    desc=${file%-any.pkg.tar.zst}/desc
    hash=$(bsdtar -xOf /var/lib/pacman/sync/clang64.db "$desc" | awk '/^%SHA256SUM%$/{getline;print}')
    [[ $hash =~ ^[a-f0-9]{64}$ ]]
    echo "$hash  $file" >> "$root/cache/SHA256SUMS"
done < "$root/packages"
cd "$root/cache"
while read -r hash file; do
    [[ ! -L $file ]]
    if [[ ! -f $file ]] || ! echo "$hash  $file" | sha256sum -c --status -; then
        curl -fsSL --proto '=https' --retry 2 "https://repo.msys2.org/mingw/clang64/$file" -o "$file"
    fi
    echo "$hash  $file" | sha256sum -c -
    bsdtar -xf "$file" -C "$root" clang64
done < SHA256SUMS
export PATH="$root/clang64/bin:/clang64/bin:/usr/bin:/bin"
"$root/clang64/bin/clang.exe" --version
"$root/clang64/bin/lld-link.exe" --version
