# Publishes the assistant's downloads on the `companion-assets` release of uxandai/launchme
# (src/net/companion_assets.hpp): the memory pack (ONNX Runtime, the model, its tokenizer) and the
# characters pack (res/companion/*/*/*.webp), both built by the `companion_packs` CMake target,
# Gablota's consoles (build\consoles\consoles.zip, made by tools/consoles/consoles.py; without it the
# published ones stay), and companion-assets.json listing them. A pack whose contents (names and bytes) did not change keeps its
# published file; a changed one is uploaded under a new name (its digest in the name) and every launcher
# offers it as an update ("Zaktualizuj pliki asystentki"). Run after changing res/companion or the model.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\companion-assets.ps1 [-DryRun]
param([switch]$DryRun, [string]$Build = 'build\temp\vs')
$ErrorActionPreference = 'Stop'
$repo = 'uxandai/launchme'
$tag = 'companion-assets'
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root
$cmake = Join-Path ${env:ProgramFiles} 'Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
& $cmake --build $Build --config Release --target companion_packs
if ($LASTEXITCODE -ne 0) { throw 'companion_packs failed' }

Add-Type -AssemblyName System.IO.Compression.FileSystem
function Get-Sha256([string]$file) { (Get-FileHash -Algorithm SHA256 $file).Hash.ToLowerInvariant() }
# What a ZIP holds, whatever its own bytes: each entry's name and SHA-256, sorted.
function Get-Content-Digest([string]$file) {
    $zip = [IO.Compression.ZipFile]::OpenRead((Resolve-Path $file))
    try {
        $sha = [Security.Cryptography.SHA256]::Create()
        $lines = foreach ($entry in ($zip.Entries | Sort-Object FullName)) {
            if ($entry.FullName.EndsWith('/')) { continue }
            $stream = $entry.Open()
            try { $hash = [BitConverter]::ToString($sha.ComputeHash($stream)).Replace('-', '').ToLowerInvariant() } finally { $stream.Dispose() }
            "$($entry.FullName) $hash"
        }
        $bytes = [Text.Encoding]::UTF8.GetBytes(($lines -join "`n"))
        return [BitConverter]::ToString($sha.ComputeHash($bytes)).Replace('-', '').ToLowerInvariant()
    } finally { $zip.Dispose() }
}

$work = Join-Path $env:TEMP 'launchme-companion-assets'
if (Test-Path $work) { Remove-Item $work -Recurse -Force }
New-Item -ItemType Directory $work | Out-Null

# PowerShell 5.1 stops on a native command's stderr under 'Stop': gh's "release not found" is an answer here.
$ErrorActionPreference = 'Continue'
gh release view $tag --repo $repo --json tagName 2>$null | Out-Null
$exists = $LASTEXITCODE -eq 0
$old = @()
if ($exists) {
    gh release download $tag --repo $repo --pattern 'companion-assets.json' --dir $work 2>$null
    if (Test-Path "$work\companion-assets.json") { $old = @((Get-Content "$work\companion-assets.json" -Raw | ConvertFrom-Json).packs) }
}
$ErrorActionPreference = 'Stop'

$packs = @(
    @{ id = 'memory-win-x64'; zip = "$Build\companion-packs\companion-memory-win-x64.zip" },
    @{ id = 'characters';     zip = "$Build\companion-packs\companion-characters.zip" },
    @{ id = 'consoles';       zip = 'build\consoles\consoles.zip' }
)
$entries = @(); $uploads = @()
foreach ($pack in $packs) {
    if ($pack.id -eq 'consoles' -and -not (Test-Path $pack.zip)) { # Not made on this PC: as published.
        $entries += @($old | Where-Object { $_.id -eq 'consoles' })
        continue
    }
    $content = Get-Content-Digest $pack.zip
    $previous = $old | Where-Object { $_.id -eq $pack.id } | Select-Object -First 1
    if ($previous -and $previous.content -eq $content) {
        Write-Host "$($pack.id): unchanged ($($previous.file))"
        $entries += $previous
        continue
    }
    $sha = Get-Sha256 $pack.zip
    $name = "companion-$($pack.id)-$($sha.Substring(0, 12)).zip"
    Copy-Item $pack.zip "$work\$name"
    $size = (Get-Item $pack.zip).Length
    Write-Host ("{0}: new {1} ({2:N1} MB)" -f $pack.id, $name, ($size / 1MB))
    $entries += [pscustomobject]@{ id = $pack.id; file = $name; size = $size; sha256 = $sha; content = $content }
    $uploads += "$work\$name"
}
$manifest = "$work\companion-assets.json"
$json = [pscustomobject]@{ packs = @($entries) } | ConvertTo-Json -Depth 4
[IO.File]::WriteAllText($manifest, $json, (New-Object Text.UTF8Encoding($false)))
Get-Content $manifest

if ($DryRun) { Write-Host 'Dry run: nothing uploaded.'; return }
if (-not $exists) {
    $notes = "The assistant's downloads for launchme (Settings → Assistant → Download required files): her semantic memory (ONNX Runtime, the multilingual MiniLM model, its tokenizer) and her pictures. Not a launchme release."
    gh release create $tag --repo $repo --prerelease --latest=false --title 'Assistant files' --notes $notes
    if ($LASTEXITCODE -ne 0) { throw 'release create failed' }
}
foreach ($file in $uploads) {
    gh release upload $tag $file --repo $repo --clobber
    if ($LASTEXITCODE -ne 0) { throw "upload failed: $file" }
}
# The manifest last: a launcher never sees a pack before its file is there.
gh release upload $tag $manifest --repo $repo --clobber
if ($LASTEXITCODE -ne 0) { throw 'manifest upload failed' }
# Files no manifest names any more.
$keep = @($entries | ForEach-Object { $_.file }) + 'companion-assets.json'
$assets = gh release view $tag --repo $repo --json assets --jq '.assets[].name'
foreach ($asset in $assets) {
    if ($keep -notcontains $asset) { gh release delete-asset $tag $asset --repo $repo --yes; Write-Host "removed $asset" }
}
Write-Host "Published: https://github.com/$repo/releases/tag/$tag"
