param([Parameter(Mandatory=$true)][string]$Candidate)
$ErrorActionPreference = 'Stop'
if ($env:GITHUB_ACTIONS -ne 'true' -or $env:RUNNER_ENVIRONMENT -ne 'github-hosted') { throw 'This test requires an isolated GitHub-hosted runner.' }
$Candidate = (Resolve-Path $Candidate).Path
if ((Get-Item $Candidate).VersionInfo.ProductVersion -ne '2.7.0') { throw 'Unexpected candidate version' }
$root = Join-Path $env:RUNNER_TEMP ('kapoy-upgrade-' + [guid]::NewGuid())
New-Item -ItemType Directory -Path $root | Out-Null
$target = Join-Path $root 'KapoySticky.exe'
gh release download v2.6.0 --repo ny0r/Kapoy-Sticky --pattern KapoySticky.exe --dir $root
if ($LASTEXITCODE -ne 0) { throw 'Previous official executable unavailable' }
$release = gh api repos/ny0r/Kapoy-Sticky/releases/tags/v2.6.0 | ConvertFrom-Json
if ($LASTEXITCODE -ne 0) { throw 'Previous release metadata unavailable' }
$asset = $release.assets | Where-Object name -eq 'KapoySticky.exe'
$oldHash = (Get-FileHash $target -Algorithm SHA256).Hash.ToLowerInvariant()
if ($asset.digest -ne ('sha256:' + $oldHash) -or (Get-Item $target).VersionInfo.ProductVersion -ne '2.6.0') { throw 'Previous official executable verification failed' }
$digest = (Get-FileHash $Candidate -Algorithm SHA256).Hash.ToLowerInvariant()
if (Get-Process KapoySticky -ErrorAction SilentlyContinue) { throw 'Another Kapoy process is running' }
$data = Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) 'KapoySticky'
$saved = $data + '.qa-' + [guid]::NewGuid()
$reg = 'HKCU:\Software\KapoySticky'
$previous = Get-ItemProperty -Path $reg -Name StartInTray -ErrorAction SilentlyContinue
$parent = $null
$updater = $null
$fixtureCreated = $false
$passed = $false
Add-Type @'
using System;
using System.Text;
using System.Runtime.InteropServices;
public static class KapoyUpgradeWindows {
    private delegate bool Callback(IntPtr window, IntPtr unused);
    [DllImport("user32.dll")] private static extern bool EnumWindows(Callback callback, IntPtr unused);
    [DllImport("user32.dll")] private static extern bool IsWindowVisible(IntPtr window);
    [DllImport("user32.dll")] private static extern uint GetWindowThreadProcessId(IntPtr window, out uint process);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] private static extern int GetClassName(IntPtr window, StringBuilder name, int capacity);
    public static bool VisibleClass(uint pid, string expected) {
        bool found = false;
        EnumWindows(delegate(IntPtr w, IntPtr ignored) {
            uint p; GetWindowThreadProcessId(w, out p);
            if (p != pid || !IsWindowVisible(w)) return true;
            var cls = new StringBuilder(256);
            GetClassName(w, cls, cls.Capacity);
            if (cls.ToString() != expected) return true;
            found = true; return false;
        }, IntPtr.Zero);
        return found;
    }
}
'@
try {
    if (Test-Path $data) { Move-Item -LiteralPath $data -Destination $saved }
    New-Item -ItemType Directory -Path (Join-Path $data 'updates') -Force | Out-Null
    $fixtureCreated = $true
    $notes = Join-Path $data 'notes.json'
    $fixture = @(@{ Id = [guid]::NewGuid().ToString(); Title = 'Upgrade fixture'; Text = 'Preserve exact note content'; Color = '#F9E4AC'; X = 100; Y = 100; Width = 330; Height = 310; Hidden = $true; Pinned = $false; Archived = $false; Trashed = $false; Tasks = @(); UnknownLegacyField = 42 })
    ConvertTo-Json -InputObject $fixture -Depth 8 -Compress | Set-Content -LiteralPath $notes -Encoding utf8NoBOM
    $notesHash = (Get-FileHash $notes -Algorithm SHA256).Hash
    New-Item -Path $reg -Force | Out-Null
    New-ItemProperty -Path $reg -Name StartInTray -PropertyType DWord -Value 1 -Force | Out-Null
    $stage = Join-Path $data ('updates\KapoySticky-' + [guid]::NewGuid() + '.exe')
    $helper = Join-Path $data ('updates\helper-' + [guid]::NewGuid() + '.exe')
    Copy-Item -LiteralPath $Candidate -Destination $stage
    Copy-Item -LiteralPath $target -Destination $helper
    $parent = Start-Process -FilePath $target -PassThru
    Start-Sleep -Seconds 3
    if ($parent.HasExited) { throw 'Previous application failed startup' }
    $args = '--apply-update ' + $parent.Id + ' "' + $target + '" "' + $stage + '" ' + $digest + ' ' + $oldHash
    $updater = Start-Process -FilePath $helper -ArgumentList $args -PassThru
    # Isolated test of the actual shipped helper after the old process exits.
    Stop-Process -Id $parent.Id -Force
    $parent.WaitForExit()
    if (!$updater.WaitForExit(90000)) { throw 'Previous updater helper timed out' }
    if ($updater.ExitCode -ne 0) { throw "Previous helper failed: $($updater.ExitCode)" }
    if ((Get-FileHash $target -Algorithm SHA256).Hash.ToLowerInvariant() -ne $digest) { throw 'Candidate executable digest mismatch' }
    if ((Get-Item $target).VersionInfo.ProductVersion -ne '2.7.0') { throw 'Replacement version mismatch' }
    $deadline = [DateTime]::UtcNow.AddSeconds(40)
    do {
        $new = Get-Process KapoySticky -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $target } | Select-Object -First 1
        if (!$new) { throw 'Replacement process not running' }
        $dashboard = [KapoyUpgradeWindows]::VisibleClass($new.Id, 'KapoySticky.List')
        $notification = [KapoyUpgradeWindows]::VisibleClass($new.Id, 'KapoySticky.UpdateDialog')
        if ($dashboard -and $notification -and !(Test-Path (Join-Path $data 'updates\success.flag'))) { $passed = $true; break }
        Start-Sleep -Milliseconds 500
    } while ([DateTime]::UtcNow -lt $deadline)
    if (!$passed) { throw 'Updated application did not visibly reopen dashboard and notification' }
    if ((Get-FileHash $notes -Algorithm SHA256).Hash -ne $notesHash) { throw 'Note fixture changed' }
    @{ previousVersion = '2.6.0'; candidateVersion = '2.7.0'; previousHash = $oldHash; candidateHash = $digest; dashboardVisible = $true; notificationVisible = $true; notesPreserved = $true } | ConvertTo-Json | Set-Content (Join-Path (Split-Path $Candidate) 'candidate-upgrade.json')
    Write-Host 'Verified shipped V2.6.0 helper replaced candidate, reopened dashboard and notification from tray mode, and preserved notes.'
} finally {
    if ($updater -and !$updater.HasExited) { Stop-Process -Id $updater.Id -Force; $updater.WaitForExit() }
    if ($parent -and !$parent.HasExited) { Stop-Process -Id $parent.Id -Force; $parent.WaitForExit() }
    Get-Process KapoySticky -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $target } | ForEach-Object { Stop-Process -Id $_.Id -Force; $_.WaitForExit() }
    if ($fixtureCreated) { Remove-Item -LiteralPath $data -Recurse -Force }
    if (Test-Path $saved) { Move-Item -LiteralPath $saved -Destination $data }
    if ($null -ne $previous -and $null -ne $previous.StartInTray) { New-ItemProperty -Path $reg -Name StartInTray -PropertyType DWord -Value $previous.StartInTray -Force | Out-Null }
    else { Remove-ItemProperty -Path $reg -Name StartInTray -ErrorAction SilentlyContinue }
    Remove-Item -LiteralPath $root -Recurse -Force
}
