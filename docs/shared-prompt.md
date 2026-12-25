# G 版 shared memory 同 Git prompt

G 沿用 [F](lazy-prompt.md) 嘅 shebang 同 chmod 行為。只改測試版 Nixspan libc 同 Win32 host，
沿用現有 process pool，冇新增 cache worker。Fish 第一次準備 command 時建立一頁 4 KiB mapping。
每個 Native process 按需要 map 一次，隨即關 section handle，離開時 unmap。
Fish 結束時關閉自己嘅 handle。呢個 prototype 用 SSH session 0 嘅固定名稱，測試要逐組跑。
Native client 連唔到 mapping 就用 F 嘅 reader。

## 點樣避免讀到舊值

- 一頁有一個 64-bit generation 同 511 個固定 slots。用 volume serial、file ID、建立時間產生 fingerprint。
  只記錄查唔到 NIXSPAN.MODE 嘅檔案。成功寫 EA 後會原子更新 generation，令整頁舊記錄失效。
- 外部 writer 唔會更新 generation。每次命中都要用同一個 handle 查 FileEaInformation。
  只有 EaSize 係零先可以略過 NtQueryEaFile。查詢失敗或者有 EA 就清除提示，再查指定名稱。
  所以即使 fingerprint 撞咗，或者有其他 EA，都唔會靠舊記錄決定權限。
- 0 同 1 長度一樣，兩者都唔會 cache。執行同 access 直接查 EA。
  外部 writer 保持 handle 開啟時，VM 嘅 directory notification 喺寫入後 50 ms 內未有回應。
  呢個觀察只適用於今次環境。G 唔依賴 notification。
- 只驗證已完成嘅寫入。檢查權限同執行之間仍然可能有並行修改。
  Fish 嘅 test -x plain 亦保留 F 已知限制，會接受冇 EA 嘅普通檔案做候選。實際執行回傳 126。

## MINI Windows VM

Fish 4.9.3、OMF default、Git 2.56.1，乾淨 nxbranch 有 32 個 tracked files。
沿用 D、E、F 獨立安裝同 F 嘅 Rust libraries。G 同 pG 用 Windows Clang 重新 build Nixspan runtime，
重新 link 測試程式。四版輪流做第一組，每版每輪暖機 5 次再量 30 次。
每次先跑 ls -la，計時只包括左右 prompt。表內時間取八輪各自 P50 同 P95 嘅中位數。
[960 個樣本](shared-times.csv) 同 [獨立 profiler 結果](shared-profile.csv)。

| 版本 | P50 ms | P95 ms | NtQueryEaFile | EaSize 核對 | NtReadFile | 直接 NT 呼叫 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| D | 51.32 | 74.17 | 9 | 0 | 65 | 876 |
| E | 62.48 | 70.13 | 56 | 0 | 121 | 1,097 |
| F | 57.01 | 70.15 | 56 | 0 | 65 | 1,037 |
| G | 56.93 | 70.96 | 3 | 53 | 65 | 1,057 |

按未四捨五入嘅 P50 計，G 比 D 慢 10.94%，比 E 快 8.88%，比 F 快 0.13%。
八輪入面 G 只得三輪快過 F，未見穩定改善。D 有跨 process 過期風險。
建議保留 F 做下一輪基準。

Profiler 另跑 30 次，只數五個 Git 模組同 date 直接呼叫嘅 NT API。
G 將 53 次 EA 讀取換成 53 次 EaSize 查詢。五個 Git process 各自多咗 open、map、close 同 unmap。
G 同 F 都有 184 次 NtCreateFile。兩版喺 stat 系列底下都冇錄到 NtReadFile。

## 驗證方法

先準備 [F 嘅測試環境](lazy-prompt.md)，包括 Native Bash 同 D、E、F 嘅 profiler builds。
喺 Windows VM 執行以下指令。

```cmd
set "NX_ABC_TAGS=G pG"
call llvm.cmd profile-abc
python -B tests\profile-libc\lazy-exec.py --shared
python -B tests\profile-libc\check-ea.py --shared
python -B tests\profile-libc\abc-profile.py --shared
python -B tests\profile-libc\abc.py --shared
```

兩款舊 script 執行成功，chmod -x 後回傳 126，+x 後再成功。
獨立 client 保持 mapping，八次 chmod 都見到 generation 改變。最後一個 client 離開後無法重開 mapping。
外部 writer 保持 handle 開啟，96 次寫入包括新增、同長度覆寫同刪除。
長開 fd 嘅 fstat、stat、lstat 同 access 結果一致，offset 冇變。
128 輪 chmod 同 96 次外部更新逐輪核對 handles、fd 集合同 live heap allocations。
Git 正確識別 1 同 32 個檔案嘅 mode changes。
Fish 每輪畫完 prompt 等輸入 80 ms 後量度，35 次都有 93 個 handles，mapping 仍然存在。
