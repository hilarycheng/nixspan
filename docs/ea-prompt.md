# 用 NTFS EaSize 減少 Git prompt 嘅 EA 查詢

MINI Windows VM，Fish 4.9.3、OMF default、Git 2.56.1，32 個 tracked files，乾淨嘅 nxbranch。
沿用 [A/B/C](abc-shebang.md) 嘅測試安裝。新編譯嘅 D0 同 D 都只放喺 build/abc-*。
每輪先跑 ls，再量左右 prompt。每組暖機 5 次再量 30 次，每輪將第一組移到最後，輪流做第一組。
以下係五輪相應 percentile 嘅中位數。[750 個原始樣本](ea-times.csv)

| 版本 | P50 ms | P95 ms | 直接 Nt 呼叫 | EA 讀取 | 目錄查詢 |
| --- | ---: | ---: | ---: | ---: | ---: |
| A 原本 256-byte probe | 60.56 | 70.54 | 1,014 | 0 | 8 |
| B 先讀 3 bytes | 60.14 | 69.94 | 1,014 | 0 | 8 |
| C 取消 stat script detection | 50.50 | 64.74 | 840 | 0 | 8 |
| D0 直接讀 EA | 55.98 | 68.65 | 1,037 | 56 | 8 |
| D 先查 EaSize | 51.32 | 68.89 | 876 | 9 | 17 |

直接 Nt 呼叫由另一組 probes 量度，只計五個 Git 模組同 date，每輪合計再取 30 輪 P50。
[逐條指令 CSV](ea-profile.csv) 顯示 git diff 嘅 EA 讀取由 34 次減到 1 次。
D 比 D0 少 161 次直接 Nt 呼叫，P50 少 4.66 ms。P95 冇相應改善。
主測試嘅 tracked files 冇 NIXSPAN.MODE。另用兩份 repo 副本將檔案先 +x 再 -x，令 EA 值為 0。
每組額外量一輪 30 次。1 個有 EA 時 D 50.87 ms、D0 56.46 ms。
32 個都有 EA 時 D 56.13 ms、D0 56.27 ms，差距好細。

## 實作範圍

- 測試版用普通檔案嘅 NIXSPAN.MODE 一個 byte 儲存 owner execute bit，冇 EA 就當 0。
  保留 .exe 原有推斷。冇 EA 嘅舊 shebang scripts 唔會自動顯示 +x。冇改 Fish 自己嘅 execution policy。
- D0 同 D 都沿用按名查 metadata 嘅路徑。D0 對需要判斷 EA 嘅普通檔案再開 handle 查詢。
  D 每個 process 最多額外掃 8 次 parent directory，每次只讀第一頁 16 KiB。
  只記錄最多 128 個 EaSize 為零嘅提示。每次都對照新查嘅 anchor、file ID、建立同變更時間。
  唔匹配、目錄唔准讀或者超出預算就用 handle 查 EA。唔會保留目錄 handle。
- chmod 清空提示。提示只用嚟跳過讀取，唔會授予執行權限。未驗證其他 process 同時寫 EA、
  timestamp 未更新、非 NTFS、完整 ACL 同 hard link 行為。EA 同 readonly 屬性分開寫，唔保證原子性。
  D 需要額外 EA 權限。呢個版本只供測試，唔係完整 POSIX chmod 或 exec 實作。

## 驗證

沿用 [libc profiler](libc-profile.md) 嘅 Windows build inputs。喺 Windows 開發環境執行以下指令。
今輪重用同一基線嘅 A/B/C 同 pA/pB/pC，設定 NX_ABC_TAGS 為 D D0 pD pD0。
首次建立全部組別時唔需要設定呢個變數。

```cmd
call llvm.cmd profile-abc
python -B tests\profile-libc\check-ea.py
python -B tests\profile-libc\abc-profile.py
python -B tests\profile-libc\abc.py
```

ea-check 喺同一個 process 做 128 輪 chmod、lstat、stat、fstat、access 同失敗路徑測試。
逐輪比較 Windows handle 數量、fd 集合同 Nixspan live heap allocations。全部一致。
check-ea.py 用獨立 repo 副本測 GNU chmod，強制更新 mtime，確認 Git 開啟 core.filemode 後
準確識別 1 個同 32 個檔案嘅 mode change，-x 後冇多餘差異。
