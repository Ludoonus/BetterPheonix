param(
    [switch]$Test,
    [string]$OutDir = 'build/native'
)
$ErrorActionPreference = 'Stop'
try {
    $builder = Join-Path $PSScriptRoot 'build-native.mjs'
    $nodeCommand = Get-Command node -CommandType Application -ErrorAction Stop
    $nodeArguments = @($builder, '--out-dir', $OutDir)
    if ($Test) { $nodeArguments += '--test' }
    & $nodeCommand.Source @nodeArguments
    exit $LASTEXITCODE
} catch {
    Write-Error $_
    exit 1
}
