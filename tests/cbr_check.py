"""Checks CBR framing of an MPEG-1 Layer III stream: walks every frame header, checks bitrate,
sample rate and frame length, and checks that the total of audio frames equals the CBR target
(the floor-accounting rule means the total may differ from exact by less than one slot).
Usage: cbr_check.py stream.mp3 kbps rate"""
import sys

BR = {1: 32, 2: 40, 3: 48, 4: 56, 5: 64, 6: 80, 7: 96, 8: 112, 9: 128, 10: 160, 11: 192, 12: 224, 13: 256, 14: 320}
SR = {0: 44100, 1: 48000, 2: 32000}


def walk(data):
    pos, out = 0, []
    while pos + 4 <= len(data):
        h = int.from_bytes(data[pos:pos + 4], "big")
        if (h >> 21) & 0x7FF != 0x7FF:
            raise SystemExit(f"lost sync at byte {pos}")
        kbps = BR[(h >> 12) & 0xF]
        rate = SR[(h >> 10) & 0x3]
        pad = (h >> 9) & 1
        size = 144000 * kbps // rate + pad
        out.append((pos, kbps, rate, pad, size))
        pos += size
    return out, pos, len(data)


def main():
    data = open(sys.argv[1], "rb").read()
    kbps_t, rate_t = int(sys.argv[2]), int(sys.argv[3])
    frames, end, total = walk(data)
    bad = [f for f in frames if f[1] != kbps_t or f[2] != rate_t]
    audio = frames[1:]  # frame 0 is the Info frame
    exact = len(audio) * 144000 * kbps_t / rate_t
    got = sum(f[4] for f in audio)
    pads = sum(f[3] for f in audio)
    print(f"frames {len(frames)} (1 Info + {len(audio)} audio), bytes walked {end} of {total}")
    print(f"bitrate/rate mismatches {len(bad)}; padded audio frames {pads}")
    print(f"audio bytes {got}, CBR target {exact:.3f}, difference {got - exact:+.3f} bytes")
    # The Info tag (frame 0) must agree with the stream: its frame count is the audio frame count
    # and its byte count is the whole file. A truncated file fails here even if it ends on a frame boundary.
    side = 17 if (data[3] >> 6) == 3 else 32  # channel mode 3 = mono
    at = 4 + side
    info_ok = data[at:at + 4] == b"Info"
    info_frames = int.from_bytes(data[at + 8:at + 12], "big") if info_ok else -1
    info_bytes = int.from_bytes(data[at + 12:at + 16], "big") if info_ok else -1
    print(f"Info tag: present {info_ok}, frames {info_frames} (audio frames {len(audio)}), bytes {info_bytes} (file {total})")
    info_match = info_ok and info_frames == len(audio) and info_bytes == total
    ok = len(bad) == 0 and end == total and abs(got - exact) < 1.0 and info_match
    print("CBR PASS" if ok else "CBR FAIL")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
