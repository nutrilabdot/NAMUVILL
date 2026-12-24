# 실제 Windows 에서 exe 가 켜지는지, 옛 버전이 배포본으로 스스로 업데이트되는지 확인한다 (CI용).
param([Parameter(Mandatory)][string]$Exe, [Parameter(Mandatory)][string]$OldExe)
$ErrorActionPreference = 'Stop'

function Stop-App { Get-Process Namuville -ErrorAction SilentlyContinue | Stop-Process -Force; Start-Sleep 1 }

$dir = Join-Path $env:RUNNER_TEMP 'smoke'
New-Item -ItemType Directory -Force $dir | Out-Null

# 1. 실행: 업데이트 확인(5초 뒤)까지 지나도 살아 있어야 한다.
$app = Join-Path $dir 'Namuville.exe'
Copy-Item $Exe $app
$p = Start-Process $app -PassThru
Start-Sleep 12
if ($p.HasExited) { throw "실행 직후 종료됨 (코드 $($p.ExitCode))" }
if ((Get-FileHash $app).Hash -ne (Get-FileHash $Exe).Hash) { throw '최신 버전인데 exe 가 바뀜' }
Stop-App
Write-Host 'OK: 실행'

# 2. 업데이트: 0.0.1 빌드가 현재 배포본으로 바뀌고 다시 시작해야 한다.
$want = ((Invoke-WebRequest "https://github.com/$env:GITHUB_REPOSITORY/releases/latest/download/latest.txt").Content |
    ForEach-Object { if ($_ -is [byte[]]) { [Text.Encoding]::UTF8.GetString($_) } else { $_ } }) -replace '(?s).*sha256=([0-9a-f]{64}).*', '$1'
Copy-Item $OldExe $app -Force
$p = Start-Process $app -PassThru
for ($i = 0; $i -lt 45; $i++) {
    Start-Sleep 1
    if ($p.HasExited) { break }
}
$got = (Get-FileHash $app).Hash.ToLower()
$running = @(Get-Process Namuville -ErrorAction SilentlyContinue).Count
Stop-App
if ($got -ne $want) { throw "업데이트되지 않음: $got (기대 $want)" }
if ($running -ne 1) { throw "업데이트 후 실행 중인 프로세스 수: $running" }
Write-Host 'OK: 자동 업데이트'
