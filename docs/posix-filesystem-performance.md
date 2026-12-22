# POSIX filesystem performance in the Fish prompt

## Results

The global Nixspan daemon took 135.59 ms per Fish prompt, compared with 90.68 ms on WSL 2.
Both ran Fish 4.9.3, Oh My Fish with bobthefish, and Git 2.56.1 in the same Windows VM.
The table shows medians from 30 warm prompts with 32 clean tracked files at Nixspan commit `1c3e11a`.

| Work per prompt | Nixspan global daemon | WSL 2 |
| --- | ---: | ---: |
| Full prompt | 135.59 ms | 90.68 ms |
| All 11 Git commands | 100.97 ms | 34.99 ms |
| Unstaged diff | 12.41 ms | 3.32 ms |
| Cached diff | 10.69 ms | 3.12 ms |

## Findings

The copied Git index contained metadata from Linux. Git reread unchanged files on Windows.
Matching the index to Windows metadata reduced the unstaged diff from 64.19 ms to 12.41 ms.

With matching metadata, increasing the file count from 1 to 32 added exactly 31 `lstat()` calls to the unstaged diff.
The `open()` and `read()` counts stayed flat. The diff took 8.04 ms even with one file.
Per-file lookups explain only part of the gap.

Across all 11 Git commands, Nixspan recorded 217 `lstat()` calls and 185 volume queries per prompt.
[Nixspan's metadata helper](../src/fs.c#L690) queries the volume serial number for `st_dev` and computes permissions for each successful lookup.

## MSYS2 3.6.12 如何處理檔案查詢

- **權限**　根目錄和磁碟掛載預設使用 [`MOUNT_NOACL`](https://github.com/msys2/msys2-runtime/blob/msys2-3.6.12/winsup/cygwin/mount.cc#L520-L551)。在此設定下，[`has_acls()`](https://github.com/msys2/msys2-runtime/blob/msys2-3.6.12/winsup/cygwin/local_includes/path.h#L176-L177) 回傳假值。[權限推算](https://github.com/msys2/msys2-runtime/blob/msys2-3.6.12/winsup/cygwin/fhandler/disk_file.cc#L470-L544)會考慮檔案類型、唯讀屬性及副檔名。若仍需判斷能否執行，可能重新開檔讀取檔頭。
- **檔案資訊**　[`stat()` 和 `lstat()`](https://github.com/msys2/msys2-runtime/blob/msys2-3.6.12/winsup/cygwin/syscalls.cc#L2053-L2081) 在解析路徑時保留控制代碼，供[同一次查詢重用檔案資訊](https://github.com/msys2/msys2-runtime/blob/msys2-3.6.12/winsup/cygwin/fhandler/disk_file.cc#L270-L289)。這段流程未見跨次 `lstat()` 共用一般檔案資訊。
- **磁碟區**　[檔案系統快取](https://github.com/msys2/msys2-runtime/blob/msys2-3.6.12/winsup/cygwin/mount.cc#L234-L276)儲存磁碟區能力。查找快取前仍會查詢磁碟區識別資料。

## Nixspan 修正計劃

完整提示符比 WSL 2 慢 44.91 ms。未暫存差異由 1 個檔案增至 32 個時，多花 4.37 ms，單檔仍需 8.04 ms。現有數據未能分辨 ACL、磁碟區查詢和每條指令的固定開銷各佔多少。上述計時未包括 MSYS2。

1. **先量度基準。** 保持 Git、索引及測試檔案一致，分別記錄路徑解析與開檔、檔案資訊、磁碟區、ACL 及執行權限判斷的耗時。另量度 Fish 與 daemon 通訊、儲存庫檢查及載入 Git 模組的時間。
2. **移除顯示權限所需的 ACL 查詢。** [C](../src/fs.c#L690) 與 [Rust](../src/rust/posix/fs.rs#L95) 共用的 [`ns_file_mode()`](../src/core/file-mode.h#L27) 改用檔案類型、唯讀屬性及現有 `.exe` 規則推算 `st_mode`。移除只為顯示權限而要求的 `READ_CONTROL`、失敗重試及使用者與群組查詢。可確定最終檔名時直接使用，避免額外查詢檔名或讀取檔頭。
3. **保留 POSIX 函式庫的存取限制。** `st_mode` 只供顯示，不用作授權。[實際存取檢查](../src/fs.c#L795)、掛載範圍、符號連結處理、硬連結寫入限制和私人暫存檔的建立保護維持不變。核對 [`mkstemp()` 的 `0600` 要求及三種 stat 結果的一致性](../tests/fs-test.c#L152-L175)。單靠檔案類型及唯讀屬性無法還原原有 ACL。
4. **重用同一次查詢的資料。** [一般檔案的 `lstat()`](../src/fs.c#L972) 已重用控制代碼。優先合併 [`stat()` 的 SYSTEM 屬性檢查](../src/fs.c#L582)與後續檔案資訊查詢。只有已確認檔案所屬磁碟區時才省略查詢。暫不跨次快取檔案資訊，以保留外部變更的即時可見性。
5. **逐項比較成效。** 在 Nixspan、MSYS2 和 WSL 2 比較重複路徑、同目錄不同檔案及不存在的路徑。按原條件重測 1 個及 32 個檔案，記錄 30 次暖機後的中位數、11 條 Git 指令及完整提示符耗時。按結果再決定是否重用同一提示符的管道連線或引入目錄緩衝。
