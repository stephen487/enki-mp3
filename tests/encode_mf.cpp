// Reference encoder: drives Windows' MP3 encoder MFT ("MP3 Encoder ACM Wrapper MFT", found with MFTEnumEx
// under MFT_CATEGORY_AUDIO_ENCODER / output MP3; CLSID {11103421-354c-4cca-a7a3-1aff9a5b6701}, mfcore.dll)
// headless through IMFTransform. Test referee only. Never linked into the encoder library.
//
// Usage:
//   encode_mf dir                              enumerate and activate the encoder, log what it offers
//   encode_mf probe                            every rate x channels x bitrate: ACCEPTED or REFUSED (with hr)
//   encode_mf encode in.f32 out.mp3 rate channels kbps
//       in.f32 = interleaved float32 whose values are exact multiples of 1/32768 (the 16-bit grid).
//       Fed to the MFT as int16 = value * 32768 (exact).
// Negotiation: input PCM first (an encoder MFT offers its outputs only after a valid input), then the output
// type that the MFT itself offers for that rate, channel count and bitrate (we do not hand-build it).
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mferror.h>
#include <mftransform.h>
#include <objbase.h>
#include <uuids.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "ole32.lib")

// Activate the first MP3 encoder MFT that the registry lists. countOut receives how many are listed.
static IMFTransform* activateEncoder(UINT32* countOut) {
    MFT_REGISTER_TYPE_INFO outInfo{MFMediaType_Audio, MFAudioFormat_MP3};
    IMFActivate** acts = nullptr;
    UINT32 n = 0;
    if (countOut) *countOut = 0;
    if (FAILED(MFTEnumEx(MFT_CATEGORY_AUDIO_ENCODER, MFT_ENUM_FLAG_ALL, nullptr, &outInfo, &acts, &n)) || n == 0) return nullptr;
    if (countOut) *countOut = n;
    IMFTransform* t = nullptr;
    acts[0]->ActivateObject(IID_PPV_ARGS(&t));
    for (UINT32 i = 0; i < n; ++i) acts[i]->Release();
    CoTaskMemFree(acts);
    return t;
}

static IMFMediaType* makePcmType(UINT32 rate, UINT32 ch) {
    IMFMediaType* mt = nullptr;
    MFCreateMediaType(&mt);
    mt->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    mt->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
    mt->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    mt->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, rate);
    mt->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, ch);
    mt->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, ch * 2);
    mt->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, rate * ch * 2);
    mt->SetUINT32(MF_MT_ALL_SAMPLES_INDEPENDENT, 1);
    return mt;
}

static void printType(const char* tag, IMFMediaType* mt) {
    GUID sub{};
    mt->GetGUID(MF_MT_SUBTYPE, &sub);
    UINT32 rate = 0, ch = 0, bps = 0;
    mt->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate);
    mt->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &ch);
    mt->GetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, &bps);
    std::printf("%s subtype=%s rate=%u ch=%u avgBytesPerSec=%u (%u kbps)\n", tag,
                sub == MFAudioFormat_MP3 ? "MP3" : (sub == MFAudioFormat_PCM ? "PCM" : "other"),
                rate, ch, bps, bps * 8 / 1000);
}

static void listOffered(IMFTransform* t) {
    for (DWORD i = 0;; ++i) {
        IMFMediaType* mt = nullptr;
        HRESULT hr = t->GetOutputAvailableType(0, i, &mt);
        if (hr == MF_E_NO_MORE_TYPES || FAILED(hr)) break;
        printType("    offered:", mt);
        mt->Release();
    }
}

// The offered output type that matches rate, channels and bitrate exactly. Caller releases it.
static IMFMediaType* findOffered(IMFTransform* t, UINT32 rate, UINT32 ch, UINT32 kbps) {
    for (DWORD i = 0;; ++i) {
        IMFMediaType* mt = nullptr;
        HRESULT hr = t->GetOutputAvailableType(0, i, &mt);
        if (hr == MF_E_NO_MORE_TYPES || FAILED(hr)) return nullptr;
        UINT32 r = 0, c = 0, bps = 0;
        mt->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &r);
        mt->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &c);
        mt->GetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, &bps);
        if (r == rate && c == ch && bps == kbps * 1000 / 8) return mt;
        mt->Release();
    }
}

// Returns a configured transform, or nullptr with the failing HRESULT in *why.
// Order: the MFT lists its MP3 outputs before any type is set; take the offered one, set it as the
// output, then set the PCM input. (Setting the PCM input first is refused with MF_E_TRANSFORM_TYPE_NOT_SET.)
static IMFTransform* configure(UINT32 rate, UINT32 ch, UINT32 kbps, HRESULT* why) {
    *why = S_OK;
    IMFTransform* t = activateEncoder(nullptr);
    if (!t) { *why = E_FAIL; return nullptr; }
    IMFMediaType* out = findOffered(t, rate, ch, kbps);
    if (!out) { *why = MF_E_INVALIDMEDIATYPE; t->Release(); return nullptr; }
    HRESULT hr = t->SetOutputType(0, out, 0);
    out->Release();
    if (FAILED(hr)) { *why = hr; t->Release(); return nullptr; }
    IMFMediaType* pcm = makePcmType(rate, ch);
    hr = t->SetInputType(0, pcm, 0);
    pcm->Release();
    if (FAILED(hr)) { *why = hr; t->Release(); return nullptr; }
    return t;
}

static int runDir() {
    UINT32 n = 0;
    IMFTransform* t = activateEncoder(&n);
    std::printf("dir: MFTEnumEx(AUDIO_ENCODER, output MP3) count=%u\n", n);
    if (!t) return 1;
    std::printf("dir: output types offered before any type is set:\n");
    listOffered(t);
    t->Release();
    return 0;
}

static int runProbe() {
    std::printf("probe: Windows MP3 encoder MFT (input PCM, then the offered MP3 output)\n");
    const UINT32 rates[] = {44100, 48000};
    const UINT32 chans[] = {1, 2};
    const UINT32 kbpss[] = {128, 192, 256, 320};
    for (UINT32 r : rates)
        for (UINT32 c : chans)
            for (UINT32 k : kbpss) {
                HRESULT why = S_OK;
                IMFTransform* t = configure(r, c, k, &why);
                std::printf("  rate=%u ch=%u kbps=%u : %s (hr=0x%08lx)\n", r, c, k, t ? "ACCEPTED" : "REFUSED",
                            static_cast<unsigned long>(why));
                if (t) t->Release();
            }
    return 0;
}

static int runEncode(const char* inPath, const char* outPath, UINT32 rate, UINT32 ch, UINT32 kbps) {
    std::FILE* f = std::fopen(inPath, "rb");
    if (!f) return 2;
    std::vector<float> pcm;
    {
        float buf[65536];
        std::size_t got;
        while ((got = std::fread(buf, sizeof(float), 65536, f)) > 0) pcm.insert(pcm.end(), buf, buf + got);
        std::fclose(f);
    }
    const std::size_t frames = pcm.size() / ch;
    std::vector<int16_t> q(pcm.size());
    for (std::size_t i = 0; i < pcm.size(); ++i) {
        long v = std::lround(static_cast<double>(pcm[i]) * 32768.0);
        if (v > 32767) v = 32767;
        if (v < -32768) v = -32768;
        q[i] = static_cast<int16_t>(v);
    }

    HRESULT why = S_OK;
    IMFTransform* t = configure(rate, ch, kbps, &why);
    if (!t) {
        std::printf("encode_mf: NO REFERENCE rate=%u ch=%u kbps=%u (hr=0x%08lx)\n", rate, ch, kbps, static_cast<unsigned long>(why));
        return 3;
    }
    t->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);
    t->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0);

    MFT_OUTPUT_STREAM_INFO osi{};
    t->GetOutputStreamInfo(0, &osi);
    const bool providesSamples = (osi.dwFlags & (MFT_OUTPUT_STREAM_PROVIDES_SAMPLES | MFT_OUTPUT_STREAM_CAN_PROVIDE_SAMPLES)) != 0;
    const DWORD outSize = osi.cbSize ? osi.cbSize : 65536;

    std::FILE* g = std::fopen(outPath, "wb");
    if (!g) return 6;
    long long outBytes = 0;

    // Pull output until the MFT asks for more input. Returns false on a hard error.
    auto drain = [&](bool& needInput) -> bool {
        for (;;) {
            MFT_OUTPUT_DATA_BUFFER db{};
            IMFSample* own = nullptr;
            if (!providesSamples) {
                MFCreateSample(&own);
                IMFMediaBuffer* mb = nullptr;
                MFCreateMemoryBuffer(outSize, &mb);
                own->AddBuffer(mb);
                mb->Release();
                db.pSample = own;
            }
            DWORD status = 0;
            HRESULT hr = t->ProcessOutput(0, 1, &db, &status);
            if (hr == MF_E_TRANSFORM_NEED_MORE_INPUT) {
                needInput = true;
                if (own) own->Release();
                return true;
            }
            if (FAILED(hr)) {
                if (own) own->Release();
                std::printf("ProcessOutput 0x%08lx\n", static_cast<unsigned long>(hr));
                return false;
            }
            IMFSample* s = db.pSample;
            IMFMediaBuffer* mb = nullptr;
            s->ConvertToContiguousBuffer(&mb);
            BYTE* p = nullptr;
            DWORD len = 0;
            mb->Lock(&p, nullptr, &len);
            std::fwrite(p, 1, len, g);
            outBytes += len;
            mb->Unlock();
            mb->Release();
            if (db.pEvents) db.pEvents->Release();
            s->Release();
            if (own && own != s) own->Release();
        }
    };

    const std::size_t chunk = 1152;  // one MPEG-1 frame of samples per input call
    bool needInput = false;
    for (std::size_t pos = 0; pos < frames; pos += chunk) {
        const std::size_t n = (frames - pos < chunk) ? frames - pos : chunk;
        IMFSample* s = nullptr;
        MFCreateSample(&s);
        IMFMediaBuffer* mb = nullptr;
        const DWORD bytes = static_cast<DWORD>(n * ch * 2);
        MFCreateMemoryBuffer(bytes, &mb);
        BYTE* p = nullptr;
        mb->Lock(&p, nullptr, nullptr);
        std::memcpy(p, q.data() + pos * ch, bytes);
        mb->Unlock();
        mb->SetCurrentLength(bytes);
        s->AddBuffer(mb);
        mb->Release();
        s->SetSampleTime(static_cast<LONGLONG>(pos) * 10000000LL / rate);
        s->SetSampleDuration(static_cast<LONGLONG>(n) * 10000000LL / rate);
        HRESULT hr = t->ProcessInput(0, s, 0);
        s->Release();
        if (FAILED(hr)) { std::printf("ProcessInput 0x%08lx at frame %zu\n", static_cast<unsigned long>(hr), pos); break; }
        needInput = false;
        while (!needInput) {
            if (!drain(needInput)) break;
        }
    }
    t->ProcessMessage(MFT_MESSAGE_NOTIFY_END_OF_STREAM, 0);
    t->ProcessMessage(MFT_MESSAGE_COMMAND_DRAIN, 0);
    for (int guard = 0; guard < 100000; ++guard) {
        bool ni = false;
        if (!drain(ni) || ni) break;
    }
    t->ProcessMessage(MFT_MESSAGE_NOTIFY_END_STREAMING, 0);
    std::fclose(g);
    std::printf("encode_mf: rate=%u ch=%u kbps=%u frames=%zu bytes=%lld\n", rate, ch, kbps, frames, outBytes);
    t->Release();
    return 0;
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: encode_mf dir | probe | encode in.f32 out.mp3 rate channels kbps\n");
        return 64;
    }
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(MFStartup(MF_VERSION))) return 1;
    int rc = 64;
    if (std::strcmp(argv[1], "dir") == 0) rc = runDir();
    else if (std::strcmp(argv[1], "probe") == 0) rc = runProbe();
    else if (std::strcmp(argv[1], "encode") == 0 && argc == 7)
        rc = runEncode(argv[2], argv[3], static_cast<UINT32>(std::atoi(argv[4])),
                       static_cast<UINT32>(std::atoi(argv[5])), static_cast<UINT32>(std::atoi(argv[6])));
    MFShutdown();
    CoUninitialize();
    return rc;
}
