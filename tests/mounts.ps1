param([string]$Baseline,[ValidateSet(99)][int]$Samples=99)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
trap {
    $reason=$_.Exception.Message -replace '\s+', ' '
    $reason=$reason.Substring(0,[Math]::Min(180,$reason.Length))
    [Console]::Error.WriteLine("ERROR $PSCommandPath line $($_.InvocationInfo.ScriptLineNumber) $reason")
    exit 1
}
if(!(whoami.exe /groups | Select-String 'S-1-16-8192\b')){throw 'Medium integrity required'}
$repo=Split-Path $PSScriptRoot -Parent
$work=(New-Item -ItemType Directory -Path (Join-Path $repo ('build\mount-'+[guid]::NewGuid().ToString('N')))).FullName
$root=& "$repo\tools\stage-unix.ps1" -Prefix "$work\root" -PassThru
$cwd=(New-Item -ItemType Directory "$work\work").FullName
$projects=(New-Item -ItemType Directory "$work\project files").FullName
$nested=(New-Item -ItemType Directory "$work\nested").FullName
$junction=New-Item -ItemType Junction -Path "$work\alias" -Target $nested
$link=$junction.FullName.Replace('\','/')
$user=[Environment]::UserName
$unixHome="/home/$user"
$fstab="$root\etc\fstab"
$conf="$root\etc\nixspan.conf"
$src=$projects.Replace('\','/').Replace(' ','\040')
$other=$nested.Replace('\','/')
$entries="$src /projects ntfs defaults 0 0"+[char]10+"$other /projects/sub ntfs defaults 0 0"
[IO.File]::WriteAllText("$projects\marker","alpha")
[IO.File]::WriteAllText("$nested\marker","beta")
[IO.File]::WriteAllText("$cwd\marker","gamma")
[IO.File]::WriteAllText("$root\home\$user\marker","local")
$locks=@()
function Start-TestShell($Image,$Line){
    $start=[Diagnostics.ProcessStartInfo]::new()
    $start.UseShellExecute=$false
    $start.FileName=$Image
    $start.WorkingDirectory=$cwd
    $start.RedirectStandardOutput=$true
    $start.RedirectStandardError=$true
    $start.RedirectStandardInput=$true
    $start.Environment['PATH']='/bin'
    $start.Environment['TERM']='dumb'
    $start.Environment['LANG']='C.UTF-8'
    $start.Environment['HOME']=$cwd.Replace('\','/')
    if($Image.EndsWith('fish.exe')){
        $start.ArgumentList.Add('-N')
        $start.ArgumentList.Add('-P')
    }
    $start.ArgumentList.Add('-c')
    $start.ArgumentList.Add($Line)
    [Diagnostics.Process]::Start($start)
}
function Invoke-TestShell($Image,$Line,$Expected=0){
    $watch=[Diagnostics.Stopwatch]::StartNew()
    $p=Start-TestShell $Image $Line
    try {
        $p.StandardInput.Close()
        $stdout=$p.StandardOutput.ReadToEndAsync()
        $stderr=$p.StandardError.ReadToEndAsync()
        if(!$p.WaitForExit(20000)){throw "Timeout $Image"}
        $watch.Stop()
        if($p.ExitCode -ne $Expected){throw "$Image $Line exit $($p.ExitCode) $($stderr.Result) $($stdout.Result)"}
        [pscustomobject]@{Output=$stdout.Result.TrimEnd().Replace([string][char]13,'');Ms=$watch.Elapsed.TotalMilliseconds}
    }finally{$p.Dispose()}
}
function Save-Measurement($Label,$Values){
    $t=@($Values | Sort-Object)
    if($t.Count -ne 99){throw "Incomplete measurement $Label"}
    $stats=[ordered]@{mean=($t | Measure-Object -Average).Average; median=$t[49]; low=$t[0]; high=$t[98]
        p90=$t[89]; p95=$t[94]; p99=$t[98]}
    $row=@{label=$Label;benchmark=$stats} | ConvertTo-Json -Compress
    $file=if($env:NX_PERF_FILE){$env:NX_PERF_FILE}else{Join-Path $repo 'build/performance.jsonl'}
    [IO.File]::AppendAllText($file,$row+[Environment]::NewLine,[Text.UTF8Encoding]::new($false))
}
function Measure-Lookup($Image,$Path){
    $line=if($Image.EndsWith('fish.exe')){
        'while read -l request; '+("test -f $Path; or exit 3; "*100)+'echo done; end'
    }else{
        'while read request; do '+("test -f $Path || exit 3; "*100)+'echo done; done'
    }
    $p=Start-TestShell $Image $line
    try {
        $err=$p.StandardError.ReadToEndAsync()
        $times=for($i=-10;$i -lt $Samples;$i++){
            $watch=[Diagnostics.Stopwatch]::StartNew()
            $p.StandardInput.WriteLine('check')
            $reply=$p.StandardOutput.ReadLineAsync()
            if(!$reply.Wait(10000) -or $reply.Result -cne 'done'){throw "Lookup failed $Image $Path"}
            if($i -ge 0){$watch.Elapsed.TotalMilliseconds*10}
        }
        $p.StandardInput.Close()
        if(!$p.WaitForExit(10000) -or $p.ExitCode -or $err.Result){throw "Lookup exit $Image"}
        $variant=if($Image -eq $old){'before'}else{'after'}
        Save-Measurement "mount $shell $variant $Path us" $times
    }finally{$p.StandardInput.Close();$p.Dispose()}
}
function Assert-Line($Line,$Value){
    $run=Invoke-TestShell $exe $Line
    if($run.Output -cne $Value){throw "$shell $Line expected [$Value] got [$($run.Output)]"}
}
try {
    $images=@("$root\bin")
    if($Baseline){
        $Baseline=(Resolve-Path -LiteralPath $Baseline).Path
        $images+=@($Baseline,"$Baseline\utils","$Baseline\bash","$Baseline\bash\bin")
    }
    foreach($dir in $images){
        if((Get-Item -LiteralPath $dir).Attributes -band [IO.FileAttributes]::ReparsePoint){throw $dir}
        foreach($item in Get-ChildItem -LiteralPath $dir -File -Filter '*.exe'){
            if($item.Attributes -band [IO.FileAttributes]::ReparsePoint){throw $item}
            $locks+=[IO.File]::Open($item.FullName,'Open','Read','Read')
        }
    }
    foreach($shell in 'fish','bash'){
        $exe="$root\bin\$shell.exe"
        [IO.File]::WriteAllText($fstab,$entries)
        [IO.File]::WriteAllText($conf,"[user]"+[char]10+'home = /home/%USERNAME%')
        Assert-Line 'echo $HOME; echo ~' ($unixHome+[char]10+$unixHome)
        Assert-Line 'cd ~; pwd; cat marker' ($unixHome+[char]10+'local')
        Assert-Line 'cat /projects/marker /projects/sub/marker' 'alphabeta'
        Assert-Line 'cd /projects; pwd; cat marker' ('/projects'+[char]10+'alpha')
        Assert-Line 'cat /projects/sub/marker | cat' 'beta'
        Assert-Line 'ls /projects' 'marker'
        Assert-Line '/usr/bin/cat /projects/marker' 'alpha'
        Assert-Line 'cat /etc/nixspan.conf' ("[user]"+[char]10+'home = /home/%USERNAME%')
        Assert-Line 'cd /tmp; pwd' '/tmp'
        Assert-Line "bash -c 'cat /projects/marker'" 'alpha'
        Assert-Line 'echo "# empty" > /etc/fstab; cat /projects/marker' 'alpha'
        if([IO.File]::ReadAllText($fstab).Trim() -ne '# empty'){throw 'Snapshot fixture'}
        [IO.File]::WriteAllText($conf,"[user]"+[char]10+'home = /projects')
        $null=Invoke-TestShell $exe 'echo invalid' 125
        [IO.File]::WriteAllText($fstab,$entries)
        Assert-Line 'cd ~; pwd; cat marker' ('/projects'+[char]10+'alpha')
        $drive='/'+$cwd.Substring(0,1).ToLowerInvariant()+$cwd.Substring(2).Replace('\','/')
        [IO.File]::WriteAllText($conf,"[user]"+[char]10+"home = $drive")
        Assert-Line 'cd ~; pwd; cat marker' ($drive+[char]10+'gamma')
        [IO.File]::WriteAllText($conf,"[user]"+[char]10+'home = /home/%USERNAME%')
        $null=Invoke-TestShell $exe 'cat /projects/../work/marker' 1
        foreach($invalid in @("$link /projects ntfs defaults 0 0","$src /bin ntfs defaults 0 0",("$src /projects ntfs defaults 0 0"+[char]10+$entries),
            "$src /projects ntfs ro 0 0","$src/.. /projects ntfs defaults 0 0","//server/share /projects ntfs defaults 0 0")){
            [IO.File]::WriteAllText($fstab,$invalid)
            $null=Invoke-TestShell $exe 'echo invalid' 125
        }
        [IO.File]::WriteAllText($fstab,$entries)
        [IO.File]::WriteAllText($conf,"[user]"+[char]10+'home = /home/../etc')
        $null=Invoke-TestShell $exe 'echo invalid' 125
        [IO.File]::WriteAllText($conf,"[user]"+[char]10+'home = /home/%USERNAME%')
    }
    if($Baseline){
        foreach($shell in 'fish','bash'){
            $old=if($shell -eq 'fish'){"$Baseline\fish.exe"}else{"$Baseline\bash\bash.exe"}
            $pair=@($old,"$root\bin\$shell.exe")
            Measure-Lookup $old 'marker'
            Measure-Lookup $pair[1] 'marker'
            Measure-Lookup $pair[1] '/projects/marker'
            foreach($cmd in 'exit 0','cat marker'){
                $times=@{0=@();1=@()}
                for($i=-10;$i -lt $Samples;$i++){
                    foreach($j in 0,1){
                        $k=($i+$j) -band 1
                        $run=Invoke-TestShell $pair[$k] $cmd
                        if($cmd -eq 'cat marker' -and $run.Output -cne 'gamma'){throw 'Benchmark mismatch'}
                        if($i -ge 0){$times[$k]+=$run.Ms}
                    }
                }
                foreach($k in 0,1){
                    $variant=@('before','after')[$k]
                    Save-Measurement "mount $shell $cmd $variant ms" $times[$k]
                }
            }
        }
    }
}finally{
    foreach($h in $locks){$h.Dispose()}
    if(Test-Path -LiteralPath $link){[IO.Directory]::Delete($link)}
    Remove-Item -LiteralPath $work -Recurse -Force
}
