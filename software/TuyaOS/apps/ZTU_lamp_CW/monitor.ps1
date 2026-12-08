param(
    [string]$Port,
    [ValidateRange(300, 2000000)][int]$BaudRate = 115200,
    [switch]$List
)

$ErrorActionPreference = 'Stop'
# Windows PowerShell 5.1 includes SerialPort in the .NET Framework.
if ($List) {
    [System.IO.Ports.SerialPort]::GetPortNames() | Sort-Object
    return
}
if (-not $Port) { throw 'Specify -Port COMx, or use -List to list available ports.' }
$taskSerial = New-Object System.IO.Ports.SerialPort $Port, $BaudRate, 'None', 8, 'One'
$taskSerial.Handshake = [System.IO.Ports.Handshake]::None
$taskSerial.DtrEnable = $false
$taskSerial.RtsEnable = $false
$taskSerial.ReadTimeout = 250
try {
    $taskSerial.Open()
    Write-Host "Monitoring $Port at $BaudRate 8N1. Press Ctrl+C to stop."
    while ($true) {
        $taskText = $taskSerial.ReadExisting()
        if ($taskText.Length) { [Console]::Write($taskText) }
        Start-Sleep -Milliseconds 100
    }
} finally {
    if ($taskSerial.IsOpen) { $taskSerial.Close() }
    $taskSerial.Dispose()
}
