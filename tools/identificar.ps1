# Read-only check: tells which chip is on the board.
# Nothing is written to the board, and the original firmware stays as it is.
. "$PSScriptRoot\comum.ps1"

& $OpenOcd -f (Join-Path $PSScriptRoot "identificar.tcl")
exit $LASTEXITCODE
