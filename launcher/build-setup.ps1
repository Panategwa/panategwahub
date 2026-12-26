param(
    [string]$GameExe = "",
    [string]$CscPath = ""
)

# Builds the XenoTerra downloads:
#   website\downloads\XenoTerra-Windows.zip  (game package the launcher downloads)
#   website\downloads\game-version.json      (version, size, SHA-256, link)
#   website\downloads\XenoTerra-Setup.exe    (launcher installer for the website)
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
    if ($stylesText -match 'GameVersion\s*=\s*"([^"]+)"') { $version = $Matches[1] }
}

$hta = Join-Path $launcherDir "XenoTerraLauncher.hta"
$downloadScript = Join-Path $launcherDir "DownloadGame.ps1"
$icon = Join-Path $launcherDir "assets\xenoterra.ico"
$installerSource = Join-Path $repoRoot "installer\XenoTerraSetup.cs"
foreach ($required in @($hta, $downloadScript, $icon, $installerSource)) {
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
    Copy-Item -LiteralPath $gameExe -Destination (Join-Path $stageDir "XenoterraEngine.exe") -Force
    $textures = Join-Path $gameBuildDir "textures"
    if (-not (Test-Path -LiteralPath $textures)) { $textures = Join-Path $repoRoot "game\src\textures" }
    if (-not (Test-Path -LiteralPath $textures)) { throw "Game textures folder was not found." }
    Copy-Item -LiteralPath $textures -Destination (Join-Path $stageDir "textures") -Recurse -Force
    if (Test-Path -LiteralPath $zipPath) { Remove-Item -LiteralPath $zipPath -Force }
    [IO.Compression.ZipFile]::CreateFromDirectory($stageDir, $zipPath, [IO.Compression.CompressionLevel]::Optimal, $false)
} finally {
    if (Test-Path -LiteralPath $stageDir) { Remove-Item -LiteralPath $stageDir -Recurse -Force }
}

$zipSize = (Get-Item -LiteralPath $zipPath).Length
$zipHash = (Get-FileHash -LiteralPath $zipPath -Algorithm SHA256).Hash.ToLowerInvariant()
# Versioned file name: a new build always gets a new URL, so web caches never
# serve an old zip for a new version file.
$zipName = "XenoTerra-Windows-v$version-$($zipHash.Substring(0, 8)).zip"
$versionedZipPath = Join-Path $downloadsDir $zipName
if (Test-Path -LiteralPath $versionedZipPath) { Remove-Item -LiteralPath $versionedZipPath -Force }
Move-Item -LiteralPath $zipPath -Destination $versionedZipPath -Force
Get-ChildItem -LiteralPath $downloadsDir -Filter "XenoTerra-Windows*.zip" | Where-Object { $_.Name -ne $zipName } | Remove-Item -Force
$zipPath = $versionedZipPath
$manifest = [ordered]@{
    version = $version
    url = $siteRoot + $zipName
    size = $zipSize
    sha256 = $zipHash
    released = (Get-Date -Format "yyyy-MM-dd")
    notes = "Windows 64-bit build $version."
}
$manifestPath = Join-Path $downloadsDir "game-version.json"
$manifestJson = ($manifest | ConvertTo-Json) + "`n"
[IO.File]::WriteAllText($manifestPath, $manifestJson, (New-Object Text.UTF8Encoding($false)))

# 2. Setup executable (website download; installs the launcher).
$setupPath = Join-Path $downloadsDir "XenoTerra-Setup.exe"
$cscArgs = @(
    "/nologo",
    "/target:winexe",
    "/optimize+",
    "/out:$setupPath",
    "/win32icon:$icon",
    "/r:System.Windows.Forms.dll",
    "/r:System.Drawing.dll",
    "/resource:$hta,XenoTerraLauncher.hta",
    "/resource:$downloadScript,DownloadGame.ps1",
    "/resource:$icon,xenoterra.ico",
    $installerSource
)
& $CscPath @cscArgs
if ($LASTEXITCODE -ne 0) { throw "The setup executable could not be compiled." }
if (-not (Test-Path -LiteralPath $setupPath)) { throw "The setup executable was not created." }

$setupSize = (Get-Item -LiteralPath $setupPath).Length
Write-Host ""
Write-Host "XenoTerra downloads built:"
Write-Host ("  Game version   : {0}" -f $version)
Write-Host ("  Launcher       : {0}" -f $launcherVersion)
Write-Host ("  Game package   : {0} ({1:N0} bytes)" -f $zipPath, $zipSize)
Write-Host ("  Version file   : {0}" -f $manifestPath)
Write-Host ("  Setup file     : {0} ({1:N0} bytes)" -f $setupPath, $setupSize)
