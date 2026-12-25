# K 版 access() 缺失路徑測試

K 沿用 [J](lookup-prompt.md) 嘅獨立測試版 Nixspan libc。只喺 access 單獨要求 R_OK 或 F_OK
時，喺已解析嘅路徑用 NtQueryInformationByName 排除缺失檔案。唔保留任何跨次結果。
明確 .exe 副檔名、要求 directory 嘅路徑、W_OK、X_OK 同組合權限沿用 J。
虛擬裝置同已安裝指令仍然先行原有分支。

STATUS_OBJECT_NAME_NOT_FOUND 直接回傳 ENOENT。STATUS_OBJECT_PATH_NOT_FOUND 仍然檢查
父目錄嘅 Nixspan link，成功展開後沿用原有深度上限再試。
查到物件、被拒絕或者其他不確定結果都照原有 access mask 開 handle。
只有原有權限檢查可以判斷成功。冇改正式 runtime、nxworker、Git 或 Fish upstream。

## MINI Windows VM

Fish 4.9.3、OMF default、Git 2.56.1，乾淨 nxbranch，32 個 tracked files。
J 同 K 用 Windows Clang 重新 build runtime，再用同一批 upstream objects 連結。
[480 個樣本](access-times.csv) 交替跑八輪，每版每輪暖機 5 次，量 30 次。
先跑 ls -la，計時只包括左右 prompt。各欄取八輪相應 percentile 嘅中位數。

| 版本 | P50 ms | P95 ms |
| --- | ---: | ---: |
| J | 47.53 | 70.43 |
| K | 46.16 | 66.31 |

K 八輪 P50 都較低，按未四捨五入嘅數字計算，少 1.37 ms，改善 2.89%。
P95 波動較大。呢個 repo 缺少多份 Git config，其他目錄未必有同樣收益。

## 每次 prompt 嘅檔案查詢

[同期 J](access-J.csv) 同 [K](access-K.csv) 另跑 30 次。只計五條 Git 指令同 date
直接呼叫嘅三款 NT API。CSV 亦包括 ls，表格已排除 ls。

| 呼叫 | J | K |
| --- | ---: | ---: |
| NtCreateFile | 126 | 86 |
| NtOpenFile | 11 | 11 |
| NtQueryInformationByName | 238 | 287 |
| 三款合計 | 375 | 384 |
| 成功開檔 | 77 | 77 |
| 失敗開檔 | 60 | 20 |

逐項比對 command、caller、路徑、權限、options 同 NTSTATUS。減少嘅 40 次全部來自 access(R_OK)，
包括 etc/gitconfig、home/.gitconfig、home/.config/git/config 各 13 次，同 home/.config/git/ignore 一次。
其中 26 次缺少最後一個 component，14 次缺少父目錄。K 用按名查詢處理呢 40 次，另外九次命中
要再開 handle。其餘 20 次失敗開檔來自 open 同 fopen，今輪冇改佢哋。

## .exe 同普通檔案

用 Native access-check 喺同一個 process 逐批計時，唔包括 spawn、複製檔案或執行 PE。
每批 16 次，按次序輪換測試項目。直接命中同省略副檔名用 16 份有效 nxpool.exe 副本。
缺失測試用 16 個唔存在嘅檔名，普通檔案命中用同一個非 .exe 檔案。
每輪每項暖機 5 批再量 30 批，用每批平均耗時嘅中位數，再取六輪中位數。

[第一版](access-first.csv) 連 .exe 都先查 metadata，直接命中嘅 R_OK 同 F_OK 分別慢 9.51% 同 10.72%。
最終 K 沿用 J 嘅 .exe 流程。[六輪實測](access-exe.csv) 每次查詢嘅單位係 μs。

| 16 次查詢一批 | J | K |
| --- | ---: | ---: |
| .exe 命中 R_OK | 126.66 | 126.48 |
| .exe 命中 F_OK | 114.85 | 113.19 |
| .exe 命中 X_OK | 134.51 | 134.37 |
| 省略 .exe 命中 X_OK | 251.80 | 250.83 |
| 省略 .exe 命中 stat | 279.71 | 277.98 |
| 普通檔案缺失 R_OK | 36.42 | 5.27 |
| 普通檔案缺失 F_OK | 33.82 | 5.70 |
| 普通檔案命中 R_OK | 126.04 | 136.95 |
| 普通檔案命中 F_OK | 114.82 | 126.24 |

.exe 命中未見穩定差異。普通檔案缺失時 R_OK 同 F_OK 分別快 85.53% 同 83.16%。
普通檔案命中時兩者六輪都較慢，分別慢 8.65% 同 9.94%。
K 暫時保留做實驗。評估正式採用之前，應該再量有齊 config 同較多普通檔案命中嘅 repo。

## 驗證同重跑

- J、K 各跑 128 輪 Native 權限測試。用 icacls 喺臨時檔案拒絕讀寫 data。
  F_OK 通過，R_OK、W_OK 同 R_OK|W_OK 回傳 EACCES。亦檢查無效 flags、兩層 link、
  建立同刪除後即時重查、chmod 同 X_OK。測試結束會還原臨時檔案 ACL。
- K 另跑 128 輪 path-check、128 輪 chmod、96 次外部 EA 修改、WSL 2 DrvFs 權限同 ownership 測試，
  以及 Git 1 同 32 個檔案嘅 filemode 測試。三類 Native 資源檢查涵蓋 handles、fd 集合同 live heap allocations。
  35 次 Fish idle 抽樣全部係 92 個 handles。以上只涵蓋受測路徑。

喺 J 嘅 Windows VM 環境執行以下指令。第一次建立 tJ 時要先 build J。

```cmd
set "NX_ABC_TAGS=J K tJ tK"
set "NX_PROBE_EXE="
call llvm.cmd profile-abc
python -B tests\profile-libc\access.py
python -B tests\profile-libc\check-ea.py --access --paths
python -B tests\profile-libc\paths.py J
python -B tests\profile-libc\paths.py K
python -B tests\profile-libc\abc.py --access
python -B tests\profile-libc\access-report.py
```

重試第一版時，build 前設定 NX_PROBE_EXE=1。第一版只量表內頭七項；
最終測試另加普通檔案命中兩項。將第一版嘅 access-exe.csv 另存為 build/access-first.csv，
再用預設設定重建 K。access-report.py --first 可以一併列出兩組數據。
