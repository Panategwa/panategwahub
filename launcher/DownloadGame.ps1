param(
    [Parameter(Mandatory = $true)][string]$ManifestUrl,
    [Parameter(Mandatory = $true)][string]$GameDir,
    [Parameter(Mandatory = $true)][string]$StatusFile,
    [string]$TargetVersion = ""
)

# Downloads one XenoTerra game version, checks it, and installs it into
# GameDir\versions\<version>. The launcher starts this script and reads
# StatusFile for progress.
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

function Get-VersionSlug {
    param([string]$Version)
    $slug = ([string]$Version).Trim()
    $slug = ($slug -replace '[^A-Za-z0-9._-]+', '-').Trim('-')
    if (-not $slug) { $slug = "version" }
    return $slug
}

# Make LinkDir a junction to SharedDir. A real folder from an older layout is
# merged into SharedDir first, so no saved data is lost.
function Ensure-SharedLink {
    param([string]$LinkDir, [string]$SharedDir)
    $item = Get-Item -LiteralPath $LinkDir -Force -ErrorAction SilentlyContinue
    if ($item) {
        if (($item.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0) { return }
        foreach ($child in @(Get-ChildItem -LiteralPath $LinkDir -Force)) {
            $target = Join-Path $SharedDir $child.Name
            if (-not (Test-Path -LiteralPath $target)) {
                Copy-Item -LiteralPath $child.FullName -Destination $target -Recurse -Force
            }
        }
        Remove-Item -LiteralPath $LinkDir -Recurse -Force
    }
    try { New-Item -ItemType Junction -Path $LinkDir -Target $SharedDir | Out-Null } catch { }
}

$zipPath = Join-Path ([IO.Path]::GetTempPath()) ("XenoTerra-game-" + [Guid]::NewGuid().ToString("N") + ".zip")
$extractDir = Join-Path ([IO.Path]::GetTempPath()) ("XenoTerra-game-" + [Guid]::NewGuid().ToString("N"))

try {
    Write-Status "manifest" 5 "Checking the game version list..."
    $manifestRequestUrl = $ManifestUrl
    if ($manifestRequestUrl.IndexOf("?") -ge 0) { $manifestRequestUrl += "&t=" + [DateTime]::UtcNow.Ticks }
    else { $manifestRequestUrl += "?t=" + [DateTime]::UtcNow.Ticks }
    $manifest = (Get-TextNoCache $manifestRequestUrl) | ConvertFrom-Json
    if (-not $manifest -or -not $manifest.url) { throw "The game version file has no download link." }

    # Pick the requested version from the history, or the latest one.
    $entry = $manifest
    $wanted = ([string]$TargetVersion).Trim()
    if ($wanted -and $manifest.versions) {
        foreach ($candidate in @($manifest.versions)) {
            if ($candidate -and ([string]$candidate.version).Trim() -eq $wanted) {
                $entry = $candidate
                break
            }
        }
    }

    $version = ([string]$entry.version).Trim()
    if (-not $version) { $version = ([string]$manifest.version).Trim() }
    $url = ([string]$entry.url).Trim()
    if (-not $url) { $url = ([string]$manifest.url).Trim() }
    if ($url -notmatch '^https?://') {
        $base = $ManifestUrl.Substring(0, $ManifestUrl.LastIndexOf('/') + 1)
        $url = $base + $url.TrimStart('/')
    }
    $expectedHash = ""
    if ($entry.sha256) { $expectedHash = ([string]$entry.sha256).Trim().ToLowerInvariant() }
    $expectedSize = 0
    try { if ($entry.size) { $expectedSize = [int64]$entry.size } } catch { }

    Write-Status "download" 8 "Downloading XenoTerra $version..."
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
                        $message = "Downloading XenoTerra {0}... {1} / {2} MB" -f $version, [Math]::Round($received / 1MB, 1), [Math]::Round($total / 1MB, 1)
                    } else {
                        $percent = 40
                        $message = "Downloading XenoTerra {0}... {1} MB" -f $version, [Math]::Round($received / 1MB, 1)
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
    if (Get-Process -Name "XenoterraEngine" -ErrorAction SilentlyContinue) {
        throw "Close XenoTerra before you install or update it."
    }

    # Each version has its own folder: GameDir\versions\<version>.
    $versionsDir = Join-Path $GameDir "versions"
    $versionDir = Join-Path $versionsDir (Get-VersionSlug $version)
    if (-not (Test-Path -LiteralPath $versionDir)) { New-Item -ItemType Directory -Path $versionDir -Force | Out-Null }

    $oldExe = Join-Path $versionDir "XenoterraEngine.exe"
    if (Test-Path -LiteralPath $oldExe) { Remove-Item -LiteralPath $oldExe -Force }
    $oldTextures = Join-Path $versionDir "textures"
    if (Test-Path -LiteralPath $oldTextures) { Remove-Item -LiteralPath $oldTextures -Recurse -Force }

    foreach ($item in @(Get-ChildItem -LiteralPath $sourceRoot -Force)) {
        if ($item.Name -ieq "worlds") { continue }
        if ($item.Name -ieq "sounds") { continue }
        Copy-Item -LiteralPath $item.FullName -Destination (Join-Path $versionDir $item.Name) -Recurse -Force
    }
    [IO.File]::WriteAllText((Join-Path $versionDir "installed-version.txt"), $version, (New-Object Text.UTF8Encoding($false)))

    # Shared worlds and sounds folders for all versions. Every build reads next
    # to the exe, so link those folders to the shared ones (junctions need no admin).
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
    Ensure-SharedLink -LinkDir (Join-Path $versionDir "worlds") -SharedDir $sharedWorlds
    Ensure-SharedLink -LinkDir (Join-Path $versionDir "sounds") -SharedDir $sharedSounds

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
