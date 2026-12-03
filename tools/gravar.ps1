# Erases the chip, writes firmware\bin\<name>.bin, verifies it and starts it.
# Usage: gravar.ps1 [teste]
param([string]$Name = "teste")
. "$PSScriptRoot\comum.ps1"

$Bin = Join-Path $ProjectRoot "firmware\bin\$Name.bin"
if (-not (Test-Path $Bin)) {
    Write-Host "Nao achei $Bin. Rode compilar.ps1 $Name antes." -ForegroundColor Red
    exit 1
}

# The OpenOCD routine takes the image as a list of 32-bit words.
$Bytes = [System.IO.File]::ReadAllBytes($Bin)
$Padding = (4 - ($Bytes.Length % 4)) % 4
if ($Padding) { $Bytes = $Bytes + (,[byte]0xFF * $Padding) }
$Lines = New-Object System.Collections.Generic.List[string]
$Lines.Add("set words {")
for ($i = 0; $i -lt $Bytes.Length; $i += 4) {
    $Lines.Add(("0x{0:X8}" -f [System.BitConverter]::ToUInt32($Bytes, $i)))
}
$Lines.Add("}")
$Words = Join-Path $ProjectRoot "firmware\bin\$Name.words.tcl"
[System.IO.File]::WriteAllLines($Words, $Lines, (New-Object System.Text.ASCIIEncoding))

$WordsPath = $Words -replace "\\", "/"
& $OpenOcd -f (Join-Path $PSScriptRoot "n32g031.tcl") -c "n32_program {$WordsPath}" -c "shutdown"
exit $LASTEXITCODE
