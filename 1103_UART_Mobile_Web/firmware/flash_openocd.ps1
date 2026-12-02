param(
  [string]$HexFile = (Join-Path $PSScriptRoot 'MDK-ARM\WebEnvMonitor\WebEnvMonitor.hex')
)

$ErrorActionPreference = 'Stop'
$OpenOcd = 'C:\ST\STM32CubeIDE_2.2.0\STM32CubeIDE\plugins\com.st.stm32cube.ide.mcu.externaltools.openocd.win32_2.4.500.202604080855\tools\bin\openocd.exe'
$OpenOcdScripts = 'C:\ST\STM32CubeIDE_2.2.0\STM32CubeIDE\plugins\com.st.stm32cube.ide.mcu.debug.openocd_2.3.400.202606220929\resources\openocd\st_scripts'

if (-not (Test-Path -LiteralPath $OpenOcd)) {
  throw "OpenOCD not found: $OpenOcd"
}
if (-not (Test-Path -LiteralPath $HexFile)) {
  throw "Firmware HEX not found: $HexFile"
}

Write-Host 'Flashing and verifying firmware through onboard CMSIS-DAP...'
& $OpenOcd -s $OpenOcdScripts `
  -f interface/cmsis-dap.cfg `
  -f target/stm32f4x.cfg `
  -c 'adapter speed 1000' `
  -c 'transport select swd' `
  -c 'init' `
  -c 'cmsis-dap quirk enable' `
  -c "program {$HexFile} verify reset exit"

if ($LASTEXITCODE -ne 0) {
  throw 'Flash or verify failed. Check USB1, P5 SWD jumpers, and CMSIS-DAP.'
}

Write-Host 'Firmware flash and verification completed.'
