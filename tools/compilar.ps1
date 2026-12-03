# Builds the firmware. Usage: compilar.ps1 [teste]
# Output: firmware\bin\<name>.elf, .bin and .lst
param([string]$Name = "teste")
. "$PSScriptRoot\comum.ps1"

$GccBin = Join-Path $ToolsRoot "xpack-arm-none-eabi-gcc-15.2.1-1.1\bin"
$Gcc = Join-Path $GccBin "arm-none-eabi-gcc.exe"
$Objcopy = Join-Path $GccBin "arm-none-eabi-objcopy.exe"
$Size = Join-Path $GccBin "arm-none-eabi-size.exe"
$Objdump = Join-Path $GccBin "arm-none-eabi-objdump.exe"

$Source = Join-Path $ProjectRoot "firmware\source"
$Vendor = Join-Path $Source "vendor"
$Out = Join-Path $ProjectRoot "firmware\bin"
New-Item -ItemType Directory -Force $Out | Out-Null

$Drivers = "n32g031_adc", "n32g031_gpio", "n32g031_rcc", "n32g031_tim", "n32g031_usart", "misc"
$Files = @(
    (Join-Path $Source "src\startup.c"),
    (Join-Path $Source "src\main_$Name.c"),
    (Join-Path $Vendor "CMSIS\device\system_n32g031.c")
) + ($Drivers | ForEach-Object { Join-Path $Vendor "n32g031_std_periph_driver\src\$_.c" })

$Elf = Join-Path $Out "$Name.elf"
$Arguments = @(
    "-mcpu=cortex-m0", "-mthumb", "-Os", "-g", "-std=gnu11",
    "-ffunction-sections", "-fdata-sections", "-fno-common", "-Wall",
    "-DN32G031", "-DUSE_STDPERIPH_DRIVER",
    "-I", (Join-Path $Source "src"),
    "-I", (Join-Path $Vendor "CMSIS\core"),
    "-I", (Join-Path $Vendor "CMSIS\device"),
    "-I", (Join-Path $Vendor "n32g031_std_periph_driver\inc"),
    "-T", (Join-Path $Source "n32g031.ld"),
    "-nostartfiles", "--specs=nano.specs", "--specs=nosys.specs",
    "-Wl,--gc-sections", "-Wl,-Map=$(Join-Path $Out "$Name.map")",
    "-o", $Elf
) + $Files

& $Gcc @Arguments
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& $Objcopy -O binary $Elf (Join-Path $Out "$Name.bin")
& $Objdump -d $Elf | Out-File -Encoding ascii (Join-Path $Out "$Name.lst")
& $Size $Elf
