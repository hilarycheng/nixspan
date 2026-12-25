# M 版 libc 嘅 access(R_OK) 預查

## 一項改動

[L](effective-prompt.md) 會先用 NtQueryInformationByName 排除缺失路徑，
再用 NtCreateFile 驗證讀取權。M 只改第一步嘅選擇。
對已識別嘅本地 volume，單獨要求 R_OK 時，近期開檔成功嘅路徑可以直接開檔。
其他情況沿用 L。冇按 executable、Git config 名稱或者 caller 加特例。
正式 runtime 同 upstream code 冇改。

[實作](../tests/profile-libc/lookup.py) 喺原有 resolver 完成路徑同 mount 檢查後，
用 anchor 同 UTF-16 路徑揀一個 slot。每個 process 有 256 個單 byte 嘅提示。
每次實際開檔後，用 atomic store 記低成功與否。
失敗就清除提示。兩個檔名撞到同一個 slot，最多只會改變下次有冇預查。
提示唔可以直接令 access 成功，亦唔可以直接拒絕讀取。

## 權限同資源邊界

- 只讀取已解析路徑嘅 Length / 2 個 UTF-16 code units。索引用陣列長度取餘數。
- 唔保留檔名、檔案內容、權限、handle 或 pointer。冇新增 shared memory、IPC 或 heap allocation。
- access 用原有權限同 sharing flags 開檔，返回前關閉 handle。fopen 重新解析路徑同開檔。
  每次開檔都交俾 Windows 檢查 [NtCreateFile 要求](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/ntifs/nf-ntifs-ntcreatefile)。
- access 同 fopen 之間仍然可以換檔。程式要檢查 fopen 回傳值，唔可以假設兩次操作指向同一個檔案。

[跨 process 測試](../tests/profile-libc/access.py) 喺獨立目錄用 pipe 同步兩個 process。
Native 程式先做兩次成功嘅 access。另一個 process 撤回讀權、獨佔、刪檔或用 B 取代 A。
Native 程式再做 fopen 同 access。前三種情況要分別收到 EACCES、EBUSY、ENOENT。
換檔後只可以讀到 B 同 EOF。每個情況重複八次，每次核對 handles、allocations 同 descriptors。

## MINI Windows VM

Windows Clang 重建 K、L、M 私有 runtime，同一批 upstream objects 重新 link。
沿用 L 嘅 [測試方法](effective-prompt.md)，Fish 4.9.3、Git 2.56.1、OMF default。
缺失同齊全指 system、global 同 XDG 三份 config。兩組都保留 repo 嘅 .git/config。
每個組合輪流排第一、第二同第三，每輪暖機兩次再量十次。每次先執行 ls -la，
只計左右 prompt 嘅 wall time。下表用每組 30 個樣本嘅中位數同第 29 個排序值。

| tracked | config | K P50 / P95 ms | L P50 / P95 ms | M P50 / P95 ms | M 比 L 減少 P50 |
| ---: | --- | ---: | ---: | ---: | ---: |
| 32 | 缺失 | 52.566 / 82.02 | 55.776 / 85.47 | 57.185 / 93.73 | -2.53% |
| 32 | 齊全 | 68.724 / 107.91 | 70.225 / 106.74 | 67.177 / 106.09 | 4.34% |
| 1,000 | 缺失 | 52.470 / 89.13 | 52.041 / 93.01 | 51.931 / 91.34 | 0.21% |
| 1,000 | 齊全 | 64.944 / 68.38 | 64.736 / 67.45 | 64.532 / 68.52 | 0.32% |
| 10,000 | 缺失 | 104.798 / 146.30 | 102.050 / 124.80 | 101.751 / 129.67 | 0.29% |
| 10,000 | 齊全 | 114.704 / 117.78 | 115.004 / 121.68 | 114.205 / 118.36 | 0.69% |

[540 個 prompt 樣本](direct-times.csv) 有明顯波動。三組 config 齊全嘅測試，
M 都係三輪中有兩輪 P50 較 L 低。未見穩定嘅整體加速。

### 獨立 libc 測試

[六輪測試](direct-exe.csv) 用齊六種執行次序。每版每輪暖機五組再量三十組。
每組做十六次，以下係每次操作平均耗時嘅中位數，單位 µs。配對包括 fclose，唔讀內容。

| 操作 | K | L | M | M 比 L 減少 |
| --- | ---: | ---: | ---: | ---: |
| 同一普通檔案反覆 R_OK | 137.050 | 137.922 | 125.322 | 9.14% |
| 同一普通檔案反覆 R_OK 加 fopen | 262.316 | 262.709 | 250.047 | 4.82% |
| 缺失 R_OK | 5.934 | 5.934 | 6.350 | -7.00% |

### NT API 次數

[獨立 32-file trace](direct-counts.csv) 每組量 30 次。只計五條 Git 指令同 date。
下表係每次 prompt 嘅呼叫次數。沿用 tK、tL，今輪另建 tM。

| config | 版本 | NtCreateFile | NtOpenFile | NtQueryInformationByName |
| --- | --- | ---: | ---: | ---: |
| 缺失 | K、L | 86 | 11 | 287 |
| 缺失 | M | 86 | 11 | 284 |
| 齊全 | K、L | 164 | 11 | 273 |
| 齊全 | M | 164 | 11 | 261 |

齊全組按三個 config 路徑篩選 VM 嘅 lookup.csv。每版分別有 39 次 access 開檔
同 39 次 fopen 開檔。access 嘅 NtQueryInformationByName 由 39 次減到 30 次。
另外三次節省來自其他路徑。M 冇將兩個開檔合併。

### 驗證範圍

K、L、M 各自通過 32 次跨 process 變更同 128 輪 ACL、sharing、link、資源檢查。
M 亦通過 128 輪路徑檢查、96 次 EA 變更、WSL2 mode 同 ownership、
Git chmod +/-x。35 次 idle Fish 量度都係 92 個 handles。測試後已核對臨時 repo 同 config 清理。

另跑原版 per-session worker-pool regression。六個 Rust 測試通過。
check 同 check-parallel 都通過 [權限檢查](../tests/lifecycle/pool-win.c#L68)。
Windows AccessCheck 冇授予測試 worker 對 parent、daemon 同 sibling 嘅
[PROCESS_VM_READ 等權限](https://learn.microsoft.com/en-us/windows/win32/procthread/process-security-and-access-rights)。
測試冇讀其他 process 嘅記憶體。兩種模式之後都喺第 84 行取消工作後嘅 NX_HIT 斷言失敗。
呢個獨立 suite 未通過，今輪冇改 pool。

呢項檢查唔涵蓋 Fish 用嘅 shared nxpool。舊版 [security review](security-rewise.md)
曾記錄 shared pool 嘅 parent 權限風險，今輪未核實現版有冇解決。
M 冇新增跨 process 讀取途徑。唔可以據此推斷成個系統已隔離所有 process。

### 重跑

沿用 L 嘅 Windows build 環境。以下包括重建 tK 同 tL 嘅指令。

```bat
set "NX_ABC_TAGS=K L M tK tL tM"
call llvm.cmd profile-abc
python -B tests\profile-libc\effective.py --direct --trace
python -B tests\profile-libc\effective.py --direct
python -B tests\profile-libc\access.py --direct
python -B tests\profile-libc\effective-report.py --direct
python -B tests\profile-libc\check-ea.py --direct --paths
call llvm.cmd worker-pool
```
