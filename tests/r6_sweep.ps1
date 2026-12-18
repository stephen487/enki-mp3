# Round 6 lowpass sweep: stereo pink, noise, band and sweep, 44.1k and 48k, 128/192/256/320 kbps,
# cutoffs 0 (none), 15500, 16000, 17000, 18000 Hz. Our encoder only; minimp3 decodes; r6_sweep_measure.py measures.
# Usage: powershell -File tests\r6_sweep.ps1 <outdir> [seconds]
param(
    [string]$Out = (Join-Path $PSScriptRoot "..\build\r6sweep"),
    [string]$Seconds = "10"
)
# Paths come from the script location. Python: set MP3_PYTHON to an interpreter, else "python" on PATH.
$ErrorActionPreference = "Continue"
$Build = Join-Path $PSScriptRoot "..\build"
$Py = if ($env:MP3_PYTHON) { $env:MP3_PYTHON } else { "python" }
New-Item -ItemType Directory -Force -Path $Out | Out-Null
$env:MP3_Q16 = "1"

$signals = @("pink", "noise", "band", "sweep")
$rates = @(44100, 48000)
$kbpss = @(128, 192, 256, 320)
$cuts = @(0, 15500, 16000, 17000, 18000)

foreach ($sig in $signals) {
    foreach ($rate in $rates) {
        $inp = Join-Path $Out "$($sig)_$($rate)_2.f32"
        foreach ($kbps in $kbpss) {
            foreach ($cut in $cuts) {
                $env:MP3_LOWPASS = "$cut"
                $stem = Join-Path $Out "$($sig)_$($rate)_2_$($kbps)_c$($cut)"
                & "$Build\audio_encode.exe" "$stem.mp3" $inp $sig $rate 2 $kbps $Seconds 0.5 | Out-Null
                & "$Build\mp3_decode_minimp3.exe" "$stem.mp3" "$stem.mm.f32" | Out-Null
            }
        }
    }
}
Remove-Item env:MP3_LOWPASS
Remove-Item env:MP3_Q16
& $Py (Join-Path $PSScriptRoot "r6_sweep_measure.py") $Out (Join-Path $Out "r6_sweep.csv")
"sweep done"
