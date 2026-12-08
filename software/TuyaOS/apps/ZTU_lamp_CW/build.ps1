<#
.SYNOPSIS
Сборка приложения TC32 через локальный Python 3.12+.
.DESCRIPTION
Module выбирает ZTU/ZT3L и соответствующий OTA Image Type. Version задаёт
SWBuildID, Tuya byte Basic и 32-битную OTA-версию; схема описана в VERSION_1_0_4.md.
Debug включает только диагностические сообщения PC4 и символы.
Без Version используется LAMP_RELEASE_VERSION из include/lamp_config.h.
NewRelease повышает выпуск и сохраняет его только после успешной сборки.
Скрипт вызывается пользователем из PowerShell; пишет _build/output приложения,
возвращает управление при успехе, бросает исключение при ненулевом коде Python.
Папка Python ищется вверх от приложения; файлы SDK скрипт не изменяет.
#>
param(
    [ValidateSet('ZTU', 'ZT3L')][string]$Module = 'ZTU',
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
