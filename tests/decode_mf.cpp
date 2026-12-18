// Referee decoder: decodes an MP3 with Windows Media Foundation (built into
// Windows) and writes the PCM as raw little-endian int16 interleaved samples.
//
// Usage: decode_mf in.mp3 out.pcm16
// Prints: rate=<Hz> channels=<n> frames=<per channel> samples=<total> errors=<n>
// Exit code 0 only if every sample read succeeded and no error flag was seen.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>

#include <cstdio>
#include <string>
#include <vector>

#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")

static std::wstring toWide(const char* s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s, -1, &w[0], n);
    if (!w.empty() && w.back() == L'\0') w.pop_back();
    return w;
}

int main(int argc, char** argv) {
    if (argc != 3) {
        std::fprintf(stderr, "usage: decode_mf in.mp3 out.pcm16\n");
        return 64;
    }
    if (FAILED(MFStartup(MF_VERSION))) {
        std::fprintf(stderr, "MFStartup failed\n");
        return 1;
    }
    int rc = 1;
    IMFSourceReader* reader = nullptr;
    HRESULT hr = MFCreateSourceReaderFromURL(toWide(argv[1]).c_str(), nullptr, &reader);
    if (FAILED(hr)) {
        std::fprintf(stderr, "open failed hr=0x%08lx\n", static_cast<unsigned long>(hr));
        MFShutdown();
        return 1;
    }

    IMFMediaType* type = nullptr;
    MFCreateMediaType(&type);
    type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    type->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
    hr = reader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, nullptr, type);
    type->Release();
    if (FAILED(hr)) {
        std::fprintf(stderr, "decoder rejected stream hr=0x%08lx\n", static_cast<unsigned long>(hr));
        reader->Release();
        MFShutdown();
        return 1;
    }

    IMFMediaType* cur = nullptr;
    reader->GetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, &cur);
    UINT32 rate = 0, channels = 0;
    cur->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate);
    cur->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &channels);
    cur->Release();

    FILE* out = std::fopen(argv[2], "wb");
    if (!out) {
        std::fprintf(stderr, "cannot open output\n");
        reader->Release();
        MFShutdown();
        return 1;
    }

    unsigned long long bytesOut = 0;
    unsigned long errors = 0;
    for (;;) {
        DWORD streamIndex = 0, flags = 0;
        LONGLONG ts = 0;
        IMFSample* sample = nullptr;
        hr = reader->ReadSample(MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, &streamIndex, &flags, &ts, &sample);
        if (FAILED(hr)) {
            ++errors;
            std::fprintf(stderr, "ReadSample failed hr=0x%08lx\n", static_cast<unsigned long>(hr));
            break;
        }
        if (flags & MF_SOURCE_READERF_ERROR) {
            ++errors;
            std::fprintf(stderr, "decoder error flag at ts=%lld\n", static_cast<long long>(ts));
            break;
        }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
            if (sample) sample->Release();
            break;
        }
        if (sample) {
            IMFMediaBuffer* buf = nullptr;
            sample->ConvertToContiguousBuffer(&buf);
            BYTE* p = nullptr;
            DWORD len = 0;
            buf->Lock(&p, nullptr, &len);
            std::fwrite(p, 1, len, out);
            bytesOut += len;
            buf->Unlock();
            buf->Release();
            sample->Release();
        }
    }
    std::fclose(out);
    reader->Release();
    MFShutdown();

    const unsigned long long samples = bytesOut / 2;
    const unsigned long long perChannel = channels ? samples / channels : 0;
    std::printf("rate=%u channels=%u frames=%llu samples=%llu errors=%lu\n", rate, channels,
                perChannel, samples, errors);
    if (errors == 0) rc = 0;
    return rc;
}
