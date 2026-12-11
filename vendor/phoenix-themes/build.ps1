param([switch]$Test)
$ErrorActionPreference = 'Stop'
& (Join-Path $PSScriptRoot '..\..\scripts\build-native.ps1') -Test:$Test
