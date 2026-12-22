param(
    [Parameter(Mandatory = $true)][string]$InstallPath,
    [string]$PreviousInstallPath
)
$ErrorActionPreference = 'Stop'
Add-Type @"
using System.Runtime.InteropServices;
using System.Text;
public static class UltraVncInstallPath {
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode)]
    public static extern uint GetLongPathName(string shortPath, StringBuilder longPath, uint capacity);
}
"@
function Resolve-ExecutablePath([string]$Path) {
    $full = [IO.Path]::GetFullPath($Path)
    $long = [Text.StringBuilder]::new(32768)
    $length = [UltraVncInstallPath]::GetLongPathName($full, $long, $long.Capacity)
    if ($length -gt 0 -and $length -lt $long.Capacity) { return $long.ToString() }
    return $full
}
try {
    $targets = @(foreach ($path in @($InstallPath, $PreviousInstallPath)) {
        if ($path) { Resolve-ExecutablePath (Join-Path $path 'winvnc.exe') }
    })
    $service = Get-CimInstance Win32_Service -Filter "Name = 'uvnc_service'"
    if ($service -and $service.State -ne 'Stopped' -and $service.PathName -match '^\s*"?(.*?winvnc\.exe)"?(?:\s|$)') {
        $targets += Resolve-ExecutablePath ([Environment]::ExpandEnvironmentVariables($Matches[1]))
    }

    $serviceStatus = Get-Service -Name uvnc_service -ErrorAction SilentlyContinue
    if ($serviceStatus -and $serviceStatus.Status -ne 'Stopped') {
        if ($serviceStatus.Status -ne 'StopPending') {
            Stop-Service -InputObject $serviceStatus -ErrorAction Stop
        }
        $serviceStatus.WaitForStatus('Stopped', [TimeSpan]::FromSeconds(20))
    }
    foreach ($image in (Get-CimInstance Win32_Process -Filter "Name = 'winvnc.exe'")) {
        if (-not $image.ExecutablePath -or (Resolve-ExecutablePath $image.ExecutablePath) -notin $targets) { continue }
        $process = Get-Process -Id $image.ProcessId -ErrorAction SilentlyContinue
        if ($process -and -not $process.HasExited -and $process.Path -and (Resolve-ExecutablePath $process.Path) -eq (Resolve-ExecutablePath $image.ExecutablePath)) {
            $process.Kill()
            if (-not $process.WaitForExit(10000)) { throw 'WinVNC is still running.' }
        }
    }
    $remaining = Get-CimInstance Win32_Process -Filter "Name = 'winvnc.exe'" |
        Where-Object { $_.ExecutablePath -and (Resolve-ExecutablePath $_.ExecutablePath) -in $targets }
    if ($remaining) { throw 'WinVNC restarted before the update.' }
    exit 0
}
catch {
    Write-Error $_ -ErrorAction Continue
    exit 1
}
