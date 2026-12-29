# Run in a Windows desktop session or on a Windows GitHub Actions runner.
param([string]$Bin = (Join-Path $PSScriptRoot '../../artifacts/windows'))
$ErrorActionPreference = 'Stop'
$Bin = (Resolve-Path $Bin).Path
$work = Join-Path ([System.IO.Path]::GetTempPath()) ("OrbitDisk-" + [guid]::NewGuid())
$fixture = Join-Path $work 'Fixture, example'
$child = Join-Path $fixture 'Каталог'
$images = Join-Path $Bin 'screens'
New-Item -ItemType Directory -Path $child | Out-Null
New-Item -ItemType Directory -Force -Path $images | Out-Null
function Invoke-OrbitTest([string]$Name, [string[]]$Parameters, [int[]]$Expected = @(0)) {
    $out = Join-Path $work 'output.txt'
    $err = Join-Path $work 'error.txt'
    $options = @{
        FilePath = (Join-Path $Bin $Name)
        WorkingDirectory = $images
        PassThru = $true
        RedirectStandardOutput = $out
        RedirectStandardError = $err
    }
    if ($Parameters.Count) { $options.ArgumentList = $Parameters }
    $p = Start-Process @options
    if (!$p.WaitForExit(90000)) {
        $p.Kill()
        throw "$Name timed out"
    }
    $p.WaitForExit()
    $output = Get-Content -Raw -Encoding utf8 -Path $out
    Write-Host $output
    if ((Get-Item $err).Length) { Write-Host (Get-Content -Raw -Encoding utf8 -Path $err) }
    if ($Expected -notcontains $p.ExitCode) { throw "$Name exited with $($p.ExitCode)" }
    return $output
}
try {
    $app = 'OrbitDisk-Windows-x64.exe'
    $info = (Get-Item (Join-Path $Bin $app)).VersionInfo
    Write-Host "OrbitDisk $($info.ProductVersion) built for Windows x64"
    if ($info.ProductName -ne 'OrbitDisk') { throw 'Incorrect product metadata' }
    [IO.File]::WriteAllText((Join-Path $fixture 'main.dat'), 'OrbitDisk')
    [IO.File]::WriteAllText((Join-Path $child 'ёж.txt'), 'abc')
    [IO.File]::WriteAllText((Join-Path $fixture 'empty'), '')
    New-Item -ItemType HardLink -Path (Join-Path $child 'hard-link') -Target (Join-Path $fixture 'main.dat') | Out-Null
    $link = Join-Path $fixture 'loop'
    New-Item -ItemType Junction -Path $link -Target $fixture | Out-Null
    $result = Invoke-OrbitTest $app @('--self-test', ('"' + $fixture + '"'))
    if ($result -notmatch 'files=4 folders=1 logical=12 repeated=1 skipped=1 errors=0 ') {
        throw 'Unexpected totals, junction or hard link handling'
    }
    Invoke-OrbitTest $app @('--self-test', ('"' + $link + '"')) @(2) | Out-Null
    [IO.Directory]::Delete($link)
    $repeat = Join-Path $work 'Parallel'
    foreach ($i in 1..36) {
        $folder = Join-Path $repeat "Folder-$i"
        New-Item -ItemType Directory -Path $folder | Out-Null
        foreach ($j in 1..75) { [IO.File]::WriteAllText((Join-Path $folder "$j.txt"), 'abc') }
    }
    $result = Invoke-OrbitTest $app @('--self-test', ('"' + $repeat + '"'))
    if ($result -notmatch 'files=2700 folders=36 logical=8100 repeated=0 skipped=0 errors=0 bulkPages=[1-9]') {
        throw 'Parallel bulk traversal failed'
    }
    $flat = Join-Path $work 'Flat'
    New-Item -ItemType Directory -Path $flat | Out-Null
    foreach ($j in 1..1600) { [IO.File]::WriteAllText((Join-Path $flat "Example-$j.txt"), 'abc') }
    $result = Invoke-OrbitTest $app @('--self-test', ('"' + $flat + '"'))
    if ($result -notmatch 'files=1600 folders=0 logical=4800 repeated=0 skipped=0 errors=0 bulkPages=[2-9]') {
        throw 'Multiple pages from one directory failed'
    }
    # Non-resident files, a second hard link and a path past the old MAX_PATH.
    $tree = Join-Path $work 'Long paths'
    $deep = $tree
    foreach ($i in 1..16) { $deep = Join-Path $deep "Пример длинного пути $i" }
    [IO.Directory]::CreateDirectory($deep) | Out-Null
    $original = Join-Path $tree 'document.bin'
    [IO.File]::WriteAllBytes($original, [byte[]]::new(1048577))
    [IO.File]::WriteAllBytes((Join-Path $deep 'фотография.bin'), [byte[]]::new(65537))
    foreach ($i in 1..2) {
        New-Item -ItemType HardLink -Path (Join-Path $tree "Copy $i") -Target $original | Out-Null
    }
    $result = Invoke-OrbitTest $app @('--self-test', ('"' + $tree + '"'))
    if ($result -notmatch 'files=4 folders=16 logical=1114114 repeated=2 skipped=0 errors=0 ') {
        throw 'Long paths or non-resident hard links failed'
    }
    $ui = Invoke-OrbitTest 'OrbitDisk-tests.exe' @('--self-test', ('"' + $fixture + '"'))
    if ($env:GITHUB_ACTIONS -and $ui -match 'PASS Explorer folder') {
        $shell = New-Object -ComObject Shell.Application
        $selection = $false
        $opened = $false
        $count = 0
        foreach ($attempt in 1..28) {
            foreach ($window in $shell.Windows()) {
                if ($window.Document.Folder.Self.Path -eq $child) {
                    $opened = $true
                    $chosen = $window.Document.SelectedItems()
                    $count = [Math]::Max($count, [int]$chosen.Count)
                    for ($i = 0; $i -lt $chosen.Count; $i++) {
                        if ($chosen.Item($i).Path -eq (Join-Path $child 'ёж.txt')) { $selection = $true }
                    }
                }
            }
            if ($selection) { break }
            Start-Sleep -Milliseconds 250
        }
        Write-Host "Explorer desktop observation: opened=$opened selected=$selection count=$count"
        if (!$opened -or !$selection) { throw 'Explorer did not select the test file' }
    }
    foreach ($file in 'home','map','start','scan','compact','update','help') {
        if ((Get-Item (Join-Path $images "$file.png")).Length -lt 10000) { throw "Missing $file" }
    }
    if ((Get-FileHash (Join-Path $images 'scan.png')).Hash -eq (Get-FileHash (Join-Path $images 'start.png')).Hash) {
        throw 'Scan did not animate'
    }
    $process = Start-Process -FilePath (Join-Path $Bin $app) -PassThru
    try {
        $deadline = [DateTime]::UtcNow.AddSeconds(15)
        do {
            Start-Sleep -Milliseconds 250
            $process.Refresh()
            if ($process.HasExited) { throw 'Early exit' }
        } while (!$process.MainWindowHandle -and [DateTime]::UtcNow -lt $deadline)
        if (!$process.MainWindowHandle -or $process.MainWindowTitle -ne 'OrbitDisk') { throw 'Window not visible' }
        Start-Sleep -Seconds 2
        if (!$process.Responding -or !$process.CloseMainWindow() -or !$process.WaitForExit(5000) -or $process.ExitCode) {
            throw 'Window did not close normally'
        }
        Write-Host 'PASS standalone window launch and close'
    } finally {
        if (!$process.HasExited) { $process.Kill() }
    }
} finally {
    # Never traverse the test junction while cleaning the temporary fixture.
    if ([IO.Directory]::Exists((Join-Path $fixture 'loop'))) { [IO.Directory]::Delete((Join-Path $fixture 'loop')) }
    [IO.Directory]::Delete($work, $true)
}
