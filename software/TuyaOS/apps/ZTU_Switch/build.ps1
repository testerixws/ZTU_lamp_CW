param(
    [ValidateSet('ZTU')][string]$Module = 'ZTU',
    [string]$Version,
    [switch]$Debug
)

$ErrorActionPreference = 'Stop'
$python = 'D:/Develop/Tuya/tools/python312/python.exe'
$buildArgs = @('-B', (Join-Path $PSScriptRoot 'build.py'))
if ($Version) { $buildArgs += @('--version', $Version) }
if ($Debug) { $buildArgs += '--debug' }
& $python @buildArgs
exit $LASTEXITCODE
