# Prints report/report.html to report/PageForge_Lite_Report.pdf with Microsoft Edge
# (or Google Chrome) in headless mode. Usage (PowerShell, from the repository root):
#   powershell -ExecutionPolicy Bypass -File scripts\make_pdf.ps1
$root = Split-Path -Parent $PSScriptRoot
$html = Join-Path $root "report\report.html"
$pdf  = Join-Path $root "report\PageForge_Lite_Report.pdf"
$candidates = @(
  "${env:ProgramFiles(x86)}\Microsoft\Edge\Application\msedge.exe",
  "$env:ProgramFiles\Microsoft\Edge\Application\msedge.exe",
  "$env:ProgramFiles\Google\Chrome\Application\chrome.exe")
$browser = $candidates | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $browser) { Write-Error "Edge/Chrome not found; open report.html and print to PDF (A4, no headers)"; exit 1 }
$uri = ([System.Uri]$html).AbsoluteUri
& $browser --headless=new --disable-gpu --no-pdf-header-footer "--print-to-pdf=$pdf" $uri | Out-Null
Start-Sleep -Seconds 2
if (Test-Path $pdf) { "wrote $pdf" } else { Write-Error "PDF not created"; exit 1 }
