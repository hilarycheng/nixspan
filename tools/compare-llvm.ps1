param([ValidateRange(1,6)][int]$Phase=1,[switch]$ClangFirst)
$ErrorActionPreference='Stop'
trap {
    $reason=$_.Exception.Message -replace '\s+', ' '
    $reason=$reason.Substring(0,[Math]::Min(180,$reason.Length))
    [Console]::Error.WriteLine("ERROR $PSCommandPath line $($_.InvocationInfo.ScriptLineNumber) $reason")
    exit 1
}
Set-StrictMode -Version Latest
if(-not (whoami.exe /groups | Select-String 'S-1-16-8192\b')){throw 'Medium integrity required'}
$root=Split-Path $PSScriptRoot -Parent
$build=Join-Path $root 'build'
$clang=Join-Path $build 'clang'
$tools=Join-Path $build 'llvm-host\clang64\bin'
$cases=@{
    1=@('--bench','fork','check','alloc','bench')
    2=@('--alloc-bench','fork','check','alloc','alloc-bench')
    3=@('--fs-bench','fs-test')
    4=@('--process-bench','process-test')
    5=@('--fd-bench','fd-test','core','empty','true','send','recv')
    6=@('--libc-bench','libc-test')
}
$case=$cases[$Phase]
$locks=@()
$oldPath=$env:PATH
try {
    foreach($dir in @($build,$clang,"$build\native","$clang\native")){
        if((Get-Item -LiteralPath $dir).Attributes -band [IO.FileAttributes]::ReparsePoint){throw $dir}
    }
    $env:PATH="$tools;C:\msys64\clang64\bin;$oldPath"
    foreach($base in @($build,$clang)){
        foreach($name in @('runner')+$case[1..($case.Length-1)]){
            $file=if($name -eq 'runner'){"$base\runner.exe"}else{"$base\native\$name.exe"}
            if((Get-Item -LiteralPath $file).Attributes -band [IO.FileAttributes]::ReparsePoint){throw $file}
            $locks+=[IO.File]::Open($file,'Open','Read','Read')
            if($name -eq 'runner'){continue}
            $pe=& "$tools\llvm-readobj.exe" --file-headers --coff-load-config --coff-imports --coff-debug-directory $file
            if($LASTEXITCODE){throw $file}
            $imports=@($pe | Where-Object {$_ -match '^\s*Name: '})
            if($imports.Count -ne 1 -or $imports[0].Trim() -ne 'Name: ntdll.dll'){throw "Imports: $file"}
            foreach($check in @('IMAGE_FILE_MACHINE_AMD64','IMAGE_SUBSYSTEM_NATIVE','DYNAMIC_BASE',
                'HIGH_ENTROPY_VA','NX_COMPAT','GUARD_CF','EX_CET_COMPAT',
                'SecurityCookie: 0x[1-9a-f]','GuardCFCheckDispatch: 0x[1-9a-f]')){
                if(!($pe -match $check)){throw "$file missing $check"}
            }
        }
    }
    $env:PATH=$oldPath
    if((Get-FileHash "$build\runner.exe").Hash -ne (Get-FileHash "$clang\runner.exe").Hash){
        throw 'Rebuild the Clang targets with the current runner'
    }
    $order=if($ClangFirst){@($clang,$build)}else{@($build,$clang)}
    foreach($base in $order){
        $compiler=if($base -eq $build){'MSVC'}else{'Clang + LLD'}
        $result=& "$base\runner.exe" $case[0] 2>&1
        if($LASTEXITCODE){throw "Phase $Phase failed in $base exit $LASTEXITCODE"}
        if($env:NX_BENCH_STREAM -eq '1'){
            $compiler
            $result
        }else{
            $result | python.exe -B "$root\tests\native-report.py" "$compiler phase $Phase"
            if($LASTEXITCODE){throw "Phase $Phase report failed"}
        }
    }
}finally{
    $env:PATH=$oldPath
    foreach($lock in $locks){$lock.Dispose()}
}
