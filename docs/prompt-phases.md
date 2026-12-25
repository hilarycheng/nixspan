# Fish + OMF 每條指令用咗幾耐

MINI Windows VM，基線 9dbe80e，Fish 4.9.3、OMF default、Git 2.56.1。
同上輪一樣，工作目錄有 32 個 tracked files，branch 係 nxbranch。
先暖機 5 次，再量 30 次。以下係每欄獨立計嘅 P50，單位係 ms。
[完整 CSV](prompt-phases.csv) 包括所有階段同另外量嘅 ls。

| 指令 | spawn 到收回 status | 申請 worker | 載入 DLL | main | 退出至 monitor 收到通知 |
| --- | ---: | ---: | ---: | ---: | ---: |
| git symbolic-ref --short HEAD | 7.67 | 0.98 | 0.51 | 4.03 | 0.93 |
| git rev-parse --is-inside-git-dir | 6.11 | 1.02 | 0.49 | 2.38 | 0.99 |
| git diff-index --cached --quiet HEAD -- | 10.76 | 0.84 | 0.53 | 7.05 | 1.03 |
| git diff --no-ext-diff --quiet --exit-code | 12.77 | 0.95 | 0.50 | 9.02 | 0.94 |
| git rev-list --count --left-right @{upstream}...HEAD | 13.50 | 1.02 | 0.49 | 9.56 | 0.97 |
| date +%H:%M:%S | 3.82 | 1.02 | 0.45 | 0.09 | 0.78 |

外部用 NXLS0 同 NXEND 量左右 prompt，P50 係 62.61 ms。上輪冇加 probes 量到 60.94 ms。
兩輪冇交替跑，唔可以將差額全數歸因於 profiler。
今輪五條 Git 指令合計 51.13 ms，加埋 date 係 54.98 ms。
每輪用外部時間減去六條指令各自嘅 elapsed time，差額 P50 係 7.71 ms。
當中包括 Fish 執行 theme、準備指令、處理輸出同外部計時誤差。唔同欄嘅 P50 唔一定加得返總數。

## 點樣解讀 CSV

- 用相同 Windows performance counter 對時。每輪先將各指令同一階段相加，再取中位數。
- spawn_pack 由 Nixspan Rust posix_spawn 入口到 nx_dispatch。verify 包括鎖定路徑同檢查 PE。
- claim 包括連接 daemon 同收取 lease。within_claim_connect 係當中嘅連線時間。
- validate 核對 worker 身份同 mailbox。bind 包括 fd、mount 同 ack。monitor 包括 registry 同開 monitor thread。
- 呢條路徑用 SetEvent 放行 worker。wake 量到 worker 醒，worker 包括整理路徑同解除 mapping。
- load 由 LdrLoadDll 前量到模組入口，包括搵 nx_tool_v1。呢度冇另外執行 execve。
- import、env 同 args 係 libc startup。main 包括 Git 入面嘅 libc 呼叫，量到 main 返回或進入 exit。
- callbacks、flush 分別包括 atexit 同 stdio 清理。terminate 包括 RtlExitUserProcess、Windows 清理同 monitor 排程。
- collect 係收到 process signal 至 ns_wait 返回。reap 量到 Rust wait 取走 status，唔代表所有非同步清理已經完成。
- overlap_wait 係 monitor 執行 ns_wait 嘅實際時間。佢同 child 重疊，唔可以再加落總數。
- gap_before 由上一條指令收回 status 計起。第一條 Git 前面包括 ls 尾段同 prompt 開頭。ls 本身唔計入 prompt。
- handles 係剛收回 status 嘅抽樣，monitor 可能仍然持有 Launch。另一次每輪執行完左右 prompt 後用 read 暫停，
  等 80 ms 再由測試程式讀 Fish 嘅 handle count。35 輪全部係 90，Fish 同 daemon 都正常退出。
  呢個檢查唔涵蓋所有 heap allocation。

## 優先研究

1. [上輪 API profile](libc-profile-stat.csv) 顯示 git diff 有 45 次 lstat，合計 6.81 ms。
   可以先量讀 shebang 同查 metadata 各佔幾多，尤其係普通 tracked files。
   git rev-list 有 42 次 lstat、21 次 stat 同 21 次 open，值得分開量 ref 同 object lookup。
2. 六次 claim 共 5.74 ms，當中連線只佔 0.64 ms。下一步可以拆開量 daemon 驗證、等候可用 worker 同傳遞 handle。
3. 六次 terminate 共 5.86 ms。要再分開 Windows teardown 同 monitor 排程先判斷可以省幾多。
   六次 libc startup 三段各自合計 1.18、0.09、0.10 ms，優先次序較低。

## 重跑

沿用 [libc profile](libc-profile.md) 所需嘅 Windows build 同乾淨測試 repo。
先喺獨立 Fish build 複製 Nixspan Rust posix backend，再用
`python -B tests/profile-prompt/rust.py build/fish/flowwork/posix` 加 probes。
用原有 Fish build 流程連同呢份 backend 編譯，將 fish-shell.lib 同 pcre2-32.lib 放喺 build/fish/flowwork。
之後喺 Windows 開發環境執行以下兩行。

```cmd
call llvm.cmd profile-prompt
python -B tests\profile-prompt\measure.py
```

每次更換基線都要用全新 build/flow。測試版改咗私人 mailbox 同模組入口，只可以喺該目錄跑固定嘅順序測試。
只重連 Git、ls 同 date，唔好用嚟執行其他指令。原始 flow.bin 包含指令參數，留喺 VM。
最後一輪收回 date status 後先寫檔，呢次寫檔包含喺外部計時。CSV 只輸出固定指令名稱同統計數據。
