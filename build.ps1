# 빌드, 테스트, 설치 파일 제작. 사용법: .\build.ps1 [-Config Release|Debug] [-Test] [-Target 이름] [-Installer]
param([string]$Config = 'Release', [switch]$Test, [string[]]$Target = @(), [switch]$Installer)
$ErrorActionPreference = 'Stop'
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) { throw 'Visual Studio Build Tools(C++)가 필요합니다.' }
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'C++ x64 빌드 도구가 필요합니다.' }
$cm = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake'
$dir = Join-Path $PSScriptRoot "build\$Config"
$vars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
# 컴파일러 환경 변수를 현재 프로세스로 가져옴
$env:PATH = "$(Split-Path $vswhere);$env:PATH"
cmd /c "`"$vars`" >nul && set" | ForEach-Object { if ($_ -match '^([^=]+)=(.*)$') { Set-Item -Path "env:$($Matches[1])" -Value $Matches[2] } }
$env:PATH = "$cm\CMake\bin;$cm\Ninja;$env:PATH"
if (-not (Test-Path "$dir\build.ninja")) {
    cmake -S $PSScriptRoot -B $dir -G Ninja "-DCMAKE_BUILD_TYPE=$Config"
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}
$opt = @('--build', $dir)
if ($Target.Count) { $opt += @('--target') + $Target }
cmake @opt
if ($LASTEXITCODE) { exit $LASTEXITCODE }
if ($Test) {
    ctest --test-dir $dir --output-on-failure --timeout 60
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}
if ($Installer) {
    $iscc = @((Get-Command iscc -ErrorAction SilentlyContinue).Source) + (@($env:LOCALAPPDATA + '\Programs', ${env:ProgramFiles(x86)}, $env:ProgramFiles) |
        ForEach-Object { foreach ($v in 7, 6) { "$_\Inno Setup $v\ISCC.exe" } }) | Where-Object { $_ -and (Test-Path $_) } | Select-Object -First 1
    if (-not $iscc) { throw 'Inno Setup 6.3 이상이 필요합니다. https://jrsoftware.org/isinfo.php' }
    & $iscc /Qp "/DExe=$dir\duruduru.exe" (Join-Path $PSScriptRoot 'installer\duruduru.iss')
    exit $LASTEXITCODE
}
