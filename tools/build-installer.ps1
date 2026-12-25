# Builds launchme-<version>-win64-setup.exe (installer/launchme.iss) into build\installer.
# -SkipBuild packs the existing build\vs instead of running tools\build.ps1 first.
# -Sign signs Setup and its uninstaller: $env:LAUNCHME_SIGN_COMMAND is the command ($f is the file),
# else signtool on PATH with the best certificate in the store and an RFC 3161 timestamp.
param([switch]$SkipBuild, [switch]$Sign)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$runtime = Join-Path $root 'build\vs'
$output = Join-Path $root 'build\installer'

if (!$SkipBuild) {
    & (Join-Path $PSScriptRoot 'build.ps1')
    if ($LASTEXITCODE -and $LASTEXITCODE -ne 0) { throw "build.ps1 failed ($LASTEXITCODE)" }
}
if (!(Test-Path -LiteralPath (Join-Path $runtime 'launchme.exe'))) { throw "No build to pack: $runtime\launchme.exe" }

# The version comes from project() in CMakeLists.txt, as the EXE's VERSIONINFO does.
$match = Select-String -LiteralPath (Join-Path $root 'CMakeLists.txt') -Pattern 'project\(launchme VERSION (\d+\.\d+\.\d+)'
if (!$match) { throw 'No version in CMakeLists.txt project()' }
$version = $match.Matches[0].Groups[1].Value
$numbers = $version
$suffix = Select-String -LiteralPath (Join-Path $root 'CMakeLists.txt') -Pattern '^set\(LAUNCHME_PRERELEASE "([a-z0-9.]+)"\)'
if ($suffix) { $version += '-' + $suffix.Matches[0].Groups[1].Value } # A pre-release: 1.3.0-beta.

$candidates = @($env:ISCC)
foreach ($folder in @($env:ProgramFiles, ${env:ProgramFiles(x86)}, (Join-Path $env:LOCALAPPDATA 'Programs'))) {
    if ($folder) { $candidates += @((Join-Path $folder 'Inno Setup 7\ISCC.exe'), (Join-Path $folder 'Inno Setup 6\ISCC.exe')) }
}
$iscc = $candidates | Where-Object { $_ -and (Test-Path -LiteralPath $_) } | Select-Object -First 1
if (!$iscc) { $iscc = (Get-Command ISCC.exe -ErrorAction SilentlyContinue).Source }
if (!$iscc) { throw 'Inno Setup 6.6+ not found (winget install JRSoftware.InnoSetup, or set $env:ISCC)' }

# The window Setup shows (installer/ui), of Setup's own architecture: 32-bit up to Inno Setup 6.
$major = (Get-Item -LiteralPath $iscc).VersionInfo.FileMajorPart
if (!$major) { $major = if ($iscc -match 'Inno Setup 7') { 7 } else { 6 } }
$arch = if ($major -ge 7) { 'x64' } else { 'Win32' }
$ui = Join-Path $root "build\temp\setup-ui-$arch"
cmake -S (Join-Path $root 'installer\ui') -B $ui -A $arch
if ($LASTEXITCODE -ne 0) { throw "The installer's window: cmake failed ($LASTEXITCODE)" }
cmake --build $ui --config Release
if ($LASTEXITCODE -ne 0) { throw "The installer's window: the build failed ($LASTEXITCODE)" }
$window = Join-Path $ui 'Release\launchme-setup-ui.dll'

$arguments = @("/DAppVersion=$version", "/DAppNumbers=$numbers", "/DSourceDir=$runtime", "/DOutputDir=$output", "/DUiDll=$window")
if ($Sign) {
    $command = if ($env:LAUNCHME_SIGN_COMMAND) { $env:LAUNCHME_SIGN_COMMAND } else { 'signtool.exe sign /fd sha256 /tr http://timestamp.digicert.com /td sha256 /a $f' }
    $arguments += @('/DSign', "/Slaunchme=$command")
}
& $iscc @arguments (Join-Path $root 'installer\launchme.iss')
if ($LASTEXITCODE -ne 0) { throw "ISCC failed ($LASTEXITCODE)" }

$setup = Join-Path $output "launchme-$version-win64-setup.exe"
"Ready: $setup"
"SHA-256: $((Get-FileHash -Algorithm SHA256 -LiteralPath $setup).Hash.ToLowerInvariant())"
