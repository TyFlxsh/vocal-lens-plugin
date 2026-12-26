# Builds the plug-in, runs the engine tests and pluginval, and puts VocalLens.vst3 in dist.
#   .\build.ps1                      everything
#   .\build.ps1 -Target Snapshots    one target, no checks after it
#   .\build.ps1 -BuildDir <folder>   a second build beside the first
#   .\build.ps1 -NoWindow            the engine with JUCE's plain editor
param(
    [string] $Target = 'all',
    [string] $BuildDir = 'C:\VocalLensTools\build\main',
    [string] $Tools = 'C:\VocalLensTools',
    [int]    $Jobs = 6,
    [switch] $NoWindow
)
$ErrorActionPreference = 'Stop'
$cmake = (Get-ChildItem "$Tools\cmake\*\bin\cmake.exe")[0].FullName

# The compiler's own set-up file only sets variables; take them over from a cmd that ran it.
cmd /c "`"$Tools\msvc\setup_x64.bat`" && set" | ForEach-Object {
    if ($_ -match '^(PATH|INCLUDE|LIB|VC\w*|Windows\w*|VSCMD\w*)=(.*)$') { Set-Item "env:$($Matches[1])" $Matches[2] }
}
$env:PATH = "$Tools\ninja;$env:PATH"      # JUCE runs a second CMake for its VST3 helper, which looks for Ninja here

& $cmake -S $PSScriptRoot -B $BuildDir -G Ninja -DCMAKE_BUILD_TYPE=Release "-DVL_WITH_WINDOW=$(if ($NoWindow) {'OFF'} else {'ON'})" -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl "-DJUCE_DIR=$($Tools -replace '\\','/')/juce/JUCE"
if ($LASTEXITCODE) { exit $LASTEXITCODE }
$what = if ($Target -eq 'all') { @() } else { @('--target', $Target) }
& $cmake --build $BuildDir -j $Jobs @what
if ($LASTEXITCODE) { exit $LASTEXITCODE }
if ($Target -ne 'all') { exit 0 }

foreach ($name in 'ChainTests', 'EngineTests') {
    $tests = "$BuildDir\${name}_artefacts\Release\$name.exe"
    & "$PSScriptRoot\tests\run_parallel.ps1" -Exe $tests
    if ($LASTEXITCODE) { Write-Host "$name FAILED"; exit 1 }
    & $tests cost                                  # alone: it measures this PC
    if ($LASTEXITCODE) { Write-Host "$name FAILED"; exit 1 }
}

$plugin = "$BuildDir\VocalLens_artefacts\Release\VST3\VocalLens.vst3"
& "$Tools\pluginval\pluginval.exe" --strictness-level 10 --validate-in-process --validate $plugin | Out-File "$BuildDir\pluginval.log" -Encoding utf8
if ($LASTEXITCODE) { Get-Content "$BuildDir\pluginval.log" -Tail 40; Write-Host 'PLUGINVAL FAILED'; exit 1 }
Write-Host 'pluginval level 10: passed'

New-Item -ItemType Directory -Force "$PSScriptRoot\dist" | Out-Null
Copy-Item $plugin "$PSScriptRoot\dist" -Recurse -Force
Write-Host "Ready: $PSScriptRoot\dist\VocalLens.vst3"
