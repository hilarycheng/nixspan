# Git prompt 嘅 shebang 成本

喺 MINI Windows VM 用 Fish 4.9.3、OMF default theme 同 Git 2.56.1。
四組各自用同一個乾淨 repo 嘅副本，branch 係 nxbranch，有 32 個 tracked files。
每次都先跑 ls -la，再由 NXLS0 量到 NXEND，只計左右 prompt。
每組每輪暖機 5 次，量 30 次。次序係 ABCM、BCMA、CMAB，M 代表 MSYS2。
以下係三輪各自 P50 同 P95 嘅中位數，單位係 ms。[360 個樣本](abc-times.csv)

| 版本 | 第 1 輪 P50 | 第 2 輪 | 第 3 輪 | P50 | P95 |
| --- | ---: | ---: | ---: | ---: | ---: |
| A 原有 256 bytes | 60.63 | 61.00 | 60.75 | 60.75 | 71.06 |
| B 先讀 3 bytes | 59.36 | 59.63 | 60.37 | 59.63 | 64.42 |
| C 停用 stat 嘅 script detection | 49.82 | 50.23 | 51.14 | 50.23 | 64.25 |
| MSYS2 | 292.53 | 289.32 | 290.83 | 290.83 | 316.54 |

B 比 A 少 1.12 ms（1.9%），遇到 #! 就由 offset 0 再讀最多 256 bytes，用返原有 parser。
呢個 fixture 冇觸發第二次讀取。Script 多嘅 repo 可能會多咗 I/O，所以正式版保留 A。
C 比 A 少 10.52 ms（17.3%）。C 同時移除讀取權限要求同 header probe，更多查詢可以直接按名完成。
C 只用嚟分辨成本，唔可以安裝做正式版本。

## 分開量 metadata 同 script detection

另一次加 probes 跑 30 次，逐輪合計五條 Git 指令同 date，再取 P50。[逐條指令 CSV](abc-profile.csv)

| 版本 | stat + lstat | 扣除 script_mode | script_mode | Header reads | NtCreateFile | NtClose | 直接 Nt 呼叫 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| A | 15.80 | 12.66 | 3.14 | 47 | 215 | 135 | 1,014 |
| B | 14.67 | 12.57 | 2.11 | 47 | 215 | 135 | 1,014 |
| C | 5.27 | 5.27 | <0.01 | 0 | 137 | 78 | 840 |

扣除 script_mode 後仍然包括為讀 header 而開關 handle 嘅時間。fstatat 已經包含喺 lstat。
各欄分開取中位數。Nt 次數只涵蓋受測模組。MSYS2 只量外部時間，未拆分 runtime 成本。
MSYS2 用官方 git 2.56.1-2、fish 4.9.3-2 同 VM 嘅 msys-2.0.dll，獨立安裝於 build/abc-msys。
用相對路徑載入同一份 OMF，fish_trace 確認五條 Git 指令同 date 相同。
今次結果只代表呢部 VM 同呢個 fixture。

## 驗證同重跑

另外用 repo 副本將五個 100644 檔案改成 sh、env bash、未知 interpreter、只有 #! 同普通文字。
git -c core.filemode=true diff --summary 喺 A、B 都只報頭兩個變成 100755。C 漏報兩個。
A、B、C 每輪 prompt 後用 read 暫停 80 ms，連續 35 輪 Fish 都係 90 個 Windows handles。
三組 daemon 同 Fish 都正常退出。呢個測試未覆蓋所有 heap allocation。

沿用 [libc profiler](libc-profile.md) 嘅 Windows build，使用全新 build/abc-* 目錄。
喺 build/abc-msys/usr/bin 準備 MSYS2 工具同 DLL，usr/share/fish 放 Fish functions。
由 build/newinstall 複製 home、tmp 同 usr/share/omf 到相應位置。執行以下指令。

```cmd
call llvm.cmd profile-abc
python -B tests\profile-libc\abc.py
python -B tests\profile-libc\abc-profile.py
```

只喺 build/abc-* 嘅 Nixspan source 副本套用變體。外部計時只重新連結 Git。
加 probes 嘅 pA、pB、pC 亦重新連結 ls 同 date。兩種測試分開執行。
