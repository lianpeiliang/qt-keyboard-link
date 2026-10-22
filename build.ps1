param([switch]$SkipTests, [string]$OutputDir = 'dist')
$ErrorActionPreference = 'Stop'
$qtBin = 'D:\Qt\Qt5.12.8\5.12.8\mingw73_64\bin'
$compilerBin = 'D:\Qt\Qt5.12.8\Tools\mingw730_64\bin'
$env:PATH = "$qtBin;$compilerBin;$env:PATH"
$buildRoot = Join-Path $PSScriptRoot 'build'
New-Item -ItemType Directory -Force -Path $buildRoot | Out-Null
Push-Location $buildRoot
try {
    & "$qtBin\qmake.exe" (Join-Path $PSScriptRoot 'keyboard_link.pro') 'CONFIG+=release' 'CONFIG-=debug'
    if ($LASTEXITCODE -ne 0) { throw 'qmake failed' }
    & "$compilerBin\mingw32-make.exe" -j4
    if ($LASTEXITCODE -ne 0) { throw 'Build failed' }
    if (!$SkipTests) {
        $testProcess = Start-Process -FilePath (Join-Path $buildRoot 'tests\release\keyboard_tests.exe') -WorkingDirectory $buildRoot -ArgumentList @('-o', 'test-results.txt,txt') -WindowStyle Hidden -Wait -PassThru
        if ($testProcess.ExitCode -ne 0) { throw 'Tests failed' }
        Get-Content (Join-Path $buildRoot 'test-results.txt')
    }
    foreach ($role in @('server', 'client')) {
        $destination = Join-Path (Join-Path $PSScriptRoot $OutputDir) $role
        New-Item -ItemType Directory -Force -Path $destination | Out-Null
        $exe = Join-Path $buildRoot "$role\release\keyboard_$role.exe"
        Copy-Item -LiteralPath $exe -Destination $destination -Force
        & "$qtBin\windeployqt.exe" --release --no-translations --no-system-d3d-compiler --no-opengl-sw $destination
        if ($LASTEXITCODE -ne 0) { throw "Deployment failed: $role" }
    }
} finally { Pop-Location }
