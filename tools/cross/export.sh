# For private cross builds using the same Windows development kit. Do not
# bundle SDK libraries with the program. Keep the target free of UCRT imports.
cross_link_inputs()(
    local base vc nt work member archive name
    base=$(cygpath -au "$tools")
    vc=$(cygpath -am "$VCToolsInstallDir")/lib/x64
    nt=$(cygpath -au "$WindowsSdkDir")/Lib/$(cygpath -u "$WindowsSDKLibVersion")/um/x64
    [[ -f $nt/ntdll.lib && -f $vc/libcmt.lib && -f $vc/libvcruntime.lib ]]
    work=$(mktemp -d "$obj/support.XXXXXXXX")
    trap 'rm -rf -- "$work"' EXIT
    (
        cd "$work"
        # Only the support modules required by the Native linker map. Never
        # allow configure to resolve a missing POSIX call via the host CRT.
        for archive in libcmt libvcruntime; do
            "$base/llvm-ar.exe" t "$vc/$archive.lib" > list
            while IFS= read -r member; do
                member=${member%$'\r'}
                name=${member##*\\}
                case "$name" in
                    amdsecgs.obj|chkstk.obj|fltused.obj|gs_cookie.obj|guard_dispatch.obj|\
                    guard_support.obj|guard_xfg_dispatch.obj|loadcfg.obj|softmemtag.obj)
                        "$base/llvm-ar.exe" x "$vc/$archive.lib" "$member"
                        [[ -f "$name" ]] ;;
                esac
            done < list
        done
        local objects=(*.obj)
        [[ ${#objects[@]} == 9 ]]
        "$base/llvm-ar.exe" rcs support.lib "${objects[@]}"
    )
    cp "$nt/ntdll.lib" "$work/support.lib" "$sys/lib/"
    (cd "$sys/lib"; sha256sum crt0.obj libc.lib ntdll.lib support.lib tool-stub.exe > cross.sha256)
)
cross_link_inputs
