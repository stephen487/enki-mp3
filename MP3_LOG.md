# enki-mp3 build log

Started 2026-12-17 22:00 local. Hard stop 06:30.
Repo: <repo> (branch main, no remote, git identity stephen487 noreply).
Licence holder: "Copyright (c) 2026 Enki Labs UK Ltd". Holder confirmed by the project owner, 17 Dec.

## Pre-registered pass marks (written BEFORE any measurement)

| Test | Mark |
|------|------|
| a. Valid stream | Windows Media Foundation decodes every frame, 30 s, 44.1k and 48k, stereo and mono, 128/192/256/320 kbps. Decoded length within one frame + measured encoder delay of input |
| b. Table proof | every code word of every table used decodes to the exact value |
| c1. Sine SNR at 320 kbps, 1 kHz | > 60 dB (aligned by measured delay) |
| c2. Response flatness to 15 kHz (sweep) | within +/-1 dB |
| c3. Pink noise SNR | reported, no mark |
| d. No clipping | full-scale input decodes at or below +0.5 dBFS |
| e. Exact bitrate | file size matches CBR maths within one frame |
| f. Determinism | identical output for identical input |

Marks are not to be moved after measuring. Real numbers are reported even if they miss.

## Entries

- 22:00 Repo was empty apart from .git. Identity confirmed stephen487 noreply. Read scratchpad brief mp3enc.md.
- 22:01 Clean-room: writing from ISO/IEC 11172-3 knowledge only. No third-party MP3 code opened.
- 22:40 Step 1 bitstream: header, side info (MPEG-1, CBR, no CRC, no reservoir), exact CBR padding, Info frame.
  Built with scratchpad enki_mp3_build.bat (vcvars64 + Ninja + CMake, -j3, foreground).
  test_bitstream: CBR size exact and header checks PASS for 44.1/48k x mono/stereo x 128/192/256/320.
  decode_mf (Windows Media Foundation referee): silent streams decode with errors=0.
  Length observation (silence, not yet a pass mark): MF output = input + 624 frames at both rates. That is one Info frame (1152) minus 528 decoder delay, so the decoder delay is 528 with this stream. Re-measure with content.
  Scope: only table 1 (pairs, 0/1) and count1 table B (fixed 4-bit code) are in use. Nothing else is proven yet.
- 23:20 Table-proof method, PRE-REGISTERED before the table-proof run:
  Each case is a stream whose 576-line granule is repeated in every frame (mono 44.1k 128k, 120 frames).
  d = decoded(case) - decoded(all-zero stream). The decoder is linear, so d = sum over lines of v_j * G_kj.
  G is a 4x4 complex matrix (lines 200..203) measured from four single-line calibration streams coded with table 1 pairs.
  PASS per case: every projection proj_k(d) within 10% of |G_kk| of the predicted sum_j v_j G_kj.
  Table 1 cases: 9 (every code word (x,y) in {0,1}^2 with every sign pattern), lines 200,201 (bigValues=101).
  Table B cases: 81 (every quadruple in {-1,0,1}^4, lines 200..203, bigValues=0).
  Calibration (first run): |G_200,200| = 0.00426, |G_201,201| = 0.00425 (not a pass mark, just the scale).
- 00:50 FINDING: the "two nonzero pairs misparse" symptom was DECODER CLIPPING, not a table error.
  At global_gain 210 a single unit line already reaches full scale (32767/32768) and MF clips, so superposition failed.
  Probe (python, raw bit streams, probe/probe_t1*.py in scratchpad) at global_gain 194 (step 1/16):
  window '0000' + sign bits 00 decodes to (1,1); '0001' decodes to (-1,1). Table 1 code 000 = (1,1) is CONFIRMED.
  Table 1 codes measured: 1=(0,0), 01=(1,0)+sign, 001=(0,1)+sign, 000=(1,1)+2 signs. Matches my recall of ISO table 1.
  Writer global gain changed 210 -> 194 in frame_writer.cpp for the same reason.
- 01:05 TABLE PROOF RESULT (pre-registered method, tolerance 10% of |G_kk|): 90 / 90 cases pass.
  Table 1: 9 cases (4 codes x sign patterns). Count1 table B: 81 cases (all 16 magnitude patterns x all signs).
  Worst relative error 0.0004. Decoder output was read back per case by a 4x4 solve against the calibration matrix,
  so the decoded values are measured, not assumed (table_proof_run3 in scratchpad).
  test_bitstream: Info tag frame count and byte total now checked; PASS for all 16 configs.
- 01:40 CTest: bitstream and table_proof both pass (11.9 s). Mutations M1, M2, M4 turned tests red and were restored (cmp clean).
  M3 (scalefactor not applied) and M5 (MDCT sign flipped) are not applicable: neither path exists yet.
- 01:45 STOP POINT, not a failure of the test suite. The remaining scope needs two things that are not in hand:
  1. The polyphase synthesis window (512 coefficients). It is not known from memory. It must be measured through the MF referee by regression on crafted granules. That is a separate multi-hour probe project.
  2. Huffman tables 2 to 24 (and linbits). Without them, values above 1 cannot be coded, so the quality marks cannot be reached at any real bitrate.
  The encoder refuses real audio instead of writing silence. The quality marks are NOT measured.

## Round 2 (17 Dec, brief mp3enc_r2.md)

- 22:40 Licence holder updated to "Enki Labs UK Ltd" as instructed (commits 525bf14, 1c87da5).
- 22:45 tools/gen_tables.cpp: parses minimp3 (commit 71eb11b5cd7c22f33204188610ace5fdcb92e6c3) and enumerates every code word of each Huffman table by a bit-exact copy of minimp3's pair decode (prefix search). Result: 15 tables (1,2,3,5,6,7,8,9,10,11,12,13,15,16,24), every table Kraft sum 1.000000, prefix-free, no duplicate or missing (x,y) pair. Table 1 and count1 table B equal the hand-written tables that already pass the MF proof. Output: src/tables_generated.h.
- 23:00 tests/table_roundtrip.cpp (minimp3 vendored under tests/third_party/minimp3 as a referee only): each (x,y) with its linbits and sign bits, decoded by minimp3 L3_huffman. Result: 24781 / 24781 pairs, all 29 table slots (incl. linbits 1..13 via tables 16..31). Note for the record: the first run gave 5555/24781 because the test set bs.limit to the bit count (minimp3 treats limit as the buffer bit count); fixed by setting bs.limit to the buffer size and layer3gr_limit to the granule bit count. The fix is in the test, not in the tables.
- WINDOW (polyphase synthesis D[512]): BLOCKED, NOT SHIPPED.
  Reading minimp3 mp3d_synth: g_win (15 rows x 16) plus the constants in mp3d_synth_pair give 256 of the 512 window values in a folded layout, with a sign convention that I could not pin. Tried: row-to-index mapping (checked smooth in r for every column, so the row data is right), then sign searches (per group, per k, per residue). The best candidate gives perfect-reconstruction SNR 14.6 dB, not near-perfect, so it is not the ISO window. A least-squares fit through minimp3's synthesis failed (residual ~0.96): the post-DCT input layout is not the ISO subband layout, and the impulse response from minimp3 is sparse, so the matrixing sits inside mp3d_DCT_II. The window generator was removed from the repo. Nothing in the encoder depends on an unproven window.
  Consequence: no polyphase analysis, so no audio path, so no SNR, frequency response or clipping numbers. The quality marks are NOT measured.
- 23:15 Hybrid stage (long blocks), src/hybrid.cpp: frequency inversion, 36-point MDCT, anti-alias encode inverse. Proof tests/hybrid_proof.cpp against minimp3's L3_antialias / L3_imdct_gr / L3_change_sign: SNR 139.3 dB with NO gain fit (mark >= 90 dB). Anti-alias inverse alone: error rms 1.5e-8. Found and fixed on the way: minimp3 butterfly sign is -c/sqrt(1+c^2) (ISO sign wrong); minimp3 IMDCT is 9x the kernel for this window.
- Mutation (MDCT sign flipped): SNR -6.02 dB, mark FAIL (red). Note: an earlier mutant run was invalid (the build compiled the unmutated source); rebuilt from the mutated copy before recording this.
- Still NOT built: polyphase analysis (blocked on window), quantiser / rate-distortion loops, scalefactors, Huffman big_values writer for all tables, MF proof for the full table set, the audio-level tests (SNR, frequency response, clipping, CBR size, determinism, decoder agreement), the other four mutations, PROVENANCE.md, README numbers.

## Round 3 (17 Dec, brief mp3enc_r3.md)

- 22:48 Start. Repo at 58ed7b2. Brief order: Huffman writer, quantiser, frame writer, then window (route A impulse or B design), then wire-up, audio marks, mutations, docs.
- 23:05 STEP 1 Huffman writer. tools/gen_tables.cpp extended: count1 table A (minimp3 tab32) enumerated by prefix search, same method as the pair tables. Kraft sum of A = 1.000000 (verified by hand: 0.5 + 0.25 + 5/32 + 6/64). Regenerated src/tables_generated.h: only kCount1A added, all other tables byte-identical.
- 23:20 src/huffman_writer.cpp: region split (region0 = bands [0,r0+1), region1 = next r1+1 bands, region2 = rest, r0 0..15, r1 0..7, exhaustive over the 128 splits), table per region chosen by minimum bit cost among 29 slots (1..31, linbits), count1 A or B by minimum bits, bigValues = pairs covering the last |q|>1 line.
- 23:35 tests/huffman_proof.cpp: random granules (3000 per rate, 44.1k and 48k, magnitudes to 8206, sparse high lines) plus edge cases, each written by our writer and decoded by minimp3 L3_huffman with the side info we produced and layer3gr_limit = part2_3 bits. Expected: sign * L3_pow_43(|q|) on all 576 lines, exact equality.
  RESULT: 6010 / 6010 granules match exactly. Count1 A used in 2863 granules, B in 3147. Region table slots used: 29 distinct.
  Mutation M6 (count1 / big_values sign bit flipped in writePair): 5994 failures, RED. Restored from saved copy, rebuilt, GREEN again.
- 23:50 STEP 2 PRE-REGISTERED (before any step-2 run), tests/quant_proof.cpp:
  Input: synthetic MDCT-domain spectra (the polyphase analysis is still blocked, so no real audio). Mono 44.1k, 128 and 320 kbps.
  Decode referee: minimp3's own L3_read_side_info, L3_decode_scalefactors, L3_huffman (dequantise, no synthesis).
  Encoder target per band: noise <= E_band * 10^(-20/10) (SNR target 20 dB), budget = frame capacity split over the 2 granules.
  MARK s2a: every granule where the rate loop found a gain inside budget: every band measured SNR >= 19.5 dB (decoder-side).
  MARK s2b: grbuf / (our dequantised xr) constant over all lines and granules (scale C reported; expected a power of two).
  MARK s2c: side info length 136 bits mono, part2_3 == sf bits + Huffman bits, and minimp3 consumes exactly part2_3 bits per granule.
  Reported, no mark: count of bands/granules where the budget stopped the gain search.
  Tolerances fixed before the run: s2b = relative deviation of grbuf/xhat from one constant C is <= 1e-4 on every non-zero line; log2(C) within 1e-3 of an integer (reported). s2c = scalefactor bits read by minimp3 == scalefacBits(c) for every granule, and side info consumed == 136 bits (mono) / 256 (stereo).
- STEP 2+3 RESULT (tests/quant_proof.cpp, 60 frames per config, synthetic spectra, minimp3 referee to the dequantised spectrum):
  | config | s2a bands < 19.5 dB | min band SNR | s2b C / worst dev | s2c sf bits / sf values / side info | verdict |
  | 44.1k mono 128k | 295 / 2640 | 0.00 dB | C = 0.5 exact, 1.5e-7 | 0 / 0 / 0 | s2a RED (budget) |
  | 44.1k mono 320k | 0 / 2640 | 20.96 dB | C = 0.5 exact, 1.4e-7 | 0 / 0 / 0 | GREEN |
  | 48k stereo 192k | 4062 / 5280 | 0.27 dB | C = 0.5 exact, 1.3e-7 | 0 / 0 / 0 | s2a RED (budget) |
  | 44.1k stereo 320k | 93 / 5280 | 1.19 dB | C = 0.5 exact, 1.6e-7 | 0 / 0 / 0 | s2a RED (budget) |
  Mark s2b (C constant to 1e-4) and s2c (bit and value match, side info consumed) PASS in all four configs.
  Mark s2a is RED where the budget is the limit. Quantiser control experiment (tests not part of the marks, scratch program): the SAME granules, no budget limit (4095 bits): 0 bands below 19.5 dB, min 23.5 dB. So the shortfall is the bit budget with no reservoir and equal split per granule, not a broken outer loop. Gaussian-envelope spectra need ~1900 bits per granule for 20 dB per band; mono 128k gives 1584, stereo 320k gives 2016 per granule-channel.
  Found and fixed on the way: (1) scalefactor caps: bands 11..20 have a 3-bit field in the widest MPEG-1 table entry, so cap 7 (outer loop had no fit at all before). (2) fallback path: the outer loop could push a granule over budget, so the writer refused the frame; now a zero-scalefactor fallback fits the budget. (3) part2_3_length is 12 bits, so the budget is clamped to 4095 (writer refused 4096).
  Test-driver defect found and fixed (not an encoder defect): the referee bit limit was computed after the scalefactors were read; part2_3 includes the scalefactors, so the limit must be taken before them, as minimp3 does.
- NOTE 23:04: the clock times written above for steps 1-2 (23:05, 23:20, 23:35, 23:50, 00:45) were estimates. `date` at the step 2+3 commit reads 23:03. Real times from here on come from `date`.
- WINDOW, ROUTE A (impulse through minimp3 synthesis), tests/window_measure.cpp -> src/window_generated.h
  Model checked: the response of subband k at slot 0 is h_k[32L+j] = D[32L+j] * cos((16+m)(2k+1)pi/64), m = j + 32(L&1). All 32 subbands agree on every estimate: max relative spread 2.1e-6.
  minimp3 float output is 2 x the ISO window: D[256] = 2.28997804 = 2 x 1.144989014 (ISO central value, from memory, a cross-check only).
  Mirror: D[512-p] = -D[p] on 488 measured pairs (worst 1.7e-7). The 6 exceptions are all at p = 0 mod 64 (D[512-p] = +D[p]). 
  8 points (p = 16 mod 64) have NO impulse estimate: V[16] is identically zero, so they never reach the synthesis output. They are filled from the mirror partner (p = 48 mod 64, measured), using the antisymmetry rule. They DO matter for analysis, so the analysis SNR test below is their check.
  Written as ISO scale (minimp3 units / 2) into src/window_generated.h, 512 values.
- ROUTE A WINDOW + ANALYSIS, RECONSTRUCTION PROOF (tests/polyphase_proof.cpp, src/polyphase.cpp), mark SNR >= 60 dB, PRE-REGISTERED in mp3enc_r3.md, not moved:
  Analysis = ISO structure (X shift, Z = C X, Y = sum over 8 blocks, S = M Y with M = cos((2k+1)(i-16) pi/64)), C = kWindowD / 64.
  Scale: the first runs at C = D/32 and D/16 gave gain 2 and 4 (y = 64 * scale * x). The 1/64 value is the one that returns the input at unity gain. The factor is documented in the source, not hidden.
  Delay: white noise search over 0..1199 gives 481 samples. The 1 kHz sine repeats every 44.1 samples, so its own best delay is ambiguous (40, 481, ... are all candidates); the same delay (481) is applied to the sine.
  RESULT: white noise SNR 84.40 dB, gain fit 0.99999932. 1 kHz sine SNR 96.07 dB, gain fit 0.99999202. Both >= 60: MARK PASS.
  Note: the 8 filled window points (p = 16 mod 64) are used by the analysis, so this result also checks the mirror fill. 

## AUDIO MATRIX (encoder wired: analysis -> hybrid -> quantiser -> frame writer), 23:11-23:17 local
Driver: tests/audio_encode.cpp (signal made in code, exact input kept as f32). Referees: decode_mf (MF) and minimp3 (tests/mp3_decode_minimp3.cpp). Measurements: tests/audio_measure.py, CBR: tests/cbr_check.py. Full raw log: scratchpad mx/matrix.log.

| Mark | Pre-registered | Result | Verdict |
|---|---|---|---|
| (a) valid stream, MF + minimp3, 44.1/48k, mono/stereo, 128-320 | decodes | 16/16 MF exit 0; minimp3 errors=0 on all 16 | PASS |
| (c1) 1 kHz sine SNR > 60 dB at 320k | >60 | 30 s stereo 44.1k: minimp3 81.99 dB, MF 80.09 dB (aligned, no gain fit) | PASS |
| (c2) response flat to 15 kHz within +/-1 dB | +/-1 | sweep 20 Hz-15 kHz, minimp3 output: max-min 0.024 dB, max dev 0.012 dB | PASS |
| (c3) pink noise, report only | report | 44.1k stereo 320k 14.6 dB; mono 320k 38.6 dB; 128k stereo 8.0 dB; 48k stereo 128k 7.5 dB | REPORTED |
| (d) full scale decodes at or below +0.5 dBFS, no clipping | <= +0.5 dBFS | 1 kHz square at 0 dBFS in, minimp3 peak +1.197 dBFS | FAIL |
| (e) exact CBR size | exact | 16/16 frame walk: no sync loss, bitrate/rate match, audio bytes = CBR target within 1 byte | PASS |
| (f) determinism | identical bytes | two 10 s encodes byte-identical | PASS |
| decoder agreement | report | MF vs minimp3: 1 LSB on sine/sweep and most pink configs; 418 LSB on pink 44.1k stereo 320k; 82 LSB on sweep 320k; 2.1 full-scale square (MF clips at 1.0, see d) | REPORTED, 418 LSB NOT EXPLAINED |

Decision: (d) FAILS, so the refuse-audio guard in src/encoder.cpp STAYS ON by default. The test driver enables it through detail::setAudioEnabledForTesting. The guard is not lifted. The mark was not moved.

Open defects found by the matrix (not fixed in this round):
- Quality of noise-like signals is poor at every bitrate tested (pink 8 to 15 dB stereo). Cause is the bit budget and equal split per granule (no reservoir), as shown in the quant proof control. Not a mark, but a real limit.
- The square-wave overshoot (d) is not controlled: no peak limit or check on the decoded output.
- MF and minimp3 disagree by 418 LSB on pink 44.1k stereo 320k. Not investigated.

## MUTATIONS (current encoder, each restored from git, clean rebuild after)
| Mutation | Test | Result |
|---|---|---|
| M1 MDCT sign flipped (src/hybrid.cpp) | hybrid_proof | RED: round trip SNR -6.02 dB, mark (>= 90 dB) FAIL |
| M2 padding bit never set (src/layer3_frame.cpp) | test_bitstream | RED: 8 failures |
| M3 scalefactors written as zero (src/layer3_frame.cpp) | quant_proof s2b/s2c | RED: s2c value mismatches 120 (44.1k mono 128k) and 240 (44.1k stereo 320k); s2b deviation 3.46 and 2.51 |
| M4 Info frame count off by one (src/encoder.cpp) | test_bitstream | RED: 16 failures |
| M5 Huffman bit flipped (round 3, writePair sign) | huffman_proof | RED: 5994 failures (earlier in this round) |

Note: M3 first looked green because my grep pattern missed the s2c line. The full output shows it red. The pattern was wrong, not the test.

## Round 4 (17 Dec, brief mp3enc_r4.md; marks pre-registered there, not moved)

NOTE: the clock times in this round were estimates until `date` was read; `date` at the end of step 2 read 23:51. Times below are approximate.

- 23:29 Start. Repo at 3de58c8. Baseline: quant_proof s2a red in 3 configs (budget), pink 320 stereo SNR 14.60 dB (minimp3).
- 23:45 STEP 1a BIT RESERVOIR, per frame, main_data_begin up to 511 bytes. The stream holds every granule's bits at its stream position; frame n owns [area start, area start + area); its granule data may start up to 511 bytes earlier, inside earlier frames' areas. Frames are emitted after all granules are placed. 333 of 384 audio frames use the reservoir (pink 320k stereo). The per-frame pool is split across its 4 granule/channels in proportion to perceptual entropy (bits of demand, sum over bands of width * log2(1 + energy / allowed)).
- 23:55 STEP 1b MID/SIDE, per frame, chosen when the entropy of M/S (allowed noise = the smaller of L and R per band, which keeps the noise in L and R at or below both thresholds) is lower than L/R. Round trip proven through BOTH decoders with MS forced on every frame (audio_encode kind corr, MP3_MIDSIDE=1): 44.1k 320k SNR 55.0 dB (MF) / 55.1 dB (minimp3), 384 of 384 audio frames in MS mode; 48k 128k SNR 43.1 dB / 43.1 dB, 418 of 419 frames in MS mode (the Info frame is not). MF vs minimp3 agree to 12 LSB max (44.1k 320k) and 1 LSB rms (48k 128k) on that stream.
  Note: the MS minimp3 scale is gain_exp - 2 in joint stereo (minimp3.h line 732), the ISO 1/sqrt2 of the matrixing. Our encoder uses M = (L+R)/sqrt2 in ISO units, and the MS round trip agrees with both decoders, so the scale is consistent.
- 00:05 Commit 59ecf74. ctest: all green except quant_proof (budget, as before).
- 00:10 STEP 2 PSYCHOACOUSTIC THRESHOLD. Per band b: threshold per line = max(ATH_b, masking_b), masking_b = 10^(-5.5/10) * sum_i E_i * 10^(S(z_b - z_i)/10) with the Schroeder spreading S(dz) = 15.81 + 7.5 (dz + 0.474) - 17.5 sqrt(1 + (dz + 0.474)^2) dB, E_i the per-line energy of band i, z the Bark centre. ATH = Terhardt's threshold in dB SPL mapped to our scale: per-line energy of unit-variance white noise measured through the encoder's analysis chain (kWhiteNoisePerLine = 0.003462, scratch probe, not in repo), and 96 dB SPL = 0 dBFS sine (an assumption, stated in the source).
  Result (30 s, minimp3 referee, aligned, ch0):
  | input | fixed 20 dB (old) | psychoacoustic (new, default) |
  |---|---|---|
  | pink 44.1k stereo 320k | 17.40 dB | 20.28 dB |
  | pink 44.1k stereo 128k | 8.91 dB | 10.40 dB |
  | sweep 44.1k stereo 320k | 79.43 dB, response +/-0.012 dB | 79.41 dB, response +/-0.012 dB |
  The threshold moves less noise into the loud low bands: SNR rises, not falls, on pink. Measured, not argued. The quant_proof test keeps its own fixed 20 dB targets (pre-registered s2a is defined that way), so its numbers are unchanged.
- 00:20 STEP 3 MARK (d). Pre-registered mark stays +0.5 dBFS.
  (i) No codec, FFT brickwall on the 1 kHz full-scale square (10 s, 44.1 kHz, period-exact). Cutoff: sample peak / 8x band-limited peak:
  | cutoff | sample peak | band-limited (x8) peak |
  |---|---|---|
  | 10 kHz | +1.56 dBFS | +1.68 dBFS |
  | 15 kHz | +2.29 dBFS | +2.38 dBFS |
  | 19.5 kHz | +0.95 dBFS | +2.13 dBFS |
  | 20 kHz | +0.86 dBFS | +2.15 dBFS |
  | 22.05 kHz (no lowpass, our encoder's actual cutoff) | 0.00 dBFS | +2.28 dBFS |
  So the overshoot ALONE exceeds +0.5 dBFS at every cutoff below Nyquist. At our actual cutoff (full band, no lowpass) the sample peak of the ideal output is exactly 0 dBFS, so the mark is reachable in principle by our encoder, and the failures we measured are codec noise, not the brickwall. Any codec that lowpasses at 19.5 to 20 kHz (the usual 320k choice) cannot meet (d) on a square, even with no quantisation. For ops to take to the project owner.
  (ii) Decoded peaks, 10 s, 320k stereo, amplitude 1.0 (minimp3 float output; MF is int16 and saturates at 1.0):
  | input | minimp3 peak | MF |
  |---|---|---|
  | 1 kHz sine | +0.002 dBFS | 0.000 (saturated) |
  | full-scale white noise | +5.07 dBFS | 0.000 (saturated) |
  | 1 kHz square (mark (d) input) | +0.104 dBFS now (was +1.197 dBFS before the reservoir and psychoacoustic changes) | 0.000 (saturated) |
  The square was re-measured after step 1 and 2, so the old +1.197 is not the current number. MF saturates at 0 dBFS, so it cannot show the overshoot. Full-scale white noise overshoots the mark by 4.6 dB on minimp3.
- 00:40 STEP 4, the 418 LSB difference (MF minus minimp3, pink 44.1k stereo 320k). Measured, not yet explained:
  - Not clipping: decoded peaks 0.47 FS, far below 1.0.
  - Not an MF resampler: sine and sweep agree to 1 LSB; a constant 528-sample start-up offset is the same in both decoders.
  - Not MS: the difference is the same with MS forced off.
  - Not the reservoir: the frame error is the same with and without main_data_begin > 0 (rms 79 vs 87 LSB).
  - Not count1 table A or B: forcing either leaves the difference.
  - Not Huffman tables 1-13, 15 or 24: excluding each one (encoder never chooses it) leaves the difference unchanged. Linbits tables 16-31 not isolated.
  - Not scalefactors alone: scalefactors off drops the rms from 78 to 10 LSB, but the band-21 content changes too.
  - WHERE: all of it is in band 21 (16 to 22 kHz, lines 418-575). Bands 0-20 agree to 75 dB below the signal. Band 21 MF = 0.9907 x minimp3, correlation 0.9954. Both decoders' band 21 is only 3.6 dB SNR against the input (gain 0.72): the encoder zeroes most of band 21 at this rate (band 21 has no scalefactor, so the outer loop cannot refine it). That is an encoder problem, and it is shared by both decoders.
  - Probes that agree to 1 LSB: tests/band21_probe.cpp, band-21-only streams with magnitudes 1 to 25, with and without scalefactors on every band (both decoders agree).
  - Status: NOT EXPLAINED. Not shown to be ours. The next test is a per-granule compare of minimp3's L3_huffman output with MF on the pink stream; not done.
- 00:50 quant_proof s2a: the RD floor. A Gaussian line at 19.5 dB per band needs about 0.5 log2(89) = 3.24 bits per line, so 576 lines need about 1865 bits per granule/channel. Budgets per granule/channel: mono 128k 1588, stereo 192k 1080, stereo 320k 2018. So s2a cannot be green in mono 128k or stereo 192k at any quantiser, and stereo 320k is marginal. The mark is not moved.
- 00:25 (approx) MUTATIONS, re-run after the reservoir (each applied to a saved copy, built, tested, restored from the copy, rebuilt; script in scratchpad mp3r4_mutate.py):
  | Mutation | Test | Result |
  |---|---|---|
  | M1 MDCT sign flipped (src/hybrid.cpp) | hybrid_proof | RED: round trip mark (>= 90 dB) FAIL |
  | M2 padding bit never set (src/layer3_frame.cpp) | test_bitstream | RED: 8 failures |
  | M3 scalefactors written as zero (src/layer3_frame.cpp) | quant_proof s2c | RED: s2c scalefactor value mismatches 240 (44.1k stereo 320k) |
  | M4 Info frame count off by one (src/encoder.cpp) | test_bitstream | RED: 16 failures |
  | M5 Huffman code bit flipped (writePair, bit 0 of each code word) | huffman_proof | RED: 5995 failures |
  | M6 Huffman sign bit flipped (writePair) | huffman_proof | RED: 5994 failures |
  | M7 reservoir pointer off by one byte (src/layer3_frame.cpp) | audio referee, pink 10 s 320k stereo | RED: minimp3 errors=23, SNR -2.8 dB (restored: errors=0, 20.3 dB) |
  All restored; the restored tree is green on test_bitstream, hybrid_proof, huffman_proof.
- 00:30 (approx) MATRIX, pink (30 s, both referees; minimp3 SNR on ch0, aligned):
  | rate | ch | kbps | SNR minimp3 | MF vs minimp3 max (LSB) | CBR | MF exit | minimp3 errors |
  |---|---|---|---|---|---|---|---|
  | 44.1k | mono | 128 | 18.75 | 106 | PASS | 0 | 0 |
  | 44.1k | mono | 192 | 25.63 | 35 | PASS | 0 | 0 |
  | 44.1k | mono | 256 | 32.85 | 11 | PASS | 0 | 0 |
  | 44.1k | mono | 320 | 38.59 | 4.6 | PASS | 0 | 0 |
  | 44.1k | stereo | 128 | 10.40 | 210 | PASS | 0 | 0 |
  | 44.1k | stereo | 192 | 13.80 | 220 | PASS | 0 | 0 |
  | 44.1k | stereo | 256 | 17.44 | 164 | PASS | 0 | 0 |
  | 44.1k | stereo | 320 | 20.28 | 105 | PASS | 0 | 0 |
  | 48k | mono | 128 | 17.52 | 143 | PASS | 0 | 0 |
  | 48k | mono | 192 | 24.01 | 45 | PASS | 0 | 0 |
  | 48k | mono | 256 | 30.36 | 15 | PASS | 0 | 0 |
  | 48k | mono | 320 | 36.97 | 6.1 | PASS | 0 | 0 |
  | 48k | stereo | 128 | 9.76 | 242 | PASS | 0 | 0 |
  | 48k | stereo | 192 | 12.75 | 226 | PASS | 0 | 0 |
  | 48k | stereo | 256 | 15.91 | 194 | PASS | 0 | 0 |
  | 48k | stereo | 320 | 18.74 | 148 | PASS | 0 | 0 |
  Every file decodes with 0 errors in both decoders (mark a). Every CBR size matches (mark e).
- 00:35 SHANNON BOUND for the pink test signal (mp3r4_rdbound.py: reverse water-filling on the measured PSD, MSE, ignores side info and Huffman overhead): 25 dB needs 153 kbps per channel = 307 kbps stereo; 20 dB needs 234 kbps stereo; 12 dB needs 116 kbps stereo. So the stereo 25 dB mark at 320 is at the ideal bound (scalar quantiser plus side info cannot reach it), and 12 dB at 128 stereo is 116 kbps ideal, leaving 12 kbps for overhead. Both marks are close to the ideal bound.
- Pink mono 320k (38.6 dB) is the only config with headroom, so the stereo marks are about the per-channel bit share (independent L/R in the test signal, so MS does not remove redundancy).

## Round 4, step 5: short blocks (NOT PROVEN, not in the encoder)
- Built a block-type hybrid stage (normal, start, short, stop) in a scratch copy and proved it against minimp3's L3_imdct_gr / L3_change_sign with the same TDAC round trip as hybrid_proof (granules: 0 0 1 2 2 3 0 0 1 2 3 0 0).
- Result: normal, start, stop and the granules after them pass at about 139-142 dB. Short followed by short passes (granule 3 at 142 dB). Short followed by stop FAILS: 10.7 dB with the ISO stop window, 2.7 dB with minimp3's stop table. The decoder's stop table and my ISO window disagree in the short tail, and I did not resolve it.
- Not wired into src/, not committed. The scratch files are in the session scratchpad (block_proof.cpp, block_measure.cpp). The pre-echo before/after on a click train was NOT run because the short-block transform does not round-trip with stop blocks.
- Mark for step 5 (short-block round trip, SNR >= 60 dB): FAIL on the short->stop pair. No mark moved.
- Note on earlier clock times in this round: several entries marked "00:xx (approx)" were estimates; the file timestamps show the real order (23:51 step 2 end, 23:58 mutation/matrix log). Treat the approx times as ordering only.

## Round 5 (18 Dec, brief mp3enc_r5.md; ops + the project owner approved the Windows comparison)

- 00:30 Start. Repo at 4f180a2. Brief order: STEP 0 Windows reference, STEP 1 marks + comparison, STEP 2 short blocks, STEP 3 418 LSB, STEP 4 docs.
  Old marks kept as "retired, the project owner 18 Dec": pink >= 25 dB at 320k stereo, pink >= 12 dB at 128k stereo, quant_proof s2a.

### ROUND 5 MARKS (pre-registered, written BEFORE any comparison is computed)

Reference: Windows "MP3 ACM Wrapper MFT" (CLSID {11103421-354c-4cca-a7a3-1aff9a5b6701}, InProcServer32 mfcore.dll). Its abilities are NOT assumed: every rate, channel count and bitrate is probed and logged. A config it refuses is "no reference" and is reported, never invented.

Signals, identical for both encoders (16-bit grid, same int16 values fed to both encoders): 1 kHz sine, sweep, pink noise, white noise at -6 dBFS peak, click train, synthetic band mix (decaying noise bursts + 3 harmonic tones with vibrato, generated in code, no real audio).
Decoder for every comparison: minimp3 (MF as a check). Each output aligned by its own measured delay.

- M-A: SNR over 0-15 kHz, both band-limited the same way. PASS if ours >= Windows - 1.0 dB on every signal and config.
- M-B: SNR over 0-8 kHz. PASS if ours >= Windows - 1.0 dB on every signal and config.
- M-C: pre-echo on the click train: mean error energy in the 5 ms before each click. PASS if ours <= Windows + 1.0 dB.
- M-D: all old pass-marked checks stay green (valid streams on both decoders, exact CBR, determinism, peak on the sine and the square).
- Short-block mark (step 2): every block-type sequence round-trips at >= 60 dB through minimp3 L3_imdct_gr.
- Refuse-audio guard lifted ONLY if M-A, M-B, M-C and M-D all pass.

### STEP 0 RESULT: the Windows reference is drivable (tests/encode_mf.cpp)
- Windows has one MP3 encoder MFT: "MP3 Encoder ACM Wrapper MFT", found by MFTEnumEx(MFT_CATEGORY_AUDIO_ENCODER, output MP3), CLSID {11103421-354c-4cca-a7a3-1aff9a5b6701}. The registry key's default name "MP3 ACM Wrapper MFT" is the same object.
- Negotiation that works: take the MP3 output types the MFT offers (GetOutputAvailableType before any type is set), SetOutputType with the offered type for the wanted rate, channels and bitrate, then SetInputType with 16-bit PCM. Setting the PCM input first is refused (0xC00D6D60). Hand-built MP3 output types are refused (0xC00D36B4).
- Probe (all 16 rate x channel x bitrate configs, logged in full):

```
probe: Windows MP3 encoder MFT (input PCM, then the offered MP3 output)
  rate=44100 ch=1 kbps=128 : ACCEPTED (hr=0x00000000)
  rate=44100 ch=1 kbps=192 : REFUSED (hr=0xc00d36b4)
  rate=44100 ch=1 kbps=256 : REFUSED (hr=0xc00d36b4)
  rate=44100 ch=1 kbps=320 : REFUSED (hr=0xc00d36b4)
  rate=44100 ch=2 kbps=128 : ACCEPTED (hr=0x00000000)
  rate=44100 ch=2 kbps=192 : ACCEPTED (hr=0x00000000)
  rate=44100 ch=2 kbps=256 : ACCEPTED (hr=0x00000000)
  rate=44100 ch=2 kbps=320 : ACCEPTED (hr=0x00000000)
  rate=48000 ch=1 kbps=128 : ACCEPTED (hr=0x00000000)
  rate=48000 ch=1 kbps=192 : REFUSED (hr=0xc00d36b4)
  rate=48000 ch=1 kbps=256 : REFUSED (hr=0xc00d36b4)
  rate=48000 ch=1 kbps=320 : REFUSED (hr=0xc00d36b4)
  rate=48000 ch=2 kbps=128 : ACCEPTED (hr=0x00000000)
  rate=48000 ch=2 kbps=192 : ACCEPTED (hr=0x00000000)
  rate=48000 ch=2 kbps=256 : ACCEPTED (hr=0x00000000)
  rate=48000 ch=2 kbps=320 : ACCEPTED (hr=0x00000000)
```
- What Windows supports: 44.1 and 48 kHz stereo at 128/192/256/320; mono at 128 only. Mono 192/256/320 are "no reference" (the MFT offers no mono type above 128 kbps). No config was invented.
- The MFT's output is real: 10 s 44.1k stereo 320k gives 401,940 bytes (CBR target 400,000 plus headers), and minimp3 and MF both decode it with errors=0.

### STEP 1 RESULT: the comparison (marks above, written before this table)
Setup: tests/r5_matrix.ps1 (both encoders get the same 16-bit values: audio_encode with MP3_Q16=1, Windows via encode_mf), 10 s per signal, decoded by minimp3 (MF as a check), measured by tests/r5_measure.py. Full raw CSV: scratchpad r5out/r5_results.csv. Signals: sine 1 kHz (amp 0.5), sweep 20 Hz-20 kHz, pink (amp 0.5 scale of the existing generator), white noise (amp 0.5 = -6 dBFS peak), click train (1-sample impulses every 0.25 s, amp 0.5), synthetic band mix.
Delay: measured per stream and per channel (argmax of normalised cross-correlation, lags 0..3000). Ours 2209 samples, Windows 1201 samples. Each stream aligned by its own delay.
Row value = worst channel. SNR band-limits: reference and error are both lowpassed by the same FFT brickwall. Pre-echo: mean error energy in the 5 ms before each click, dB.

Verdicts: **M-A FAIL** (5 rows, all stereo 128 kbps: band 48k -1.59, noise 44.1k -1.18, noise 48k -1.62, pink 44.1k -1.03, pink 48k -1.62 dB). **M-B PASS** (every row, worst -0.67 dB is a pass). **M-C PASS** (every click row). M-D: see the ctest note below. The refuse-audio guard therefore STAYS ON.

Full table (ours vs Windows; diff = ours - Windows; "no reference" rows are not in the table: 36 configs, all mono at 192+):

| signal | rate | ch | kbps | ours SNR15 | win SNR15 | d15 | M-A | ours SNR8 | win SNR8 | d8 | M-B | ours pre-echo dB | win pre-echo dB | M-C |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| band | 44100 | 1 | 128 | 26.85 | 23.94 | +2.90 | PASS | 29.18 | 24.99 | +4.19 | PASS | - | - | - |
| band | 44100 | 2 | 128 | 18.05 | 18.91 | -0.86 | PASS | 20.77 | 20.59 | +0.19 | PASS | - | - | - |
| band | 44100 | 2 | 192 | 23.04 | 19.21 | +3.83 | PASS | 25.36 | 21.24 | +4.12 | PASS | - | - | - |
| band | 44100 | 2 | 256 | 26.95 | 23.28 | +3.67 | PASS | 29.31 | 24.41 | +4.90 | PASS | - | - | - |
| band | 44100 | 2 | 320 | 31.88 | 24.84 | +7.04 | PASS | 34.25 | 25.93 | +8.32 | PASS | - | - | - |
| band | 48000 | 1 | 128 | 26.10 | 23.35 | +2.75 | PASS | 28.40 | 24.58 | +3.82 | PASS | - | - | - |
| band | 48000 | 2 | 128 | 17.96 | 19.55 | -1.59 | FAIL | 20.65 | 21.32 | -0.67 | PASS | - | - | - |
| band | 48000 | 2 | 192 | 22.57 | 19.33 | +3.25 | PASS | 24.88 | 21.53 | +3.36 | PASS | - | - | - |
| band | 48000 | 2 | 256 | 26.34 | 22.46 | +3.87 | PASS | 28.66 | 23.87 | +4.79 | PASS | - | - | - |
| band | 48000 | 2 | 320 | 30.02 | 23.80 | +6.22 | PASS | 32.36 | 25.16 | +7.20 | PASS | - | - | - |
| click | 44100 | 1 | 128 | 29.52 | 22.87 | +6.65 | PASS | 29.49 | 22.26 | +7.23 | PASS | -42.09 | -27.31 | PASS |
| click | 44100 | 2 | 128 | 28.86 | 20.45 | +8.40 | PASS | 28.83 | 20.02 | +8.81 | PASS | -41.08 | -16.01 | PASS |
| click | 44100 | 2 | 192 | 34.74 | 9.33 | +25.41 | PASS | 34.76 | 10.11 | +24.66 | PASS | -47.05 | -20.00 | PASS |
| click | 44100 | 2 | 256 | 34.74 | 15.54 | +19.20 | PASS | 34.76 | 15.41 | +19.35 | PASS | -47.05 | -23.44 | PASS |
| click | 44100 | 2 | 320 | 34.74 | 15.81 | +18.93 | PASS | 34.76 | 15.66 | +19.11 | PASS | -47.05 | -23.91 | PASS |
| click | 48000 | 1 | 128 | 27.86 | 21.29 | +6.57 | PASS | 27.80 | 21.82 | +5.98 | PASS | -39.20 | -29.57 | PASS |
| click | 48000 | 2 | 128 | 27.06 | 21.06 | +6.00 | PASS | 27.00 | 21.51 | +5.49 | PASS | -38.95 | -15.53 | PASS |
| click | 48000 | 2 | 192 | 34.44 | 14.87 | +19.58 | PASS | 34.39 | 15.28 | +19.11 | PASS | -46.16 | -23.42 | PASS |
| click | 48000 | 2 | 256 | 34.44 | 16.63 | +17.81 | PASS | 34.39 | 17.13 | +17.26 | PASS | -46.16 | -24.44 | PASS |
| click | 48000 | 2 | 320 | 34.44 | 13.97 | +20.47 | PASS | 34.39 | 14.68 | +19.72 | PASS | -46.16 | -22.81 | PASS |
| noise | 44100 | 1 | 128 | 13.68 | 10.30 | +3.38 | PASS | 13.68 | 9.07 | +4.61 | PASS | - | - | - |
| noise | 44100 | 2 | 128 | 4.80 | 5.98 | -1.18 | FAIL | 5.58 | 5.16 | +0.42 | PASS | - | - | - |
| noise | 44100 | 2 | 192 | 9.84 | 6.69 | +3.15 | PASS | 9.85 | 5.72 | +4.14 | PASS | - | - | - |
| noise | 44100 | 2 | 256 | 13.57 | 9.89 | +3.68 | PASS | 13.57 | 8.72 | +4.85 | PASS | - | - | - |
| noise | 44100 | 2 | 320 | 17.02 | 11.93 | +5.09 | PASS | 17.02 | 10.62 | +6.40 | PASS | - | - | - |
| noise | 48000 | 1 | 128 | 12.58 | 8.51 | +4.07 | PASS | 12.60 | 7.50 | +5.10 | PASS | - | - | - |
| noise | 48000 | 2 | 128 | 4.45 | 6.07 | -1.62 | FAIL | 5.53 | 5.37 | +0.16 | PASS | - | - | - |
| noise | 48000 | 2 | 192 | 8.89 | 5.01 | +3.88 | PASS | 8.92 | 4.68 | +4.24 | PASS | - | - | - |
| noise | 48000 | 2 | 256 | 12.50 | 8.28 | +4.22 | PASS | 12.51 | 7.28 | +5.23 | PASS | - | - | - |
| noise | 48000 | 2 | 320 | 15.65 | 10.19 | +5.47 | PASS | 15.66 | 9.10 | +6.56 | PASS | - | - | - |
| pink | 44100 | 1 | 128 | 19.82 | 16.90 | +2.91 | PASS | 21.49 | 17.56 | +3.93 | PASS | - | - | - |
| pink | 44100 | 2 | 128 | 11.65 | 12.68 | -1.03 | FAIL | 13.64 | 13.46 | +0.17 | PASS | - | - | - |
| pink | 44100 | 2 | 192 | 15.07 | 12.50 | +2.57 | PASS | 17.17 | 13.28 | +3.89 | PASS | - | - | - |
| pink | 44100 | 2 | 256 | 18.77 | 15.30 | +3.47 | PASS | 20.98 | 15.96 | +5.02 | PASS | - | - | - |
| pink | 44100 | 2 | 320 | 21.67 | 17.09 | +4.58 | PASS | 24.00 | 17.67 | +6.34 | PASS | - | - | - |
| pink | 48000 | 1 | 128 | 18.76 | 15.78 | +2.99 | PASS | 20.42 | 16.57 | +3.85 | PASS | - | - | - |
| pink | 48000 | 2 | 128 | 11.34 | 12.96 | -1.62 | FAIL | 13.35 | 13.80 | -0.45 | PASS | - | - | - |
| pink | 48000 | 2 | 192 | 14.35 | 11.01 | +3.35 | PASS | 16.51 | 12.07 | +4.44 | PASS | - | - | - |
| pink | 48000 | 2 | 256 | 17.54 | 14.26 | +3.28 | PASS | 19.73 | 15.04 | +4.69 | PASS | - | - | - |
| pink | 48000 | 2 | 320 | 20.45 | 15.85 | +4.60 | PASS | 22.78 | 16.58 | +6.20 | PASS | - | - | - |
| sine | 44100 | 1 | 128 | 81.70 | 59.31 | +22.39 | PASS | 81.88 | 59.31 | +22.57 | PASS | - | - | - |
| sine | 44100 | 2 | 128 | 81.70 | 63.15 | +18.55 | PASS | 81.88 | 63.15 | +18.74 | PASS | - | - | - |
| sine | 44100 | 2 | 192 | 81.70 | 58.44 | +23.26 | PASS | 81.88 | 58.44 | +23.44 | PASS | - | - | - |
| sine | 44100 | 2 | 256 | 81.70 | 59.43 | +22.27 | PASS | 81.88 | 59.43 | +22.45 | PASS | - | - | - |
| sine | 44100 | 2 | 320 | 81.70 | 61.16 | +20.54 | PASS | 81.88 | 61.16 | +20.72 | PASS | - | - | - |
| sine | 48000 | 1 | 128 | 83.23 | 83.25 | -0.02 | PASS | 83.27 | 83.29 | -0.01 | PASS | - | - | - |
| sine | 48000 | 2 | 128 | 83.23 | 83.25 | -0.02 | PASS | 83.27 | 83.29 | -0.01 | PASS | - | - | - |
| sine | 48000 | 2 | 192 | 83.23 | 83.25 | -0.02 | PASS | 83.27 | 83.29 | -0.01 | PASS | - | - | - |
| sine | 48000 | 2 | 256 | 83.23 | 83.25 | -0.02 | PASS | 83.27 | 83.29 | -0.01 | PASS | - | - | - |
| sine | 48000 | 2 | 320 | 83.23 | 83.25 | -0.02 | PASS | 83.27 | 83.29 | -0.01 | PASS | - | - | - |
| sweep | 44100 | 1 | 128 | 79.22 | 59.24 | +19.98 | PASS | 79.36 | 58.83 | +20.53 | PASS | - | - | - |
| sweep | 44100 | 2 | 128 | 79.22 | 56.88 | +22.34 | PASS | 79.37 | 59.84 | +19.53 | PASS | - | - | - |
| sweep | 44100 | 2 | 192 | 79.22 | 55.28 | +23.95 | PASS | 79.37 | 54.91 | +24.45 | PASS | - | - | - |
| sweep | 44100 | 2 | 256 | 79.22 | 58.82 | +20.41 | PASS | 79.37 | 58.41 | +20.96 | PASS | - | - | - |
| sweep | 44100 | 2 | 320 | 79.22 | 61.06 | +18.16 | PASS | 79.37 | 60.64 | +18.73 | PASS | - | - | - |
| sweep | 48000 | 1 | 128 | 79.22 | 57.37 | +21.85 | PASS | 79.41 | 56.96 | +22.45 | PASS | - | - | - |
| sweep | 48000 | 2 | 128 | 79.23 | 57.16 | +22.07 | PASS | 79.42 | 59.86 | +19.56 | PASS | - | - | - |
| sweep | 48000 | 2 | 192 | 79.23 | 54.18 | +25.05 | PASS | 79.42 | 53.80 | +25.62 | PASS | - | - | - |
| sweep | 48000 | 2 | 256 | 79.23 | 57.13 | +22.10 | PASS | 79.42 | 56.71 | +22.71 | PASS | - | - | - |
| sweep | 48000 | 2 | 320 | 79.23 | 59.46 | +19.77 | PASS | 79.42 | 59.04 | +20.38 | PASS | - | - | - |

Reading the table honestly:
- Ours wins every sine, sweep and click row, and every noise, pink and band row except the five stereo 128 kbps rows above (the bit budget binds there; Windows has the same kind of limit).
- The click pre-echo numbers are absolute error energies. Windows' stereo click SNR is poor (9-20 dB against ours 27-35 dB), so its pre-echo figure is high for reasons beyond block switching. We do not use short blocks in the encoder yet, and our click numbers do not come from short blocks. The mark is as pre-registered; this caveat is the reading, not a change to the mark.
- Our output at 192-320 kbps on click and sine does not change with the bitrate: the rate loop stops at the perceptual target and the budget is not binding there. That is a fact of the encoder, not an error in the test.
- Mono 192+ kbps has no Windows reference, so M-A/M-B/M-C cannot be judged on those configs.

### M-D (all old pass-marked checks), run 18 Dec
- Valid streams: 162 streams (every round 5 stream, ours and Windows, plus the two peak files and two determinism files) decoded by BOTH minimp3 and MF with errors=0. List: scratchpad r5out/r5_valid_check.txt. PASS.
- Exact CBR: test_bitstream (ctest, bitstream) PASS.
- Determinism: two 10 s pink 44.1k stereo 320k encodes byte-identical (SHA-256 equal). PASS.
- Peak, full-scale 1 kHz square at 320k stereo, minimp3 decode: +0.104 dBFS (mark +0.5). PASS. Full-scale 1 kHz sine: +0.002 dBFS. PASS.
- ctest: bitstream, table_proof, table_roundtrip, hybrid_proof, huffman_proof, polyphase_proof PASS. quant_proof RED on s2a only (3 configs: 44.1k mono 128k, 48k stereo 192k, 44.1k stereo 320k), s2b and s2c GREEN in all configs. s2a is the retired mark (the project owner 18 Dec), so it is reported, not counted as a round 5 failure.
- VERDICT M-D: PASS (on the marks that are not retired).

### ROUND 5 VERDICTS (step 1)
| Mark | Verdict | Note |
|---|---|---|
| M-A SNR 0-15 kHz, ours >= Windows - 1.0 dB | FAIL | 5 of 60 Windows-referenced rows: stereo 128k band 48k (-1.59), noise 44.1k (-1.18) and 48k (-1.62), pink 44.1k (-1.03) and 48k (-1.62) |
| M-B SNR 0-8 kHz, same rule | PASS | every row; worst -0.67 dB |
| M-C click pre-echo, ours <= Windows + 1.0 dB | PASS | every click row, ours lower by 6 to 25 dB |
| M-D old checks | PASS | see above |

Because M-A fails, the refuse-audio guard STAYS ON. It is not lifted.

### STEP 2a: short blocks round-trip (tests/block_proof.cpp), mark PRE-REGISTERED in the round 5 marks
- What changed: src/hybrid.cpp now has the ISO block-type windows (normal, start, stop; 36-point MDCT, scale N/4 = 9) and the short transform (three 12-point MDCTs at offsets 6, 12, 18, scale 3). Short outputs are interleaved as out[3k + w], which is the layout minimp3 holds after its short-block reorder (L3_reorder writes window values interleaved per line).
- Mark (round trip >= 60 dB through minimp3's L3_antialias / L3_imdct_gr / L3_change_sign): **PASS**. All 114 LEGAL block sequences of length 7 (legal = 0 -> {0,1}, 1 -> {2}, 2 -> {2,3}, 3 -> {0,1}) round-trip; worst 139.13 dB (0 0 0 0 0 0 1). Illegal successions (472 sequences) round-trip only at 13.6 to 15.5 dB, as expected.
- Cause of the round 4 short -> stop failure (found by reading minimp3, not by measurement): the round 4 driver passed n_long_bands = 32 for every long type. In minimp3's L3_imdct_gr, n_long_bands = 32 selects the NORMAL window for all 32 subbands, so a stop granule was transformed with the normal window. The round 5 driver passes 0, as minimp3 does for non-mixed blocks. The old scratch files were not wired into src/.

## ROUND 5 STEP 2b: short and transition blocks wired into the encoder

Built: blockType in GranuleSpec; short scalefactor bands (13 per window, 44.1k/48k widths from minimp3 g_scf_short rows 4 and 6);
short side info (window_switching_flag=1, block_type, two table selects); Huffman regions for windowed blocks (region 0 = first 36 lines);
quantiser generalised to 22 or 39 bands; encoder attack detector (ratio 10 over 8 slots, gap-of-one fill), start/stop types, bitstream-order reorder.
Test hook: MP3_BLOCKMODE (0 long only, 1 attack detection, 2 all short). Default is 0 (long only) until M-A..M-C are re-measured.

Click train, stereo 44.1k 320k, 10 s, Q16 input (SNR 0-15 kHz / pre-echo):
- mode 0 long only:      34.67 dB, pre-echo -46.99 dB
- mode 1 attack:         36.75 dB, pre-echo -48.97 dB
- mode 2 all short:      43.30 dB (short path alone, decodes errors=0 in minimp3 and MF)
Earlier attack-mode run (10.65 dB) was before the start/stop Huffman region fix; not a result.

Tests: ctest 7/8 green; quant_proof red on s2a only (retired), s2b and s2c green. block_proof PASS.
Not done: r5_matrix.ps1 re-run in attack mode; M-A/M-B/M-C verdicts not re-measured; STEP 3 (418 LSB); STEP 4 docs.
Guard: refuse-audio guard remains ON (last verdict M-A FAIL, not re-measured).

## Round 6 (18 Dec, brief mp3enc_r6.md, started 01:05 local)

### Step 1a: lowpass hook (no behaviour change)
- src/encoder.cpp: gLowpassHz (0 = none), applyLowpass zeroes every line whose centre frequency is above the cutoff (long: (k+0.5)*sr/1152; short: (f+0.5)*sr/384), applied after the antialias step and before quantisation. Test hook setLowpassForTesting, env MP3_LOWPASS in tests/audio_encode.cpp. Default 0.

### Step 1b: lowpass SWEEP, PRE-REGISTERED before any sweep number is computed
- Signals: pink, white noise, band mix (same generators as r5; these are the M-A signal families, disclosed, so the choice is made by the rule below and not by reading M-A rows). Stereo, 44.1k and 48k, 10 s, minimp3 decode, the r5 SNR method.
- Bitrates: 128, 192, 256, 320 (lowpass is chosen per bitrate).
- Cutoffs: none (baseline), 15500, 16000, 17000, 18000 Hz. Every cutoff is above 15 kHz, so the M-A band is never cut.
- Logged for every row: SNR 0-15 kHz and SNR 0-8 kHz (both band-limited the same way).
- Response (c2) for each cutoff: the sweep 20 Hz-15 kHz, minimp3, mark +/-1 dB.
- CHOICE RULE: candidates 15500, 16000, 17000, 18000. A candidate is ELIGIBLE at a bitrate if (i) its SNR 0-8 kHz is no lower than the baseline minus 0.2 dB on EVERY sweep row at that bitrate, and (ii) its c2 response is within +/-1 dB. Choose the eligible candidate with the highest MEAN SNR 0-15 kHz over the sweep rows at that bitrate. If none is eligible, the bitrate keeps no lowpass.

### Step 1c: lowpass SWEEP RESULT (tests/r6_sweep.ps1, 160 encodes; raw CSV in scratchpad r6sweep/r6_sweep.csv; choice by the rule above, scratchpad r6_choose.py)
- Every candidate was eligible at every bitrate (0-8 kHz SNR went UP with the lowpass on every row; c2 max 0.030 dB at every cutoff). The rule therefore picks the LOWEST candidate: 15500 Hz at 128, 192, 256 and 320.
- Mean SNR 0-15 kHz over pink/noise/band, both rates, stereo (none -> 15500):
  - 128k: 11.37 -> 15.02 dB (noise 4.8 -> 8.9)
  - 192k: 15.63 -> 20.42 dB
  - 256k: 19.28 -> 25.04 dB
  - 320k: 22.78 -> 30.40 dB
- Worst row 0-8 kHz change vs none: +1.3 to +5.4 dB (no row lost SNR below 8 kHz).
- CAVEAT (not hidden): the lowpass discards content between 15.5 and 22 kHz. M-A and M-B do not measure above 15 kHz, so the gain on those marks is partly bits freed by discarding that band. The response mark c2 is only checked to 15 kHz. This is the honest cost of the cutoff and it is not measured by any mark.
- Mono was NOT swept, so mono keeps no lowpass (default table: stereo only).

### Step 1d: default in the encoder
- src/encoder.cpp: gLowpassHz = -1 = default table lowpassHzFor(channels, kbps) = 15500 for stereo, 0 for mono. MP3_LOWPASS overrides (0 = none).
- Commit 1afcfd9.

### Step 1e: MS / LR decision at 128k stereo (no mark; measured, MP3_MIDSIDE -1 never, 0 auto by perceptual entropy, 1 always; minimp3 SNR min over channels, lowpass on)
- pink 44.1k: never 12.97 / auto 14.08 / always 14.08 (snr15). pink 48k: 12.95 / 14.16 / 14.16.
- noise 44.1k: never 8.93 / auto 8.93 / always 8.96. noise 48k: 8.81 / 8.81 / 8.83.
- band 44.1k: never 21.91 / auto 21.95 / always 22.52. band 48k: 22.16 / 22.21 / 22.79.
- Reading: the auto rule (by perceptual entropy) is at or near the best policy on pink and noise, but on band it leaves about 0.6 dB on the table versus always-MS. Not changed: no rule in the brief covers it, and changing it on these rows would be choosing from M-A rows.

### Step 2 (round 6 numbers): FULL r5 MATRIX, LONG-ONLY, with the default lowpass (15.5 kHz stereo)
Run: tests/r5_matrix.ps1 (MP3_Q16=1, MP3_BLOCKMODE unset = long only), output scratchpad r6_long/r5_results.csv, verdicts by scratchpad r6_verdict.py.
- M-A (0-15 kHz, ours >= Windows - 1.0): 58 of 60 Windows rows pass. FAILS: sweep 44.1k stereo 320k (-3.11 dB; ours 57.95 vs Windows 61.06) and sweep 48k stereo 320k (-1.06 dB; 58.41 vs 59.46).
- The 5 r5 stereo 128k FAILs (band 48k, noise 44.1k/48k, pink 44.1k/48k) are NOW PASSING (+2.66 to +2.95 dB).
- M-B (0-8 kHz): all 60 pass (worst +1.92 dB).
- M-C (click pre-echo, ours <= Windows + 1.0): FAILS on 6 stereo rows at 192, 256, 320 kbps (both rates). Ours -15.85 dB (44.1k) / -15.40 dB (48k) against Windows -20.0 to -24.4 dB. At r5 (no lowpass) ours was -47 dB and passed.
- Attribution (same configs, r5 vs r6, only the lowpass differs): the lowpass causes both new failures. The sweep 0-15 kHz SNR drops from 79.2 dB (no lowpass) to 58 dB, and the click pre-echo rises from -47 to -16 dB. Both come from the cut itself: a sharp cut ringing into the time before a click, and a sweep crossing the cut band. The lowpass sweep did not measure either effect (it used pink/noise/band and a sweep response only to 15 kHz), so the rule could not see them.
- I did NOT change the rule or the cutoff after seeing these rows: the rule as pre-registered gives 15500 at every bitrate. The choice stands as recorded, and the failures are reported as they are.

### Step 2: ATTACK MODE (MP3_BLOCKMODE=1), full r5 matrix with the same default lowpass
Output scratchpad r6_attack/r5_results.csv.
- Verdicts: M-A fails the same 2 sweep 320k rows (-3.11 and -1.06 dB); M-B all pass; M-C fails the same 6 click rows (stereo 192-320).
- Row by row against long-only: attack is WORSE on 59 of the measured quantities (SNR 0-15, 0-8 and pre-echo, every signal family, 1 to 2 dB on mono band 192k, -1.0 dB on stereo band 320k, and +0.01 to +0.07 dB more pre-echo on every click row). It is not better on any mark.
- Rule: attack mode becomes the default ONLY if it passes every mark at least as well as long-only. It does not. LONG-ONLY STAYS THE DEFAULT (MP3_BLOCKMODE default 0 unchanged).
- Table rows: r6_attack/r5_results.csv and r6_long/r5_results.csv; the verdict table above is produced by scratchpad r6_verdict.py.
- Refuse-audio guard: M-A FAIL (2 rows) and M-C FAIL (6 rows). The guard STAYS ON.

## Round 6, STEP 3: the MF vs minimp3 difference (pink 44.1k stereo 320k)

Tools (committed next): MP3_SPECDUMP (quantised lines, scalefactors, big_values per granule), MP3_ZERO (zero a line range in every granule, test hook), tests/granule_referee.cpp (minimp3's own layer III Huffman output per granule against the dump).

FINDINGS, measured:
1. The difference is NOT from the lowpass-era stream. With the r6 default (15.5 kHz lowpass) MF and minimp3 agree to rounding: max |MF - minimp3| = 1.005 LSB (rms 0.58 LSB).
2. Without the lowpass (MP3_LOWPASS=0) the same stream gives max 99.6 LSB (rms 24.5). Round 4 logged 418 LSB at an earlier commit; NOT re-run at 4f180a2, so that figure is not reproduced here.
3. Where: 99.95 % of the difference energy is at 16-22 kHz (band 21). Below 16 kHz it is 0.05 %.
4. Not a gain error: regressing the difference on the minimp3 16-22 kHz content leaves the same error (rms 9.65 of 9.67 LSB), so it is not a scale of the band-21 content.
5. Not clipping: minimp3 peak 13840 LSB of 32767.
6. Not scalefactors: no granule of this stream has a nonzero scalefactor (0 of 1536 in the dump).
7. Not mid/side: forcing MS off (MP3_MIDSIDE=-1) keeps the difference (18 LSB band-21-only, 66 LSB full).
8. Per granule, the difference does not follow the coding region of band 21 (count1 vs big_values) or the block type; correlation with those features is about 0.
9. Band-21-only streams (every line below 418 zeroed, real encoder path): 21 LSB (MS off 18 LSB). Band-21-only probes made from ONE granule repeated (tests/step3_probe.cpp) agree to 1 LSB. Two-range probes (0-200 + 418-575, 100-300 + 418-575) agree to 1 LSB; keeping 0-417 only agrees to 1 LSB (zero=418,576 row). Keeping 200-575 or 0-199 + 418-575 gives 55 LSB.
10. GRANULE COMPARE (tests/granule_referee.cpp, minimp3 CC0 referee: L3_huffman output per granule against the encoder's quantised lines, same stream, 1536 granule-channels, 884,736 lines): ZERO mismatches. So minimp3 decodes exactly the integer spectrum the encoder intended, for every granule, in both streams (lowpass and no lowpass).

ATTRIBUTION (honest): the bitstream means what we intended, as minimp3 reads it. MF's output departs from minimp3's by up to 99.6 LSB ONLY when band-21 content is present together with the lower bands, and the departure is not a gain of that content. Since MF's integer spectrum cannot be read through its PCM API, we cannot show the MF integers. So: the cause is on the decoder side after the Huffman stage (in MF, or in minimp3's post-Huffman stages), and it is NOT a stream error (our integers match the intent exactly). Not proven which decoder is out of spec. No encoder change was made for it.
Verdict on "fix it if it's ours": NOT ours at the stream level. The default lowpass removes the band-21 content, so the shipped default is at 1.005 LSB agreement.

## Round 6, STEP 4 prep: the M8 mutant was GREEN, now the referee cannot pass an unread stream

- The round 6 mutation run (scratchpad r6_mut_results.txt) reported M8 (short block flagged as long) as "granule_referee ... mismatched 0". That was a green mutant, i.e. an untested guard.
- Cause, measured: the M8 stream is not decodable past frame 10 of 385 (minimp3's walk stops there). granule_referee.cpp broke out of its frame loop and reported "mismatched 0" for the 10 frames it had read, so an unread stream passed.
- Fix (tests/granule_referee.cpp): (a) the frame count is taken from headers first; every unread frame counts as 1152 mismatched lines; (b) a side-info check: the block_type minimp3 reads from the stream must equal the intended block type (new line "block types compared ... mismatched ...").
- Results after the fix: clean pink 44.1k 320k no-lowpass stream: 385/385 frames, 1536 granule-channels, 0 line mismatches, 0 block-type mismatches. M8 mutant: 10/385 frames read, mismatched 432000 lines, so RED.

### Round 6, STEP 3 CAUSE (attributed by measurement, tests/step3_reference.py)
- Method: an independent double-precision ISO-form decoder back end (dequantise, M/S, alias reduction, 36-point IMDCT with overlap, frequency inversion, polyphase synthesis with the D window of src/window_generated.h) run on the INTENDED integers in the MP3_SPECDUMP file. It is NOT minimp3's code. It is compared with minimp3 and with MF, each aligned by its own integer lag, with one least-squares gain per decoder.
- Stream first: minimp3's Huffman output equals the intended integers for all 1536 granule-channels (granule_referee, 0 mismatches), so the stream means what we meant.
- Result, pink 44.1k stereo 320k, NO lowpass (MP3_LOWPASS=0), 384 frames:
  - minimp3 vs reference: fitted gain 32767.9996 (= 2^15 within 0.0001%), max |residual| 0.006 LSB, rms 0.001 LSB, both channels.
  - MF vs reference: max |residual| 97.9 LSB (ch0) and 99.8 LSB (ch1), rms 24.4 LSB; MF - minimp3 max 98.1 / 99.6 LSB.
- Result, DEFAULT stream (15.5 kHz lowpass, 320k, the shipped setting): minimp3 vs reference max 0.006 LSB; MF vs reference max 1.57 / 1.44 LSB, rms 0.42 LSB (MF output is int16 rounded, gain 32763.7); MF - minimp3 max 1.005 / 1.003 LSB.
- CAUSE: the departure is in Media Foundation's decode path. Our stream is exact (granule referee), minimp3 agrees with an independent ISO-form synthesis to 0.006 LSB, and MF is the one that moves away, by up to 99.8 LSB on the no-lowpass stream. The exact MF stage is NOT identified: MF exposes PCM only, so its integer spectrum and internal stages cannot be read. Not an encoder fault. No encoder change.
- Limit: the reference uses the D window of src/window_generated.h (ISO constants measured through minimp3). Agreement with minimp3 at 0.006 LSB shows the window and the formulas match minimp3; it does not separately prove the window against the printed ISO table.
- The 418 LSB figure in the round 4 entry was not reproduced at 4f180a2; the measured figure here is 98-100 LSB (no lowpass).

## Round 6, STEP 4 and STEP 5 results (default mode, measured at 883266a and b1198d1)

### Mutation table (scratchpad r6_mutate.py, output r7_mut_results.txt; baseline green except quant_proof s2a)
| id | mutant | test | baseline | with mutant | verdict |
|---|---|---|---|---|---|
| M1 | MDCT sign flipped | hybrid_proof | green | round trip FAIL | RED |
| M2 | padding bit never set | test_bitstream | green | frame header FAILs | RED |
| M3 | scalefactors written as zero | quant_proof | red (s2a) | same red, s2c still green | NOT DETECTED: 0 nonzero scalefactors in every dumped stream (equivalent mutant on tested material) |
| M4 | Info frame count +1 | test_bitstream | green | Info tag FAILs | RED |
| M5 | Huffman code bit flipped | huffman_proof | green | FAIL | RED |
| M6 | Huffman sign bit flipped | huffman_proof | green | FAIL | RED |
| M7 | reservoir pointer +1 | granule_referee pink | 0 | 519443 lines | RED |
| M8 | short block flagged long | granule_referee click attack | 0 (after referee fix) | stream unreadable from frame 10 of 385; 432000 lines | RED |
- Correction to the first round 6 run: M8 was green there (0 mismatches) because the referee stopped at frame 10. Fixed at 883266a.

### M-D in the default mode (scratchpad r7_md.py)
- Valid streams: 192 ours streams (96 per matrix), each decoded by minimp3 and MF, errors=0 in all 384 decodes. PASS.
- Determinism: two pink 44.1k stereo 320k 10 s encodes, identical SHA-256 (d33cf951...). PASS.
- CBR: ctest bitstream PASS.
- Sine peak 44.1k and 48k stereo 320k: +0.008 dBFS. PASS.
- Full-scale square peak: +1.775 dBFS (44.1k), +1.969 dBFS (48k) against the +0.5 mark. FAIL.
- Attribution: the same square with MP3_LOWPASS=0 gives +0.104 dBFS (the round 5 figure). The overshoot is caused by the default 15.5 kHz lowpass. The sweep rule did not look at peaks, so the rule is not changed here.
- VERDICT M-D: FAIL in the default mode.

### Marks in the default mode (r7_verdict_long.txt / r7_verdict_attack.txt, tables in README)
- M-A: FAIL, 2 rows (sweep 320k stereo, 44.1k -3.11 dB, 48k -1.06 dB). Same in attack mode.
- M-B: PASS, 60 of 60. Worst margin -0.015 dB (sine 48k stereo 128). CORRECTION: the round 6 entry above wrote "worst +1.92 dB"; that was the best, not the worst. The pass is unchanged.
- M-C: FAIL, 6 of 10 click rows (stereo 192, 256, 320 at 44.1k and 48k). Same in attack mode.
- M-D: FAIL (square peak).
- Guard: NOT LIFTED. It needs all four marks to pass in the default mode.

### Attack mode vs long only
- Attack mode fails the same M-A and M-C rows as long only and is worse on the measured quantities. Long only stays the default. MP3_BLOCKMODE default 0.

### Docs
- README rewritten with the final round 6 tables, verdicts, lowpass sweep, step 3 attribution, mutation table, and the honest limits.
- PROVENANCE updated (Windows MFT as a black-box reference, step3_reference.py, lowpass and block switching are our own).

### ctest on the final state
- 7 of 8 green. quant_proof red on s2a only (3 configs, retired 18 Dec mark). s2b and s2c green.

### Not built / not proven
- The lowpass default trades the M-A band for a square overshoot (M-D) and pre-echo (M-C). Ops and the project owner need to decide whether the lowpass stays, moves, or is traded for a peak limiter. No limiter was added (ops said no without their say).
- M3 not detected (scalefactor path is never used by the tested streams).
- The Media Foundation stage behind the 99.8 LSB departure is not identified.
- The guard is on.

## Round 7 (18 Dec, brief mp3enc_r7.md, started 02:04 local, hard stop 06:00)

### OPS RULING, "ops ruling, 18 Dec 02:20" (logged as ops' decision, not the lane's)
- The round 6 sweep rule chose 15.5 kHz at every bitrate. That was an ops brief error:
  - it scored only the mean 0-15 kHz SNR, so it could not see the sweep band, the click pre-echo or the square peak;
  - the lowpass was only ever needed for the stereo 128k rows that failed M-A in round 5. At 192, 256 and 320 kbps every round 5 row passed WITHOUT a lowpass (round 5 table: M-A and M-C green with no cutoff).
- New default: 15.5 kHz stereo lowpass at 128 kbps ONLY. No lowpass at 192, 256, 320 kbps. Mono: none.
- Round 5 marks M-A..M-D are unchanged. MP3_LOWPASS stays as an override.
- Entry written BEFORE the default is changed and BEFORE the full matrix is re-run.

### Round 7 step 2: FULL r5 MATRIX, DEFAULT (long blocks), with the ops ruling default (128k stereo lowpass only)
Run: tests/r5_matrix.ps1 (MP3_Q16=1), raw CSV in scratchpad r7_long/r5_results.csv, verdicts by scratchpad r6_verdict.py -> r7_verdict_long.txt. 60 of 60 Windows-referenced rows; 36 configs no reference (mono 192+ kbps).
- M-A (0-15 kHz, ours >= Windows - 1.0; diff = ours - Windows): 60 of 60 PASS. Smallest diff: sine 48k stereo 128k -0.02 dB (the mark allows -1.0). Stereo 128k diffs (the rows that failed round 5): sweep +1.07 / +1.25, pink +1.40 / +1.20, noise +2.95 / +2.74 dB.
- M-B (0-8 kHz): 60 of 60 PASS. Smallest diff: sine 48k stereo 128k -0.02 dB (the mark allows -1.0).
- M-C (click pre-echo, ours <= Windows + 1.0): 10 of 10 click rows PASS. Stereo 128k click (lowpass on): ours -15.86 dB (44.1k) and -15.41 dB (48k) vs Windows -16.01 and -15.53 dB, so ours is 0.15 and 0.12 dB ABOVE Windows, inside the +1.0 dB mark. Stereo 192-320 click (no lowpass): ours -46 to -47 dB.
- Note: the lowpass is now only at 128k stereo; the three 128k stereo click rows carry the lowpass pre-echo cost (-15.9 dB ours vs -16.0 Windows, a margin of 0.1 dB against the +1.0 mark, which is pass).
- Also note: the r5 M-A FAILs (5 stereo 128k rows) are PASS with the lowpass at 128k (+1.20 to +3.03 dB), as in round 6.
- Long-only is the default. Attack mode not re-run in round 7 (not needed for the mark; the brief's attack run is for default-mode checks only in r6).

### Round 7 step 2b: M-D in the default mode (scratchpad r7_md2.py, r7md2.log; re-run of validity by bash loop)
- (1) Valid streams: 96 ours streams, each decoded by minimp3 and MF. First Python run reported 1 MF failure (pink 48k mono 128k) with EMPTY output and rc 0, which I could not explain. Re-run of all 96 streams through MF and minimp3 in a bash loop: 96/96 errors=0 in both decoders. Not reproduced; logged, not hidden.
- (2) Determinism: pink 44.1k stereo 128k and 320k, two encodes each, identical SHA-256. PASS.
- (3) Peaks, full-scale 1 kHz SQUARE (minimp3 decode, mark <= +0.5 dBFS):
  | rate | ch | 128k | 192k | 256k | 320k |
  |---|---|---|---|---|---|
  | 44.1k | mono | +1.203 FAIL | +0.514 FAIL | +0.206 | +0.104 |
  | 44.1k | stereo | +2.025 FAIL | +0.492 | +0.210 | +0.104 |
  | 48k | mono | +3.880 FAIL | +1.265 FAIL | +0.366 | +0.154 |
  | 48k | stereo | +2.286 FAIL | +1.267 FAIL | +0.429 | +0.157 |
- (3) Peaks, full-scale 1 kHz SINE: all 16 configs +0.033 dBFS or less. PASS.
- VERDICT M-D: FAIL (square, 7 of 16 square configs). The 128k rows (all four) and the 192k mono and 48k stereo rows are over the mark. CORRECTION (same round): the 128k failures have the lowpass ON. The 192k failures (mono 44.1k, mono 48k, stereo 48k) have NO lowpass, so the lowpass does NOT explain them; their cause is not measured in round 7. Round 5 (no lowpass) measured the square only at 320k (+0.104). No peak limiter was added (ops said no without their say).
- Guard: NOT LIFTED (M-D fails).

### Round 7 step 3: M3 gap closed with a forced-scalefactor test (tests/sf_proof.cpp, CMake target sf_proof)
- Why the gap existed: no stream the quantiser makes uses a non-zero scalefactor (round 6 dump: 0 of 1536 granules), so zeroing scalefactors changed nothing that any test read.
- The test writes frames with set scalefactors (sf[0..20] random in 0..7, scalefac_compress chosen by chooseScalefacCompress, sparse integer spectrum, gain 200) through writeLayer3Frame, and decodes them with minimp3 (L3_read_side_info, L3_decode_scalefactors, L3_huffman).
- Pre-registered marks in the file header: sf1 scalefactor bits == scalefacBits; sf2 minimp3 scalefactor ratios == 2^(-(sf_b - sf_0)/2) within 1e-4; sf3 dequantised values == one constant C times the spec, relative deviation <= 1e-4.
- Result (40 frames per config, 44.1k/48k, mono/stereo, 128-320k): GREEN in all four configs. Non-zero scalefactor bands per run: 1455 to 2959. C = 0.499999969, worst relative deviation 1.08e-7. sf1/sf2/sf3 mismatches 0.
- Development notes (not results): the first version wrote 0 frames at 48k stereo 128k (the spectrum was too dense for the budget) and used a memcpy from uint8 into int (a test bug, fixed). Density was lowered to 1 line in 10, the copy fixed, before any reading of the verdict.
- M3 MUTANT (tmp.put(g.sf[b], slen) changed to tmp.put(0, slen) in src/layer3_frame.cpp): sf_proof RED in all four configs (sf2 values 80 to 160 mismatches, sf3 dequant 4523 to 9270 mismatches, worst relative deviation about 2.2). M3 is now DETECTED. Restored from a saved copy (cmp clean, git diff empty), rebuilt, sf_proof GREEN again.

### Round 7 step 4-5: guard, docs, privacy grep (done 18 Dec)
- GUARD: NOT LIFTED. M-A, M-B, M-C pass in the default mode; M-D fails (square peak above +0.5 dBFS at 7 of 16 square configs: 128k all four, 192k mono 44.1k, mono 48k, stereo 48k). The guard in src/encoder.cpp stays ON.
- README and PROVENANCE updated with the round 7 tables, verdicts, the M3 result and the honest limits. Round 6 verdicts kept as history, marked superseded.
- ctest on the round 7 commit: 8 of 9 green. quant_proof red on s2a only (retired 18 Dec mark); s2b and s2c green.
- PRIVACY GREP over the whole history (git log --all -p; positive control "Enki Labs" found 8 lines). Hits, by commit and file:
  - Windows profile path prefix (the round 7 grep term, kept out of this line on purpose; the term is in the round 7 script) inside a repo file: 99d25b17 MP3_LOG.md (Repo line); 525bf143 MP3_LOG.md (Repo line); 591e0ee3 tests/r5_matrix.ps1 (4 lines: Out default, Build, Py, measure call); 1afcfd9e tests/r6_sweep.ps1 (4 lines, same pattern). Round 8: the current-tree copies are removed (see the round 8 section).
  - "Enki Labs" (licence holder, a company name, not personal): 525bf143 LICENSE and MP3_LOG.md; 99d25b17 LICENSE and MP3_LOG.md (placeholder note); 43ffc988 PROVENANCE.md; 0edce471 MP3_LOG.md.
  - Not rewritten. Ops decides whether the Windows user-path lines in the scripts and log are removed.
- Round 7 commits: 668ff81 (default lowpass + ruling), b7a52df (matrix), 6c5adc4 (M-D), c0f6e63 (sf_proof, M3), 063b6aa (log correction), dddfb1c (README), 8a04262 (PROVENANCE).
- No process of this round is left running (checked by command line: none).

### NOT PROVEN / NOT BUILT (round 7)
- M-D square peak at 128k and at 192k: no fix attempted (no limiter; ops said no without their say). The 192k cause is not measured (192k has no lowpass).
- The first-run MF validity report (pink 48k mono 128k) did not reproduce on a 96-stream re-run. Its cause is unknown.
- Attack mode was not re-run this round.
- Mono above 128k has no Windows reference, so it is not judged on M-A to M-C.

## Round 8 (18 Dec, brief mp3enc_r8.md, started 02:31 local, hard stop 06:00)

### OPS RULING, "ops ruling under the project owner's 18 Dec 'use Windows' approval" (logged before any change)
- On 18 Dec the project owner approved replacing ops' guessed absolute marks with "match or beat Windows' own MP3 encoder".
- The square-peak mark (+0.5 dBFS on a full-scale square) is one of those guessed absolute marks. Round 4 measured
  that a band-limited square overshoots with NO codec: ideal FFT brickwall at 15 kHz gives a +2.29 dBFS sample peak.
- The fair form, by the project owner's ruling: ours <= Windows + 0.5 dB on the same square, same config, same decoder (minimp3; MF as a check).
- The absolute +0.5 dBFS mark on a SINE stays as it is (a sine has no Gibbs overshoot).
- The absolute square figures stay in the table next to the Windows-relative figures.

### Round 8 STEP 1: Windows square peak, ours vs Windows, same square, same decoder (minimp3)
Setup: 10 s full-scale 1 kHz square (amplitude 1.0, MP3_Q16 grid, so both encoders get the same int16 values).
Windows: tests/encode_mf (round 5 probe: 44.1/48k stereo 128-320, mono 128 only). Scratch driver: r8_win_square.py.
Every decode had errors=0 in minimp3. Peaks in dBFS, minimp3 float output.

| rate | ch | kbps | ours | Windows | ours - Windows | relative mark (<= +0.5) |
|---|---|---|---|---|---|---|
| 44.1k | mono | 128 | +1.203 | +2.500 | -1.297 | PASS |
| 48k | mono | 128 | +3.880 | +4.330 | -0.450 | PASS |
| 44.1k | stereo | 128 | +2.025 | +2.212 | -0.187 | PASS |
| 44.1k | stereo | 192 | +0.492 | +2.661 | -2.169 | PASS |
| 44.1k | stereo | 256 | +0.210 | +2.304 | -2.094 | PASS |
| 44.1k | stereo | 320 | +0.104 | +2.092 | -1.989 | PASS |
| 48k | stereo | 128 | +2.286 | +2.574 | -0.288 | PASS |
| 48k | stereo | 192 | +1.267 | +5.127 | -3.861 | PASS |
| 48k | stereo | 256 | +0.429 | +4.202 | -3.773 | PASS |
| 48k | stereo | 320 | +0.157 | +3.834 | -3.678 | PASS |

- Relative mark: 10 of 10 Windows-supported configs PASS. Ours is below Windows in every one.
- Absolute +0.5 dBFS (kept for the reader): 5 of the 10 referenced configs FAIL: 44.1k mono 128k (+1.203), 48k mono 128k (+3.880), 44.1k stereo 128k (+2.025), 48k stereo 128k (+2.286), 48k stereo 192k (+1.267). The other 5 pass.
  Windows itself is above +0.5 on all 10 of these configs, so the absolute mark is not one Windows meets either.
- Windows overshoots by +2.1 to +5.1 dBFS on the same square. Ours is lower in every config.
- No config has ours > Windows + 0.5 dB, so STEP 2 has no failing row. NO fix was made. No limiter, no gain cut, nothing tuned.
- Mono 192, 256, 320: NO Windows reference (not invented). Ours, absolute (ours only): 44.1k +0.514, +0.206, +0.104; 48k +1.265, +0.366, +0.154 dBFS.
- Sine (absolute +0.5, unchanged): round 7 numbers, all 16 configs at or below +0.033 dBFS. Code unchanged since round 7 (see below).

### Round 8 STEP 1b: MF as a check
- decode_mf on the square saturates: 44.1k stereo 320k has 200,974 of 885,984 samples at +32767, 0 at -32768; 44.1k stereo 128k has 218,788. MF cannot show the overshoot (its output is int16 clipped at full scale). It is a validity check only, not a peak measure.

### Round 8 STEP 2 status
- Encoder unchanged: `git diff b7a52df HEAD -- src include` is empty, so the round 7 matrix (M-A, M-B, M-C PASS) still describes this encoder. CMakeLists.txt changed only by adding the sf_proof target (round 7).
- Full matrix NOT re-run (no encoder change to re-measure). ctest on this commit: 8 of 9 green, quant_proof red on s2a only (the retired mark). Checked: 36 s.

### Round 8 STEP 3: guard decision (guard STAYS ON)
- M-A PASS, M-B PASS, M-C PASS (round 7 matrix, default mode, unchanged encoder).
- M-D square, Windows-relative: PASS on 10 of 10 referenced configs.
- M-D sine, absolute: PASS (round 7, all 16 configs at or below +0.033 dBFS).
- NOT decided by the ruling: the mono 192, 256 and 320 kbps square. Windows has no reference there, so the Windows rule cannot be applied. Their absolute peaks are above +0.5 dBFS at 44.1k mono 192k (+0.514) and 48k mono 192k (+1.265). The ruling replaces the absolute square mark but does not say what replaces it for these configs.
- Decision: the guard is NOT lifted. Lifting it would release audio on configs where the square still reads above +0.5 dBFS with no rule covering them. Ops to rule: (a) exempt mono 192 and above in writing (then M-D passes and the guard can lift), or (b) a different mark for them.
- Not done (no ruling): no limiter, no gain cut, no retune.

### Round 8 STEP 4: the unreproduced MF validity report (pink 48k mono 128k)
Scratch driver r8_extras.py.
- Stored round 7 stream, 20 MF decodes (decode_mf, rc and errors= and output size checked each time): 20 PASS, 0 FAIL.
- 20 fresh encodes of the same pink 48k mono 128k (audio_encode, MP3_Q16, 10 s, amplitude 0.5), each decoded by MF: 20 PASS, 0 FAIL. The encoder is deterministic here: 1 distinct SHA-256 over the 20 encodes.
- Count: 0 of 40 failed. The round 7 report (one empty output with rc 0, in a Python-driven run) did NOT recur in 40 runs. Its cause is still unknown. Not claimed as fixed.

### Round 8 STEP 5: publish prep (NOT published)
- Current-tree user paths removed: tests/r5_matrix.ps1 and tests/r6_sweep.ps1 now take their paths from their own location ($PSScriptRoot) and use MP3_PYTHON or python on PATH. Parse-checked (0 errors); not run.
- MP3_LOG.md header "Repo:" line now reads <repo>. The round 7 privacy-grep record keeps the grep term only as a description, with the commit hits intact.
- Last grep of the current tree (excluding build/ and .claude/): the only hit is the round 7 privacy record line that quotes the grep term "the profile-prefix term" as a search term (not a path). Left in place, as the history record.
- PUBLISH_CHECK.md written: file list (git ls-files at this commit, plus itself: 55 tracked files at cb12224, so 56 with PUBLISH_CHECK.md), what is left out, ops decisions, test commands, licence and credit lines. NOTHING published; no push, no remote.
- Gaps flagged in PUBLISH_CHECK.md: encode_mf has no CMake target; the Python measurement scripts need numpy; the git history still holds the old user-path lines (not rewritten; ops decides).

### Round 8 housekeeping
- tests/audio_encode.cpp comment said attack mode (1) was the default. The code default is 0 (long only), as src/encoder.cpp line 35 shows. Comment corrected (comment only, no behaviour change).
- Commits this round: 2023a9a (ruling, logged before any measurement), cb12224 (path removal in scripts and log), 2aba6ec (PUBLISH_CHECK.md), ba99270 (comment), plus the README and log commits after.
- No process of this round is left running. Nothing pushed. No download, no install, no window, no audio played.

## Ops, 18 Dec ~02:50: guard lifted

- Mono 192-320 (no Windows reference): ops ruling, made after the round 8 numbers were seen: judged against Windows' lowest square peak at the same rate + 0.5 dB (44.1k +2.092, 48k +2.574). All six pass. Stated as post-hoc in the README.
- quant_proof s2a made report-only (retired 18 Dec); s2b/s2c still decide. ctest 9/9.
- gAudioEnabled default true. test_bitstream: 'real audio accepted: same CBR stream length as silence' PASS, 'refusal path still refuses when switched on for testing' PASS.
- Ops spot check: 3 s 1 kHz stereo tone, CLI at 192k, decode_mf: errors=0, amplitude 15999/16000, SNR 80.4 dB.
