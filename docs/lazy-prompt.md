# F 版只喺執行時檢查 shebang

F 沿用 D 嘅 owner execute bit，借用 E 嘅三態 EA reader。只改獨立測試版 Nixspan libc、
Fish 嘅 Nixspan Rust backend 同 Win32 host。每次查詢重新讀 EA，唔保留 D 嘅跨次 EaSize 提示。

| 普通檔案 NIXSPAN.MODE | stat 顯示 owner x | Native access(X_OK) | Fish 執行 script |
| --- | --- | --- | --- |
| 冇 EA | 否 | 否 | 到 spawn 先檢查 header |
| 0 | 否 | 否 | 拒絕 |
| 1 | 是 | 視乎 Windows 權限 | 仍然要檢查格式 |

chmod -x 必須保留 0。刪除 EA 會重新容許 legacy fallback。chmod 同 stat 都唔會檢查 script 內容。
.exe 保留原有規則。特殊 link 嘅解碼唔屬於普通檔案呢條路徑。

Fish 喺呼叫 posix_spawn 之前用 X_OK 篩選 command。因此 Rust backend 接受冇 EA 嘅普通檔案做候選。
Fish test -x plain 實測成功，但 ./plain 回傳 126。呢個差異亦可能影響 PATH 揀邊個同名 command。
未解決呢個限制之前，F 只適合做 benchmark。

## Windows VM 實測

MINI，Fish 4.9.3、OMF default、Git 2.56.1，32 個 tracked files，乾淨 nxbranch。
D、E 沿用之前嘅獨立安裝，三版重新輪流量。六輪每輪每版先暖機 5 次，再量 30 次。
先執行 ls，計時只計左右 prompt。每欄取六輪相應 percentile 嘅中位數。
[540 個樣本](lazy-times.csv) 同 [另一組 30 輪 profiler 數據](lazy-profile.csv)。

| 版本 | P50 ms | P95 ms | NtQueryEaFile | NtReadFile | 直接 Nt 呼叫 |
| --- | ---: | ---: | ---: | ---: | ---: |
| D，EaSize 提示 | 51.26 | 68.90 | 9 | 65 | 876 |
| E，查權限時檢查舊 script | 62.50 | 70.57 | 56 | 121 | 1,097 |
| F，執行時檢查舊 script | 57.28 | 72.47 | 56 | 65 | 1,037 |

F 比 E 少 5.22 ms，較 D 多 6.02 ms。F 嘅 P95 最高。
Nt 次數只包括五個 Git 模組同 date。pF 如果喺 stat、lstat、fstatat、fstat 底下錄到 NtReadFile，
會令測試失敗。實測通過。其餘 NtReadFile 包括 Git 正常讀檔。
F 仲需要開 handle 查 EA，D 透過目錄記錄略過部分查詢，代價係有跨 process 過期風險。

## 驗證同重跑

用 Windows VM 嘅獨立 Fish build，先將 src/rust/posix 複製到 build/fish/lazywork/posix。
執行 python -B tests/profile-libc/lazy-rust.py build/fish/lazywork/posix，再用呢份 backend
編譯 Fish，將 fish-shell.lib 同 pcre2-32.lib 放入 build/fish/lazywork。
沿用 D、E、pD、pE 安裝。執行以下指令。

```cmd
set "NX_ABC_TAGS=F pF"
call llvm.cmd profile-abc
python -B tests\profile-libc\check-ea.py --lazy
python -B tests\profile-libc\abc-profile.py --lazy
python -B tests\profile-libc\abc.py --lazy
```

執行 tests/profile-libc/lazy-exec.py 前，用 F 嘅 sysroot 同 tools/cross/nixspan-cc
將現有 Bash Native objects 重新 link 成 build/bash/lazy-bash.exe。測試會暫時裝入 F，
結束後移除。舊 Bash binary 直接用會回傳 122，重新 link 後兩款 script 都實際執行成功。
測試用 /bin/sh 同 /usr/bin/env bash。兩款都喺 -x 後回傳 126，+x 後再次成功。
普通文字同未知 interpreter 都回傳 126。

另一個 process 保持 writer handle 開啟，寫 0、寫 1、刪除 EA 共 96 次。
每次同步後用同一個 fd 同路徑查詢，結果一致，offset 冇變。
128 輪 chmod 測試同跨 process 測試逐輪核對 Windows handles、fd 集合同 live heap allocations。
Git 正確識別 1 同 32 個檔案嘅 mode changes。額外 35 輪每輪等候 80 ms 後 Fish 都有 90 個 handles。
以上只驗證已完成嘅寫入，冇保證並行寫入同執行之間嘅原子性。
