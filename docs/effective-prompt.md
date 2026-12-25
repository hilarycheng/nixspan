# L 版 access() 同 EffectiveAccess

L 喺 [K](access-prompt.md) 嘅獨立測試版 libc 加入一條 F_OK 快速路徑。
正式 runtime、nxworker 同 upstream code 都冇改。

## 點解保留實際開檔

MINI Windows VM build 26100。用 [probe](../tests/profile-libc/effective-probe.py)
喺同一個 NTFS 檔案比較 NtQueryInformationByName 嘅 FileStatLxInformation
同 NtCreateFile。三個 open 都要求 FILE_READ_ATTRIBUTES 同 SYNCHRONIZE。
R_OK 另加 FILE_READ_DATA，W_OK 另加 FILE_WRITE_DATA。表內只列開檔結果。

| 條件 | EffectiveAccess | F_OK | R_OK | W_OK |
| --- | --- | --- | --- | --- |
| 普通檔案 | 0x1f01ff | 成功 | 成功 | 成功 |
| 已獨佔開啟 | 0x1f01ff | 成功 | C0000043 | C0000043 |
| ACL 拒絕讀寫資料 | 0x1f01fc | 成功 | C0000022 | C0000022 |
| ACL 拒絕讀屬性 | 0x1f017f | 成功 | 成功 | 成功 |
| ACL 拒絕同步 | 0xf01ff | C0000022 | C0000022 | C0000022 |

獨佔開檔令 R_OK 同 W_OK 遇到 STATUS_SHARING_VIOLATION，mask 完全冇變。
拒絕讀屬性時，mask 缺少要求嘅 bit，但實際開檔仍然成功。
所以 L 保留所有資料同執行權限檢查。mask 缺少 bit 時亦會照開檔，避免誤判。

只喺已確認嘅本地 volume 上，F_OK 先可以沿用 H 嘅 by_name。
查詢要回傳完整 96 bytes，同時具備兩個 metadata 權限。
普通檔案命中就直接成功，唔取得 handle，亦唔 cache。
目錄、短名候選、SYSTEM、reparse point 同不確定結果交返原有 resolver。
明確 .exe 沿用 K。父路徑缺失仍然處理 Nixspan link。

## Windows 測試方法

用 Windows Clang 重建 J、K、L 私有 runtime，同一批 upstream objects 重新 link。
Fish 4.9.3、OMF default、Git 2.56.1。每版由同一個 32-file repo 複製獨立目錄。
較大嘅 repo 將額外檔案放喺 bulk/。用各版 Git 建立 commit，同步 nxbranch 同 base。
每次先核對 git ls-files 數量，每輪確認 git status --porcelain 乾淨。

兩組都保留 .git/config 同 tracking branch。缺失組冇 /etc/gitconfig、
/home/.gitconfig 同 /home/.config/git/config。齊全組三份都有，各自有獨立設定，
用 git config --get 驗證。每次跑完清理新增檔案同目錄。

每個組合輪流排第一、第二同第三。每輪先暖機兩次，再量十次，合共三輪。
每次執行 ls -la，之後只計 fish_prompt 同 fish_right_prompt 嘅 wall time。
[P50 同 P95](effective-times.csv) 分別用每組 30 次嘅中位數同第 29 個排序值。

| tracked | config | J P50 / P95 ms | K P50 / P95 ms | L P50 / P95 ms | L 比 K 減少 P50 |
| ---: | --- | ---: | ---: | ---: | ---: |
| 32 | 缺失 | 56.264 / 83.79 | 53.352 / 83.98 | 50.718 / 82.05 | 4.94% |
| 32 | 齊全 | 61.081 / 104.41 | 61.194 / 104.99 | 61.339 / 104.28 | -0.24% |
| 1,000 | 缺失 | 55.470 / 94.24 | 53.933 / 88.87 | 52.813 / 58.46 | 2.08% |
| 1,000 | 齊全 | 64.657 / 68.74 | 65.800 / 69.42 | 66.152 / 111.06 | -0.54% |
| 10,000 | 缺失 | 104.203 / 148.42 | 102.412 / 143.76 | 102.331 / 124.44 | 0.08% |
| 10,000 | 齊全 | 114.921 / 119.88 | 114.988 / 120.19 | 115.812 / 122.33 | -0.72% |

## 成功開檔成本

[獨立 access 測試](effective-exe.csv) 用六種排列，每輪每版 30 組，每組 16 次。
以下係每次呼叫嘅 P50，單位 µs。

| 普通檔案 | J | K | L |
| --- | ---: | ---: | ---: |
| 存在 F_OK | 113.237 | 123.263 | 5.253 |
| 存在 R_OK | 125.628 | 135.006 | 136.209 |
| 缺失 F_OK | 33.472 | 5.753 | 5.703 |
| 缺失 R_OK | 36.200 | 5.978 | 5.872 |

[32-file trace](effective-counts.csv) 每組另跑 30 次。只計五條 Git 指令同 date。
成功同失敗開檔包括 NtCreateFile 同 NtOpenFile。最後兩欄只計 access 發出嘅 open。

| config | 版本 | 成功 | 失敗 | NtQueryInformationByName | R_OK | F_OK |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| 缺失 | J | 77 | 60 | 238 | 49 | 0 |
| 缺失 | K、L | 77 | 20 | 287 | 9 | 0 |
| 齊全 | J | 155 | 21 | 224 | 49 | 0 |
| 齊全 | K、L | 155 | 20 | 273 | 48 | 0 |

三份 config 齊全時，三版各自為呢三個路徑做 39 次 access(R_OK) 同 39 次 fopen。
K 同 L 嘅開檔次數完全相同。L 嘅 F_OK 命中快咗 95.74%，但呢個 prompt 冇用到。
各輪 wall time 有波動，未有證據顯示 L 可以穩定加快 Git prompt。
下一步可以量度成功率高嘅路徑直接開檔，省略 K 嘅預查，同時保留開檔權限檢查。

J、K、L 通過 128 輪 ACL、跨 process 獨佔、link 同資源檢查。
測試比較 handles、allocations 同 descriptors。L 亦通過 128 輪路徑檢查、
96 次跨 process 變更、WSL2 mode 同 ownership、Git 1 同 32 個檔案 chmod +/-x。
35 次 idle Fish 量度都係 92 個 handles。測試結束後核對過臨時 repo 同 config 已清理。

## 重跑

沿用 K 嘅 Windows Clang build 環境同 upstream objects。今輪沿用已有嘅 tJ 同 tK。
以下指令會重建全部六個私有版本。

```bat
set "NX_ABC_TAGS=J K L tJ tK tL"
call llvm.cmd profile-abc
python -B tests\profile-libc\effective-probe.py
python -B tests\profile-libc\access.py --effective
python -B tests\profile-libc\check-ea.py --effective --paths
python -B tests\profile-libc\effective.py
python -B tests\profile-libc\effective.py --trace
python -B tests\profile-libc\effective-report.py
```
