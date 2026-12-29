#Requires -Version 5.1
<#
.SYNOPSIS
  Hands-free, zero-gap in-place installer/updater for Barrier on Windows x64.
  Upgrades directly over v2.4.0+ without uninstalling first, keeping KVM alive
  during download & SHA-256 verification and auto-reconnecting immediately after.
.EXAMPLE
  irm https://raw.githubusercontent.com/wxm0394/barrier/master/scripts/install-windows.ps1 | iex
#>

$ErrorActionPreference = "Stop"

$Repo = "wxm0394/barrier"
$ApiUrl = "https://api.github.com/repos/$Repo/releases/latest"

Write-Host "[barrier] Checking latest release from $Repo ..." -ForegroundColor Cyan
$Headers = @{
    "Accept"     = "application/vnd.github+json"
    "User-Agent" = "Barrier-Windows-Updater"
}
$Release = Invoke-RestMethod -Uri $ApiUrl -Headers $Headers
$Tag = $Release.tag_name
$ExeAsset = $Release.assets | Where-Object { $_.name -like "*-windows-x64-setup.exe" } | Select-Object -First 1
$SumAsset = $Release.assets | Where-Object { $_.name -eq "SHA256SUMS.txt" } | Select-Object -First 1

if (-not $ExeAsset -or -not $SumAsset) {
    throw "Failed to find windows-x64-setup.exe or SHA256SUMS.txt in release $Tag."
}

Write-Host "[barrier] Latest release: $Tag ($($ExeAsset.name))" -ForegroundColor Green

$TmpDir = Join-Path $env:TEMP ("barrier-update-" + [guid]::NewGuid().ToString("N").Substring(0, 8))
New-Item -ItemType Directory -Force -Path $TmpDir | Out-Null
$InstallerPath = Join-Path $TmpDir $ExeAsset.name
$SumsPath = Join-Path $TmpDir "SHA256SUMS.txt"

try {
    # Download while existing Barrier KVM remains 100% active
    Write-Host "[barrier] Downloading $($ExeAsset.name) (existing Barrier stays active)..." -ForegroundColor Cyan
    & curl.exe -fL --progress-bar -o $InstallerPath $ExeAsset.browser_download_url
    if ($LASTEXITCODE -ne 0) { throw "curl.exe failed downloading installer (exit $LASTEXITCODE)." }

    & curl.exe -fsSL -o $SumsPath $SumAsset.browser_download_url
    if ($LASTEXITCODE -ne 0) { throw "curl.exe failed downloading SHA256SUMS.txt (exit $LASTEXITCODE)." }

    $SumLine = Get-Content $SumsPath | Where-Object { $_ -match ("\s+\*?" + [regex]::Escape($ExeAsset.name) + "$") } | Select-Object -First 1
    if (-not $SumLine) {
        throw "Checksum entry for $($ExeAsset.name) not found in SHA256SUMS.txt."
    }
    $ExpectedSha = ($SumLine -split '\s+')[0].Trim().ToLowerInvariant()
    $ActualSha = (Get-FileHash -Path $InstallerPath -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($ActualSha -ne $ExpectedSha) {
        throw "SHA-256 mismatch! expected=$ExpectedSha actual=$ActualSha"
    }
    Write-Host "[barrier] SHA-256 verified: $ActualSha" -ForegroundColor Green

    # Ensure Barrier auto-reconnects immediately upon launch after silent in-place upgrade
    $RegPath = "HKCU:\Software\Debauchee\Barrier"
    if (Test-Path $RegPath) {
        Set-ItemProperty -Path $RegPath -Name "autoStart" -Value "true" -Type String
        Set-ItemProperty -Path $RegPath -Name "startedBefore" -Value "true" -Type String
    }

    # Remove stale Inno Setup 2.4.0 Uninstall registry entry (without deleting files)
    $OldInnoKey = "HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\Barrier_is1"
    if (Test-Path $OldInnoKey) {
        Remove-Item -Path $OldInnoKey -Force -ErrorAction SilentlyContinue
    }

    # Silent in-place upgrade: stops old Barrier/service, overwrites C:\Program Files\Barrier,
    # registers & starts new barrierd.exe service, and auto-launches new barrier.exe (/LAUNCH).
    Write-Host "[barrier] Upgrading in-place silently to $Tag (KVM will reconnect in ~3 seconds)..." -ForegroundColor Yellow
    $Proc = Start-Process -FilePath $InstallerPath -ArgumentList "/S /LAUNCH" -Verb RunAs -PassThru -Wait
    if ($Proc.ExitCode -ne 0) {
        throw "Installer exited with code $($Proc.ExitCode)."
    }

    Write-Host "[barrier] Upgraded to $Tag successfully!" -ForegroundColor Green
}
finally {
    Remove-Item -Path $TmpDir -Recurse -Force -ErrorAction SilentlyContinue
}
