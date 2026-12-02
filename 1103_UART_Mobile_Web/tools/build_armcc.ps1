param(
  [string]$FirmwareRoot = (Join-Path $PSScriptRoot '..\firmware')
)

$ErrorActionPreference = 'Stop'
$FirmwareRoot = [IO.Path]::GetFullPath($FirmwareRoot)
$ProjectDirectory = Join-Path $FirmwareRoot 'MDK-ARM'
$ProjectFile = Join-Path $ProjectDirectory 'WebEnvMonitor.uvprojx'
$OutputDirectory = Join-Path $ProjectDirectory 'WebEnvMonitor'
$ObjectDirectory = Join-Path $OutputDirectory 'Objects'
$ScatterFile = Join-Path $OutputDirectory 'WebEnvMonitor.sct'
$Armcc = 'C:\Keil_v5\ARM\ARMCC\bin\armcc.exe'
$Armasm = 'C:\Keil_v5\ARM\ARMCC\bin\armasm.exe'
$Armlink = 'C:\Keil_v5\ARM\ARMCC\bin\armlink.exe'
$Fromelf = 'C:\Keil_v5\ARM\ARMCC\bin\fromelf.exe'

New-Item -ItemType Directory -Path $ObjectDirectory -Force | Out-Null

[xml]$Project = Get-Content -LiteralPath $ProjectFile -Raw
$CompileFlags = @(
  '--c99',
  '--cpu', 'Cortex-M4.fp',
  '--apcs=interwork',
  '-O3',
  '-DUSE_HAL_DRIVER',
  '-DSTM32F407xx',
  '-I', (Join-Path $FirmwareRoot 'Core\Inc'),
  '-I', (Join-Path $FirmwareRoot 'Drivers\STM32F4xx_HAL_Driver\Inc'),
  '-I', (Join-Path $FirmwareRoot 'Drivers\STM32F4xx_HAL_Driver\Inc\Legacy'),
  '-I', (Join-Path $FirmwareRoot 'Drivers\CMSIS\Device\ST\STM32F4xx\Include'),
  '-I', (Join-Path $FirmwareRoot 'Drivers\CMSIS\Include')
)

$Objects = @()
$Files = $Project.Project.Targets.Target.Groups.Group |
  ForEach-Object { $_.Files.File } |
  Where-Object { $_.FileName -like '*.c' -or $_.FileName -like '*.s' }

foreach ($File in $Files) {
  $Source = [IO.Path]::GetFullPath((Join-Path $ProjectDirectory $File.FilePath))
  $ObjectName = [IO.Path]::GetFileNameWithoutExtension($File.FileName) + '.o'
  $ObjectFile = Join-Path $ObjectDirectory $ObjectName
  if ($File.FileName -like '*.s') {
    & $Armasm --cpu Cortex-M4.fp $Source -o $ObjectFile
  }
  else {
    & $Armcc @CompileFlags -c $Source -o $ObjectFile
  }
  if ($LASTEXITCODE -ne 0) {
    throw "Compilation failed for $Source"
  }
  $Objects += $ObjectFile
}

$Axf = Join-Path $OutputDirectory 'WebEnvMonitor.axf'
$Map = Join-Path $OutputDirectory 'WebEnvMonitor.map'
& $Armlink --cpu Cortex-M4.fp --strict --scatter $ScatterFile `
  $Objects --map --summary_stderr --info summarysizes --info sizes `
  --info totals --info unused --info veneers --list $Map -o $Axf
if ($LASTEXITCODE -ne 0) {
  throw 'Link failed'
}

$Hex = Join-Path $OutputDirectory 'WebEnvMonitor.hex'
$Bin = Join-Path $OutputDirectory 'WebEnvMonitor.bin'
& $Fromelf --i32combined --output $Hex $Axf
if ($LASTEXITCODE -ne 0) {
  throw 'HEX generation failed'
}
& $Fromelf --bincombined --output $Bin $Axf
if ($LASTEXITCODE -ne 0) {
  throw 'BIN generation failed'
}

Write-Host ''
Write-Host "AXF: $Axf"
Write-Host "HEX: $Hex"
Write-Host "BIN: $Bin"
