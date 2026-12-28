# Puts the plug-in that build.ps1 made and tested into one ZIP for testers.
#   .\package.ps1
param([string] $To = "$HOME\VocalLens testers", [string] $Tools = 'C:\VocalLensTools')
$ErrorActionPreference = 'Stop'
$version = [regex]::Match((Get-Content "$PSScriptRoot\CMakeLists.txt" -Raw), 'VERSION (\d+\.\d+\.\d+) LANGUAGES').Groups[1].Value
$box = Join-Path ([IO.Path]::GetTempPath()) "vocallens_$PID"
New-Item -ItemType Directory -Force "$box\Licences", $To | Out-Null
try {
    Copy-Item "$PSScriptRoot\dist\VocalLens.vst3" $box -Recurse
    Copy-Item "$PSScriptRoot\testers\Read me first.txt" $box
    Copy-Item "$PSScriptRoot\assets\fonts\IBMPlexSans-OFL.txt" "$box\Licences"
    $modules = "$Tools\juce\JUCE\modules"
    $texts = @{ 'VST3 SDK' = 'juce_audio_processors_headless\format_types\VST3_SDK\LICENSE.txt'; 'zlib' = 'juce_core\zip\zlib\LICENSE'; 'libpng' = 'juce_graphics\image_formats\pnglib\LICENSE'
                'LunaSVG' = 'juce_graphics\drawables\lunasvg\LICENSE'; 'PlutoVG' = 'juce_graphics\drawables\lunasvg\plutovg\LICENSE'; 'SheenBidi' = 'juce_graphics\unicode\sheenbidi\LICENSE' }
    foreach ($name in $texts.Keys) { Copy-Item "$modules\$($texts[$name])" "$box\Licences\$name.txt" }
    'Made with JUCE (juce.com). VST is a trademark of Steinberg Media Technologies GmbH. This software is based in part on the work of the Independent JPEG Group.' | Set-Content "$box\Licences\Notices.txt" -Encoding utf8

    # Nothing of this computer may be in what leaves it, and the plug-in must load where Microsoft's runtime was never installed.
    foreach ($file in Get-ChildItem "$box\VocalLens.vst3" -Recurse -File) {
        $bytes = [IO.File]::ReadAllBytes($file.FullName)
        foreach ($text in [Text.Encoding]::GetEncoding(28591).GetString($bytes), [Text.Encoding]::Unicode.GetString($bytes)) {
            foreach ($bad in $env:USERNAME, 'VocalLensTools', 'MSVCP140', 'VCRUNTIME140') { if ($text.IndexOf($bad, [StringComparison]::OrdinalIgnoreCase) -ge 0) { throw "$($file.Name) contains '$bad'" } }
        }
    }
    $zip = "$To\VocalLens $version for Windows.zip"
    Compress-Archive "$box\*" $zip -Force
    Write-Host "Ready: $zip"
    Write-Host "SHA-256: $((Get-FileHash $zip).Hash)"
} finally { Remove-Item $box -Recurse -Force }
