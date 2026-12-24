# Microsoft Defender 로 exe 를 검사한다 (CI용). 탐지되면 실패한다.
# CI 의 검사는 사용자 PC 나 VirusTotal 의 결과와 다를 수 있다. 통과가 오탐이 없다는 보장은 아니다.
param([Parameter(Mandatory)][string]$Exe)
$cmd = Get-ChildItem "$env:ProgramData\Microsoft\Windows Defender\Platform\*\MpCmdRun.exe" -ErrorAction SilentlyContinue |
    Sort-Object FullName | Select-Object -Last 1 -ExpandProperty FullName
if (-not $cmd) { $cmd = "$env:ProgramFiles\Windows Defender\MpCmdRun.exe" }
if (-not (Test-Path $cmd)) { Write-Host '::warning::Defender 가 없어 검사하지 못했습니다.'; exit 0 }
& $cmd -SignatureUpdate | Out-Host

# 비교용: 지금 배포 중인 exe 도 검사해서 기록만 남긴다.
$cur = Join-Path $env:RUNNER_TEMP 'current-release.exe'
curl.exe -fsSL -o $cur "https://github.com/$env:GITHUB_REPOSITORY/releases/latest/download/Namuville.exe"
Write-Host '--- 현재 배포본 (참고)'
if (Test-Path $cur) { & $cmd -Scan -ScanType 3 -File $cur -DisableRemediation | Out-Host }

Write-Host '--- 이번 빌드'
$out = & $cmd -Scan -ScanType 3 -File (Resolve-Path $Exe).Path -DisableRemediation | Out-String
$code = $LASTEXITCODE
Write-Host $out
if ($out -match 'found no threats') { exit 0 }
if ($out -match 'Threat ') { Write-Host '::error::Defender 가 exe 를 탐지했습니다.'; exit 1 }
Write-Host "::warning::Defender 검사를 실행하지 못했습니다 (코드 $code)."
exit 0
