# 舊 script 同跨 process EA 更新

測試版 E 以 [D](ea-prompt.md) 作對照，只修改 Windows 測試目錄入面嘅 Nixspan 副本。
E 每次重新讀 NIXSPAN.MODE，唔會跨次保留 EaSize 提示。普通檔案冇 EA 時，先讀 3 bytes，
遇到 #! 再用原有 parser 檢查最多 256 bytes。明確嘅 0 優先過 shebang，1 表示 owner execute。
檢查已有 fd 時另外開同一個檔案物件，唔會改 caller 嘅 offset。Fish 測試版亦重新連結 host，
讓 script 判斷尊重明確嘅 0。保留 .exe 原有規則。

chmod -x 只會喺確認唔係支援嘅 script 時刪除 NIXSPAN.MODE。
支援嘅 script 或未能讀到 header 時寫 0。普通檔案之後如果改成有 shebang，就會重新推斷。
刪除同寫入只指定 NIXSPAN.MODE。冇改正式版本。

## MINI Windows VM

Fish 4.9.3、OMF default、Git 2.56.1，32 個 tracked files，乾淨 nxbranch。
每組六輪，D/E 交替先後。每輪暖機 5 次再量 30 次。先執行 ls，再量左右 prompt。
以下用六輪相應 percentile 嘅中位數。[360 個樣本](compat-times.csv)

| 組別 | P50 ms | P95 ms | EA reads | NtReadFile | 直接 Nt 呼叫 |
| --- | ---: | ---: | ---: | ---: | ---: |
| D | 51.13 | 73.20 | 9 | 65 | 876 |
| E | 61.90 | 70.57 | 56 | 121 | 1,097 |

E 嘅 P50 多 10.76 ms，約 21%。P95 變動較大。測試同時改咗舊 script fallback 同 EA 查詢策略，
唔可以將差額全部歸因於其中一項。呢組 repo 冇預先寫入 EA。
[另一組 30 輪 profile](compat-profile.csv) 只計五條 Git 指令同 date。stat、lstat、fstat
累積 P50 由 6.63 升到 16.45 ms，當中 E 嘅 legacy_header 佔 3.51 ms。
header_nested_nt 包括為保留 fd offset 而額外開關 handle 嘅 Nt 呼叫。

## 驗證同限制

- 128 輪原有 ea-check 通過。Git 分別識別 1 同 32 個檔案嘅 mode changes。
- 另一個 Windows process 保持 writer handle 開啟，循環寫 0、1 同刪除 EA。
  Native reader 用原有 fd 同 path，96 次同步後嘅 fstat、stat、lstat 同 access 都正確。
  每輪檢查 fd offset、Windows handles、fd 集合同 live heap allocations。
- 舊 env bash script 冇 EA 時顯示 0700，-x 後 0600，EA 為 0。普通文字檔 -x 後 EA 消失，
  另一個 OTHER EA 保持原值。Fish test -x 亦有跟隨 script 權限改變。
- 未驗證同時寫入嘅原子性或非 NTFS。EA 同 readonly 屬性分開寫，失敗時只嘗試還原。
  測試安裝冇 sh 或 bash interpreter，未驗證完整 script body 執行。E 仍然係 prototype。

沿用 D 嘅 Windows build inputs 同安裝，喺 Windows 開發環境執行以下指令。

```cmd
set "NX_ABC_TAGS=E pE"
call llvm.cmd profile-abc
python -B tests\profile-libc\check-ea.py --compat
python -B tests\profile-libc\abc-profile.py --compat
python -B tests\profile-libc\abc.py --compat
```
