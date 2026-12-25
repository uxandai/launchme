# Builds the installer around a stand-in for launchme and clicks through it: install, update, for everyone, silent,
# the plain wizard. Installs and uninstalls "Launchme" on this computer: for a build machine, never for a person's own.
param([string]$Shots = 'shots')

$ErrorActionPreference = 'Stop'
if (!$env:CI) { throw 'This installs and removes Launchme: only on a build machine (CI=1).' }
$root = Split-Path -Parent $PSScriptRoot
New-Item -ItemType Directory -Force $Shots | Out-Null
$Shots = (Resolve-Path $Shots).Path
$marker = Join-Path $env:TEMP 'launchme-stand-in.txt'

# The stand-in says it was started; the files beside it give the copying something to do.
$stand = Join-Path $root 'build\vs'
New-Item -ItemType Directory -Force $stand | Out-Null
$source = Join-Path $env:TEMP 'stand-in.cs'
Set-Content $source 'class P { static void Main() { System.IO.File.WriteAllText(System.IO.Path.Combine(System.IO.Path.GetTempPath(), "launchme-stand-in.txt"), "started"); } }'
& "$env:WINDIR\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo "/out:$stand\launchme.exe" $source
if ($LASTEXITCODE) { throw 'No stand-in' }
$random = [Random]::new(7)
foreach ($i in 1..12) { $bytes = [byte[]]::new(8MB); $random.NextBytes($bytes); [IO.File]::WriteAllBytes("$stand\part$i.bin", $bytes) }
& (Join-Path $PSScriptRoot 'build-installer.ps1') -SkipBuild
$setup = (Get-ChildItem (Join-Path $root 'build\installer') -Filter 'launchme-*-win64-setup.exe' | Select-Object -First 1).FullName

Add-Type -AssemblyName System.Drawing, System.Windows.Forms
Add-Type @'
using System; using System.Runtime.InteropServices; using System.Text;
public static class W {
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr FindWindowW(string type, string title);
  [DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr w, uint m, IntPtr a, IntPtr b);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr w);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr GetPropW(IntPtr w, string name);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr w, out R r);
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  public struct R { public int L, T, Right, B; }
}
'@
[W]::SetProcessDPIAware() | Out-Null
$failed = [Collections.Generic.List[string]]::new()
function Check($what, $ok) { Write-Host "$(if ($ok) { 'ok    ' } else { 'FAILED' }) $what"; if (!$ok) { $failed.Add($what) } }
function Shot($name) {
    $all = [Windows.Forms.SystemInformation]::VirtualScreen
    $picture = [Drawing.Bitmap]::new($all.Width, $all.Height)
    $graphics = [Drawing.Graphics]::FromImage($picture)
    try { $graphics.CopyFromScreen($all.X, $all.Y, 0, 0, $picture.Size); $picture.Save((Join-Path $Shots "$name.png")) } catch { Write-Host "No picture ${name}: $_" }
    $graphics.Dispose(); $picture.Dispose()
}
function Wait-For([scriptblock]$ready, $seconds = 20) {
    $until = [DateTime]::Now.AddSeconds($seconds)
    while ([DateTime]::Now -lt $until) { $value = & $ready; if ($value) { return $value }; Start-Sleep -Milliseconds 60 }
    return $null
}
function Window { $w = [W]::FindWindowW('LaunchmeSetupWindow', [NullString]::Value); if ($w -ne [IntPtr]::Zero -and [W]::IsWindowVisible($w)) { $w } }
function Press($keys) { foreach ($key in $keys) { [W]::PostMessageW((Window), 0x100, [IntPtr]$key, [IntPtr]1) | Out-Null; Start-Sleep -Milliseconds 130 } }
# Which page it shows: 1 the first, 2 installing, 3 done.
function Page { $w = Window; if ($w) { [int][W]::GetPropW($w, 'LaunchmeSetupPage') } else { 0 } }
function Finished { $done = Wait-For { (Page) -eq 3 } 60; Start-Sleep -Milliseconds 1300; $done } # And its button came in.
$tab = 9; $enter = 13; $escape = 27; $space = 32
$own = Join-Path $env:LOCALAPPDATA 'Programs\Launchme'; $common = Join-Path $env:ProgramFiles 'Launchme'
$link = Join-Path ([Environment]::GetFolderPath('Desktop')) 'Launchme.lnk'
function Remove-Installed($folder) {
    if (Test-Path "$folder\unins000.exe") { Start-Process "$folder\unins000.exe" '/VERYSILENT /SUPPRESSMSGBOXES' -Wait; Wait-For { !(Test-Path "$folder\launchme.exe") } | Out-Null }
}

# 1. A first installation, by the keys: the options, a desktop shortcut, install, start.
$run = Start-Process $setup '/CURRENTUSER /LANG=pl' -PassThru
Check 'the window opens' (Wait-For { Window })
Start-Sleep -Milliseconds 350; Shot '1-logo'
Start-Sleep -Milliseconds 1800; Shot '2-welcome'
Press $tab, $tab, $enter; Start-Sleep -Milliseconds 500; Shot '3-options'
Press $tab, $tab, $tab, $space; Start-Sleep -Milliseconds 400; Shot '4-desktop-on'  # Close, the folder, the shortcut.
Press $tab, $tab, $enter                                                          # For everyone, install.
foreach ($i in 1..6) { Start-Sleep -Milliseconds 400; Shot "5-installing-$i" }
Check 'the files are there' (Wait-For { Test-Path "$own\part12.bin" } 60)
Check 'it says it is done' (Finished)
Shot '6-done'
Check 'it waits at the end' ((Window) -and !$run.HasExited)
Remove-Item $marker -ErrorAction Ignore
Press $enter
Check 'Setup ends' (Wait-For { $run.HasExited } 30)
Check 'launchme starts' (Wait-For { Test-Path $marker } 15)
Check 'the desktop shortcut' (Test-Path $link)
Check 'installed for this person' ((Test-Path "$own\launchme.exe") -and !(Test-Path $common))
Shot '7-after'

# 2. Over it: an update, closed at first, then done with the shortcut left as it was.
$run = Start-Process $setup '/CURRENTUSER /LANG=en' -PassThru
Wait-For { Window } | Out-Null; Start-Sleep -Milliseconds 2200; Press $tab, $tab, $enter; Start-Sleep -Milliseconds 500; Shot '8-update'
Press $escape
Check 'closed without installing' (Wait-For { $run.HasExited } 15)
$run = Start-Process $setup '/CURRENTUSER /LANG=de' -PassThru
Wait-For { Window } | Out-Null; Start-Sleep -Milliseconds 1500; Press $enter
Check 'the update is done' (Finished)
Shot '9-updated'
Press $escape
Check 'the update ends' (Wait-For { $run.HasExited } 30)

# 3. The launcher's own update: no window at all.
$run = Start-Process $setup '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /CURRENTUSER' -PassThru
$seen = Wait-For { if ($run.HasExited) { 'gone' } elseif (Window) { 'window' } } 60
Check 'silent without a window' ($seen -eq 'gone' -and $run.ExitCode -eq 0)
Remove-Installed $own
Check 'uninstalled' (!(Test-Path "$own\launchme.exe"))

# 4. For everyone: Setup starts again as an administrator and goes straight on.
$run = Start-Process $setup "/CURRENTUSER /LANG=fr /LOG=`"$Shots\everyone.log`"" -PassThru
Wait-For { Window } | Out-Null; Start-Sleep -Milliseconds 1500
Press $tab, $tab, $enter; Start-Sleep -Milliseconds 400; Press $tab, $tab, $tab, $tab, $space; Start-Sleep -Milliseconds 400; Shot '10-everyone'
Press $tab, $enter
Check 'installed for everyone' (Wait-For { Test-Path "$common\part12.bin" } 60)
Check 'done for everyone' (Finished)
Shot '11-everyone-done'
if (Window) { Press $escape }
Check 'its window closes' (Wait-For { !(Window) } 30)
Start-Sleep -Seconds 1
Remove-Installed $common

# 5. The plain wizard stays for those who ask for it.
$run = Start-Process $setup '/CURRENTUSER /LANG=en /CLASSIC=1' -PassThru
Check 'the plain wizard' (Wait-For { $w = [W]::FindWindowW('TWizardForm', [NullString]::Value); $w -ne [IntPtr]::Zero -and [W]::IsWindowVisible($w) } 20)
Start-Sleep -Milliseconds 700; Shot '12-classic'
Get-Process | Where-Object { $_.Path -and $_.ProcessName -like 'launchme-*setup*' } | Stop-Process -Force

if ($failed.Count) { throw "Failed: $($failed -join '; ')" }
'All of it passed'
