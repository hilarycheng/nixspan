# Windows 執行效能測試

測試喺 MINI 嘅 Windows x64 VM 跑，配置係 4 個 vCPU 同 4 GiB RAM。
原版用 `98ce63e`，改動版用同一個 checkout 加今輪 runtime 修改。
兩版用相同測試、Clang 23.1.8 同一批由 Git 2.56.1 source 編譯出嚟嘅 object files。
每版分開連結自己嘅 runtime，亦各自編譯 daemon 同 worker。

## Git 查詢

每組用 `nxpool prompt --timing` 跑 [11 條指令](../src/core/git-queries.h)。
兩份 repo 各有 32 個內容相同嘅 tracked files。
計時前用新編譯嘅 Git 執行 `update-index --refresh`，並確認兩種 diff 都冇改動。
每組開始前等齊 16 個 worker，完成後核對每條指令嘅 exit code、輸出同 worker 計數。
所有輸出一致，冇 worker 等候或錯誤。

每個時段先暖機 3 組，再量 15 組。順序係原版、改動版、改動版、原版，每版共 30 組。
P95 取排序後第 29 個樣本。兩項計時都唔包括 Fish 啟動同 prompt 繪製。

| 計時範圍 | 原版 P50 | 改動版 P50 | 原版 P95 | 改動版 P95 |
| --- | ---: | ---: | ---: | ---: |
| 連接 daemon 至收齊 11 個結果 | 94.55 ms | 88.66 ms | 98.28 ms | 93.03 ms |
| 包括啟動 CLI 同等佢退出 | 124.81 ms | 119.37 ms | 131.34 ms | 128.23 ms |

## Warm worker 同 POSIX API

按 [測試步驟](../tests/README.md#warm-worker-timing) 生成兩版嘅 `measure.exe`。
由各自嘅 `home` 目錄執行 `..\bin\measure.exe`。
順序係原版、改動版、改動版、原版、原版、改動版，每版每個 workload 共 93 個樣本。
以下數字係中位數。各行有重疊，唔可以直接相加。

| 工作 | 原版 | 改動版 |
| --- | ---: | ---: |
| 8 個環境變數，worker 就緒至空指令退出 | 1.081 ms | 1.048 ms |
| 128 個環境變數，單計 binding | 239.7 µs | 145.0 µs |
| 128 個環境變數，worker 就緒至空指令退出 | 1.226 ms | 1.061 ms |
| 128 個環境變數，worker 就緒至 I/O 指令退出 | 21.80 ms | 13.96 ms |
| 同一個普通文字檔，每次 stat | 312.88 µs | 199.67 µs |
| 同一個普通文字檔，每次 lstat | 310.92 µs | 195.53 µs |
| 由 pipe 用 fgets 讀一行 1 KiB 文字 | 248.2 µs | 17.2 µs |

環境變數驗證用 offset table 搵重複名稱。遇到 hash collision 會比較完整名稱。
掛載目錄下嘅一般檔案會共用同一個 handle 查 metadata 同讀 shebang。
如果開唔到讀取同執行權限，仍然可以單獨查 metadata。
每次 stat 都會重新查檔案，所以改寫 script 之後會即時見到新狀態。
唯讀 pipe 嘅 fgets 會預讀，剩低嘅資料留喺同一個 FILE stream。
需要直接讀 descriptor 嘅程式可以喺首次讀取前用 `setbuf(stream, NULL)` 關閉預讀。

## 獨立 process

用 `runner.exe --fd-bench` 同 `runner.exe --process-bench` 交替測兩版。
每版跑 3 次，每次暖機 5 次，再量 101 次。表內係三次 P50 嘅中位數。

| 工作 | 原版 | 改動版 |
| --- | ---: | ---: |
| nsh 外部指令 | 13.04 ms | 13.38 ms |
| nsh pipeline | 17.47 ms | 17.90 ms |
| fork + execve + wait | 11.48 ms | 11.70 ms |
| fork + execvp + wait | 11.45 ms | 11.58 ms |

呢四項嘅中位數高咗約 1.2% 至 2.6%。各輪有快有慢，未能確認有穩定改善。
普通 fork 同 exec 唔經 warm worker 嘅環境變數驗證。
下一步可以用現有 [分段計時](../tests/phases.c) 分開量 process 建立、resume 同 wait。

## POSIX 目錄同 libc 讀取

呢輪用 `7be3d0f` 做基準。兩版喺同一部 Windows VM 用 Clang 23.1.8 編譯。
順序係原版、改動版、改動版、原版、原版、改動版。

### Git 列出未追蹤檔案

兩版用同一批 Git 2.56.1 object files，分別連結各自嘅 Nixspan libc。
測試 repo 有 32 個 tracked files，另有 `scan/item0000` 至 `scan/item2047`。
用 Nixspan Windows launcher 嘅 `prepare_native` 啟動 `git ls-files --others -- scan`。
由準備 process 開始，計到等候結束同釋放 launch 資源。
每次都核對 2,048 個檔名同次序。暖機後每次再核對 launcher 嘅 handle 數。
每輪暖機 4 次，再量 31 次。每版合共 93 個樣本。

| Git 列出 2,048 個檔案 | 原版 | 改動版 |
| --- | ---: | ---: |
| P50 | 20.81 ms | 12.75 ms |
| P95 | 23.94 ms | 14.91 ms |

### API 同 process 測試

每輪暖機 5 次，再量 101 次。下表用三輪 P50 嘅中位數。
頭兩項用 [io-bench](../tests/io-bench.c)，包埋檔名同重複項目檢查。
第三項用獨立 Native 測試程式開一個 4 KiB 檔案，呼叫 `setbuf(f,NULL)`。
每次先移到檔頭，單計 `fread(buf,1,4096,f)`，再核對全部內容。
最後四項用 `--fd-bench` 同 `--process-bench`。

| 工作 | 原版 | 改動版 |
| --- | ---: | ---: |
| 開目錄、掃 192 個檔案、關目錄 | 761.3 µs | 202.7 µs |
| 有預讀資料嘅 stream 上查 256 次 ftell | 103.0 µs | 57.7 µs |
| 關閉 buffering 後讀 4 KiB | 10,097.7 µs | 16.5 µs |
| nsh 外部指令 | 11.51 ms | 11.61 ms |
| nsh pipeline | 15.61 ms | 15.60 ms |
| fork + execve + wait | 9.91 ms | 9.93 ms |
| fork + execvp + wait | 9.80 ms | 9.89 ms |

`readdir` 用 4 KiB buffer 一次讀多個項目，每個開啟中嘅 DIR 多用約 3.4 KiB。
`rewinddir` 會清除未讀項目，`closedir` 會連同 DIR 釋放 buffer。
`lseek(fd,0,SEEK_CUR)` 查完位置就返回，唔再寫返同一個位置。
關閉 buffering 後，細過 BUFSIZ 嘅 `fread` 可以直接讀入 caller 嘅 buffer。
預設有 buffering 嘅 stream 唔會有同樣嘅加速幅度。

普通 process 測試嘅 P50 差距都喺 1% 以內，未見穩定加速。
128 輪 I/O 資源檢查同兩組 process 測試都冇發現 handle 數、開啟中嘅 fd 集合或 heap allocation 數有淨增長。
呢啲檢查只量度測試覆蓋嘅路徑，唔包括峰值記憶體用量。

## Fish 4.9.3 + Oh My Fish default theme

本機 Linux 用獨立嘅 Fish 4.9.3、OMF、HOME 同 XDG 目錄。
MINI 嘅 Windows VM 用 `807b51a` 嘅 runtime 同 launcher，另行啟動 session daemon。
Linux 用 GNU ls 9.4 同 Git 2.43.0。Nixspan 用 GNU ls 9.7 同 Git 2.56.1。
兩邊都用乾淨嘅 nxbranch，目錄有 32 個 tracked files 同 .git。
測試用 Fish 嘅 ls function，保留輸出，再呼叫 fish_prompt 同 fish_right_prompt。
用 pipe 收取分段標記計時，唔包括開 shell、啟動 daemon、按鍵同 terminal 繪圖。

每邊跑三輪，每輪先暖機 5 次，再量 30 次。下表係三輪 P50 嘅中位數。

| 工作 | Linux | Nixspan |
| --- | ---: | ---: |
| ls -la | 3.79 ms | 56.66 ms |
| OMF 左右 prompt | 13.64 ms | 68.76 ms |
| 全程 | 17.51 ms | 125.81 ms |

全程三輪 P50 分別係 Linux 17.51、18.90、13.03 ms，Nixspan 125.37、125.81、125.84 ms。
兩邊硬件、虛擬化同工具版本都有差異，結果只代表呢兩套環境。

### Windows 全新編譯同安裝

用 `6772ddd` 嘅程式碼喺 MINI Windows VM 新目錄重建測試用嘅工具。
包括 Nixspan SDK、runtime、daemon、worker、Fish 4.9.3、PCRE2、Git 2.56.1、Git HTTP helper 同 70 個 utilities。
zlib 1.3.1、OpenSSL 3.6.3 同 libcurl 8.24.0 亦由 source 重建。
Cargo 離線使用按 Cargo.lock 準備嘅 source。Windows 上用 Bash 執行 Fish 原裝版本檢查 script。
OMF 同 default theme 由 project 指定嘅 archive 重新安裝。
測試前已確認 Git 工作目錄乾淨，兩邊 prompt 都顯示 nxbranch。

沿用上一節嘅 Linux 數據同計時方法。Windows 每輪暖機 5 次，再量 30 次。
以下係三輪 P50 同 P95 各自嘅中位數，單位係 ms。

| 工作 | Linux P50 | Windows 第 1 輪 P50 | 第 2 輪 | 第 3 輪 | Windows P50 | Windows P95 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| ls -la | 3.79 | 55.13 | 56.44 | 56.84 | 56.44 | 58.81 |
| OMF 左右 prompt | 13.64 | 67.13 | 68.01 | 67.51 | 67.51 | 70.69 |
| 全程 | 17.51 | 122.66 | 123.23 | 124.19 | 123.23 | 127.71 |

全程 P50 係 Linux 嘅 7.04 倍。相比上次 Windows 嘅 125.81 ms，今次低約 2.1%。
兩次測試冇交替跑，未能確認呢個差距係由重新編譯帶嚟。

### stdout buffering

Nixspan libc 喺第一次做 I/O 時先揀預設模式。TTY 用 line buffering，其他 stdout 用 8 KiB full buffering。
stderr 預設唔用 buffer。`setvbuf()` 可以改模式、指定容量或者用 caller 提供嘅 buffer。
正常 `exit()` 跑完 `atexit()` callbacks 先 flush。`_exit()` 同 exec 唔會 flush。
直接用 `write()` 嘅程式唔經 stdio buffer。

喺 MINI Windows VM 用 Clang 喺新目錄由 source 重建上節嘅工具同依賴，再安裝 Fish 同 OMF default theme。
舊版用上節嘅安裝。兩邊各有一個乾淨 Git repo，同樣有 32 個 tracked files，branch 係 nxbranch。
以下量度用冇加 profiler 嘅版本。每輪用新 session，先暖機 5 次，再量 30 次。
次序係舊、新、新、舊、舊、新。每欄取三輪相應 percentile 嘅中位數，單位係 ms。
用 Fish 輸出嘅標記分開計時。全程由開始執行 `ls -la` 量到左右 prompt 完成，唔包括 shell 啟動。

| 工作 | 舊版 P50 | 新版 P50 | 舊版 P95 | 新版 P95 |
| --- | ---: | ---: | ---: | ---: |
| ls -la | 56.88 | 11.02 | 59.37 | 11.98 |
| OMF 左右 prompt | 67.57 | 67.11 | 70.80 | 69.53 |
| 全程 | 124.43 | 78.02 | 126.65 | 81.22 |

全程 P50 減少 37.3%。主要改善來自 `ls -la`，三輪新版 P50 分別係 10.80、11.05、11.02 ms。
測試用 pipe 收集 Fish 輸出，所以呢個結果適用於 full buffering。直接連 TTY 嘅 line buffering 會逐行 flush。

另外用 [libc profiler](libc-profile.md) 跑 30 次。[新版 CSV](libc-profile-buffered.csv) 保留每個 API 嘅數據。
每次 ls 仍然有 282 次 `fwrite()`，但 `write()` 由 282 次減到 1 次，直接呼叫 Nt API 由 1,300 次減到 176 次。
ls 嘅 35 次 `lstat()` 合計 P50 係 6.51 ms。
左右 prompt 嘅五條 Git 指令同 date 每輪合計有 138 次 `lstat()`，P50 係 16.98 ms。
當中包括 `fstatat()` 嘅時間，兩者唔可以相加。呢組數據只涵蓋受測模組，唔包括 Fish 本身。

### Git prompt 嘅 metadata 查詢

今次用 `e548976` 做 Windows 舊版，已經有 stdout buffering。Linux 沿用之前獨立 Fish + OMF 嘅數據。
Windows 兩版沿用上節測試方法。新版喺 VM 新目錄用 Clang 重建同安裝，測試 repo 由舊版複製。

Nixspan libc 喺本機磁碟已知 volume ID 時，可以用 `NtQueryInformationByName` 直接查 FileStatInformation。
每次都會重新查檔案，唔會 cache 檔案狀態。呢條路徑適用於 `stat()` 同經 `AT_FDCWD` 嘅 `fstatat()`，包括 `lstat()`。
需要確認權限、檢查 link、處理短檔名或者讀 script header 時，會用返原有 handle 路徑。
如果查完仍然要開檔讀 header，之後四次可能要讀 header 嘅查詢會直接開檔。
指定 directory fd 嘅查詢繼續用原有路徑。

每版三輪，每輪暖機 5 次再量 30 次。耗時單位係 ms。百分比用未四捨五入嘅 Windows P50 計。

| 工作 | Linux P50 | 舊版 P50 | 新版 P50 | P50 減少 | 舊版 P95 | 新版 P95 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| ls -la | 3.79 | 10.93 | 10.81 | 1.1% | 12.17 | 13.28 |
| OMF 左右 prompt | 13.64 | 66.34 | 60.94 | 8.1% | 72.68 | 64.80 |
| 全程 | 17.51 | 77.36 | 71.65 | 7.4% | 84.85 | 75.54 |

新版 prompt 三輪 P50 係 60.97、60.94、60.58 ms。第二輪 P95 升到 78.19 ms。
ls 嘅 P50 差距細，P95 反而多咗 1.11 ms。查完 metadata 仲要讀 script header 會多一次查詢。
ls 每輪直接 Nt 呼叫由 176 次增至 179 次。

另外比較 [舊版 profile](libc-profile-buffered.csv) 同 [新版 profile](libc-profile-stat.csv)。
以下係 prompt 五條 Git 指令加 date 每輪嘅直接 Nt 呼叫次數，唔包括 Fish 本身。

| API | 舊版 | 新版 |
| --- | ---: | ---: |
| NtCreateFile | 299 | 215 |
| NtQueryInformationFile | 213 | 168 |
| NtClose | 180 | 135 |
| NtQueryInformationByName | 0 | 108 |
| 全部 Nt API | 1,080 | 1,014 |

每輪仍然有 138 次 `lstat()`，內含嘅 Nt 呼叫由 391 次減至 345 次，累積 P50 由 16.98 ms 降至 12.98 ms。
`fstatat()` 包含喺 `lstat()` 入面。兩組 profile 分開量，時間只供參考。
