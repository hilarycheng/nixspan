# H 版用 FileStatLxInformation 讀取 $LXMOD

H 以 [F](lazy-prompt.md) 做基礎。測試版 Nixspan libc 同 Win32 host 用
[Class 70](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/ntifs/ns-ntifs-_file_stat_lx_information)
讀 NTFS metadata。普通檔案有有效嘅 LxMode 時，stat 會顯示當中嘅 permission bits。
Windows 權限檢查仍然生效。冇新增 cache、worker 或者 directory EaSize 提示。

## Windows VM 實測

MINI Windows build 26100、Fish 4.9.3、OMF default、Git 2.56.1。
四版各自有一份乾淨嘅 nxbranch，包含 32 個 tracked files。
D、F、G 用已有嘅獨立安裝。H 用 Windows Clang 重新編譯 Nixspan runtime 同 host，
沿用 F 嘅 Rust libraries 同已編譯嘅 upstream objects，重新 link Fish、Git、ls 同 chmod。
每輪輪換起始版本，每組先暖機 5 次再量 30 次。先跑 ls -la，計時只包括左右 prompt。
P50、P95 分別取八輪相應 percentile 嘅中位數。
[960 個時間樣本](lx-times.csv) 同 [逐條指令 profiler](lx-profile.csv)。

| 版本 | P50 ms | P95 ms | H 嘅 P50 改善 | NtCreateFile | NtQueryEaFile | 直接 NT 呼叫 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| D | 51.83 | 70.56 | 2.56% | 137 | 9 | 876 |
| F | 57.69 | 70.08 | 12.46% | 184 | 56 | 1,037 |
| G | 57.92 | 70.04 | 12.80% | 184 | 3 | 1,057 |
| H | 50.51 | 72.16 | — | 137 | 0 | 840 |

按未四捨五入嘅數值計算，H 比 F 少 7.19 ms。八輪 H 嘅 P50 都最低，P95 中位數就比 F 高 2.08 ms。

Profiler 另跑 30 次，統計五條 Git 指令同 date 直接呼叫嘅 NT API。
H 嘅 stat、lstat、fstat 合計 P50 由 F 嘅 11.67 ms 減到 5.60 ms。
H 冇獨立呼叫 NtQueryEaFile，Class 70 內部仍然可能要處理 EA。
四版每次 prompt 都有 65 次 NtReadFile。pH 如果喺 stat、lstat、fstatat 或 fstat 底下讀取內容，測試會失敗。
今次通過。結果只反映呢部 VM 同呢個 repo。

## 權限同限制

- 有本地 volume ID 嘅普通路徑可以用 NtQueryInformationByName 一次讀 metadata 同 LxMode。
  首次查詢、特殊路徑同 fd 會行其他路徑。按 handle 查 Class 70 需要 FILE_READ_EA。
  原有 directory anchor 同鎖定嘅 PE handle 可以用 Class 68，其他有需要嘅 handle 會重新開啟再關閉。
- chmod 保留普通檔案類型，寫入四個 bytes 嘅 $LXMOD。只改指定 EA。
  如果更新 Windows attributes 失敗，會嘗試還原原先嘅 $LXMOD。
  chmod -x 保留明確 mode，避免舊 shebang fallback 再次容許執行。
- 沿用 F 嘅 owner execute 判斷。冇 $LXMOD 時，access 同執行路徑會查舊 NIXSPAN.MODE。
  stat 唔會顯示只存在舊 EA 嘅 +x。冇兩款 EA 嘅檔案到執行時先驗證 interpreter。
  Fish test -x plain 仍會接受普通文字做候選，實際執行回傳 126。
- 保留原有 .exe、directory、特殊檔案同多重 hard link 限制。
  今輪驗證普通檔案 mode 互通，冇實作 WSL 身份映射或完整 Linux 權限判斷。
  依賴 VM 支援 Class 70 同 NTFS，未測其他 filesystem。

## 測試

1. 外部 writer 保持 handle 開啟，96 次新增、覆寫、刪除 $LXMOD。
   每次寫完先通知同一個 Native process。fstat、stat、lstat 同 access 結果一致，fd offset 冇變。
   測試只涵蓋已完成嘅更新，唔保證並行 chmod 同 exec 之間嘅原子性。
2. WSL 2 NxBench 用獨立 mount namespace 暫時掛載 DrvFs，開啟 metadata。
   WSL 建立 0751、UID 1234、GID 2345 嘅檔案。Nixspan chmod -x 後 WSL 讀到 0640，
   u+x 後讀到 0740，兩次都保留原有 UID 同 GID。WSL 寫 0644 後 Nixspan 讀到相同 mode。
   Windows 建立嘅檔案經 Nixspan chmod 0755 後，WSL 亦讀到 0755。
3. /bin/sh 同 /usr/bin/env bash 舊 script 都執行成功。-x 後回傳 126，+x 後再次成功。
   WSL 寫 0644 後 H 拒絕執行，寫 0755 後 H 執行成功。反方向亦試過 WSL 執行 H 改過權限嘅 script，
   +x 後成功，-x 後回傳 126。舊 NIXSPAN.MODE=0 阻止執行，H chmod +x 後可以執行。
   Git 正確識別 1 同 32 個檔案嘅 mode changes。無關嘅 OTHER EA 保留原值。
4. 128 輪 chmod 同 96 次外部更新逐輪核對 Windows handles、fd 集合同 live heap allocations。
   Fish 每次畫完 prompt 等輸入 80 ms 後抽樣，35 次都係 92 個 handles。

## 重跑

先準備 F 嘅 Windows build 同 D、F、G 對應嘅 profiler 版本。
用 H 嘅 sysroot 同 tools/cross/nixspan-cc 將 Native Bash objects 重新 link 成 build/bash/lx-bash.exe。
lazy-exec.py 只會喺測試期間將佢放入 H。WSL 測試需要 C drive 上嘅獨立測試目錄同 NxBench。

```cmd
set "NX_ABC_TAGS=H pH"
call llvm.cmd profile-abc
rem Relink Native Bash against build/abc-H/sysroot before running the execution tests.
python -B tests\profile-libc\lazy-exec.py --lx
python -B tests\profile-libc\check-ea.py --lx
python -B tests\profile-libc\abc-profile.py --lx
python -B tests\profile-libc\abc.py --lx
```
