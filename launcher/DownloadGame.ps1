param(
    [Parameter(Mandatory = $true)][string]$ManifestUrl,
    [Parameter(Mandatory = $true)][string]$GameDir,
    [Parameter(Mandatory = $true)][string]$StatusFile,
    [switch]$Verify
)

# Downloads the XenoTerra game, checks it, and installs it into GameDir.
# An update replaces the installed game files directly in GameDir.
# The launcher starts this script and reads StatusFile for progress.
# StatusFile format: phase|percent|message   (phases: manifest, download,
# extract, done, error).
# Saved worlds (GameDir\worlds) and custom sounds (GameDir\sounds) are never
# overwritten or removed.

$ErrorActionPreference = "Stop"
try { [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12 } catch { }

$script:statusPath = $StatusFile

function Write-Status {
    param([string]$Phase, [int]$Percent, [string]$Message)
    try {
        $text = "{0}|{1}|{2}" -f $Phase, $Percent, $Message
        [IO.File]::WriteAllText($script:statusPath, $text, (New-Object Text.UTF8Encoding($false)))
    } catch { }
}

function Get-TextNoCache {
    param([string]$Url)
    $client = New-Object Net.WebClient
    $client.Encoding = [Text.Encoding]::UTF8
    $client.Headers.Add("User-Agent", "XenoTerraLauncher")
    $client.CachePolicy = New-Object Net.Cache.HttpRequestCachePolicy([Net.Cache.HttpRequestCacheLevel]::NoCache)
    try { return $client.DownloadString($Url) }
    finally { $client.Dispose() }
}

# Compare the package files with the installed game folder. Missing or
# damaged files are copied again. Saved worlds and custom sounds are skipped.
function Repair-GameFiles {
    param([string]$Source, [string]$Destination)
    foreach ($item in @(Get-ChildItem -LiteralPath $Source -Force)) {
        if ($item.Name -ieq "worlds" -or $item.Name -ieq "sounds" -or $item.Name -ieq "installed-version.txt") { continue }
        $target = Join-Path $Destination $item.Name
        if ($item.PSIsContainer) {
            if (-not (Test-Path -LiteralPath $target)) {
                New-Item -ItemType Directory -Path $target -Force | Out-Null
                $script:repairCount++
            }
            Repair-GameFiles -Source $item.FullName -Destination $target
        } else {
            $needsCopy = $false
            if (-not (Test-Path -LiteralPath $target)) {
                $needsCopy = $true
            } else {
                $existing = Get-Item -LiteralPath $target -Force
                if ($existing.Length -ne $item.Length) {
                    $needsCopy = $true
                } elseif ((Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash -ne (Get-FileHash -LiteralPath $item.FullName -Algorithm SHA256).Hash) {
                    $needsCopy = $true
                }
            }
            if ($needsCopy) {
                Copy-Item -LiteralPath $item.FullName -Destination $target -Force
                $script:repairCount++
            }
        }
    }
}

# Remove an old Game\versions folder from older installs. Junction links to the
# shared worlds and sounds are removed first, so the shared data is safe.
function Remove-LegacyVersions {
    param([string]$Dir)
    if (-not (Test-Path -LiteralPath $Dir)) { return }
    foreach ($versionFolder in @(Get-ChildItem -LiteralPath $Dir -Directory -Force)) {
        foreach ($name in @("worlds", "sounds")) {
            $link = Join-Path $versionFolder.FullName $name
            $item = Get-Item -LiteralPath $link -Force -ErrorAction SilentlyContinue
            if (-not $item) { continue }
            $shared = Join-Path $GameDir $name
            if (($item.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0) {
                cmd /c rmdir "$link" 2>$null | Out-Null
            } else {
                if (-not (Test-Path -LiteralPath $shared)) { New-Item -ItemType Directory -Path $shared -Force | Out-Null }
                Get-ChildItem -LiteralPath $link -Force | ForEach-Object {
                    $target = Join-Path $shared $_.Name
                    if (-not (Test-Path -LiteralPath $target)) {
                        Copy-Item -LiteralPath $_.FullName -Destination $target -Recurse -Force
                    }
                }
                Remove-Item -LiteralPath $link -Recurse -Force
            }
        }
        Remove-Item -LiteralPath $versionFolder.FullName -Recurse -Force -ErrorAction SilentlyContinue
    }
    Remove-Item -LiteralPath $Dir -Recurse -Force -ErrorAction SilentlyContinue
}

$zipPath = Join-Path ([IO.Path]::GetTempPath()) ("XenoTerra-game-" + [Guid]::NewGuid().ToString("N") + ".zip")
$extractDir = Join-Path ([IO.Path]::GetTempPath()) ("XenoTerra-game-" + [Guid]::NewGuid().ToString("N"))

try {
    Write-Status "manifest" 5 "Checking the game version..."
    $manifestRequestUrl = $ManifestUrl
    if ($manifestRequestUrl.IndexOf("?") -ge 0) { $manifestRequestUrl += "&t=" + [DateTime]::UtcNow.Ticks }
    else { $manifestRequestUrl += "?t=" + [DateTime]::UtcNow.Ticks }
    $manifest = (Get-TextNoCache $manifestRequestUrl) | ConvertFrom-Json
    if (-not $manifest -or -not $manifest.url) { throw "The game version file has no download link." }

    $version = ([string]$manifest.version).Trim()
    if (-not $version) { $version = "latest" }
    $url = ([string]$manifest.url).Trim()
    if ($url -notmatch '^https?://') {
        $base = $ManifestUrl.Substring(0, $ManifestUrl.LastIndexOf('/') + 1)
        $url = $base + $url.TrimStart('/')
    }
    $expectedHash = ""
    if ($manifest.sha256) { $expectedHash = ([string]$manifest.sha256).Trim().ToLowerInvariant() }
    $expectedSize = 0
    try { if ($manifest.size) { $expectedSize = [int64]$manifest.size } } catch { }

    $activity = "Downloading"
    if ($Verify) { $activity = "Checking" }
    Write-Status "download" 8 ("{0} XenoTerra {1}..." -f $activity, $version)
    $request = [Net.HttpWebRequest]::Create($url)
    $request.UserAgent = "XenoTerraLauncher"
    $request.Timeout = 30000
    $request.ReadWriteTimeout = 30000
    $request.CachePolicy = New-Object Net.Cache.HttpRequestCachePolicy([Net.Cache.HttpRequestCacheLevel]::NoCache)
    $response = $request.GetResponse()
    try {
        $total = [int64]$response.ContentLength
        if ($total -le 0) { $total = $expectedSize }
        $input = $response.GetResponseStream()
        $output = [IO.File]::Create($zipPath)
        try {
            $buffer = New-Object byte[] 65536
            $received = [int64]0
            $lastReport = [DateTime]::MinValue
            while (($read = $input.Read($buffer, 0, $buffer.Length)) -gt 0) {
                $output.Write($buffer, 0, $read)
                $received += $read
                $now = [DateTime]::UtcNow
                if (($now - $lastReport).TotalMilliseconds -ge 300) {
                    $lastReport = $now
                    if ($total -gt 0) {
                        $percent = [int](8 + [Math]::Min(82, ($received / $total) * 82))
                        $message = "{0} XenoTerra {1}... {2} / {3} MB" -f $activity, $version, [Math]::Round($received / 1MB, 1), [Math]::Round($total / 1MB, 1)
                    } else {
                        $percent = 40
                        $message = "{0} XenoTerra {1}... {2} MB" -f $activity, $version, [Math]::Round($received / 1MB, 1)
                    }
                    Write-Status "download" $percent $message
                }
            }
        } finally {
            $output.Close()
            $input.Close()
        }
    } finally {
        $response.Close()
    }

    if ($expectedSize -gt 0) {
        $actualSize = (Get-Item -LiteralPath $zipPath).Length
        if ($actualSize -ne $expectedSize) { throw "The game download is incomplete. Try again." }
    }

    Write-Status "extract" 92 "Checking the download..."
    if ($expectedHash) {
        $actualHash = (Get-FileHash -LiteralPath $zipPath -Algorithm SHA256).Hash.ToLowerInvariant()
        if ($actualHash -ne $expectedHash) { throw "The game download is damaged. Try again." }
    }

    Write-Status "extract" 96 "Installing XenoTerra $version..."
    New-Item -ItemType Directory -Path $extractDir -Force | Out-Null
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    [IO.Compression.ZipFile]::ExtractToDirectory($zipPath, $extractDir)

    $sourceRoot = $extractDir
    if (-not (Test-Path -LiteralPath (Join-Path $extractDir "XenoterraEngine.exe"))) {
        $subFolders = @(Get-ChildItem -LiteralPath $extractDir -Directory)
        if ($subFolders.Count -eq 1 -and (Test-Path -LiteralPath (Join-Path $subFolders[0].FullName "XenoterraEngine.exe"))) {
            $sourceRoot = $subFolders[0].FullName
        }
    }
    if (-not (Test-Path -LiteralPath (Join-Path $sourceRoot "XenoterraEngine.exe"))) {
        throw "The downloaded package does not contain XenoterraEngine.exe."
    }
    if ($Verify) {
        Write-Status "verify" 96 "Scanning game files for missing or damaged files..."
        if (Get-Process -Name "XenoterraEngine" -ErrorAction SilentlyContinue) {
            throw "Close XenoTerra before you verify or repair it."
        }
        if (-not (Test-Path -LiteralPath $GameDir)) { New-Item -ItemType Directory -Path $GameDir -Force | Out-Null }
        $script:repairCount = 0
        Repair-GameFiles -Source $sourceRoot -Destination $GameDir
        foreach ($shared in @("worlds", "sounds")) {
            $sharedPath = Join-Path $GameDir $shared
            if (-not (Test-Path -LiteralPath $sharedPath)) {
                New-Item -ItemType Directory -Path $sharedPath -Force | Out-Null
                $script:repairCount++
            }
        }
        $versionPath = Join-Path $GameDir "installed-version.txt"
        $versionText = ""
        if (Test-Path -LiteralPath $versionPath) { $versionText = [IO.File]::ReadAllText($versionPath).Trim() }
        if ($versionText -ne $version) {
            [IO.File]::WriteAllText($versionPath, $version, (New-Object Text.UTF8Encoding($false)))
            $script:repairCount++
        }
        # Add default sounds only when they are missing. Custom sounds are kept.
        $packageSounds = Join-Path $sourceRoot "sounds"
        if (Test-Path -LiteralPath $packageSounds) {
            $sharedSounds = Join-Path $GameDir "sounds"
            foreach ($soundFile in @(Get-ChildItem -LiteralPath $packageSounds -Force)) {
                $soundTarget = Join-Path $sharedSounds $soundFile.Name
                if (-not (Test-Path -LiteralPath $soundTarget)) {
                    Copy-Item -LiteralPath $soundFile.FullName -Destination $soundTarget -Recurse -Force
                    $script:repairCount++
                }
            }
        }
        if ($script:repairCount -gt 0) {
            Write-Status "done" 100 ("Scan complete. {0} missing or damaged file(s) repaired." -f $script:repairCount)
        } else {
            Write-Status "done" 100 "Scan complete. All game files are intact."
        }
        exit 0
    }

    if (Get-Process -Name "XenoterraEngine" -ErrorAction SilentlyContinue) {
        throw "Close XenoTerra before you install or update it."
    }

    if (-not (Test-Path -LiteralPath $GameDir)) { New-Item -ItemType Directory -Path $GameDir -Force | Out-Null }

    # Replace the old game files in GameDir. Old Game\versions folders are
    # removed: an update replaces the installed game in one place.
    $oldExe = Join-Path $GameDir "XenoterraEngine.exe"
    if (Test-Path -LiteralPath $oldExe) { Remove-Item -LiteralPath $oldExe -Force }
    $oldTextures = Join-Path $GameDir "textures"
    if (Test-Path -LiteralPath $oldTextures) { Remove-Item -LiteralPath $oldTextures -Recurse -Force }
    Remove-LegacyVersions -Dir (Join-Path $GameDir "versions")

    foreach ($item in @(Get-ChildItem -LiteralPath $sourceRoot -Force)) {
        if ($item.Name -ieq "worlds") { continue }
        if ($item.Name -ieq "sounds") { continue }
        Copy-Item -LiteralPath $item.FullName -Destination (Join-Path $GameDir $item.Name) -Recurse -Force
    }
    [IO.File]::WriteAllText((Join-Path $GameDir "installed-version.txt"), $version, (New-Object Text.UTF8Encoding($false)))

    # Saved worlds and custom sounds stay in GameDir\worlds and GameDir\sounds.
    $sharedWorlds = Join-Path $GameDir "worlds"
    if (-not (Test-Path -LiteralPath $sharedWorlds)) { New-Item -ItemType Directory -Path $sharedWorlds -Force | Out-Null }
    $sharedSounds = Join-Path $GameDir "sounds"
    if (-not (Test-Path -LiteralPath $sharedSounds)) { New-Item -ItemType Directory -Path $sharedSounds -Force | Out-Null }

    # Copy default sounds only when they are missing, so custom sounds the
    # player added are never overwritten.
    $packageSounds = Join-Path $sourceRoot "sounds"
    if (Test-Path -LiteralPath $packageSounds) {
        foreach ($soundFile in @(Get-ChildItem -LiteralPath $packageSounds -Force)) {
            $soundTarget = Join-Path $sharedSounds $soundFile.Name
            if (-not (Test-Path -LiteralPath $soundTarget)) {
                Copy-Item -LiteralPath $soundFile.FullName -Destination $soundTarget -Recurse -Force
            }
        }
    }

    Write-Status "done" 100 "XenoTerra $version is installed."
    exit 0
} catch {
    $reason = $_.Exception.Message
    if (-not $reason) { $reason = "The download did not finish." }
    $reason = $reason -replace "[\r\n|]+", " "
    Write-Status "error" 0 $reason
    exit 1
} finally {
    try { if (Test-Path -LiteralPath $zipPath) { Remove-Item -LiteralPath $zipPath -Force } } catch { }
    try { if (Test-Path -LiteralPath $extractDir) { Remove-Item -LiteralPath $extractDir -Recurse -Force } } catch { }
}
