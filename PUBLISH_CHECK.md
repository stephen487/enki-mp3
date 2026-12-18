# PUBLISH CHECK (round 8, for ops)

NOTHING IS PUBLISHED. Ops publishes. This file says what a fresh public repository would contain if it started
from the current tree with no history, the test commands, and the licence and credit lines.

## Files a fresh repo would contain (git ls-files at this commit, plus this file)
- .gitignore
- CMakeLists.txt
- LICENSE
- MP3_LOG.md
- PROVENANCE.md
- README.md
- include/enki_mp3.h
- src/bit_writer.h
- src/encoder.cpp
- src/frame_writer.cpp
- src/frame_writer.h
- src/huffman_tables.cpp
- src/huffman_tables.h
- src/huffman_writer.cpp
- src/huffman_writer.h
- src/hybrid.cpp
- src/hybrid.h
- src/layer3_frame.cpp
- src/layer3_frame.h
- src/polyphase.cpp
- src/polyphase.h
- src/quantiser.cpp
- src/quantiser.h
- src/tables_generated.h
- src/window_generated.h
- tests/audio_encode.cpp
- tests/audio_measure.py
- tests/band21_probe.cpp
- tests/block_proof.cpp
- tests/cbr_check.py
- tests/decode_mf.cpp
- tests/encode_mf.cpp
- tests/granule_referee.cpp
- tests/huffman_proof.cpp
- tests/hybrid_proof.cpp
- tests/mp3_decode_minimp3.cpp
- tests/polyphase_proof.cpp
- tests/quant_proof.cpp
- tests/r5_matrix.ps1
- tests/r5_measure.py
- tests/r6_sweep.ps1
- tests/r6_sweep_measure.py
- tests/sf_proof.cpp
- tests/step3_probe.cpp
- tests/step3_reference.py
- tests/table_proof.cpp
- tests/table_roundtrip.cpp
- tests/test_bitstream.cpp
- tests/third_party/minimp3/LICENSE
- tests/third_party/minimp3/SOURCE.txt
- tests/third_party/minimp3/minimp3.h
- tests/window_measure.cpp
- tools/enki_mp3_cli.cpp
- tools/gen_tables.cpp
- PUBLISH_CHECK.md (this file)

## Left out on purpose
- build/ (gitignored build output)
- *.mp3, *.pcm16 (gitignored encoder output)
- .claude/ (untracked local harness logs: evidence.jsonl, gate_firings.jsonl). Not for publication.
- Scratchpad files (session folder, outside the repo). Nothing in the repo reads them.

## Decisions for ops before publishing
- MP3_LOG.md is the working log with round-by-round verdicts and internal notes. It is in the tree. Ops decides whether it ships.
- tests/encode_mf.cpp (the Windows reference) has NO CMake target. The matrix scripts expect build\r5\encode_mf.exe. Fresh builds need the command below, or a CMake target added.
- The Python measurement scripts need numpy.
- The git history contains the older user-path lines and the licence-holder name. Not rewritten. See MP3_LOG.md, round 7 privacy grep.

## Test commands
Build and tests (Windows, MSVC, from the repo root):

    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build build
    ctest --test-dir build --output-on-failure

Expected state: 9 ctest tests, 8 green. quant_proof is red on s2a only (the mark retired by the project owner on 18 Dec, see MP3_LOG.md). s2b and s2c green.

Windows reference encoder (not built by CMake):

    cl /nologo /EHsc /std:c++20 /O2 /W3 /DUNICODE /D_UNICODE tests\encode_mf.cpp /Fobuild\r5\ /Fe:build\r5\encode_mf.exe /link mfplat.lib mfuuid.lib ole32.lib

Matrices (PowerShell, from the repo root; Python from MP3_PYTHON, else python on PATH):

    powershell -File tests\r5_matrix.ps1 <outdir> [seconds]
    powershell -File tests\r6_sweep.ps1 <outdir> [seconds]

Single runs:

    build\audio_encode.exe out.mp3 in.f32 <kind> <rate> <channels> <kbps> <seconds> [amplitude]
      kinds: sine, sweep, pink, noise, fullscale, corr, band, click
      env: MP3_Q16 (16-bit grid input), MP3_LOWPASS (Hz, 0 = none), MP3_BLOCKMODE (0 long, 1 attack, 2 all short), MP3_MIDSIDE (-1 never, 0 auto, 1 always)
    build\decode_mf.exe in.mp3 out.pcm16        (Windows Media Foundation referee)
    build\mp3_decode_minimp3.exe in.mp3 out.f32 (minimp3 referee)
    build\enki_mp3_cli.exe                      (see tools/enki_mp3_cli.cpp)

Measurement scripts: tests\r5_measure.py, tests\r6_sweep_measure.py, tests\audio_measure.py, tests\cbr_check.py, tests\step3_reference.py (all take paths as arguments).

## Licence and credit lines (as they will appear)
- LICENSE: MIT License, Copyright (c) 2026 Enki Labs UK Ltd.
- minimp3 (test referee only, not linked into the encoder library): CC0-1.0 public domain dedication. Source: github.com/lieff/minimp3, commit 71eb11b5cd7c22f33204188610ace5fdcb92e6c3. Vendored under tests/third_party/minimp3/ with its LICENSE and SOURCE.txt.
- Standard constants (Huffman tables, scalefactor band tables, polyphase window) were generated from minimp3 at that commit. See PROVENANCE.md.
- Windows Media Foundation and the "MP3 Encoder ACM Wrapper MFT" are used as black-box references in tests only. No Microsoft code is vendored.
