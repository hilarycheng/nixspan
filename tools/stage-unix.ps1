param([Parameter(Mandatory)][string]$Prefix)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
if(!(whoami.exe /groups | Select-String 'S-1-16-8192\b')){throw 'Medium integrity required'}
$build=Join-Path (Split-Path $PSScriptRoot -Parent) 'build\clang'
$root=[IO.Path]::GetFullPath($Prefix)
if($root -notmatch '^[A-Za-z]:\\[^:]+$' -or (Test-Path -LiteralPath $root)){throw 'Use a new local prefix'}
$parent=Get-Item -LiteralPath (Split-Path $root -Parent)
while($parent){
    if($parent.Attributes -band [IO.FileAttributes]::ReparsePoint){throw $parent}
    $parent=$parent.Parent
}
$user=[Environment]::UserName
if($user -match '[\\/:*?"<>|%]|[. ]$'){throw 'Unsupported username'}
function Copy-PackageFile($Source,$Relative){
    $item=Get-Item -LiteralPath $Source
    if($item.Attributes -band [IO.FileAttributes]::ReparsePoint){throw $item}
    $dest=Join-Path $root $Relative
    [IO.File]::Copy($item.FullName,$dest,$false)
    if((Get-FileHash -LiteralPath $Source).Hash -ne (Get-FileHash -LiteralPath $dest).Hash){throw $dest}
}
New-Item -ItemType Directory -Path $root | Out-Null
foreach($dir in 'bin','etc\fish',"home\$user",'tmp','usr\bin','usr\include','usr\lib','usr\libexec',
    'usr\share\fish','usr\share\nixspan','var\cache','var\log','var\tmp'){
    [IO.Directory]::CreateDirectory((Join-Path $root $dir)) | Out-Null
}
Copy-PackageFile "$build\fish.exe" 'bin\fish.exe'
Copy-PackageFile "$build\bash\bash.exe" 'bin\bash.exe'
Copy-PackageFile "$build\bash\bin\bash.exe" 'bin\bash-native.exe'
Copy-PackageFile "$build\sbase\LICENSE" 'usr\share\nixspan\sbase-LICENSE'
foreach($license in 'COPYING.coreutils','COPYING.diffutils','COPYING.find','COPYING.grep','COPYING.sed','COPYING.rev','COPYING.procps','COPYING.LIB.procps'){
    Copy-PackageFile "$build\sbase\$license" "usr\share\nixspan\$license"
}
$recipe=Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot '..\ports\sbase\0.1\build.sh')
if($recipe -cnotmatch '(?m)^sbase_programs=\(([a-z0-9_ \r\n]+)\)'){throw 'Invalid package list'}
foreach($name in $Matches[1].Trim() -split '\s+'){
    Copy-PackageFile "$build\sbase\$name.exe" "bin\$name.exe"
    Copy-PackageFile "$build\sbase\$name.nx.dll" "bin\$name.nx.dll"
    & python.exe -B "$PSScriptRoot\cross\pair.py" --verify "$root\bin\$name.exe" "$root\bin\$name.nx.dll"
    if($LASTEXITCODE -ne 0){throw "Invalid installed module for $name"}
}
foreach($name in 'interactive','prompt','session'){
    Copy-PackageFile "$build\share\nixspan\$name.fish" "usr\share\nixspan\$name.fish"
}
[IO.File]::WriteAllText("$root\etc\fstab",'')
[IO.File]::WriteAllText("$root\etc\nixspan.conf","[user]"+[char]10+'home = /home/%USERNAME%'+[char]10)
$root
