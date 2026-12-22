<# : Eternal Ring PC port: gets what it needs, builds the game and starts it. Double-click it, or drop a disc image on it.
@echo off
setlocal
title Eternal Ring PC port
set "ER_BAT=%~f0"
set "ER_ARG=%~1"
powershell -NoProfile -ExecutionPolicy Bypass -Command "& ([ScriptBlock]::Create([IO.File]::ReadAllText($env:ER_BAT)))"
set "ER_RESULT=%errorlevel%"
if not "%ER_RESULT%"=="0" pause
exit /b %ER_RESULT%
: The rest is PowerShell. #>

# This one file is enough on a PC with nothing installed (Windows 10 or 11, 64-bit). It installs nothing: all it downloads
# and makes is in %LOCALAPPDATA%\eternal-ring-build, and deleting that folder takes it away again. Saves and settings are
# elsewhere, in %APPDATA%\eternal-ring.
#
# In a git clone of the port it builds that clone as it is. Anywhere else it keeps a copy of the newest main and brings it
# up to date at every start. "build-and-play.bat --build-only" does not start the game.

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$repository = 'https://github.com/verdite-project/eternal-ring-pc-port.git'
$base = Join-Path $env:LOCALAPPDATA 'eternal-ring-build'
$tools = Join-Path $base 'tools'
$log = Join-Path $base 'build.log'

# The tools, each from its makers' own releases, pinned by its SHA-256: the versions of .github/actions/windows-tools and of
# Holyland's packaging/toolchain.lock. Folder: where it is unpacked; Inside: where in it the wanted folder is.
$downloads = @(
    @{ Name = 'Compiler (llvm-mingw)'; Folder = 'llvm-mingw-20260616'; Inside = 'llvm-mingw-20260616-ucrt-x86_64'
       Url = 'https://github.com/mstorsjo/llvm-mingw/releases/download/20260616/llvm-mingw-20260616-ucrt-x86_64.zip'
       Sha256 = 'b9b68a4d276e16fa25802aaba458e4638f64b3884c290aaccdc2d87083b6ca35' }
    @{ Name = 'CMake'; Folder = 'cmake-3.31.6'; Inside = 'cmake-3.31.6-windows-x86_64'
       Url = 'https://github.com/Kitware/CMake/releases/download/v3.31.6/cmake-3.31.6-windows-x86_64.zip'
       Sha256 = 'd163cd3ab4959b0a53fa8988f2ddbd2e6c501658201e6a154386bad9dbe4f836' }
    @{ Name = 'Ninja'; Folder = 'ninja-1.12.1'; Inside = ''
       Url = 'https://github.com/ninja-build/ninja/releases/download/v1.12.1/ninja-win.zip'
       Sha256 = 'f550fec705b6d6ff58f2db3c374c2277a37691678d6aba463adcbb129108467a' }
    @{ Name = 'SDL3'; Folder = 'sdl3-3.4.20'; Inside = 'SDL3-3.4.20'
       Url = 'https://github.com/libsdl-org/SDL/releases/download/release-3.4.20/SDL3-devel-3.4.20-mingw.zip'
       Sha256 = '5d321d3d2d499cfabad3023921e4b56bbec03558060f4e195ce626d200126442' }
    @{ Name = 'Shader compiler (glslang)'; Folder = 'glslang-16.7.0'; Inside = ''
       Url = 'https://github.com/KhronosGroup/glslang/releases/download/16.7.0/glslang-16.7.0-windows-x86_64-release.zip'
       Sha256 = '33ac52645145fe2f31f4d7bd451d9b5b8843a38d43efb8945aab49cc9fe28ae1' }
    @{ Name = 'Git'; Folder = 'mingit-2.56.1.2'; Inside = ''
       Url = 'https://github.com/git-for-windows/git/releases/download/v2.56.1.windows.2/MinGit-2.56.1.2-64-bit.zip'
       Sha256 = 'e9a9cad9be796c049d2bf709aadb728d85615011675b8e0c67548bda66f30d28' }
)

function Get-ToolFolder($name) {
    $tool = $downloads | Where-Object { $_.Folder -like "$name-*" }
    $folder = Join-Path $tools $tool.Folder
    if ($tool.Inside) { $folder = Join-Path $folder $tool.Inside }
    return $folder
}

# Runs a program with all it says in the log; with -Show its last line is on the screen too. Gives its exit code.
function Invoke-Logged([string]$Program, [string[]]$Arguments, [switch]$Show) {
    Add-Content -LiteralPath $log -Encoding UTF8 -Value "`r`n> $Program $($Arguments -join ' ')"
    $writer = New-Object IO.StreamWriter($log, $true)
    $ErrorActionPreference = 'Continue' # (what a program says on its error stream is no error of ours)
    try {
        & $Program @Arguments 2>&1 | ForEach-Object {
            $line = "$_"
            $writer.WriteLine($line)
            if ($Show -and $line -match '^\[(\d+)/(\d+)\]') {
                Write-Host -NoNewline ("`r  {0} of {1} parts   " -f $Matches[1], $Matches[2])
            }
        }
        $code = $LASTEXITCODE
    } finally {
        $writer.Dispose()
    }
    if ($Show) { Write-Host '' }
    return $code
}

function Get-Tool($tool) {
    $folder = Join-Path $tools $tool.Folder
    if (Test-Path -LiteralPath $folder) { return }
    Write-Host "  $($tool.Name)"
    $zip = "$folder.zip"
    $unpacked = "$folder.new"
    & "$env:SystemRoot\System32\curl.exe" -fL --retry 3 --progress-bar -o $zip $tool.Url
    if ($LASTEXITCODE -ne 0) { throw "$($tool.Name) could not be downloaded. Is this PC online? Start this file again to go on." }
    if ((Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash -ne $tool.Sha256) {
        Remove-Item -LiteralPath $zip
        throw "$($tool.Name) arrived damaged and was thrown away. Start this file again to go on."
    }
    if (Test-Path -LiteralPath $unpacked) { Remove-Item -LiteralPath $unpacked -Recurse -Force }
    New-Item -ItemType Directory -Path $unpacked | Out-Null
    & "$env:SystemRoot\System32\tar.exe" -xf $zip -C $unpacked
    if ($LASTEXITCODE -ne 0) { throw "$($tool.Name) could not be unpacked. Is the disk full?" }
    Move-Item -LiteralPath $unpacked -Destination $folder # (whole or not there at all)
    Remove-Item -LiteralPath $zip
}

function Update-Source($source) {
    if (-not (Test-Path -LiteralPath (Join-Path $source '.git'))) {
        Write-Host 'Getting the port''s source...'
        New-Item -ItemType Directory -Force -Path $source | Out-Null
        if ((Invoke-Logged $git @('-C', $source, 'init', '-q')) -ne 0 -or
            (Invoke-Logged $git @('-C', $source, 'remote', 'add', 'origin', $repository)) -ne 0) {
            throw 'The source''s folder could not be made.'
        }
    } else {
        Write-Host 'Looking for a newer version...'
    }
    $have = Test-Path -LiteralPath (Join-Path $source 'CMakeLists.txt')
    if ((Invoke-Logged $git @('-C', $source, 'fetch', '-q', '--depth', '1', 'origin', 'main')) -ne 0) {
        if (-not $have) { throw 'The source could not be downloaded. Is this PC online?' }
        Write-Host '  GitHub does not answer: going on with the version that is here.'
        return
    }
    if ((Invoke-Logged $git @('-C', $source, 'checkout', '-q', '--detach', 'FETCH_HEAD')) -ne 0) {
        throw 'The newer version could not be put in place: files in the source''s folder were changed.'
    }
}

function Start-All {
    if (-not [Environment]::Is64BitOperatingSystem -or [Environment]::OSVersion.Version.Build -lt 17134) {
        throw 'This needs a 64-bit Windows 10 (version 1803) or newer.'
    }
    $disc = ''
    $buildOnly = $env:ER_ARG -eq '--build-only'
    if ($env:ER_ARG -and -not $buildOnly) {
        if (-not (Test-Path -LiteralPath $env:ER_ARG -PathType Leaf)) { throw "There is no file $($env:ER_ARG)" }
        $disc = (Resolve-Path -LiteralPath $env:ER_ARG).ProviderPath
    }

    New-Item -ItemType Directory -Force -Path $tools | Out-Null
    Set-Content -LiteralPath $log -Encoding UTF8 -Value "Eternal Ring PC port, build-and-play.bat, $(Get-Date -Format s), Windows $([Environment]::OSVersion.Version)"

    $missing = @($downloads | Where-Object { -not (Test-Path -LiteralPath (Join-Path $tools $_.Folder)) })
    if ($missing.Count -gt 0) {
        $free = (New-Object IO.DriveInfo ([IO.Path]::GetPathRoot($base))).AvailableFreeSpace / 1GB
        if ($free -lt 4) { throw ('This needs 4 GB of free space on drive {0}, and there are {1:N1}.' -f [IO.Path]::GetPathRoot($base), $free) }
        Write-Host 'The first time this downloads what the build needs. Later starts are quick.'
        Write-Host "Everything goes in $base"
        Write-Host ''
        foreach ($tool in $missing) { Get-Tool $tool }
        Write-Host ''
    }

    # nothing of another compiler or git on this PC is to be used
    foreach ($name in 'CC', 'CXX', 'CFLAGS', 'CXXFLAGS', 'LDFLAGS', 'CPATH', 'LIBRARY_PATH', 'GIT_DIR', 'GIT_WORK_TREE') {
        Remove-Item -LiteralPath "Env:$name" -ErrorAction SilentlyContinue
    }
    $compiler = Join-Path (Get-ToolFolder 'llvm-mingw') 'bin'
    $ninja = Join-Path (Get-ToolFolder 'ninja') 'ninja.exe'
    $sdl3 = Join-Path (Get-ToolFolder 'sdl3') 'x86_64-w64-mingw32\lib\cmake\SDL3'
    $glslang = Join-Path (Get-ToolFolder 'glslang') 'bin\glslang.exe'
    $cmake = Join-Path (Get-ToolFolder 'cmake') 'bin\cmake.exe'
    $git = Join-Path (Get-ToolFolder 'mingit') 'cmd\git.exe'
    $env:PATH = "$compiler;$(Split-Path -Parent $git);$env:SystemRoot\System32;$env:SystemRoot"
    $env:GIT_TERMINAL_PROMPT = '0'
    $env:GIT_CONFIG_COUNT = '2'
    $env:GIT_CONFIG_KEY_0 = 'core.longpaths'; $env:GIT_CONFIG_VALUE_0 = 'true'
    $env:GIT_CONFIG_KEY_1 = 'core.autocrlf'; $env:GIT_CONFIG_VALUE_1 = 'false'

    $here = Split-Path -Parent $env:ER_BAT
    if ((Test-Path -LiteralPath (Join-Path $here '.git')) -and (Test-Path -LiteralPath (Join-Path $here 'port'))) {
        $source = $here
        Write-Host "Building the clone in $source as it is (git pull brings it up to date)."
    } else {
        $source = Join-Path $base 'source'
        Update-Source $source
    }
    if ((Invoke-Logged $git @('-C', $source, 'submodule', 'update', '-q', '--init', '--depth', '1', 'decomp')) -ne 0 -and
        -not (Test-Path -LiteralPath (Join-Path $source 'decomp\src\game'))) {
        throw 'The game''s decompiled source could not be downloaded. Is this PC online?'
    }

    $build = Join-Path $source 'out\play'
    $game = Join-Path $build 'eternal-ring.exe'
    if (Get-Process -Name 'eternal-ring' -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $game }) {
        throw 'The game is running. Close it first, then start this file again.'
    }
    Write-Host 'Building the game (some minutes the first time)...'
    $code = Invoke-Logged $cmake @('-S', $source, '-B', $build, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=RelWithDebInfo',
        '-DCMAKE_C_COMPILER=clang', '-DCMAKE_CXX_COMPILER=clang++', "-DCMAKE_MAKE_PROGRAM=$($ninja.Replace('\', '/'))",
        "-DSDL3_DIR=$($sdl3.Replace('\', '/'))", '-DCMAKE_REQUIRE_FIND_PACKAGE_SDL3=ON', "-DER_GLSLANG=$($glslang.Replace('\', '/'))",
        "-DGIT_EXECUTABLE=$($git.Replace('\', '/'))", '-DER_RENDER_TESTS=OFF')
    # one compiler for each GB of memory, and one processor left for whatever else is done meanwhile
    $memory = [int][Math]::Floor((Get-CimInstance Win32_ComputerSystem).TotalPhysicalMemory / 1GB)
    $jobs = [Math]::Max(1, [Math]::Min([Environment]::ProcessorCount - 1, $memory))
    if ($code -eq 0) { $code = Invoke-Logged $cmake @('--build', $build, '--target', 'eternal-ring', '-j', "$jobs") -Show }
    if ($code -ne 0 -or -not (Test-Path -LiteralPath $game)) { throw 'The build failed.' }

    if ($buildOnly) {
        Write-Host "Done: $game"
        return
    }
    Write-Host ''
    Write-Host 'Starting the game. The first time it asks for your disc image (US release, SLUS-20015).'
    Write-Host 'F1 opens the settings, with a page for reporting a problem.'
    $arguments = @()
    if ($disc) { $arguments = @('--disc', $disc) }
    Set-Location -LiteralPath $build
    & $game @arguments # (in this window: it shows the game's log)
    if ($LASTEXITCODE -ne 0) {
        Write-Host ''
        Write-Host "The game stopped with an error ($LASTEXITCODE). Its log: $(Join-Path $env:APPDATA 'eternal-ring\game.log')" -ForegroundColor Yellow
        exit 1
    }
}

try {
    Start-All
} catch {
    Write-Host ''
    Write-Host $_.Exception.Message -ForegroundColor Yellow
    if (Test-Path -LiteralPath $log) {
        Add-Content -LiteralPath $log -Encoding UTF8 -Value "`r`n$($_.Exception.Message)`r`n$($_.ScriptStackTrace)"
        Write-Host "If you ask for help, please send this file: $log"
    }
    exit 1
}
exit 0
