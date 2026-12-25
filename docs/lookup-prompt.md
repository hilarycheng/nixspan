# H 嘅重複開檔同缺失路徑

今輪只改獨立測試版 Nixspan libc 同量度工具。[H](lx-prompt.md)、
I 同 J 都用同一份 Git 2.56.1 objects、Fish 4.9.3 同 OMF default。
冇改 Git、Fish upstream、nxworker 或正式安裝。冇用跨次 cache，亦冇按 Git 檔名特判。

## Windows VM 計時

MINI，乾淨 nxbranch，32 個 tracked files，先跑 ls -la，再計左右 prompt。
每輪輪換起始版本，每版暖機 5 次再量 30 次。各欄用每輪相應 percentile 嘅中位數。
[第一組 480 個樣本](lookup-times.csv) 交替跑 H、I 八輪，P50 由 50.77 ms 減至 49.39 ms，
八輪都有改善。P95 由 70.74 ms 減至 70.23 ms。
[第二組 540 個樣本](probe-times.csv) 加入 J，三版輪流跑六輪。時間都用冇加 probes 嘅版本。

| 版本 | P50 ms | P95 ms | 比同期 H 少幾多 P50 |
| --- | ---: | ---: | ---: |
| H | 50.93 | 67.43 | — |
| I | 49.68 | 61.98 | 2.45% |
| J | 47.27 | 54.43 | 7.18% |

J 六輪 P50 都最低，比 H 少 3.66 ms，比 I 快 4.85%。P95 每輪波動較大。
兩組各自比較，唔會用上輪 H 嘅 50.51 ms 做分母。

## 逐次追蹤

另用 tH、tI、tJ 各量 30 次。每個 Native module 嘅固定 buffer 最多容納 256 項，
每項保留最多 384 個 UTF-16 code units。按 UNICODE_STRING.Length 記錄，避免將父目錄誤記成完整路徑。
容量不足、時間記錄異常、stat 系列讀取普通檔案內容，或者追蹤筆數同 profiler 不符都會令測試失敗。
module 結束時先寫入 VM 本地 trace，唔會將 profiler 自己嘅輸出當成 workload。

[H](lookup-H.csv)、[I](lookup-I.csv)、[J](lookup-J.csv) 按指令內嘅次序列出 caller、
最外層 span、NTSTATUS、路徑、access mask 同時間中位數。relative 表示相對於 RootDirectory。
絕對路徑用 <lab> 代替測試目錄。按名查詢嘅 options 欄係 information class。
VM 嘅 paths.csv 另有每次呼叫嘅原始 handle、行號同時間。以下只計五條 Git 指令同 date，
唔包 ls、Fish host、daemon、worker 入面嘅其他呼叫，亦唔代表全部 NT syscall。

| 每次 prompt | H | I | J |
| --- | ---: | ---: | ---: |
| NtCreateFile | 137 | 126 | 126 |
| NtOpenFile | 101 | 76 | 11 |
| NtQueryInformationByName | 173 | 173 | 238 |
| 三款呼叫合計 | 411 | 375 | 375 |
| 成功開檔 | 77 | 77 | 77 |
| 失敗開檔 | 161 | 125 | 60 |

每個位置嘅呼叫次序、路徑同結果喺 30 次測試都一致。逐版比較成功查詢嘅 command、API、
路徑、access、options 同次數，結果相同。J 比 H 少 101 次開檔嘗試，當中 65 次改用按名查詢，
三款 API 合共減少 36 次。以下只數 NtCreateFile 同 NtOpenFile。

| 指令 | H | I | J |
| --- | ---: | ---: | ---: |
| git symbolic-ref | 31 | 29 | 24 |
| git rev-parse | 18 | 18 | 16 |
| git diff-index | 61 | 54 | 40 |
| git diff | 20 | 20 | 18 |
| git rev-list | 107 | 80 | 38 |
| date | 1 | 1 | 1 |

## 改咗邊度

1. H 嘅 stat 按名查詢 packed-refs，收到 STATUS_OBJECT_NAME_NOT_FOUND (C0000034) 後，
   rt_console_image 會再開原名，然後試 .exe。I 先試 .exe。只有候選存在先重新核對原名，
   保留同名檔案優先。每次 prompt 少咗 25 次失敗嘅 NtOpenFile。
2. H 有 11 次按名查詢已經回報 STATUS_OBJECT_PATH_NOT_FOUND (C000003A)，
   仍然再用 NtCreateFile 開同一路徑。I 直接進入 follow_prefix，沿用原有 link 解析同深度上限。
   rev-list 少咗 27 次開檔、diff-index 少咗 7 次、symbolic-ref 少咗 2 次。
3. I 嘅 follow_prefix 仲有 40 次 NtOpenFile，29 次搵唔到最後一個 component，11 次缺少上層路徑。
   J 用 NtQueryInformationByName 查父目錄同 stat 嘅 .exe 候選，只接受上述兩款 missing status。
   父目錄再上一層缺失時繼續向上查。遇到現存物件、權限錯誤或其他不確定結果，就照舊開 handle 檢查。
   因此有大量真實 link 或 .exe 命中嘅 workload 可能多一次查詢。

J 仲會查 packed-refs.exe 25 次、home/.config/git 14 次，同 refs/remotes 8 次。
三個 Git config 路徑各有 13 次失敗嘅 NtCreateFile。下一步可以獨立量 access 嘅 missing fast path，
要保留現有權限同 link 語義，亦要量 config 存在時額外查詢嘅代價。

## 驗證同重跑

三版各做 128 輪 path-check，涵蓋連續兩個 Nixspan link、缺失父目錄、建立同刪除子目錄、
同名普通檔案遮住 .exe 同刪除後再次 fallback。另有 128 輪 chmod 同 96 次跨 process EA 修改。
各輪核對 Native handles、fd 集合同 live heap allocations。每版 35 次 Fish idle 抽樣都係 92 個 handles。
WSL 2 DrvFs mode 同 ownership 測試、Git 1 同 32 個檔案嘅 mode changes 都通過。
測試範圍內冇發現資源淨增加，未涵蓋所有並行修改同其他 filesystem。

先準備 H 原有 Windows Clang 環境。下列指令喺 VM 獨立目錄執行。

```cmd
set "NX_ABC_TAGS=H I J tH tI tJ"
call llvm.cmd profile-abc
python -B tests\profile-libc\check-ea.py --lx --paths
python -B tests\profile-libc\check-ea.py --lookup --paths
python -B tests\profile-libc\check-ea.py --probe --paths
python -B tests\profile-libc\paths.py H
python -B tests\profile-libc\paths.py I
python -B tests\profile-libc\paths.py J
python -B tests\profile-libc\abc.py --lookup
python -B tests\profile-libc\abc.py --probe
```
