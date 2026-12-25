# Fish、ls 同 OMF 嘅 libc profile

喺 MINI Windows VM 用 Fish 4.9.3、OMF default theme、Git 2.56.1 同 GNU ls 9.7。
測試目錄有 32 個 tracked files，Git branch 係 nxbranch，工作目錄乾淨。
每組先暖機 5 次，再量 30 次。以下係每輪合計嘅 P50。
[CSV](libc-profile.csv) 有每個錄到嘅 API、每條指令同 30 輪總數。

## ls 嘅時間主要用嚟等輸出

Fish 自己嘅 profiler 量到 `ls -la` 用 56.04 ms。
另一組加咗 instrumentation 嘅測試，用 54.02 ms 執行 ls 模組，錄到 1,300 次直接 Nt 呼叫。

| ls 路徑 | 呼叫次數 | 累積時間 | 內含 Nt 呼叫 |
| --- | ---: | ---: | ---: |
| fwrite | 282 | 46.426 ms | 1,128 |
| write | 282 | 46.397 ms | 1,128 |
| lstat | 35 | 6.524 ms | 141 |
| readdir | 36 | 0.054 ms | 3 |
| getpwuid | 1 | 0.351 µs | 0 |
| getgrgid | 1 | 0.060 µs | 0 |

[write](../src/io.c) 會經 [rt_stream_write](../src/tty.c) 逐次同 Fish 通訊。
每次要等 guard、通知接收端、等 reply，再釋放 guard。
282 次等 reply 合計 39.96 ms，等 guard 只用 0.11 ms，NtSetEvent 用 6.11 ms。
將輸出轉去 /dev/null 仍然要經 Fish。另一組對照量到正常輸出 55.57 ms，重定向 49.30 ms。

再用冇 profiler 嘅同一份 ls object files 做對照。
測試版喺 Nixspan 一側用 8 KiB 暫存 stdout，退出前先經原本嘅 stream 送出。
依次執行 `command ls --color=auto -la` 同測試版，每輪核對全部 1,909 bytes。
原版 54.89 ms，測試版 10.81 ms，每對樣本嘅差額中位數係 43.71 ms。
以上係加入 stdout buffering 前嘅結果。當時只喺 VM 做實驗。
之後嘅 [libc 實作同新舊版比較](execution-performance.md#stdout-buffering) 包括 flush 同寫入錯誤嘅處理。

## OMF prompt

Fish 內置 profiler 量到左右 prompt 合計 71.86 ms，當中五條 Git 指令合計 57.37 ms。
下表分開列出 Fish 計時同 Native 模組計時。兩組測試各自執行，唔可以相減推算 launch 成本。

| 指令 | Fish 計時 | Native 模組 | 直接 Nt 呼叫 |
| --- | ---: | ---: | ---: |
| git symbolic-ref | 8.90 ms | 5.48 ms | 148 |
| git rev-parse | 7.21 ms | 3.77 ms | 109 |
| git diff-index | 11.87 ms | 8.69 ms | 236 |
| git diff | 14.03 ms | 10.48 ms | 244 |
| git rev-list | 15.42 ms | 11.96 ms | 316 |
| date | 4.82 ms | 2.22 ms | 56 |

六個模組合計 42.60 ms，錄到 1,109 次直接 Nt 呼叫。
最花時間嘅 libc 路徑係 [lstat → fstatat](../src/fs.c)，138 次合計 16.95 ms，內含 391 次 Nt 呼叫。
單係 git diff 就做咗 45 次 lstat，用咗 7.39 ms。
access 有 59 次，用 4.56 ms。stat 有 40 次，用 4.31 ms。
按 NT API 分類，NtCreateFile 299 次用 13.82 ms，NtOpenFile 101 次用 3.50 ms，NtClose 180 次用 10.36 ms。
呢啲數字包括成功同失敗嘅呼叫，唔代表同時開啟嘅 handle 數量。

## 點樣讀 CSV

- `[listing]` 同 `[prompt]` 分別係 ls 同 prompt 嘅外部工具總計。`[module]` 由工具初始化量到退出前，唔包括寫入 trace。
- `calls_total` 同 `nt_calls_total` 係 30 輪總數。`inclusive_us_total` 包括子呼叫。`self_us_total` 扣除已量度嘅子呼叫。模組行嘅 self 唔適用，填 0。
- `*_p50` 係每輪合計嘅中位數，時間單位係 µs。fwrite 包含 write，lstat 包含 fstatat。唔好將重疊時間或次數相加。
- Nt 次數係 Nixspan C 原始碼直接呼叫 NT API 嘅次數。唔包括 Fish Rust host、daemon、Windows library 內部、profiler 自身或其他 kernel transition。
- 只量到編譯入受測模組、執行時經過 probe 嘅函數。函數 macro、inline、靜態 helper 同 upstream 內部實作未必有獨立行。
- 每個受測工具嘅主 thread 固定喺第二個 vCPU。用有 fence 嘅 cycle counter 計各段時間，再用同一個模組嘅 Windows performance counter 校準。結果包括等候同 probe 開銷。極短呼叫只宜參考次數。

## 重跑 Windows 測試

沿用 clean build 嘅 `build/newinstall`、`build/clang`、`build/git/git-2.56.1`、cross SDK、GNU utility objects 同 Python 3.12。
預備 `home/case-io/repo` 測試 repo，檔名由 entry0 至 entry31。
用有 clang、llvm-ar、python 同 python3 嘅 Windows 開發環境執行。

```cmd
call llvm.cmd profile-libc
python -B tests\profile-libc\measure.py
```

[build.sh](../tests/profile-libc/build.sh) 只喺 `build/trace7` 加 probes 同重新連結測試工具。
首次執行會複製測試安裝。更換版本時要用新測試目錄。
[measure.py](../tests/profile-libc/measure.py) 會核對 theme、Git 狀態、檔名、branch 同每輪七個模組嘅記錄。
輸出係 `build/trace7/profile.csv`。原始 trace 會記錄指令參數，只適合喺獨立測試目錄跑固定指令。
