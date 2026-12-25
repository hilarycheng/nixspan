# H 版 Git prompt 嘅 process lifecycle

MINI Windows VM，Fish 4.9.3、OMF default、Git 2.56.1，乾淨 nxbranch，32 個 tracked files。
[H](lx-prompt.md) 沿用 FileStatLxInformation 同 $LXMOD。今輪只加測試 probes，冇改正式 runtime。
先跑 ls -la，再用 pipe 標記量左右 prompt，唔計 ls、開 shell 同啟動 daemon。
四輪交替用原版 H 同加 probes 嘅 H 做第一組。每組暖機 5 次，量 30 次，合併每版 120 個樣本。

| 版本 | P50 ms | P95 ms |
| --- | ---: | ---: |
| H | 50.46 | 53.97 |
| H 加 probes | 52.72 | 56.97 |

上輪 H 係 50.51 ms。今輪兩版 P50 相差 2.26 ms，包含重新 build 同測量波動。
唔會將加 probes 後各階段嘅時間按比例套落上輪。
[外部計時](h-wall.csv) 入面同一行係同一輪嘅樣本序號，兩版分開跑。
[逐條指令原始數據](h-samples.csv) 有 840 行，包括 ls。另有 [P50 統計](h-phases.csv)。

## 每條指令 P50，單位 ms

| 指令 | spawn 到收回 status | claim | load | main | terminate | ns_wait 重疊時間 | reap |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| git symbolic-ref | 6.84 | 0.84 | 0.51 | 3.17 | 0.95 | 3.46 | 0.12 |
| git rev-parse | 5.79 | 1.00 | 0.51 | 1.95 | 1.09 | 2.64 | 0.13 |
| git diff-index | 9.95 | 0.86 | 0.50 | 6.20 | 1.00 | 6.05 | 0.39 |
| git diff | 6.37 | 1.05 | 0.50 | 2.63 | 1.00 | 3.72 | 0.07 |
| git rev-list | 11.87 | 0.95 | 0.51 | 7.97 | 1.02 | 8.41 | 0.42 |
| date | 3.85 | 1.06 | 0.46 | 0.09 | 0.77 | 1.26 | 0.36 |
| 五條 Git 加 date | 44.91 | 5.94 | 3.17 | 22.07 | 5.97 | 23.85 | 1.46 |

每個樣本先合計六條指令，再取各欄中位數。各欄 P50 唔可以直接相加。
main 以外嘅 child lifecycle 合計 22.73 ms。另有 7.84 ms 喺六條指令範圍以外，
包括 Fish 執行 theme、準備 command、處理輸出同計時誤差。
最後一次 date 收回 status 後會寫一次 flow.bin。原始參數只留喺 VM。

## 可以改善嘅位置

- 優先查 git rev-list 同 git diff-index 嘅重複路徑查詢。另一組 [pH libc 測試](h-nt.csv)
  暖機後量 30 次。兩條指令分別有 45 同 40 次 NtCreateFile，累積 P50 係 2.03 同 1.99 ms。
  rev-list 有 14 次 follow_prefix，當中 24 次 NtOpenFile 用咗 0.90 ms，其他位置另有 38 次。
  diff-index 有 8 次 follow_prefix，當中 9 次 NtOpenFile 用咗 0.30 ms，其他位置另有 12 次。
  下一步應按 caller、路徑同 NTSTATUS 分組，核對邊啲失敗查詢可以安全提早返回。
  pH 將 NtOpenFile.follow_prefix 同其他 NtOpenFile 分欄。POSIX inclusive 時間包含內層 NT 呼叫，
  呢組時間唔可以再加落 lifecycle 嘅 main。

- Claim 嘅 5.94 ms 包括 pipe connect 0.65、發送請求至 pool_lease 入口 1.58、
  檢查 worker 同 caller 1.19、鎖定同驗證 EXE/DLL 1.60、job 同 lease 登記 0.25、
  複製 handles 0.11、收回回覆 0.45。請求段包括 transport、排程同選 worker。
  可以先試喺同一個 session 重用已鎖定同驗證嘅 Git image pair，量度更新工具時嘅鎖定影響同 handle 回收。
- Terminate 由 RtlExitUserProcess 前量到 monitor 見到 process signal，包含 Windows 清理同排程。
  P95 係 8.80 ms，高過 claim 嘅 7.23 ms。要再分拆 kernel teardown 同 monitor 延遲，
  先可以估到重用 worker 嘅收益。現有數據未證明可以安全重用 Git process。
- Load 3.17 ms 入面，LdrLoadDll 佔 3.05 ms。搵入口同進入模組只佔 0.11 ms。
  monitor 嘅 ns_wait 同 child 重疊。真正由 signal 至取走 status 嘅 collect 加 reap 合共 1.58 ms。

## 驗證同重跑

沿用 H 同 pH 獨立安裝。將 src/rust/posix 複製到 build/fish/hflowwork/posix。
依次用 lazy-rust.py 同 rust.py 處理呢份 Nixspan backend，再按原有 Windows Fish 流程產生
build/fish/hflowwork 入面嘅 fish-shell.lib 同 pcre2-32.lib。只喺 Windows VM 跑以下步驟。

```cmd
set "NX_FLOW_H=1"
call llvm.cmd profile-prompt
python -B tests\profile-prompt\h.py
python -B tests\profile-prompt\h-idle.py
set "NX_ABC_TAGS=pH"
call llvm.cmd profile-abc
python -B tests\profile-prompt\h-nt.py
```

build/flow-h 用私人 mailbox 同 module entry ABI，只可以跑呢套順序測試。
probe 用固定陣列同原有 mapping 傳時間，冇額外 worker。五項 daemon tests 通過。
量度時核對指令次序、各段時間同總數。獨立測試每次 prompt 後等 80 ms，
35 次 Fish idle 抽樣全部係 90 個 handles，daemon 正常退出。呢項檢查唔涵蓋所有 heap 或 kernel allocations。
