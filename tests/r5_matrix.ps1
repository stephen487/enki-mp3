# Round 5 matrix: every signal x rate x channels x bitrate through OUR encoder (audio_encode) and through
# Windows' MP3 encoder MFT (encode_mf), decoded by minimp3 (and MF as a check), then measured by r5_measure.py.
# Both encoders get the same 16-bit values (MP3_Q16=1). Usage: powershell -File tests\r5_matrix.ps1 <outdir> [seconds]
param(
    [string]$Out = (Join-Path $PSScriptRoot "..\build\r5out"),
    [string]$Seconds = "10"
)
# Paths come from the script location. Python: set MP3_PYTHON to an interpreter, else "python" on PATH.
$ErrorActionPreference = "Continue"
$Build = Join-Path $PSScriptRoot "..\build"
$Py = if ($env:MP3_PYTHON) { $env:MP3_PYTHON } else { "python" }
New-Item -ItemType Directory -Force -Path $Out | Out-Null
$env:MP3_Q16 = "1"

$signals = @("sine", "sweep", "pink", "noise", "click", "band")
$rates = @(44100, 48000)
$chans = @(1, 2)
$kbpss = @(128, 192, 256, 320)
$noRef = @()

foreach ($sig in $signals) {
    foreach ($rate in $rates) {
        foreach ($ch in $chans) {
            $inp = Join-Path $Out "$($sig)_$($rate)_$($ch).f32"
            foreach ($kbps in $kbpss) {
                $stem = Join-Path $Out "$($sig)_$($rate)_$($ch)_$($kbps)"
                # ours (also writes the exact input file used by both encoders)
                & "$Build\audio_encode.exe" "$stem`_ours.mp3" $inp $sig $rate $ch $kbps $Seconds 0.5 | Out-Null
                & "$Build\mp3_decode_minimp3.exe" "$stem`_ours.mp3" "$stem`_ours.mm.f32" | Out-Null
                & "$Build\decode_mf.exe" "$stem`_ours.mp3" "$stem`_ours.mf.pcm16" | Out-Null
                # Windows (the same input file)
                $w = & "$Build\r5\encode_mf.exe" encode $inp "$stem`_win.mp3" $rate $ch $kbps
                if ($LASTEXITCODE -ne 0 -or -not (Test-Path "$stem`_win.mp3") -or ((Get-Item "$stem`_win.mp3").Length -eq 0)) {
                    $noRef += "$sig $rate ch$ch $kbps"
                    Remove-Item -ErrorAction SilentlyContinue "$stem`_win.mp3"
                    continue
                }
                & "$Build\mp3_decode_minimp3.exe" "$stem`_win.mp3" "$stem`_win.mm.f32" | Out-Null
                & "$Build\decode_mf.exe" "$stem`_win.mp3" "$stem`_win.mf.pcm16" | Out-Null
                "$sig $rate ch$ch $kbps : $w" | Out-File -Append -Encoding utf8 (Join-Path $Out "r5_win_encode.log")
            }
        }
    }
}
$noRef | Out-File -Encoding utf8 (Join-Path $Out "r5_no_reference.txt")
Remove-Item env:MP3_Q16
& $Py (Join-Path $PSScriptRoot "r5_measure.py") $Out (Join-Path $Out "r5_results.csv")
"matrix done"
