# Run idf.py with the ESP-IDF environment loaded.
#   .\tools\idf.ps1 build
#   .\tools\idf.ps1 -p COM6 flash monitor
$ErrorActionPreference = "Stop"
if (-not $env:IDF_PATH) { $env:IDF_PATH = "$env:USERPROFILE\esp\esp-idf-v5.5.6" }
$py = "$env:LOCALAPPDATA\Programs\Python\Python313"
$env:PATH = "$py;$py\Scripts;$env:PATH"
$env:IDF_PYTHON_ENV_PATH = "$env:USERPROFILE\.espressif\python_env\idf5.5_py3.13_env"
Remove-Item Env:MSYSTEM -ErrorAction SilentlyContinue
. "$env:IDF_PATH\export.ps1" | Out-Null
Set-Location (Split-Path -Parent $PSScriptRoot)
idf.py @args
exit $LASTEXITCODE
