# Windows PowerShell 5.1+. No instance paths, serial numbers or network addresses.
$ErrorActionPreference = 'Stop'
$computer = Get-CimInstance Win32_ComputerSystem
"Model: $($computer.Model)"
"BIOS: $((Get-CimInstance Win32_BIOS).SMBIOSBIOSVersion)"
Get-PnpDevice -PresentOnly | ForEach-Object {
    $device = $_
    $parts = $device.InstanceId -split '\\'
    if ($parts.Count -ge 2 -and $parts[0] -in @('PCI','USB','HID','ACPI','HDAUDIO','I2C')) {
        $id = $parts[1]
        if ($id -match '^[A-Za-z0-9_&.-]+$') {
            "$($device.Class) $($parts[0])\$id"
        }
    }
} | Sort-Object -Unique
