# The caller selects its own Native sysroot and isolated output directory.
"${cc[@]}" /UNATIVE /Isrc /Fo"$obj/" src/daemon/native.c src/daemon/transport.c
rustc=$(cygpath -u "$(rustup.exe which rustc)")
args=(--edition=2024 -Copt-level=3 -Ctarget-feature=+crt-static -Cpanic=abort -Coverflow-checks=yes -Ccontrol-flow-guard=yes
      -Clinker="$tools/lld-link.exe" -Clink-arg=/CETCOMPAT -Clink-arg=/DYNAMICBASE -Clink-arg=/NXCOMPAT
      -Clink-arg=/HIGHENTROPYVA -Clink-arg=/threads:1 -Clink-arg="$obj/native.obj" -Clink-arg="$obj/transport.obj"
      -ladvapi32 -lbcrypt -lkernel32 -lntdll -llibcmt)
"$rustc" "${args[@]}" -o "$native/nxpool.exe" src/daemon/shared.rs
"$rustc" "${args[@]}" -Cpanic=unwind --test -o "$obj/shared-tests.exe" src/daemon/shared.rs
"$obj/shared-tests.exe" --test-threads=1
"${cc[@]}" "${platform[@]}" /Fo"$obj/runner.obj" src/daemon/runner.c
"${ld[@]/\/entry:entry/\/entry:worker_entry}" /threads:1 /stack:8388608 /opt:ref /out:"$native/nxworker.exe" \
    "$obj/runner.obj" "$sys/lib/crt0.obj" "$sys/lib/libc.lib" ntdll.lib libcmt.lib libvcruntime.lib
check_native "$native/nxworker.exe"
