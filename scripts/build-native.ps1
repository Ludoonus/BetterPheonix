param([switch]$Test)
$ErrorActionPreference = 'Stop'
$Root = [System.IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$Vendor = Join-Path $Root 'vendor\phoenix-themes'
$Build = Join-Path $Root 'build\native'
$Dist = Join-Path $Build 'dist'
$TempDir = Join-Path $Build 'tmp'
$drive = [System.IO.DriveInfo]::new([System.IO.Path]::GetPathRoot($Root))
if ($drive.AvailableFreeSpace -lt 512MB) { throw 'Native build requires 512 MB free on the project drive; no files were built.' }
$VsRoot = 'C:\Program Files\Microsoft Visual Studio\2022\Community'
$CompilerRoot = Get-ChildItem -LiteralPath (Join-Path $VsRoot 'VC\Tools\MSVC') -Directory | Sort-Object { [version]$_.Name } -Descending | Select-Object -First 1 -ExpandProperty FullName
if (-not $CompilerRoot) { throw 'An existing MSVC x64 C++ installation is required.' }
$CompilerDir = Join-Path $CompilerRoot 'bin\Hostx64\x64'
$Compiler = Join-Path $CompilerDir 'cl.exe'
$SdkRoot = 'C:\Program Files (x86)\Windows Kits\10'
$SdkVersion = '10.0.26100.0'
if (-not (Test-Path -LiteralPath (Join-Path $SdkRoot "Include\$SdkVersion\um\windows.h"))) {
    $SdkVersion = Get-ChildItem -LiteralPath (Join-Path $SdkRoot 'Include') -Directory | Where-Object { $_.Name -match '^\d+\.\d+\.\d+\.\d+$' } | Sort-Object { [version]$_.Name } -Descending | Select-Object -First 1 -ExpandProperty Name
}
if (-not $SdkVersion -or -not (Test-Path -LiteralPath $Compiler)) { throw 'MSVC compiler and Windows SDK were not found.' }
$IncludeDirs = @((Join-Path $CompilerRoot 'include'),(Join-Path $SdkRoot "Include\$SdkVersion\ucrt"),(Join-Path $SdkRoot "Include\$SdkVersion\shared"),(Join-Path $SdkRoot "Include\$SdkVersion\um"),(Join-Path $SdkRoot "Include\$SdkVersion\winrt")) -join ';'
$LibraryDirs = @((Join-Path $CompilerRoot 'lib\x64'),(Join-Path $SdkRoot "Lib\$SdkVersion\ucrt\x64"),(Join-Path $SdkRoot "Lib\$SdkVersion\um\x64")) -join ';'
New-Item -ItemType Directory -Force -Path $Build,$Dist,$TempDir | Out-Null
$previousTemp = $env:TEMP
$previousTmp = $env:TMP
try {
    $env:TEMP = $TempDir
    $env:TMP = $TempDir
    $mh = Join-Path $Vendor 'third_party\minhook\src'
    $steps = @(
        '@echo off'
        'setlocal'
        ('set "PATH=' + $CompilerDir + ';%PATH%"')
        ('set "INCLUDE=' + $IncludeDirs + '"')
        ('set "LIB=' + $LibraryDirs + '"')
        'if errorlevel 1 exit /b %errorlevel%'
        ('"' + $Compiler + '" /nologo /c /O2 /MT /W3 /Fo"' + $Build + '\mh_buffer.obj" "' + $mh + '\buffer.c"')
        'if errorlevel 1 exit /b %errorlevel%'
        ('"' + $Compiler + '" /nologo /c /O2 /MT /W3 /Fo"' + $Build + '\mh_hook.obj" "' + $mh + '\hook.c"')
        'if errorlevel 1 exit /b %errorlevel%'
        ('"' + $Compiler + '" /nologo /c /O2 /MT /W3 /Fo"' + $Build + '\mh_trampoline.obj" "' + $mh + '\trampoline.c"')
        'if errorlevel 1 exit /b %errorlevel%'
        ('"' + $Compiler + '" /nologo /c /O2 /MT /W3 /Fo"' + $Build + '\mh_hde64.obj" "' + $mh + '\hde\hde64.c"')
        'if errorlevel 1 exit /b %errorlevel%'
        ('"' + $Compiler + '" /nologo /std:c++17 /utf-8 /O2 /MT /W4 /WX /LD /EHsc /Fo"' + $Build + '\phoenix_themes.obj" "' + $Vendor + '\src\phoenix_themes.cpp" "' + $Build + '\mh_buffer.obj" "' + $Build + '\mh_hook.obj" "' + $Build + '\mh_trampoline.obj" "' + $Build + '\mh_hde64.obj" /Fe:"' + $Dist + '\phoenix-themes.dll" /link /IMPLIB:"' + $Build + '\phoenix-themes.lib" user32.lib dwrite.lib dwmapi.lib ole32.lib uuid.lib comdlg32.lib shell32.lib windowscodecs.lib')
        'if errorlevel 1 exit /b %errorlevel%'
        ('"' + $Compiler + '" /nologo /std:c++17 /utf-8 /O2 /MT /W4 /WX /EHsc /Fo"' + $Build + '\launcher.obj" "' + $Vendor + '\src\launcher.cpp" /Fe:"' + $Dist + '\betterpheonix-native.exe" user32.lib kernel32.lib shell32.lib')
        'if errorlevel 1 exit /b %errorlevel%'
    )
    if ($Test) {
        $steps += @(
            ('"' + $Compiler + '" /nologo /std:c++17 /utf-8 /O2 /MT /W4 /WX /EHsc /Fo"' + $Build + '\test_themes.obj" "' + $Vendor + '\tests\test_themes.cpp" /Fe:"' + $Build + '\test_themes.exe" dwrite.lib ole32.lib')
            'if errorlevel 1 exit /b %errorlevel%'
        )
    }
    $steps += 'exit /b 0'
    $cmdFile = Join-Path $Build 'build.cmd'
    [System.IO.File]::WriteAllLines($cmdFile,$steps,[System.Text.Encoding]::ASCII)
    Push-Location -LiteralPath $Build
    try { & rtk proxy cmd.exe /d /c $cmdFile; $code = $LASTEXITCODE } finally { Pop-Location }
    if ($code -ne 0) { throw "Native compilation failed with exit code $code" }
    New-Item -ItemType Directory -Force -Path (Join-Path $Dist 'themes') | Out-Null
    Get-ChildItem -LiteralPath (Join-Path $Vendor 'themes') -Filter '*.theme.css' | ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $Dist 'themes') -Force }
    if ($Test) {
        foreach ($mode in @('cjk_fallback','all','custom_file')) {
            & rtk proxy (Join-Path $Build 'test_themes.exe') (Join-Path $Dist 'phoenix-themes.dll') $mode
            if ($LASTEXITCODE -ne 0) { throw "Native test failed: $mode (exit $LASTEXITCODE)" }
        }
        & rtk proxy (Join-Path $Dist 'betterpheonix-native.exe') --help
        if ($LASTEXITCODE -ne 0) { throw 'Launcher help smoke check failed.' }
    }
    Copy-Item -LiteralPath (Join-Path $Vendor 'LICENSE') -Destination (Join-Path $Dist 'LICENSE-Phoenix-Themes.txt') -Force
    Copy-Item -LiteralPath (Join-Path $Vendor 'third_party\minhook\LICENSE.txt') -Destination (Join-Path $Dist 'LICENSE-MinHook.txt') -Force
    $receipt = @{
        upstream = 'https://github.com/sh-ayu/phoenix-themes'
        commit = '19233b0dfca14658b2b4787169493660af5a655b'
        builtAtUtc = [DateTime]::UtcNow.ToString('o')
        tests = [bool]$Test
        artifacts = @('betterpheonix-native.exe','phoenix-themes.dll') | ForEach-Object {
            $file = Get-Item -LiteralPath (Join-Path $Dist $_)
            @{ name = $file.Name; bytes = $file.Length; sha256 = (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash.ToLowerInvariant() }
        }
    }
    $receipt | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $Build 'receipt.json') -Encoding UTF8
    Write-Output "Built native artifacts in $Dist"
} finally {
    $env:TEMP = $previousTemp
    $env:TMP = $previousTmp
}
