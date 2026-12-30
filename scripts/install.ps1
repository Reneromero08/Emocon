<#
.SYNOPSIS
    Zero-admin Windows installer & uninstaller for Emocon.
.DESCRIPTION
    Downloads emocon-windows-x86_64.zip + SHA256SUMS.txt from GitHub Releases,
    verifies the SHA-256 checksum (failing closed on mismatch), installs into
    %LOCALAPPDATA%\Emocon\app, creates a Start Menu shortcut, and optionally
    enables silent login startup (--background).
.EXAMPLE
    irm https://github.com/Reneromero08/Emocon/releases/latest/download/install.ps1 | iex
.EXAMPLE
    .\install.ps1 -Autostart
.EXAMPLE
    .\install.ps1 -Uninstall
#>
[CmdletBinding()]
param(
    [string]$Version = "",
    [string]$InstallDir = "",
    [string]$LocalZip = "",
    [string]$LocalSums = "",
    [switch]$Autostart,
    [switch]$NoShortcut,
    [switch]$Uninstall,
    [switch]$Purge
)

$ErrorActionPreference = "Stop"
$Repo = "Reneromero08/Emocon"
$RunRegPath = "HKCU:\Software\Microsoft\Windows\CurrentVersion\Run"
$RunRegName = "Emocon"

if ([string]::IsNullOrWhiteSpace($InstallDir)) {
    $InstallDir = Join-Path $env:LOCALAPPDATA "Emocon"
}
$AppDir = Join-Path $InstallDir "app"
$MarkerPath = Join-Path $InstallDir ".emocon-managed"
$StartMenuDir = Join-Path $env:APPDATA "Microsoft\Windows\Start Menu\Programs"
$ShortcutPath = Join-Path $StartMenuDir "Emocon.lnk"

function Stop-EmoconIfRunning {
    param([string]$ExePath)
    if (Test-Path -LiteralPath $ExePath) {
        try {
            & $ExePath --quit 2>$null | Out-Null
            Start-Sleep -Milliseconds 300
        } catch {
            # Ignore if not running
        }
    }
}

function Remove-EmoconAutostart {
    if (Test-Path -LiteralPath $RunRegPath) {
        $prop = Get-ItemProperty -LiteralPath $RunRegPath -Name $RunRegName -ErrorAction SilentlyContinue
        if ($null -ne $prop) {
            $val = [string]$prop.$RunRegName
            if ($val -match 'emocon-blood\.exe') {
                Remove-ItemProperty -LiteralPath $RunRegPath -Name $RunRegName -ErrorAction SilentlyContinue
            }
        }
    }
}

function Get-ExpectedSha256 {
    param(
        [string]$SumsFile,
        [string]$AssetName
    )
    if (-not (Test-Path -LiteralPath $SumsFile)) {
        throw "SHA256SUMS.txt not found at '$SumsFile' — refusing unverified install."
    }
    foreach ($line in (Get-Content -LiteralPath $SumsFile)) {
        if ($line -match '^\s*([0-9a-fA-F]{64})\s+\*?(.+?)\s*$') {
            $hash = $Matches[1].ToLowerInvariant()
            $name = [System.IO.Path]::GetFileName($Matches[2].Trim())
            if ($name -eq $AssetName) {
                return $hash
            }
        }
    }
    throw "No SHA-256 entry found for '$AssetName' in '$SumsFile'."
}

function Verify-ZipSha256 {
    param(
        [string]$ZipPath,
        [string]$SumsFile,
        [string]$AssetName
    )
    $expected = Get-ExpectedSha256 -SumsFile $SumsFile -AssetName $AssetName
    $actual = (Get-FileHash -Algorithm SHA256 -LiteralPath $ZipPath).Hash.ToLowerInvariant()
    if ($actual -ne $expected) {
        throw "SHA-256 verification failed for $AssetName (expected $expected, got $actual)."
    }
}

if ($Uninstall) {
    Write-Host "Uninstalling Emocon from $InstallDir..."
    $exePath = Join-Path $AppDir "emocon-blood.exe"
    Stop-EmoconIfRunning -ExePath $exePath
    Remove-EmoconAutostart

    if (Test-Path -LiteralPath $ShortcutPath) {
        Remove-Item -LiteralPath $ShortcutPath -Force -ErrorAction SilentlyContinue
    }
    if (Test-Path -LiteralPath $InstallDir) {
        if (-not (Test-Path -LiteralPath $MarkerPath)) {
            throw "Refusing to remove '$InstallDir' because it is missing Emocon's ownership marker ($MarkerPath)."
        }
        if (Test-Path -LiteralPath $AppDir) {
            Remove-Item -LiteralPath $AppDir -Recurse -Force
        }
        Remove-Item -LiteralPath (Join-Path $InstallDir "install.ps1") -Force -ErrorAction SilentlyContinue
        Remove-Item -LiteralPath $MarkerPath -Force -ErrorAction SilentlyContinue
        $rem = Get-ChildItem -LiteralPath $InstallDir -Force -ErrorAction SilentlyContinue
        if (-not $rem) {
            Remove-Item -LiteralPath $InstallDir -Force -ErrorAction SilentlyContinue
        }
    }
    if ($Purge) {
        $cfgDir = Join-Path $env:APPDATA "emocon"
        $dataDir = Join-Path $env:LOCALAPPDATA "emocon"
        foreach ($d in @($cfgDir, $dataDir)) {
            if (Test-Path -LiteralPath $d) {
                Remove-Item -LiteralPath $d -Recurse -Force
            }
        }
        Write-Host "Removed Emocon application and Emocon user data directories."
    } else {
        Write-Host "Uninstalled Emocon. Your snippets, settings, and GIF Vault in %APPDATA%\emocon and %LOCALAPPDATA%\emocon were preserved."
    }
    exit 0
}

# Safety check: refuse to install into an existing non-empty directory that Emocon does not own
if (Test-Path -LiteralPath $InstallDir) {
    $hasItems = @(Get-ChildItem -LiteralPath $InstallDir -Force -ErrorAction SilentlyContinue).Count -gt 0
    if ($hasItems -and -not (Test-Path -LiteralPath $MarkerPath)) {
        throw "Refusing to install into non-empty unmanaged directory '$InstallDir'."
    }
}

$TmpDir = Join-Path ([System.IO.Path]::GetTempPath()) ("emocon-install-" + [System.Guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Force -Path $TmpDir | Out-Null

try {
    $AssetName = "emocon-windows-x86_64.zip"
    $ZipFile = ""
    $SumsFile = ""

    if (-not [string]::IsNullOrWhiteSpace($LocalZip)) {
        $ZipFile = (Resolve-Path -LiteralPath $LocalZip).Path
        if (-not [string]::IsNullOrWhiteSpace($LocalSums)) {
            $SumsFile = (Resolve-Path -LiteralPath $LocalSums).Path
            Verify-ZipSha256 -ZipPath $ZipFile -SumsFile $SumsFile -AssetName $AssetName
            Write-Host "Verified local archive SHA-256."
        }
    } else {
        $tag = $Version.Trim()
        if ([string]::IsNullOrWhiteSpace($tag)) {
            Write-Host "Resolving latest Emocon release..."
            $req = Invoke-WebRequest -Uri "https://github.com/$Repo/releases/latest" -MaximumRedirection 5 -UseBasicParsing
            $finalUri = $req.BaseResponse.ResponseUri.AbsoluteUri
            if ($finalUri -match '/releases/tag/([^/?#]+)$') {
                $tag = $Matches[1]
            } else {
                throw "Could not determine latest Emocon release tag from '$finalUri'."
            }
        }
        $BaseUrl = "https://github.com/$Repo/releases/download/$tag"
        $ZipFile = Join-Path $TmpDir $AssetName
        $SumsFile = Join-Path $TmpDir "SHA256SUMS.txt"

        Write-Host "Downloading Emocon $tag..."
        Invoke-WebRequest -Uri "$BaseUrl/$AssetName" -OutFile $ZipFile -UseBasicParsing
        Invoke-WebRequest -Uri "$BaseUrl/SHA256SUMS.txt" -OutFile $SumsFile -UseBasicParsing
        Verify-ZipSha256 -ZipPath $ZipFile -SumsFile $SumsFile -AssetName $AssetName
        Write-Host "Verified release SHA-256 checksum."
    }

    $StageDir = Join-Path $TmpDir "stage"
    Expand-Archive -LiteralPath $ZipFile -DestinationPath $StageDir -Force
    $PayloadDir = Join-Path $StageDir "emocon"
    $StageExe = Join-Path $PayloadDir "emocon-blood.exe"
    if (-not (Test-Path -LiteralPath $StageExe)) {
        throw "Archive missing expected emocon\emocon-blood.exe payload."
    }

    New-Item -ItemType Directory -Force -Path $InstallDir | Out-Null
    Stop-EmoconIfRunning -ExePath (Join-Path $AppDir "emocon-blood.exe")

    $NextDir = Join-Path $InstallDir "app.next"
    $OldDir = Join-Path $InstallDir "app.old"
    if (Test-Path -LiteralPath $NextDir) { Remove-Item -LiteralPath $NextDir -Recurse -Force }
    if (Test-Path -LiteralPath $OldDir) { Remove-Item -LiteralPath $OldDir -Recurse -Force }

    Copy-Item -LiteralPath $PayloadDir -Destination $NextDir -Recurse -Force
    if (Test-Path -LiteralPath $AppDir) {
        Move-Item -LiteralPath $AppDir -Destination $OldDir -Force
    }
    try {
        Move-Item -LiteralPath $NextDir -Destination $AppDir -Force
        if (Test-Path -LiteralPath $OldDir) {
            Remove-Item -LiteralPath $OldDir -Recurse -Force -ErrorAction SilentlyContinue
        }
    } catch {
        if ((Test-Path -LiteralPath $OldDir) -and -not (Test-Path -LiteralPath $AppDir)) {
            Move-Item -LiteralPath $OldDir -Destination $AppDir -Force
        }
        throw
    }

    "emocon-windows-managed-v1" | Set-Content -LiteralPath $MarkerPath -Encoding UTF8
    if (-not [string]::IsNullOrWhiteSpace($PSCommandPath) -and (Test-Path -LiteralPath $PSCommandPath)) {
        Copy-Item -LiteralPath $PSCommandPath -Destination (Join-Path $InstallDir "install.ps1") -Force
    }

    $FinalExe = Join-Path $AppDir "emocon-blood.exe"

    if (-not $NoShortcut) {
        try {
            New-Item -ItemType Directory -Force -Path $StartMenuDir | Out-Null
            $wsh = New-Object -ComObject WScript.Shell
            $lnk = $wsh.CreateShortcut($ShortcutPath)
            $lnk.TargetPath = $FinalExe
            $lnk.WorkingDirectory = $AppDir
            $lnk.Description = "Emocon — Fast emoji, GIF, snippet & clipboard picker"
            $lnk.Save()
            Write-Host "Created Start Menu shortcut: $ShortcutPath"
        } catch {
            Write-Warning "Could not create Start Menu shortcut: $_"
        }
    }

    if ($Autostart) {
        New-Item -Path $RunRegPath -Force | Out-Null
        Set-ItemProperty -LiteralPath $RunRegPath -Name $RunRegName -Value "`"$FinalExe`" --background"
        Write-Host "Enabled silent login startup (HKCU\...\Run\Emocon)."
    }

    Write-Host ""
    Write-Host "Emocon installed to $AppDir"
    Write-Host "Launch from Start Menu or run: `"$FinalExe`""
    Write-Host "Press Win+Shift+. to toggle Emocon while running."
    Write-Host "Uninstall anytime: & `"$InstallDir\install.ps1`" -Uninstall"
} finally {
    if (Test-Path -LiteralPath $TmpDir) {
        Remove-Item -LiteralPath $TmpDir -Recurse -Force -ErrorAction SilentlyContinue
    }
}
