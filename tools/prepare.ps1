# Makes the folder to copy to the memory card, from your own Android copy of the game.
#
# Put the APK in the "apk" folder, open PowerShell in the folder that contains it, and run:
#   powershell -ExecutionPolicy Bypass -File .\tools\prepare.ps1
# The result goes to "for-the-vita".
# With your own paths:
#   powershell -ExecutionPolicy Bypass -File prepare.ps1 -Apk "C:\path\to\game.apk" -Out "C:\ib1-vita"
#
# The APK is only read. Nothing is downloaded. An interrupted run goes on where it stopped.
param([string]$Apk, [string]$Out, [int]$Threads = [Math]::Max(1, [Environment]::ProcessorCount - 1))
# Started with a click, the window would close before anyone can read it: wait for a key press.
function Wait-Reader {
    $up = try { (Get-Process -Id (Get-CimInstance Win32_Process -Filter "ProcessId=$PID").ParentProcessId -ErrorAction Stop).ProcessName } catch { '' }
    if ($up -notmatch '^(powershell|powershell_ise|pwsh|cmd|bash)$') { try { [void](Read-Host "`nPress Enter to close / Appuyez sur Entree pour fermer") } catch { } }
}
trap { Write-Host ''; Write-Host "STOPPED: $($_.Exception.Message)" -ForegroundColor Red; Wait-Reader; exit 1 }
$ErrorActionPreference = 'Stop'
$known = 'D0B2334720319C8F90F0A4B8F5A600853B01E78C9FE5C3E6603FD705AB38F5D7'
$root = Split-Path -Parent $PSScriptRoot; $click = -not $Out
if (-not $Apk) {
    # several files in the folder: the one with the right size first
    $Apk = Get-ChildItem -LiteralPath "$root\apk" -Filter *.apk -File -ErrorAction SilentlyContinue | Sort-Object { $_.Length -ne 1160273125 } | Select-Object -First 1 -ExpandProperty FullName
    if (-not $Apk) { throw "there is no APK in the folder  $root\apk`n  Put your InfinityBlade APK in it, then start again.`n  (FR) Mettez votre APK dans ce dossier, puis recommencez." }
}
if (-not $Out) { $Out = "$root\for-the-vita" }
$Apk = (Resolve-Path -LiteralPath $Apk).ProviderPath
$Out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Out)
$work = Join-Path $Out 'work'; $card = Join-Path $Out 'ib1'; $files = Join-Path $card 'files\UnrealEngine3'
[void][IO.Directory]::CreateDirectory($work); [void][IO.Directory]::CreateDirectory($files)
[Diagnostics.Process]::GetCurrentProcess().PriorityClass = 'BelowNormal'
$clock = [Diagnostics.Stopwatch]::StartNew()

"1/4  Checking the APK...  $Apk"
$hash = (Get-FileHash -LiteralPath $Apk -Algorithm SHA256).Hash
if ($hash -ne $known) { throw "This is not the version this port was made for.`n  expected SHA-256 $known`n  yours            $hash" }
if ((New-Object IO.DriveInfo ([IO.Path]::GetPathRoot($Out))).AvailableFreeSpace -lt 5GB) { throw 'Not enough free space: 5 GB are needed.' }

'2/4  Converting the textures (the Vita cannot read the ones of the phone version). This is the long part...'
if (-not ('Conv' -as [type])) {
    # one source text: every "using" line first
    $using = @(); $code = @()
    foreach ($f in Get-ChildItem -LiteralPath "$PSScriptRoot\textures" -Filter *.cs) { foreach ($l in [IO.File]::ReadAllLines($f.FullName)) { if ($l -match '^using ') { $using += $l -split '(?<=;)' | ForEach-Object Trim | Where-Object { $_ } } else { $code += $l } } }
    Add-Type -TypeDefinition ((($using | Select-Object -Unique) + $code) -join "`n") -ReferencedAssemblies 'System.Core', 'System.IO.Compression', 'System.IO.Compression.FileSystem'
}
$run = [PowerShell]::Create().AddScript({ param($a, $o, $c, $n) [Conv]::Run($a, $o, $c, $null, $n) }).AddArgument($Apk).AddArgument("$work\converted").AddArgument("$work\cache").AddArgument($Threads)
$h = $run.BeginInvoke()
while (-not $h.AsyncWaitHandle.WaitOne(15000)) { '     {0,5:n0} s   {1} of {2} packages' -f $clock.Elapsed.TotalSeconds, [Conv]::Done, [Conv]::Count }
[void]$run.EndInvoke($h)
if ([Conv]::Errors.Count) { [Conv]::Errors | Select-Object -First 10; throw 'Some textures could not be converted.' }

'3/4  Writing the game files...'
Add-Type -AssemblyName System.IO.Compression.FileSystem
$z = [IO.Compression.ZipFile]::OpenRead($Apk)
try {
    foreach ($e in $z.Entries) {
        if (-not $e.Length) { continue }
        if ($e.FullName -eq 'lib/armeabi-v7a/libIB1.so') { $to = "$card\libIB1.so" }
        elseif ($e.FullName -match '^assets/(Engine|SwordGame|music)/') { $to = Join-Path $files $e.FullName.Substring(7).Replace('/', '\') }
        else { continue }
        [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($to))
        # B_Wp_* keep their own textures: the game cuts pieces out of them to dress the hero.
        $c = "$work\converted\SwordGame\CookedAndroid\$($e.Name)"
        if ($e.FullName -match '/CookedAndroid/[^/]+\.xxx$' -and $e.Name -notlike 'B_Wp_*') {
            if ((Get-Item -LiteralPath $c).Length -ne $e.Length) { throw "$($e.Name): the size changed" }
            [IO.File]::Copy($c, $to, $true)
        } else { [IO.Compression.ZipFileExtensions]::ExtractToFile($e, $to, $true) }
    }
} finally { $z.Dispose() }
foreach ($n in 'textures.bin', 'textures.tbl') { [IO.File]::Copy("$work\converted\$n", "$files\$n", $true) }

'4/4  Fitting the options menu to the Vita...'
# script-changes.txt: place, bytes before, bytes after. Every byte is checked first.
$s = "$files\SwordGame\CookedAndroid\SwordGame.xxx"; $b = [IO.File]::ReadAllBytes($s); $n = 0
foreach ($l in [IO.File]::ReadAllLines("$PSScriptRoot\script-changes.txt")) {
    if ($l -match '^\s*(#|$)') { continue }
    $at, $old, $new = $l -split '\s+'; $at = [int]$at
    for ($i = 0; $i -lt $old.Length / 2; $i++) {
        if ($b[$at + $i] -ne [Convert]::ToByte($old.Substring(2 * $i, 2), 16)) { throw "SwordGame.xxx: unexpected byte at $($at + $i)" }
        $b[$at + $i] = [Convert]::ToByte($new.Substring(2 * $i, 2), 16); $n++
    }
}
[IO.File]::WriteAllBytes($s, $b)

$m = Get-ChildItem -LiteralPath $card -Recurse -File | Measure-Object Length -Sum
''
"Done in {0:n0} minutes: {1} files, {2:n0} MB." -f $clock.Elapsed.TotalMinutes, $m.Count, ($m.Sum / 1MB)
if ($click) { [IO.Directory]::Delete($work, $true); Start-Process explorer.exe "`"$Out`"" }
else { "Afterwards the folder  $work  can be deleted." }
"Copy the folder  $card  to  ux0:data/  on the Vita (you get ux0:data/ib1/libIB1.so)."
"(FR) Termine. Copiez le dossier  $card  dans  ux0:data/  sur la Vita."
Wait-Reader
