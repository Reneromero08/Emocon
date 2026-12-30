<#
.SYNOPSIS
    Zero-admin Windows installer & uninstaller for Emocon.
.DESCRIPTION
    Downloads emocon-windows-x86_64.zip + SHA256SUMS.txt from GitHub Releases,
    verifies the SHA-256 checksum (failing closed on mismatch), installs into
    %LOCALAPPDATA%\Programs\Emocon\app, creates a Start Menu shortcut, and optionally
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
    [switch]$Purge,
    [int]$LockTimeoutMs = 15000
)

$ErrorActionPreference = "Stop"
$Repo = "Reneromero08/Emocon"
$RunRegPath = "HKCU:\Software\Microsoft\Windows\CurrentVersion\Run"
$RunRegName = "Emocon"

if ([string]::IsNullOrWhiteSpace($InstallDir)) {
    # If invoked from a local installed copy inside a managed directory, default to THAT directory
    # so running `& "<custom>\install.ps1" -Uninstall` never targets a different installation!
    $scriptDir = if (-not [string]::IsNullOrWhiteSpace($PSCommandPath)) { Split-Path -Parent $PSCommandPath } else { "" }
    if (-not [string]::IsNullOrWhiteSpace($scriptDir) -and (Test-Path -LiteralPath (Join-Path $scriptDir ".emocon-managed"))) {
        $InstallDir = $scriptDir
    } else {
        # Separate from %LOCALAPPDATA%\emocon user data/cache dir (case-insensitive NTFS!)
        $InstallDir = Join-Path (Join-Path $env:LOCALAPPDATA "Programs") "Emocon"
    }
}
$AppDir = Join-Path $InstallDir "app"
$MarkerPath = Join-Path $InstallDir ".emocon-managed"
$StartMenuDir = Join-Path $env:APPDATA "Microsoft\Windows\Start Menu\Programs"
$ShortcutPath = Join-Path $StartMenuDir "Emocon.lnk"

function Get-NormFullPath {
    param([string]$P)
    try {
        return [System.IO.Path]::GetFullPath($P).TrimEnd('\', '/')
    } catch {
        return $P.TrimEnd('\', '/')
    }
}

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

function Extract-RunEntryExePath {
    param([string]$CommandLine)
    if ([string]::IsNullOrWhiteSpace($CommandLine)) { return "" }
    $t = $CommandLine.Trim()
    if ($t.StartsWith('"')) {
        $endQ = $t.IndexOf('"', 1)
        if ($endQ -gt 1) {
            return $t.Substring(1, $endQ - 1).Trim()
        }
        return ""
    }
    $m = [regex]::Match($t, '^(.*?\.(?:exe|bat|cmd|com))(?:\s|$)', [System.Text.RegularExpressions.RegexOptions]::IgnoreCase)
    if ($m.Success) {
        return $m.Groups[1].Value.Trim()
    }
    $sp = $t.IndexOf(' ')
    if ($sp -gt 0) {
        return $t.Substring(0, $sp).Trim()
    }
    return $t
}

function Test-RunEntryOwnedByExe {
    param(
        [string]$CommandLine,
        [string]$ExpectedExe
    )
    $actual = Extract-RunEntryExePath -CommandLine $CommandLine
    if ([string]::IsNullOrWhiteSpace($actual)) { return $false }
    $normActual = Get-NormFullPath $actual
    $normExe = Get-NormFullPath $ExpectedExe
    return [string]::Equals($normActual, $normExe, [System.StringComparison]::OrdinalIgnoreCase)
}

function Remove-EmoconAutostartForApp {
    param([string]$ExpectedExe)
    if (-not (Test-Path -LiteralPath $RunRegPath)) { return }
    $prop = Get-ItemProperty -LiteralPath $RunRegPath -Name $RunRegName -ErrorAction SilentlyContinue
    if ($null -eq $prop) { return }
    $val = [string]$prop.$RunRegName
    if (Test-RunEntryOwnedByExe -CommandLine $val -ExpectedExe $ExpectedExe) {
        Remove-ItemProperty -LiteralPath $RunRegPath -Name $RunRegName -ErrorAction SilentlyContinue
    }
}

function Remove-OwnedStartMenuShortcut {
    param([string]$ExpectedExe)
    if (-not (Test-Path -LiteralPath $ShortcutPath)) { return }
    try {
        $wsh = New-Object -ComObject WScript.Shell
        $lnk = $wsh.CreateShortcut($ShortcutPath)
        $tgt = [string]$lnk.TargetPath
        if (-not [string]::IsNullOrWhiteSpace($tgt)) {
            $normTgt = Get-NormFullPath $tgt
            $normExp = Get-NormFullPath $ExpectedExe
            if ([string]::Equals($normTgt, $normExp, [System.StringComparison]::OrdinalIgnoreCase)) {
                Remove-Item -LiteralPath $ShortcutPath -Force -ErrorAction SilentlyContinue
            }
        }
    } catch {
        # Preserve shortcut if ownership cannot be verified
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

function Verify-FileSha256 {
    param(
        [string]$FilePath,
        [string]$SumsFile,
        [string]$AssetName
    )
    $expected = Get-ExpectedSha256 -SumsFile $SumsFile -AssetName $AssetName
    $actual = (Get-FileHash -Algorithm SHA256 -LiteralPath $FilePath).Hash.ToLowerInvariant()
    if ($actual -ne $expected) {
        throw "SHA-256 verification failed for $AssetName (expected $expected, got $actual)."
    }
}

function Get-InstallMutexName {
    param([string]$TargetDir)
    $norm = (Get-NormFullPath $TargetDir).ToLowerInvariant()
    $sha = [System.Security.Cryptography.SHA256]::Create()
    try {
        $bytes = [System.Text.Encoding]::UTF8.GetBytes($norm)
        $hash = $sha.ComputeHash($bytes)
        $hex = ([System.BitConverter]::ToString($hash)).Replace("-", "").ToLowerInvariant().Substring(0, 32)
        return "Local\EmoconInstall_$hex"
    } finally {
        $sha.Dispose()
    }
}

$MutexName = Get-InstallMutexName -TargetDir $InstallDir
$InstallMutex = New-Object System.Threading.Mutex($false, $MutexName)
$LockAcquired = $false
try {
    try {
        $LockAcquired = $InstallMutex.WaitOne([Math]::Max(0, $LockTimeoutMs))
    } catch [System.Threading.AbandonedMutexException] {
        $LockAcquired = $true
    }
    if (-not $LockAcquired) {
        throw "Another Emocon install/uninstall is already running for '$InstallDir'. Retry once it completes."
    }

    if ($Uninstall) {
        # Validate ownership BEFORE stopping processes or modifying shared Run / Start Menu entries!
        if (-not (Test-Path -LiteralPath $InstallDir)) {
            throw "Emocon installation directory not found at '$InstallDir'."
        }
        if (-not (Test-Path -LiteralPath $MarkerPath)) {
            throw "Refusing to uninstall '$InstallDir' because it is missing Emocon's ownership marker ($MarkerPath)."
        }
        Write-Host "Uninstalling Emocon from $InstallDir..."
        $exePath = Join-Path $AppDir "emocon-blood.exe"
        Stop-EmoconIfRunning -ExePath $exePath
        Remove-EmoconAutostartForApp -ExpectedExe $exePath
        Remove-OwnedStartMenuShortcut -ExpectedExe $exePath

        if (Test-Path -LiteralPath $AppDir) {
            Remove-Item -LiteralPath $AppDir -Recurse -Force
        }
        Remove-Item -LiteralPath (Join-Path $InstallDir "install.ps1") -Force -ErrorAction SilentlyContinue
        Remove-Item -LiteralPath $MarkerPath -Force -ErrorAction SilentlyContinue
        $rem = Get-ChildItem -LiteralPath $InstallDir -Force -ErrorAction SilentlyContinue
        if (-not $rem) {
            Remove-Item -LiteralPath $InstallDir -Force -ErrorAction SilentlyContinue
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
    # Safety check: refuse before modifying files if -Autostart would overwrite another installation's Run entry
    if ($Autostart -and (Test-Path -LiteralPath $RunRegPath)) {
        $preRun = Get-ItemProperty -LiteralPath $RunRegPath -Name $RunRegName -ErrorAction SilentlyContinue
        $expectedPreExe = Join-Path $AppDir "emocon-blood.exe"
        if ($null -ne $preRun -and -not [string]::IsNullOrWhiteSpace([string]$preRun.$RunRegName)) {
            if (-not (Test-RunEntryOwnedByExe -CommandLine ([string]$preRun.$RunRegName) -ExpectedExe $expectedPreExe)) {
                throw "Refusing to overwrite existing HKCU\...\Run\Emocon entry owned by another installation: $($preRun.$RunRegName)"
            }
        }
    }

    $TmpDir = Join-Path ([System.IO.Path]::GetTempPath()) ("emocon-install-" + [System.Guid]::NewGuid().ToString("N"))
    New-Item -ItemType Directory -Force -Path $TmpDir | Out-Null

    try {
    $AssetName = "emocon-windows-x86_64.zip"
    $ZipFile = ""
    $SumsFile = ""
    $BaseUrl = ""
    $DownloadedScript = ""

    if (-not [string]::IsNullOrWhiteSpace($LocalZip)) {
        $ZipFile = (Resolve-Path -LiteralPath $LocalZip).Path
        if (-not [string]::IsNullOrWhiteSpace($LocalSums)) {
            $SumsFile = (Resolve-Path -LiteralPath $LocalSums).Path
            Verify-FileSha256 -FilePath $ZipFile -SumsFile $SumsFile -AssetName $AssetName
            Write-Host "Verified local archive SHA-256."
        }
    } else {
        $tag = $Version.Trim()
        if ([string]::IsNullOrWhiteSpace($tag)) {
            Write-Host "Resolving latest Emocon release..."
            $req = Invoke-WebRequest -Uri "https://github.com/$Repo/releases/latest" -MaximumRedirection 5 -UseBasicParsing
            $finalUri = $null
            if ($null -ne $req.BaseResponse) {
                if ($null -ne $req.BaseResponse.PSObject.Properties['ResponseUri'] -and $null -ne $req.BaseResponse.ResponseUri) {
                    $finalUri = $req.BaseResponse.ResponseUri.AbsoluteUri
                } elseif ($null -ne $req.BaseResponse.PSObject.Properties['RequestMessage'] -and $null -ne $req.BaseResponse.RequestMessage.RequestUri) {
                    $finalUri = $req.BaseResponse.RequestMessage.RequestUri.AbsoluteUri
                }
            }
            if (-not [string]::IsNullOrWhiteSpace($finalUri) -and $finalUri -match '/releases/tag/([^/?#]+)$') {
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
        Verify-FileSha256 -FilePath $ZipFile -SumsFile $SumsFile -AssetName $AssetName
        Write-Host "Verified release SHA-256 checksum."

        # Fetch SHA-256-verified install.ps1 so `irm ... | iex` always leaves a working local uninstaller
        if ([string]::IsNullOrWhiteSpace($PSCommandPath)) {
            $candPs = Join-Path $TmpDir "install.ps1"
            Invoke-WebRequest -Uri "$BaseUrl/install.ps1" -OutFile $candPs -UseBasicParsing
            Verify-FileSha256 -FilePath $candPs -SumsFile $SumsFile -AssetName "install.ps1"
            $DownloadedScript = $candPs
        }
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

    $DestScript = Join-Path $InstallDir "install.ps1"
    if (-not [string]::IsNullOrWhiteSpace($PSCommandPath) -and (Test-Path -LiteralPath $PSCommandPath)) {
        $normSrc = Get-NormFullPath $PSCommandPath
        $normDst = Get-NormFullPath $DestScript
        if (-not [string]::Equals($normSrc, $normDst, [System.StringComparison]::OrdinalIgnoreCase)) {
            Copy-Item -LiteralPath $PSCommandPath -Destination $DestScript -Force
        }
    } elseif (-not [string]::IsNullOrWhiteSpace($DownloadedScript) -and (Test-Path -LiteralPath $DownloadedScript)) {
        Copy-Item -LiteralPath $DownloadedScript -Destination $DestScript -Force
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
        # NEVER call `New-Item -Force` on an existing shared Run key (it wipes other apps' entries!)
        if (-not (Test-Path -LiteralPath $RunRegPath)) {
            New-Item -Path $RunRegPath -Force | Out-Null
        }
        $existingRun = Get-ItemProperty -LiteralPath $RunRegPath -Name $RunRegName -ErrorAction SilentlyContinue
        if ($null -ne $existingRun -and -not [string]::IsNullOrWhiteSpace([string]$existingRun.$RunRegName)) {
            if (-not (Test-RunEntryOwnedByExe -CommandLine ([string]$existingRun.$RunRegName) -ExpectedExe $FinalExe)) {
                throw "Refusing to overwrite existing HKCU\...\Run\Emocon entry owned by another installation: $($existingRun.$RunRegName)"
            }
        }
        Set-ItemProperty -LiteralPath $RunRegPath -Name $RunRegName -Value "`"$FinalExe`" --background"
        Write-Host "Enabled silent login startup (HKCU\...\Run\Emocon)."
    }

    Write-Host ""
    Write-Host "Emocon installed to $AppDir"
    Write-Host "Launch from Start Menu or run: `"$FinalExe`""
    Write-Host "Press Win+Shift+. to toggle Emocon while running."
    if (Test-Path -LiteralPath $DestScript) {
        Write-Host "Uninstall anytime: & `"$DestScript`" -InstallDir `"$InstallDir`" -Uninstall"
    }
    } finally {
        if (Test-Path -LiteralPath $TmpDir) {
            Remove-Item -LiteralPath $TmpDir -Recurse -Force -ErrorAction SilentlyContinue
        }
    }
} finally {
    if ($LockAcquired) {
        try { $InstallMutex.ReleaseMutex() } catch {}
    }
    if ($null -ne $InstallMutex) {
        $InstallMutex.Dispose()
    }
}
