#include "audio.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <numeric>

#include "platform.h"
#include "miniz.h"
#include "minimp3.h"
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

namespace orb {

namespace {

constexpr int MAX_SECONDS = 600;
struct Setup {
    uint32_t crc;
    const char* sha;
};
constexpr Setup SETUPS[] = {
#include "vorbis_setups.inc"
};

const std::vector<uint32_t> CRC_TABLE = [] {
    std::vector<uint32_t> t(256);
    for (uint32_t i = 0; i < 256; ++i) {
        uint32_t v = i << 24;
        for (int bit = 0; bit < 8; ++bit) v = v << 1 ^ (v & 0x80000000u ? 0x04C11DB7u : 0);
        t[i] = v;
    }
    return t;
}();
uint32_t oggCrc(std::string_view page) {  // The checksum bytes themselves count as zero.
    uint32_t crc = 0;
    for (size_t i = 0; i < page.size(); ++i) crc = crc << 8 ^ CRC_TABLE[crc >> 24 ^ (i >= 22 && i < 26 ? 0 : uint8_t(page[i]))];
    return crc;
}

// Thrown when the packets cannot be used directly. The song is then decoded instead.
struct NotCopyable {
    std::string why;
};

struct Packets {
    Bytes data;                                 // Audio packets, each with its 16-bit length in front.
    std::vector<uint32_t> sizes;                // Of the audio packets.
    std::vector<bool> isLong;
    uint32_t setupCrc = 0;
    int64_t frames = 0;
    int rate = 0;
};

Packets readPackets(const Bytes& ogg) {
    auto need = [](bool ok, const char* why) {
        if (!ok) throw NotCopyable{why};
    };
    Packets out;
    Bytes partial, headers[3];
    size_t count = 0, at = 0, earlierCount = 0;
    int64_t last = 0, earlierLabel = 0;
    uint32_t sequence = 0, serial = 0;
    bool ended = false;
    out.data.reserve(ogg.size());
    while (at < ogg.size()) {
        need(!ended && ogg.size() - at >= 27 && !ogg.compare(at, 5, "OggS\0", 5), "trailing or damaged pages");
        int flags = uint8_t(ogg[at + 5]), segments = uint8_t(ogg[at + 26]);
        int64_t label = readLe<int64_t>(ogg, at + 6);
        uint32_t stream = readLe<uint32_t>(ogg, at + 14);
        need(!(flags & ~7) && bool(flags & 1) == !partial.empty(), "invalid page flags");
        need(readLe<uint32_t>(ogg, at + 18) == sequence && bool(flags & 2) == (sequence == 0) && (!sequence || stream == serial), "several streams");
        serial = stream, ++sequence;
        need(ogg.size() - at >= size_t(27 + segments), "truncated page");
        size_t body = at + 27 + size_t(segments), end = body;
        for (int i = 0; i < segments; ++i) end += uint8_t(ogg[at + 27 + size_t(i)]);
        need(end <= ogg.size(), "truncated page");
        need(oggCrc({ogg.data() + at, end - at}) == readLe<uint32_t>(ogg, at + 22), "page checksum mismatch");
        int length = 255;
        for (int i = 0; i < segments; ++i) {
            length = uint8_t(ogg[at + 27 + size_t(i)]);
            partial.append(ogg, body, size_t(length));
            body += size_t(length);
            if (length == 255) {
                need(count < 3 || partial.size() <= 65534, "a packet is too long");
                continue;
            }
            if (count < 3) {
                headers[count] = std::move(partial);
            } else {
                need(!partial.empty() && !(partial[0] & 1) && partial.size() <= 65534, "invalid audio packet");
                putLe(out.data, uint16_t(partial.size()));
                out.data += partial;
                out.sizes.push_back(uint32_t(partial.size()));
                out.isLong.push_back(partial[0] & 2);
            }
            partial.clear();
            ++count;
        }
        if (flags & 4) ended = true, last = label;
        else if (count > 3 && segments && length < 255) earlierCount = count - 3, earlierLabel = label;
        at = end;
    }
    need(ended && partial.empty() && count >= 4, "incomplete stream");
    const Bytes &ident = headers[0], &setup = headers[2];
    need(ident.size() == 30 && startsWith(ident, "\x01vorbis") && readLe<uint32_t>(ident, 7) == 0 && startsWith(headers[1], "\x03vorbis") &&
             startsWith(setup, "\x05vorbis"), "not Vorbis");
    out.rate = int(readLe<uint32_t>(ident, 12));
    need(ident[11] == 2 && (out.rate == 44100 || out.rate == 48000) && endsWith(ident, "\xb8\x01"), "not stereo at 44.1 or 48 kHz");
    need(last >= out.rate && last <= int64_t(out.rate) * MAX_SECONDS, "unsupported length");
    out.setupCrc = uint32_t(mz_crc32(MZ_CRC32_INIT, reinterpret_cast<const uint8_t*>(setup.data()), setup.size()));
    const Setup* known = std::find_if(std::begin(SETUPS), std::end(SETUPS), [&](const Setup& s) { return s.crc == out.setupCrc; });
    need(known != std::end(SETUPS) && sha256(setup) == known->sha, "unknown codebooks");
    out.frames = last;
    if (earlierCount) {  // Edited files can label pages a few milliseconds ahead of their audio.
        int64_t position = 0;
        for (size_t i = 1; i < earlierCount; ++i) position += ((out.isLong[i - 1] ? 2048 : 256) + (out.isLong[i] ? 2048 : 256)) / 4;
        out.frames -= std::max<int64_t>(0, earlierLabel - position);
    }
    need(out.frames >= out.rate, "unsupported length");
    return out;
}

SongAudio copyPackets(const Bytes& ogg) {
    Packets p = readPackets(ogg);
    Bytes seeks;
    int64_t position = 0, lastSeek = -1;
    uint32_t offset = 0;
    for (size_t i = 0; i < p.sizes.size(); ++i) {
        if (i) position += ((p.isLong[i - 1] ? 2048 : 256) + (p.isLong[i] ? 2048 : 256)) / 4;
        if (position < p.frames && (lastSeek < 0 || position - lastSeek >= p.rate)) {
            putLe(seeks, int32_t(position)), putLe(seeks, offset);
            lastSeek = position;
        }
        offset += 2 + p.sizes[i];
    }
    if (position < p.frames) throw NotCopyable{"the last label exceeds the audio"};
    Bytes sample;
    putLe(sample, uint64_t(1 | uint64_t(p.rate == 44100 ? 8 : 9) << 1 | 1 << 5 | uint64_t(p.frames) << 34));
    putLe(sample, uint32_t(11u << 25 | uint32_t(8 + seeks.size()) << 1));
    putLe(sample, p.setupCrc), putLe(sample, uint32_t(seeks.size()));
    sample += seeks;
    sample.append((16 - (60 + sample.size()) % 16) % 16, '\0');
    SongAudio out;
    out.fsb = "FSB5";
    for (uint32_t v : {1u, 1u, uint32_t(sample.size()), 0u, uint32_t(p.data.size() + 2), 15u, 1u}) putLe(out.fsb, v);
    out.fsb.append(28, '\0');
    out.fsb.reserve(out.fsb.size() + sample.size() + p.data.size() + 2);
    out.fsb += sample;
    out.fsb += p.data;
    out.fsb.append(2, '\0');
    out.rate = p.rate;
    out.frames = p.frames;
    out.samples = p.rate == 44100 ? p.frames : int64_t(std::nearbyint(double(p.frames) * 44100 / p.rate));
    return out;
}

// The same song with an empty comment header. The decoder cannot read very long ones, which hold cover art.
Bytes withoutComments(const Bytes& ogg) {
    Bytes packets[3];
    size_t count = 0, at = 0;
    while (count < 3) {
        if (at + 27 > ogg.size() || ogg.compare(at, 4, "OggS")) return ogg;
        size_t segments = uint8_t(ogg[at + 26]), body = at + 27 + segments;
        if (body > ogg.size()) return ogg;
        for (size_t i = 0; i < segments; ++i) {
            size_t length = uint8_t(ogg[at + 27 + i]);
            if (count == 3 || length > ogg.size() - body) return ogg;  // Audio always starts on a new page.
            packets[count].append(ogg, body, length);
            body += length;
            count += length < 255;
        }
        at = body;
    }
    packets[1] = Bytes("\x03vorbis\0\0\0\0\0\0\0\0\x01", 16);
    if (packets[2].size() > 60000) return ogg;
    Bytes out;
    auto page = [&](char flags, std::initializer_list<const Bytes*> list) {
        Bytes sizes, body;
        for (const Bytes* packet : list) sizes.append(packet->size() / 255, '\xff'), sizes += char(packet->size() % 255), body += *packet;
        out += "OggS", out += '\0', out += flags;
        out.append(8, '\0'), out.append(ogg, 14, 4), out.append(8, '\0');  // The decoder does not check page checksums.
        out += char(sizes.size()), out += sizes, out += body;
    };
    page(2, {&packets[0]});
    page(0, {&packets[1], &packets[2]});
    return out.append(ogg, at, Bytes::npos);
}

// stb_vorbis rewrites its shared CRC table on every open. Seeking uses it too; decoding samples does not.
platform::Mutex vorbisCrc;
struct Decoder {
    Bytes cleaned;
    stb_vorbis* handle;
    stb_vorbis_info info;
    explicit Decoder(const Bytes& ogg) {
        platform::Locked lock(vorbisCrc);
        int error = 0;
        handle = stb_vorbis_open_memory(reinterpret_cast<const uint8_t*>(ogg.data()), int(ogg.size()), &error, nullptr);
        if (!handle) {
            cleaned = withoutComments(ogg);
            handle = stb_vorbis_open_memory(reinterpret_cast<const uint8_t*>(cleaned.data()), int(cleaned.size()), &error, nullptr);
        }
        if (!handle) throw Refuse("the song is not in a supported Ogg Vorbis format");
        info = stb_vorbis_get_info(handle);
    }
    ~Decoder() { stb_vorbis_close(handle); }
    Decoder(const Decoder&) = delete;
    std::vector<int16_t> read(int64_t frames) {  // Interleaved stereo; shorter at the end of the song.
        std::vector<int16_t> out(size_t(frames) * 2);
        int64_t done = 0;
        while (done < frames) {
            int got = stb_vorbis_get_samples_short_interleaved(handle, 2, out.data() + done * 2, int(std::min<int64_t>(frames - done, 1 << 20)) * 2);
            if (got <= 0) break;
            done += got;
        }
        out.resize(size_t(done) * 2);
        return out;
    }
};

// Windowed-sinc conversion to another sample rate.
std::vector<int16_t> resample(const std::vector<int16_t>& in, int rate, int wanted) {
    if (rate == wanted || in.empty()) return in;
    constexpr int HALF = 16;
    int g = std::gcd(rate, wanted), up = wanted / g, down = rate / g;
    double cutoff = std::min(1.0, double(wanted) / rate);
    std::vector<float> taps(size_t(up) * HALF * 2);
    for (int phase = 0; phase < up; ++phase) {
        double sum = 0;
        float* row = &taps[size_t(phase) * HALF * 2];
        for (int i = 0; i < HALF * 2; ++i) {
            double x = i - HALF + 1 - double(phase) / up, angle = M_PI * x * cutoff;
            double value = (x == 0 ? 1 : std::sin(angle) / angle) * (0.5 + 0.5 * std::cos(M_PI * x / HALF));
            row[i] = float(value), sum += value;
        }
        for (int i = 0; i < HALF * 2; ++i) row[i] = float(row[i] / sum);
    }
    int64_t frames = int64_t(in.size() / 2), total = frames * up / down;
    std::vector<int16_t> out(size_t(total) * 2);
    for (int64_t n = 0; n < total; ++n) {
        int64_t position = n * down, base = position / up - HALF + 1;
        const float* row = &taps[size_t(position % up) * HALF * 2];
        float left = 0, right = 0;
        for (int i = 0; i < HALF * 2; ++i) {
            int64_t at = base + i;
            if (at < 0 || at >= frames) continue;
            left += row[i] * in[size_t(at) * 2], right += row[i] * in[size_t(at) * 2 + 1];
        }
        out[size_t(n) * 2] = int16_t(std::lround(std::clamp(left, -32768.f, 32767.f)));
        out[size_t(n) * 2 + 1] = int16_t(std::lround(std::clamp(right, -32768.f, 32767.f)));
    }
    return out;
}

Bytes raw(const std::vector<int16_t>& pcm) { return Bytes(reinterpret_cast<const char*>(pcm.data()), pcm.size() * 2); }

SongAudio decodeSong(const Bytes& ogg) {
    Decoder decoder(ogg);
    int64_t rate = decoder.info.sample_rate;
    if (rate < 8000 || rate > 192000) throw Refuse("the song has an unsupported sample rate");
    std::vector<int16_t> pcm = decoder.read((MAX_SECONDS + 1) * rate);
    if (int64_t(pcm.size() / 2) > MAX_SECONDS * rate) throw Refuse("the song is longer than 10 minutes");
    pcm = resample(pcm, int(rate), 44100);
    if (pcm.size() / 2 < 44100) throw Refuse("the song is shorter than one second");
    SongAudio out;
    out.original = false;
    out.frames = out.samples = int64_t(pcm.size() / 2);
    out.fsb = "FSB5";
    for (uint32_t v : {1u, 1u, 65u, 0u, uint32_t(pcm.size() * 2), 2u, 1u}) putLe(out.fsb, v);
    out.fsb.append(28, '\0');
    putLe(out.fsb, uint64_t(1 | 8 << 1 | 1 << 5 | uint64_t(out.frames) << 34));
    putLe(out.fsb, uint32_t(1 | 1 << 1 | 1 << 25));  // Two channels.
    out.fsb += '\x02';
    putLe(out.fsb, uint32_t(4 << 1 | 2 << 25));  // Sample rate.
    putLe(out.fsb, uint32_t(44100));
    out.fsb.append(125 - out.fsb.size(), '\0');
    out.fsb += raw(pcm);
    return out;
}

}  // namespace

SongAudio storeAudio(const Bytes& ogg) {
    if (!startsWith(ogg, "OggS")) throw Refuse("the song is not an Ogg Vorbis file");
    if (ogg.size() > 200'000'000) throw Refuse("the song file is too large");
    try {
        return copyPackets(ogg);
    } catch (const NotCopyable&) {
        return decodeSong(ogg);
    }
}

Bytes previewWav(const Bytes& ogg, double start, double seconds) {
    Decoder decoder(ogg);
    int rate = int(decoder.info.sample_rate);
    if (rate < 8000 || rate > 192000) throw Refuse("the song has an unsupported sample rate");
    if (start > 0) {
        platform::Locked lock(vorbisCrc);
        if (!stb_vorbis_seek(decoder.handle, unsigned(start * rate))) stb_vorbis_seek_start(decoder.handle);
    }
    std::vector<int16_t> pcm = resample(decoder.read(int64_t(std::ceil(seconds * rate)) + 1), rate, 44100);
    size_t wanted = size_t(std::nearbyint(seconds * 44100)) * 2;
    pcm.resize(std::min(wanted, pcm.size()));
    if (pcm.size() / 2 < 44100) throw Refuse("the song preview is shorter than one second");
    Bytes out = "RIFF";
    putLe(out, uint32_t(36 + pcm.size() * 2));
    out += "WAVEfmt ";
    putLe(out, uint32_t(16)), putLe(out, uint16_t(1)), putLe(out, uint16_t(2));
    putLe(out, uint32_t(44100)), putLe(out, uint32_t(44100 * 4)), putLe(out, uint16_t(4)), putLe(out, uint16_t(16));
    out += "data";
    putLe(out, uint32_t(pcm.size() * 2));
    return out + raw(pcm);
}

std::vector<int16_t> decodeClip(const Bytes& file) {
    constexpr size_t MOST_SECONDS = 60;
    const auto bad = [] { return Refuse("this preview can't be played"); };
    std::vector<int16_t> pcm;
    int rate = 0;
    if (startsWith(file, "RIFF")) {  // Always with the 44 bytes that previewWav() writes.
        if (file.size() < 48 || file.compare(8, 8, "WAVEfmt ") || readLe<uint16_t>(file, 22) != 2 || readLe<uint16_t>(file, 34) != 16 || file.compare(36, 4, "data")) throw bad();
        rate = int(readLe<uint32_t>(file, 24));
        if (rate != 44100) throw bad();
        pcm.resize(std::min((file.size() - 44) / 4, MOST_SECONDS * size_t(rate)) * 2);
        memcpy(pcm.data(), file.data() + 44, pcm.size() * 2);
    } else {
        auto decoder = std::make_unique<mp3dec_t>();
        mp3dec_init(decoder.get());
        std::vector<int16_t> frame(MINIMP3_MAX_SAMPLES_PER_FRAME);
        for (size_t at = 0; at < file.size() && file.size() < 1 << 26;) {
            mp3dec_frame_info_t info{};
            const int samples = mp3dec_decode_frame(decoder.get(), reinterpret_cast<const uint8_t*>(file.data()) + at, int(file.size() - at), frame.data(), &info);
            if (info.frame_bytes <= 0) break;
            at += size_t(info.frame_bytes);
            if (samples <= 0) continue;
            if (!rate) rate = info.hz;
            if (info.hz != rate || info.channels < 1 || info.channels > 2) continue;
            for (int i = 0; i < samples; ++i) pcm.push_back(frame[size_t(i * info.channels)]), pcm.push_back(frame[size_t(i * info.channels + info.channels - 1)]);
            if (pcm.size() / 2 > MOST_SECONDS * size_t(rate)) break;
        }
    }
    if (rate < 8000 || rate > 48000 || pcm.empty()) throw bad();
    return resample(pcm, rate, CLIP_RATE);
}

}  // namespace orb
