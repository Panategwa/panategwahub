param(
    [string]$GameExe = "",
    [string]$CscPath = ""
)

# Builds the XenoTerra downloads:
#   website\downloads\XenoTerra-Windows-*.zip  (game package; also inside setup)
#   website\downloads\game-version.json        (version, size, SHA-256, link)
#   website\downloads\XenoTerra-Setup.exe      (installs XenoTerra folder: game + launcher + uninstaller)
#
# Run from the repository root:
#   powershell -NoProfile -ExecutionPolicy Bypass -File launcher\build-setup.ps1

$ErrorActionPreference = "Stop"
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$launcherDir = Join-Path $repoRoot "launcher"
$downloadsDir = Join-Path $repoRoot "website\downloads"
$siteRoot = "https://panategwa.github.io/panategwahub/website/downloads/"

if (-not $GameExe) { $GameExe = Join-Path $repoRoot "game\out\build\x64-Debug\XenoterraEngine.exe" }
if (-not (Test-Path -LiteralPath $GameExe)) {
    throw "Game executable was not found: $GameExe. Build the game (x64-Debug) first."
}
$gameExe = (Resolve-Path -LiteralPath $GameExe).Path
$gameBuildDir = Split-Path -Parent $gameExe

$stylesFile = Join-Path $repoRoot "game\src\ui\styles.h"
$version = "0.0.0"
if (Test-Path -LiteralPath $stylesFile) {
    $stylesText = Get-Content -LiteralPath $stylesFile -Raw
    if ($stylesText -match 'game_version\s*=\s*"([^"]+)"') { $version = $Matches[1] }
    elseif ($stylesText -match 'GameVersion\s*=\s*"([^"]+)"') { $version = $Matches[1] }
}
# A safe folder and file name for this version (keeps letters, digits, . _ -).
$versionSlug = ($version -replace '[^A-Za-z0-9._-]+', '-').Trim('-');
if (-not $versionSlug) { $versionSlug = "version" }

$hta = Join-Path $launcherDir "XenoTerraLauncher.hta"
$downloadScript = Join-Path $launcherDir "DownloadGame.ps1"
$icon = Join-Path $launcherDir "assets\xenoterra.ico"
$installerSource = Join-Path $repoRoot "installer\XenoTerraSetup.cs"
$uninstallerSource = Join-Path $repoRoot "installer\XenoTerraUninstaller.cs"
foreach ($required in @($hta, $downloadScript, $icon, $installerSource, $uninstallerSource)) {
    if (-not (Test-Path -LiteralPath $required)) { throw "Required file is missing: $required" }
}
$launcherVersionMatch = Select-String -LiteralPath $hta -Pattern 'var LAUNCHER_VERSION = "([^"]+)"' | Select-Object -First 1
if (-not $launcherVersionMatch) { throw "LAUNCHER_VERSION was not found in the launcher." }
$launcherVersion = $launcherVersionMatch.Matches[0].Groups[1].Value

if (-not $CscPath) {
    $CscPath = Join-Path $env:WINDIR "Microsoft.NET\Framework64\v4.0.30319\csc.exe"
}
if (-not (Test-Path -LiteralPath $CscPath)) { throw "C# compiler was not found: $CscPath" }

New-Item -ItemType Directory -Path $downloadsDir -Force | Out-Null
Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem

# 1. Game package (the launcher downloads this zip).
$zipPath = Join-Path $downloadsDir "XenoTerra-Windows.zip"
$stageDir = Join-Path ([IO.Path]::GetTempPath()) ("XenoTerra-package-" + [Guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Path $stageDir -Force | Out-Null
try {
    # One top-level XenoTerra folder holds the whole game.
    $packageRoot = Join-Path $stageDir "XenoTerra"
    New-Item -ItemType Directory -Path $packageRoot -Force | Out-Null
    Copy-Item -LiteralPath $gameExe -Destination (Join-Path $packageRoot "XenoterraEngine.exe") -Force
    $textures = Join-Path $gameBuildDir "textures"
    if (-not (Test-Path -LiteralPath $textures)) { $textures = Join-Path $repoRoot "game\src\textures" }
    if (-not (Test-Path -LiteralPath $textures)) { throw "Game textures folder was not found." }
    Copy-Item -LiteralPath $textures -Destination (Join-Path $packageRoot "textures") -Recurse -Force
    $sounds = Join-Path $gameBuildDir "sounds"
    if (-not (Test-Path -LiteralPath $sounds)) { $sounds = Join-Path $repoRoot "game\sounds" }
    if (-not (Test-Path -LiteralPath $sounds)) { throw "Game sounds folder was not found." }
    Copy-Item -LiteralPath $sounds -Destination (Join-Path $packageRoot "sounds") -Recurse -Force
    [IO.File]::WriteAllText((Join-Path $packageRoot "installed-version.txt"), $version, (New-Object Text.UTF8Encoding($false)))
    if (Test-Path -LiteralPath $zipPath) { Remove-Item -LiteralPath $zipPath -Force }
    [IO.Compression.ZipFile]::CreateFromDirectory($stageDir, $zipPath, [IO.Compression.CompressionLevel]::Optimal, $false)
} finally {
    if (Test-Path -LiteralPath $stageDir) { Remove-Item -LiteralPath $stageDir -Recurse -Force }
}

$zipSize = (Get-Item -LiteralPath $zipPath).Length
$zipHash = (Get-FileHash -LiteralPath $zipPath -Algorithm SHA256).Hash.ToLowerInvariant()
# Versioned file name: a new build always gets a new URL, so web caches never
# serve an old zip for a new version file. Old version zips are kept, so the
# launcher can install and run every version that has ever existed.
$zipName = "XenoTerra-Windows-$versionSlug-$($zipHash.Substring(0, 8)).zip"
$versionedZipPath = Join-Path $downloadsDir $zipName
if (Test-Path -LiteralPath $versionedZipPath) { Remove-Item -LiteralPath $versionedZipPath -Force }
Move-Item -LiteralPath $zipPath -Destination $versionedZipPath -Force
$zipPath = $versionedZipPath
# Remove stale packages of this same version only. Packages of other versions
# are kept forever so the launcher can install any old version.
Get-ChildItem -LiteralPath $downloadsDir -Filter ("XenoTerra-Windows-" + $versionSlug + "-*.zip") |
    Where-Object { $_.Name -ne $zipName } | Remove-Item -Force
$releaseDate = Get-Date -Format "yyyy-MM-dd"
$newEntry = [ordered]@{
    version = $version
    url = $siteRoot + $zipName
    size = $zipSize
    sha256 = $zipHash
    released = $releaseDate
    notes = "Windows 64-bit build $version."
}

# Keep the version history. Each build adds its version to the list and leaves
# older versions in place so installed launchers can still download them.
$manifestPath = Join-Path $downloadsDir "game-version.json"
$versionHistory = @()
if (Test-Path -LiteralPath $manifestPath) {
    try {
        $oldManifest = Get-Content -LiteralPath $manifestPath -Raw | ConvertFrom-Json
        if ($oldManifest -and $oldManifest.versions) {
            foreach ($oldEntry in @($oldManifest.versions)) {
                if (-not $oldEntry -or -not $oldEntry.version) { continue }
                $oldVersion = ([string]$oldEntry.version).Trim()
                if ($oldVersion -eq $version) { continue }
                $versionHistory += [ordered]@{
                    version = $oldVersion
                    url = [string]$oldEntry.url
                    size = [int64]$oldEntry.size
                    sha256 = [string]$oldEntry.sha256
                    released = [string]$oldEntry.released
                    notes = [string]$oldEntry.notes
                }
            }
        } elseif ($oldManifest -and $oldManifest.version) {
            $oldVersion = ([string]$oldManifest.version).Trim()
            if ($oldVersion -ne $version) {
                $versionHistory += [ordered]@{
                    version = $oldVersion
                    url = [string]$oldManifest.url
                    size = [int64]$oldManifest.size
                    sha256 = [string]$oldManifest.sha256
                    released = [string]$oldManifest.released
                    notes = [string]$oldManifest.notes
                }
            }
        }
    } catch { }
}
$versionHistory += $newEntry
$manifest = [ordered]@{
    version = $version
    url = $siteRoot + $zipName
    size = $zipSize
    sha256 = $zipHash
    released = $releaseDate
    notes = "Windows 64-bit build $version."
    versions = $versionHistory
}
$manifestJson = ($manifest | ConvertTo-Json -Depth 5) + "`n"
[IO.File]::WriteAllText($manifestPath, $manifestJson, (New-Object Text.UTF8Encoding($false)))

# 2. Uninstaller executable (a real Windows window, stored inside setup).
$uninstallerExe = Join-Path ([IO.Path]::GetTempPath()) ("XenoTerraUninstaller-" + [Guid]::NewGuid().ToString("N") + ".exe")
try {
    $uninstallerArgs = @(
        "/nologo",
        "/target:winexe",
        "/optimize+",
        "/out:$uninstallerExe",
        "/win32icon:$icon",
        "/r:System.Windows.Forms.dll",
        "/r:System.Drawing.dll",
        $uninstallerSource
    )
    & $CscPath @uninstallerArgs
    if ($LASTEXITCODE -ne 0) { throw "The uninstaller executable could not be compiled." }
    if (-not (Test-Path -LiteralPath $uninstallerExe)) { throw "The uninstaller executable was not created." }

    # 3. Setup executable (website download; installs the whole XenoTerra folder).
    $setupPath = Join-Path $downloadsDir "XenoTerra-Setup.exe"
    $cscArgs = @(
        "/nologo",
        "/target:winexe",
        "/optimize+",
        "/out:$setupPath",
        "/win32icon:$icon",
        "/r:System.Windows.Forms.dll",
        "/r:System.Drawing.dll",
        "/r:System.IO.Compression.dll",
        "/resource:$hta,XenoTerraLauncher.hta",
        "/resource:$downloadScript,DownloadGame.ps1",
        "/resource:$icon,xenoterra.ico",
        "/resource:$zipPath,XenoTerra-Game.zip",
        "/resource:$uninstallerExe,XenoTerraUninstaller.exe",
        $installerSource
    )
    & $CscPath @cscArgs
    if ($LASTEXITCODE -ne 0) { throw "The setup executable could not be compiled." }
    if (-not (Test-Path -LiteralPath $setupPath)) { throw "The setup executable was not created." }
} finally {
    if (Test-Path -LiteralPath $uninstallerExe) { Remove-Item -LiteralPath $uninstallerExe -Force }
}

# 4. Publish the launcher file and its version file. Installed copies check
# launcher-version.json and download XenoTerraLauncher.hta to update themselves.
$publishedLauncher = Join-Path $downloadsDir "XenoTerraLauncher.hta"
Copy-Item -LiteralPath $hta -Destination $publishedLauncher -Force
$launcherHash = (Get-FileHash -LiteralPath $publishedLauncher -Algorithm SHA256).Hash.ToLowerInvariant()
$launcherManifest = [ordered]@{
    version = $launcherVersion
    url = $siteRoot + "XenoTerraLauncher.hta"
    sha256 = $launcherHash
    released = (Get-Date -Format "yyyy-MM-dd")
    notes = "XenoTerra launcher $launcherVersion."
}
$launcherManifestPath = Join-Path $downloadsDir "launcher-version.json"
[IO.File]::WriteAllText($launcherManifestPath, ($launcherManifest | ConvertTo-Json) + "`n", (New-Object Text.UTF8Encoding($false)))

$setupSize = (Get-Item -LiteralPath $setupPath).Length
Write-Host ""
Write-Host "XenoTerra downloads built:"
Write-Host ("  Game version   : {0}" -f $version)
Write-Host ("  Launcher       : {0}" -f $launcherVersion)
Write-Host ("  Game package   : {0} ({1:N0} bytes)" -f $zipPath, $zipSize)
Write-Host ("  Version file   : {0}" -f $manifestPath)
Write-Host ("  Setup file     : {0} ({1:N0} bytes)" -f $setupPath, $setupSize)
Write-Host ("  Launcher file  : {0}" -f $publishedLauncher)
Write-Host ("  Launcher version file : {0}" -f $launcherManifestPath)
