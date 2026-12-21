<#
.SYNOPSIS
Сборка приложения TC32 через локальный Python 3.12+.
.DESCRIPTION
ZTU Switch, PC4 Debug, OTA 0xD3A5.
Без Version используется SWITCH_RELEASE_VERSION из include/app_config.h.
NewRelease повышает выпуск и сохраняет его только после успешной сборки.
Скрипт вызывается пользователем из PowerShell; пишет _build/output приложения,
возвращает управление при успехе, бросает исключение при ненулевом коде Python.
Папка Python ищется вверх от приложения; файлы SDK скрипт не изменяет.
#>
param(
    [ValidateSet('ZTU')][string]$Module = 'ZTU',
    [string]$Version,
    [switch]$Debug,
    [switch]$NewRelease
)

$ErrorActionPreference = 'Stop'
if ($NewRelease -and $PSBoundParameters.ContainsKey('Version')) {
    throw 'Use either -NewRelease or -Version, not both.'
}
$taskDirectory = $PSScriptRoot
$taskPython = $null
while ($taskDirectory) {
    $taskCandidate = Join-Path $taskDirectory 'tools\python312\python.exe'
    if (Test-Path -LiteralPath $taskCandidate -PathType Leaf) {
        $taskPython = $taskCandidate
        break
    }
    $taskParent = Split-Path $taskDirectory -Parent
    if ($taskParent -eq $taskDirectory) { break }
    $taskDirectory = $taskParent
}
if (-not $taskPython) {
    throw 'Python not found. Place Python 3.12+ in tools\python312 under the project or a parent directory.'
}
$taskArguments = @('-B', (Join-Path $PSScriptRoot 'build.py'), '--module', $Module)
if ($PSBoundParameters.ContainsKey('Version')) { $taskArguments += @('--version', $Version) }
if ($NewRelease) { $taskArguments += '--new-release' }
if ($Debug) { $taskArguments += '--debug' }
# Декодировать русский вывод Python одинаково в Windows PowerShell и PowerShell7.
$taskPreviousEncoding = [Console]::OutputEncoding
try {
    [Console]::OutputEncoding = [System.Text.UTF8Encoding]::new($false)
    & $taskPython @taskArguments
    if ($LASTEXITCODE -ne 0) { throw "Build failed (exit code $LASTEXITCODE)." }
} finally {
    [Console]::OutputEncoding = $taskPreviousEncoding
}
