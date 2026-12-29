// k3 graphics library
// functions to load and save KTX2 files

#include "k3internal.h"
#include "ktx2handler.h"

// KTX2 load/save for k3fmt. Spec: https://registry.khronos.org/KTX/specs/2.0/ktxspec.v2.html
//
// Scope: little-endian host. Loading handles uncompressed, ZLIB and Zstandard files
// (not BasisLZ). Saving is always uncompressed. Link with zlib and libzstd.
//
// What the header functions report:
//   - Single level: depth = number of 2D images (z slices * array layers * cube faces).
//   - Mip chain: depth = 0, width/height = mip 0. Only plain 2D textures with a full
//     chain, floor(log2(max(width, height))) + 1 levels, are accepted. Mipmapped arrays,
//     cubemaps, 3D textures and partial chains are rejected.
//
// The load-data functions take no format or size, so they re-read them from the 80-byte
// fixed header that precedes the current position:
//   - k3ktx2_LoadData: the FILE* must be seekable and left where LoadHeaderInfo left it.
//   - k3ktx2_LoadDataFromMem: mem must be (original buffer + value returned by
//     k3ktx2_LoadHeaderInfoFromMem), because the 80 bytes before mem are read.
//
// pitch = bytes between rows (rows of 4x4 blocks for BCn); slice_pitch = bytes between
// depth slices. Passing 0 for either means tightly packed.
//
// Saving mirrors this: depth = 0 writes the full mip chain of a 2D texture, reading data
// in the layout below. depth >= 1 writes a single level.
//
// Mip chain layout in data: mip 0 first, then mip 1, and so on, each starting right after
// the last row of the one before. A non-zero pitch is used for EVERY level; pitch = 0
// packs each level tightly. slice_pitch is ignored. Bytes needed = sum over levels of
// (pitch or that level's row bytes) * that level's row count.

k3image_file_handler_t k3KTX2Handler = { k3ktx2_LoadHeaderInfo,
                                         k3ktx2_LoadData,
                                         k3ktx2_SaveData,
                                         k3ktx2_LoadHeaderInfoFromMem,
                                         k3ktx2_LoadDataFromMem };

namespace {

    const uint8_t  KTX2_ID[12] = { 0xAB,'K','T','X',' ','2','0',0xBB,'\r','\n',0x1A,'\n' };
    const uint32_t HEADER_SIZE = 80;            // identifier + header + index
    const uint32_t LEVEL_ENTRY = 24;
    const uint32_t MAX_DIM = 65536;
    const uint32_t MAX_LEVELS = 17;            // full chain for MAX_DIM
    const uint32_t SCHEME_NONE = 0;
    const uint32_t SCHEME_ZSTD = 2;
    const uint32_t SCHEME_ZLIB = 3;
    const uint32_t MAX_KV_ENTRY = 64;            // longer entries are none of ours

    struct FmtInfo { k3fmt fmt; uint32_t vk; uint32_t bytes; uint32_t dim; uint32_t type_size; };

    // Where several k3fmts share a VkFormat, the one returned on load comes first.
    const FmtInfo FORMATS[] = {
        { k3fmt::RGBA8_UNORM,   37, 4,1,1 },{ k3fmt::BGRA8_UNORM,   44, 4,1,1 },
        { k3fmt::RGBX8_UNORM,   37, 4,1,1 },{ k3fmt::BGRX8_UNORM,   44, 4,1,1 },
        { k3fmt::RGBA16_UNORM,  91, 8,1,2 },{ k3fmt::RGBA16_FLOAT,  97, 8,1,2 },
        { k3fmt::RGBA32_UINT,  107,16,1,4 },{ k3fmt::RGBA32_UNORM, 107,16,1,4 },
        { k3fmt::RGBA32_FLOAT, 109,16,1,4 },
        { k3fmt::RGB10A2_UNORM, 64, 4,1,4 },{ k3fmt::BGR5A1_UNORM,   8, 2,1,2 },
        { k3fmt::RGBA16_UINT,   95, 8,1,2 },
        { k3fmt::RGB8_UNORM,    23, 3,1,1 },{ k3fmt::BGR8_UNORM,    30, 3,1,1 },
        { k3fmt::RGB32_FLOAT,  106,12,1,4 },{ k3fmt::B5G6R5_UNORM,   4, 2,1,2 },
        { k3fmt::RGB32_UINT,   104,12,1,4 },
        { k3fmt::RG8_UNORM,     16, 2,1,1 },{ k3fmt::RG16_UNORM,    77, 4,1,2 },
        { k3fmt::RG16_FLOAT,    83, 4,1,2 },
        { k3fmt::RG32_UINT,    101, 8,1,4 },{ k3fmt::RG32_UNORM,   101, 8,1,4 },
        { k3fmt::RG32_FLOAT,   103, 8,1,4 },{ k3fmt::RG16_UINT,     81, 4,1,2 },
        { k3fmt::R8_UNORM,       9, 1,1,1 },{ k3fmt::A8_UNORM,       9, 1,1,1 },
        { k3fmt::R16_UNORM,     70, 2,1,2 },{ k3fmt::R16_FLOAT,     76, 2,1,2 },
        { k3fmt::R32_UINT,      98, 4,1,4 },{ k3fmt::R32_UNORM,     98, 4,1,4 },
        { k3fmt::R32_FLOAT,    100, 4,1,4 },{ k3fmt::R16_UINT,      74, 2,1,2 },
        { k3fmt::BC1_UNORM,    133, 8,4,1 },{ k3fmt::BC2_UNORM,    135,16,4,1 },
        { k3fmt::BC3_UNORM,    137,16,4,1 },{ k3fmt::BC4_UNORM,    139, 8,4,1 },
        { k3fmt::BC5_UNORM,    141,16,4,1 },{ k3fmt::BC6_UNORM,    143,16,4,1 },  // UFLOAT
        { k3fmt::BC7_UNORM,    145,16,4,1 },
        { k3fmt::D16_UNORM,    124, 2,1,2 },{ k3fmt::D24X8_UNORM,  125, 4,1,4 },
        { k3fmt::D24_UNORM_S8_UINT, 129, 4,1,4 },{ k3fmt::D32_FLOAT, 126, 4,1,4 },
        { k3fmt::D32_FLOAT_S8X24_UINT, 130, 8,1,4 },
        { k3fmt::RGB9E5_FLOAT, 123, 4,1,4 },
    };

    const FmtInfo* FindByFmt(k3fmt f) {
        for (const FmtInfo& i : FORMATS) if (i.fmt == f) return &i;
        return nullptr;
    }

    // k3fmt has no sRGB or BC1-RGB variants, so those load as the closest UNORM format.
    const FmtInfo* FindByVk(uint32_t vk) {
        switch (vk) {
        case 15: vk = 9;   break;  case 22: vk = 16;  break;
        case 29: vk = 23;  break;  case 36: vk = 30;  break;
        case 43: vk = 37;  break;  case 50: vk = 44;  break;
        case 131: case 132: case 134: vk = 133; break;
        case 136: vk = 135; break; case 138: vk = 137; break;
        case 146: vk = 145; break;
        }
        for (const FmtInfo& i : FORMATS) if (i.vk == vk) return &i;
        return nullptr;
    }

    void Copy(void* dst, const void* src, size_t n) {
        uint8_t* d = static_cast<uint8_t*>(dst);
        const uint8_t* s = static_cast<const uint8_t*>(src);
        while (n--) *d++ = *s++;
    }

    bool Equal(const void* a, const void* b, size_t n) {
        const uint8_t* x = static_cast<const uint8_t*>(a);
        const uint8_t* y = static_cast<const uint8_t*>(b);
        while (n--) if (*x++ != *y++) return false;
        return true;
    }

    size_t Length(const char* s) { size_t n = 0; while (s[n]) n++; return n; }

    uint32_t Get32(const uint8_t* p) {
        return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
    }
    uint64_t Get64(const uint8_t* p) { return Get32(p) | uint64_t(Get32(p + 4)) << 32; }

    // Fixed-capacity output buffer. The largest header + level index + DFD + KVD is under 700 bytes.
    struct Buffer {
        uint8_t data[768] = {};
        uint32_t size = 0;
        void Put(uint64_t v, int n) { for (int i = 0; i < n; i++) data[size++] = uint8_t(v >> (8 * i)); }
        void Append(const void* src, size_t n) { Copy(data + size, src, n); size += uint32_t(n); }
    };

    bool Seek(FILE* f, int64_t offset) {
#ifdef _WIN32
        return _fseeki64(f, offset, SEEK_CUR) == 0;
#else
        return fseeko(f, (off_t)offset, SEEK_CUR) == 0;
#endif
    }

    struct Image {
        const FmtInfo* info;
        uint32_t width, height, depth;
        uint32_t level_count, kvd_offset, kvd_length;
        size_t row_bytes, rows;                     // tightly packed layout of one slice
        uint32_t scheme;                            // supercompression scheme
        uint64_t size() const { return uint64_t(row_bytes) * rows * depth; }
    };

    void SetLayout(Image& img) {
        uint32_t d = img.info->dim;
        img.row_bytes = size_t((img.width + d - 1) / d) * img.info->bytes;
        img.rows = (img.height + d - 1) / d;
    }

    uint32_t FullChainLength(uint32_t width, uint32_t height) {
        uint32_t n = 1;
        for (uint32_t m = width > height ? width : height; m > 1; m >>= 1) n++;
        return n;
    }

    // The layout of one mip level.
    Image Level(Image img, uint32_t level) {
        img.width = (img.width >> level) ? (img.width >> level) : 1;
        img.height = (img.height >> level) ? (img.height >> level) : 1;
        SetLayout(img);
        return img;
    }

    bool ParseHeader(const uint8_t* h, Image& img) {
        if (!Equal(h, KTX2_ID, 12)) return false;
        img.info = FindByVk(Get32(h + 12));
        uint32_t w = Get32(h + 20), ht = Get32(h + 24), z = Get32(h + 28);
        uint32_t layers = Get32(h + 32), faces = Get32(h + 36);
        img.level_count = Get32(h + 40) ? Get32(h + 40) : 1;
        uint32_t scheme = Get32(h + 44);
        if (!img.info || (scheme != SCHEME_NONE && scheme != SCHEME_ZSTD && scheme != SCHEME_ZLIB))
            return false;
        img.scheme = scheme;
        if (!ht) ht = 1;
        if (!z) z = 1;
        if (!layers) layers = 1;
        if (!w || w > MAX_DIM || ht > MAX_DIM || z > MAX_DIM || layers > MAX_DIM ||
            (faces != 1 && faces != 6)) return false;
        // Mipmaps: plain 2D textures with a full chain only.
        if (img.level_count > 1 &&
            (Get32(h + 28) || Get32(h + 32) || faces != 1 || img.level_count != FullChainLength(w, ht)))
            return false;
        uint64_t depth = uint64_t(z) * layers * faces;
        if (depth > MAX_DIM) return false;
        img.width = w; img.height = ht; img.depth = uint32_t(depth);
        img.kvd_offset = Get32(h + 56);
        img.kvd_length = Get32(h + 60);
        SetLayout(img);
        return true;
    }

    // Recovers k3fmts that have no VkFormat of their own.
    // entry is one key/value pair: "key\0value\0", n bytes long.
    k3fmt ApplyKeyValue(k3fmt fmt, const uint8_t* entry, uint32_t n) {
        auto is = [&](const char* key, const char* value) {
            size_t k = Length(key) + 1, v = Length(value);
            return n >= k + v && Equal(entry, key, k) && Equal(entry + k, value, v);
            };
        if (is("KTXswizzle", "rgb1")) {
            if (fmt == k3fmt::RGBA8_UNORM) return k3fmt::RGBX8_UNORM;
            if (fmt == k3fmt::BGRA8_UNORM) return k3fmt::BGRX8_UNORM;
        }
        if (is("KTXswizzle", "000r") && fmt == k3fmt::R8_UNORM) return k3fmt::A8_UNORM;
        if (is("K3format", "unorm32")) {
            if (fmt == k3fmt::R32_UINT)    return k3fmt::R32_UNORM;
            if (fmt == k3fmt::RG32_UINT)   return k3fmt::RG32_UNORM;
            if (fmt == k3fmt::RGBA32_UINT) return k3fmt::RGBA32_UNORM;
        }
        return fmt;
    }

    // Bytes taken by an entry's payload, including padding to 4.
    uint64_t Padded(uint32_t n) { return (uint64_t(n) + 3) & ~uint64_t(3); }

    k3fmt ResolveFromMem(k3fmt fmt, const uint8_t* kvd, uint32_t len) {
        uint64_t pos = 0;
        while (pos + 4 <= len) {
            uint32_t n = Get32(kvd + pos);
            pos += 4;
            if (n > len - pos) break;
            if (n <= MAX_KV_ENTRY) fmt = ApplyKeyValue(fmt, kvd + pos, n);
            pos += Padded(n);
        }
        return fmt;
    }

    // Reads the key/value data one entry at a time, starting at the current position.
    // consumed returns how far the file position moved.
    bool ResolveFromFile(FILE* f, uint32_t len, k3fmt& fmt, int64_t& consumed) {
        uint64_t pos = 0;
        while (pos + 4 <= len) {
            uint8_t size[4], entry[MAX_KV_ENTRY];
            if (fread(size, 1, 4, f) != 4) return false;
            pos += 4;
            uint32_t n = Get32(size);
            if (n > len - pos) break;
            uint64_t skip = Padded(n);
            if (n <= MAX_KV_ENTRY) {
                if (fread(entry, 1, n, f) != n) return false;
                fmt = ApplyKeyValue(fmt, entry, n);
                skip -= n;
                pos += n;
            }
            if (!Seek(f, int64_t(skip))) return false;
            pos += skip;
        }
        consumed = int64_t(pos);
        return true;
    }

    // ---- Level data ----

    // Streams one level, from a FILE* or from memory, decompressing it if needed.
    class LevelReader {
    public:
        uint64_t left;                              // stored bytes not yet taken from the source

        LevelReader(FILE* f, const uint8_t* m, uint64_t length, uint32_t supercompression)
            : left(length), file(f), mem(m), scheme(supercompression),
            src(nullptr), avail(0), ended(false), ok(true), zs(), zstd(nullptr) {
            if (scheme == SCHEME_ZLIB) ok = inflateInit(&zs) == Z_OK;
            if (scheme == SCHEME_ZSTD) ok = (zstd = ZSTD_createDStream()) != nullptr;
        }
        ~LevelReader() {
            if (scheme == SCHEME_ZLIB && ok) inflateEnd(&zs);
            ZSTD_freeDStream(zstd);                 // accepts nullptr
        }
        LevelReader(const LevelReader&) = delete;
        LevelReader& operator=(const LevelReader&) = delete;

        // Produces exactly n bytes of uncompressed data.
        bool Read(uint8_t* dst, size_t n) {
            if (!ok) return false;
            if (scheme == SCHEME_NONE) {
                if (n > left) return false;
                if (file) { if (fread(dst, 1, n, file) != n) return false; } else { Copy(dst, mem, n); mem += n; }
                left -= n;
                return true;
            }
            while (n) {
                size_t produced = 0;
                if (ended || !Decode(dst, n, produced)) return false;
                dst += produced;
                n -= produced;
            }
            return true;
        }

        // Call after the last Read. For compressed levels, checks that the stream ends
        // here (which also verifies its checksum, if it has one).
        bool Finish() {
            if (!ok) return false;
            if (scheme == SCHEME_NONE) return true;
            while (!ended) {
                uint8_t extra;
                size_t produced = 0;
                if (!Decode(&extra, 1, produced) || produced) return false;
            }
            return true;
        }

    private:
        FILE* file;
        const uint8_t* mem;
        uint32_t scheme;
        const uint8_t* src;                         // compressed input not yet consumed
        size_t avail;
        bool ended, ok;
        z_stream zs;
        ZSTD_DStream* zstd;
        uint8_t chunk[4096];

        bool Refill() {
            if (avail || !left) return true;        // the decoder may still hold output
            if (file) {
                size_t n = left < sizeof(chunk) ? size_t(left) : sizeof(chunk);
                if (fread(chunk, 1, n, file) != n) return false;
                src = chunk;
                avail = n;
            } else {                                // memory levels are smaller than 4 GiB
                src = mem;
                avail = size_t(left);
            }
            left -= avail;
            return true;
        }

        // One decompression step. Fails on bad data, or if no progress is possible
        // because the stream is truncated.
        bool Decode(uint8_t* dst, size_t n, size_t& produced) {
            if (!Refill()) return false;
            size_t consumed = 0;
            if (scheme == SCHEME_ZLIB) {
                zs.next_in = const_cast<Bytef*>(src);
                zs.avail_in = uInt(avail);
                zs.next_out = dst;
                zs.avail_out = uInt(n);
                int r = inflate(&zs, Z_NO_FLUSH);
                if (r != Z_OK && r != Z_STREAM_END) return false;
                consumed = avail - zs.avail_in;
                produced = n - zs.avail_out;
                ended = r == Z_STREAM_END;
            } else {
                ZSTD_inBuffer in = { src, avail, 0 };
                ZSTD_outBuffer out = { dst, n, 0 };
                size_t r = ZSTD_decompressStream(zstd, &out, &in);
                if (ZSTD_isError(r)) return false;
                consumed = in.pos;
                produced = out.pos;
                ended = r == 0;                     // frame complete and flushed
            }
            src += consumed;
            avail -= consumed;
            return ended || consumed || produced;
        }
    };

    bool LoadLevel(LevelReader& in, const Image& lv, uint8_t* out, size_t pitch, size_t slice_pitch) {
        for (uint32_t z = 0; z < lv.depth; z++) {
            for (size_t y = 0; y < lv.rows; y++) {
                if (!in.Read(out + z * slice_pitch + y * pitch, lv.row_bytes)) return false;
            }
        }
        return in.Finish();
    }

    // Checks a level index entry against the expected uncompressed size.
    bool CheckEntry(const uint8_t* entry, const Image& lv) {
        uint64_t stored = Get64(entry + 8), uncompressed = Get64(entry + 16);
        return lv.scheme != SCHEME_NONE ? uncompressed == lv.size() : stored >= lv.size();
    }

    // ---- Data Format Descriptor (mandatory in KTX2) ----

    struct Sample { uint32_t offset, bits, channel, lower, upper; };

    Buffer BuildDfd(const FmtInfo& f) {
        enum { R = 0, G = 1, B = 2, S = 13, D = 14, A = 15, EXP = 0x20, SGN = 0x40, FLT = 0x80 };
        const uint32_t ONE = 0x3F800000u, NEG = 0xBF800000u, ALL = 0xFFFFFFFFu;
        Sample s[6];             // RGB9E5 needs the most
        uint32_t count = 0;
        auto add = [&](uint32_t off, uint32_t bits, uint32_t ch, uint32_t lower, uint32_t upper) {
            s[count++] = { off, bits, ch, lower, upper };
            };
        uint32_t model = 1;  // RGBSDA

        auto unorm = [&](uint32_t off, uint32_t bits, uint32_t ch) {
            add(off, bits, ch, 0, bits >= 32 ? ALL : (1u << bits) - 1);
            };
        auto array = [&](uint32_t n, uint32_t bits, int kind, const char* order) {  // 0 unorm, 1 uint, 2 float
            for (uint32_t i = 0; i < n; i++) {
                uint32_t ch = order[i] == 'r' ? R : order[i] == 'g' ? G : order[i] == 'b' ? B : A;
                if (kind == 0) unorm(i * bits, bits, ch);
                else if (kind == 1) add(i * bits, bits, ch, 0, 1);
                else add(i * bits, bits, ch | FLT | SGN, NEG, ONE);
            }
            };

        switch (f.fmt) {
        case k3fmt::RGBA8_UNORM:  array(4, 8, 0, "rgba"); break;
        case k3fmt::BGRA8_UNORM:  array(4, 8, 0, "bgra"); break;
        case k3fmt::RGBA16_UNORM: array(4, 16, 0, "rgba"); break;
        case k3fmt::RGBA16_FLOAT: array(4, 16, 2, "rgba"); break;
        case k3fmt::RGBA16_UINT:  array(4, 16, 1, "rgba"); break;
        case k3fmt::RGBA32_UINT:  array(4, 32, 1, "rgba"); break;
        case k3fmt::RGBA32_FLOAT: array(4, 32, 2, "rgba"); break;
        case k3fmt::RGB8_UNORM:   array(3, 8, 0, "rgb"); break;
        case k3fmt::BGR8_UNORM:   array(3, 8, 0, "bgr"); break;
        case k3fmt::RGB32_FLOAT:  array(3, 32, 2, "rgb"); break;
        case k3fmt::RGB32_UINT:   array(3, 32, 1, "rgb"); break;
        case k3fmt::RG8_UNORM:    array(2, 8, 0, "rg"); break;
        case k3fmt::RG16_UNORM:   array(2, 16, 0, "rg"); break;
        case k3fmt::RG16_FLOAT:   array(2, 16, 2, "rg"); break;
        case k3fmt::RG16_UINT:    array(2, 16, 1, "rg"); break;
        case k3fmt::RG32_UINT:    array(2, 32, 1, "rg"); break;
        case k3fmt::RG32_FLOAT:   array(2, 32, 2, "rg"); break;
        case k3fmt::R8_UNORM:     array(1, 8, 0, "r"); break;
        case k3fmt::R16_UNORM:    array(1, 16, 0, "r"); break;
        case k3fmt::R16_FLOAT:    array(1, 16, 2, "r"); break;
        case k3fmt::R16_UINT:     array(1, 16, 1, "r"); break;
        case k3fmt::R32_UINT:     array(1, 32, 1, "r"); break;
        case k3fmt::R32_FLOAT:    array(1, 32, 2, "r"); break;
        case k3fmt::RGB10A2_UNORM: unorm(0, 10, R); unorm(10, 10, G); unorm(20, 10, B); unorm(30, 2, A); break;
        case k3fmt::BGR5A1_UNORM:  unorm(0, 5, B); unorm(5, 5, G); unorm(10, 5, R); unorm(15, 1, A); break;
        case k3fmt::B5G6R5_UNORM:  unorm(0, 5, B); unorm(5, 6, G); unorm(11, 5, R); break;
        case k3fmt::RGB9E5_FLOAT:
            for (uint32_t c = 0; c < 3; c++) {
                add(c * 9, 9, c, 0, 8448);
                add(27, 5, c | EXP, 15, 31);
            }
            break;
        case k3fmt::BC1_UNORM: model = 128; add(0, 64, 1, 0, ALL); break;
        case k3fmt::BC2_UNORM: model = 129; add(0, 64, A, 0, ALL); add(64, 64, 0, 0, ALL); break;
        case k3fmt::BC3_UNORM: model = 130; add(0, 64, A, 0, ALL); add(64, 64, 0, 0, ALL); break;
        case k3fmt::BC4_UNORM: model = 131; add(0, 64, 0, 0, ALL); break;
        case k3fmt::BC5_UNORM: model = 132; add(0, 64, R, 0, ALL); add(64, 64, G, 0, ALL); break;
        case k3fmt::BC6_UNORM: model = 133; add(0, 128, FLT, 0, ONE); break;
        case k3fmt::BC7_UNORM: model = 134; add(0, 128, 0, 0, ALL); break;
        case k3fmt::D16_UNORM:   unorm(0, 16, D); break;
        case k3fmt::D24X8_UNORM: unorm(0, 24, D); break;
        case k3fmt::D24_UNORM_S8_UINT: add(0, 24, D, 0, 0xFFFFFF); add(24, 8, S, 0, 1); break;
        case k3fmt::D32_FLOAT:   add(0, 32, D | FLT | SGN, NEG, ONE); break;
        case k3fmt::D32_FLOAT_S8X24_UINT: add(0, 32, D | FLT | SGN, NEG, ONE); add(32, 8, S, 0, 1); break;
        default: break;
        }

        Buffer out;
        uint32_t block = 24 + 16 * count;
        out.Put(4 + block, 4);                        // total size
        out.Put(0, 4);                                // Khronos basic descriptor
        out.Put(2, 2); out.Put(block, 2);
        out.Put(model, 1); out.Put(1, 1);             // BT.709 primaries
        out.Put(1, 1); out.Put(0, 1);                 // linear transfer, straight alpha
        out.Put(f.dim - 1, 1); out.Put(f.dim - 1, 1); out.Put(0, 2);
        out.Put(f.bytes, 8);                          // bytesPlane0..7
        for (uint32_t i = 0; i < count; i++) {
            out.Put(s[i].offset, 2); out.Put(s[i].bits - 1, 1); out.Put(s[i].channel, 1);
            out.Put(0, 4);                            // sample position
            out.Put(s[i].lower, 4); out.Put(s[i].upper, 4);
        }
        return out;
    }

    void AddKeyValue(Buffer& kvd, const char* key, const char* value) {
        size_t k = Length(key) + 1, v = Length(value) + 1;
        kvd.Put(k + v, 4);
        kvd.Append(key, k);
        kvd.Append(value, v);
        while (kvd.size % 4) kvd.Put(0, 1);
    }

    // Resolves pitches of 0 and rejects pitches that are too small.
    bool CheckPitches(const Image& img, size_t& pitch, size_t& slice_pitch) {
        if (!pitch) pitch = img.row_bytes;
        if (!slice_pitch) slice_pitch = pitch * img.rows;
        return pitch >= img.row_bytes && (img.depth == 1 || slice_pitch >= pitch * img.rows);
    }

    // Reads the header and key/value data, leaving the position just after the fixed header.
    bool ReadHeaderFromFile(FILE* f, Image& img, k3fmt& fmt) {
        uint8_t h[HEADER_SIZE];
        if (fread(h, 1, HEADER_SIZE, f) != HEADER_SIZE || !ParseHeader(h, img)) return false;
        fmt = img.info->fmt;
        if (img.kvd_length && img.kvd_offset >= HEADER_SIZE) {
            int64_t skip = int64_t(img.kvd_offset) - HEADER_SIZE, consumed = 0;
            if (!Seek(f, skip) || !ResolveFromFile(f, img.kvd_length, fmt, consumed) ||
                !Seek(f, -(skip + consumed)))
                return false;
        }
        return true;
    }

}  // namespace

// ------------------------------------------------------------------------------------------

// On success the file position is left just after the 80-byte fixed header.
// On failure: *format = UNKNOWN, the dimensions are 0, and the file position is
// put back where it was on entry.
void k3ktx2_LoadHeaderInfo(FILE* file_handle,
    uint32_t* width, uint32_t* height, uint32_t* depth, k3fmt* format)
{
    *width = *height = *depth = 0;
    *format = k3fmt::UNKNOWN;
    if (!file_handle) return;

    fpos_t start;
    bool have_start = fgetpos(file_handle, &start) == 0;

    Image img;
    k3fmt fmt;
    if (!ReadHeaderFromFile(file_handle, img, fmt)) {
        if (have_start) fsetpos(file_handle, &start);
        return;
    }
    *width = img.width; *height = img.height;
    *depth = img.level_count > 1 ? 0 : img.depth;
    *format = fmt;
}

// On failure nothing is reported; check ferror/feof if you need to know.
void K3CALLBACK k3ktx2_LoadData(FILE* file_handle, uint32_t pitch, uint32_t slice_pitch, void* data)
{
    uint8_t h[HEADER_SIZE], index[MAX_LEVELS * LEVEL_ENTRY];
    Image img;
    if (!file_handle || !data || !Seek(file_handle, -int64_t(HEADER_SIZE)) ||
        fread(h, 1, HEADER_SIZE, file_handle) != HEADER_SIZE || !ParseHeader(h, img))
        return;

    size_t index_size = img.level_count * LEVEL_ENTRY;
    if (fread(index, 1, index_size, file_handle) != index_size) return;
    int64_t pos = int64_t(HEADER_SIZE + index_size);    // relative to the start of the KTX2 data

    uint8_t* out = static_cast<uint8_t*>(data);
    for (uint32_t i = 0; i < img.level_count; i++) {
        Image lv = Level(img, i);
        size_t p = pitch, sp = img.level_count > 1 ? 0 : slice_pitch;
        const uint8_t* entry = index + i * LEVEL_ENTRY;
        uint64_t offset = Get64(entry), length = Get64(entry + 8);
        if (!CheckPitches(lv, p, sp) || !CheckEntry(entry, lv) || offset > uint64_t(INT64_MAX) ||
            !Seek(file_handle, int64_t(offset) - pos))
            return;

        LevelReader in(file_handle, nullptr, length, lv.scheme);
        if (!LoadLevel(in, lv, out, p, sp)) return;
        pos = int64_t(offset + length - in.left);
        out += p * lv.rows;                             // start of the next mip
    }
}

// Writes a KTX2 file starting at the current position.
// depth = 0 writes a 2D texture with its full mip chain (slice_pitch is ignored).
// depth > 1 is written as a 3D texture (as a 2D array for depth formats, which can't be 3D).
void K3CALLBACK k3ktx2_SaveData(FILE* file_handle,
    uint32_t width, uint32_t height, uint32_t depth,
    uint32_t pitch, uint32_t slice_pitch, k3fmt format,
    const void* data)
{
    const FmtInfo* info = FindByFmt(format);
    if (!file_handle || !data || !info || !width || !height ||
        width > MAX_DIM || height > MAX_DIM || depth > MAX_DIM)
        return;

    Image img = {};
    img.info = info;
    img.width = width; img.height = height; img.depth = depth ? depth : 1;
    img.level_count = depth ? 1 : FullChainLength(width, height);
    SetLayout(img);
    size_t p = pitch, sp = slice_pitch;
    if (!CheckPitches(img, p, sp)) return;

    // Formats that share a VkFormat are written using the base format's descriptor.
    const FmtInfo& base = *FindByVk(info->vk);
    Buffer dfd = BuildDfd(base);

    Buffer kvd;  // keys must be in sorted order
    if (format == k3fmt::R32_UNORM || format == k3fmt::RG32_UNORM || format == k3fmt::RGBA32_UNORM)
        AddKeyValue(kvd, "K3format", "unorm32");
    if (format == k3fmt::RGBX8_UNORM || format == k3fmt::BGRX8_UNORM)
        AddKeyValue(kvd, "KTXswizzle", "rgb1");
    if (format == k3fmt::A8_UNORM)
        AddKeyValue(kvd, "KTXswizzle", "000r");
    AddKeyValue(kvd, "KTXwriter", "k3ktx2");

    bool is_depth = info->vk >= 124 && info->vk <= 130;
    uint32_t dfd_offset = HEADER_SIZE + img.level_count * LEVEL_ENTRY;
    uint32_t kvd_offset = dfd_offset + dfd.size;

    // Each level is aligned to lcm(block size, 4). The file holds the smallest mip first.
    uint32_t align = info->bytes;
    while (align % 4) align += info->bytes;
    uint64_t offset[MAX_LEVELS];
    uint64_t end = uint64_t(kvd_offset) + kvd.size;
    for (uint32_t i = img.level_count; i-- > 0;) {
        offset[i] = (end + align - 1) / align * align;
        end = offset[i] + Level(img, i).size();
    }

    Buffer out;
    out.Append(KTX2_ID, 12);
    out.Put(info->vk, 4);
    out.Put(info->type_size, 4);
    out.Put(width, 4);
    out.Put(height, 4);
    out.Put((img.depth > 1 && !is_depth) ? img.depth : 0, 4);  // pixelDepth
    out.Put((img.depth > 1 && is_depth) ? img.depth : 0, 4);   // layerCount
    out.Put(1, 4);                                             // faceCount
    out.Put(img.level_count, 4);
    out.Put(0, 4);                                             // no supercompression
    out.Put(dfd_offset, 4); out.Put(dfd.size, 4);
    out.Put(kvd_offset, 4); out.Put(kvd.size, 4);
    out.Put(0, 8); out.Put(0, 8);                             // no SGD
    for (uint32_t i = 0; i < img.level_count; i++) {            // level index, mip 0 first
        uint64_t size = Level(img, i).size();
        out.Put(offset[i], 8); out.Put(size, 8); out.Put(size, 8);
    }
    out.Append(dfd.data, dfd.size);
    out.Append(kvd.data, kvd.size);
    if (fwrite(out.data, 1, out.size, file_handle) != out.size) return;

    uint64_t written = out.size;
    const uint8_t zeros[48] = {};                               // alignment is at most 48
    for (uint32_t i = img.level_count; i-- > 0;) {
        size_t pad = size_t(offset[i] - written);
        if (fwrite(zeros, 1, pad, file_handle) != pad) return;

        // Find this level in data: it follows all the larger levels.
        const uint8_t* base = static_cast<const uint8_t*>(data);
        for (uint32_t j = 0; j < i; j++) {
            Image larger = Level(img, j);
            base += (pitch ? p : larger.row_bytes) * larger.rows;
        }

        Image lv = Level(img, i);
        size_t level_pitch = pitch ? p : lv.row_bytes;
        for (uint32_t z = 0; z < lv.depth; z++) {
            for (size_t y = 0; y < lv.rows; y++) {
                const uint8_t* src = base + z * sp + y * level_pitch;
                if (fwrite(src, 1, lv.row_bytes, file_handle) != lv.row_bytes) return;
            }
        }
        written = offset[i] + lv.size();
    }
}

// Returns the number of bytes consumed (80), or 0 on failure.
uint32_t K3CALLBACK k3ktx2_LoadHeaderInfoFromMem(void* mem, uint32_t mem_size,
    uint32_t* width, uint32_t* height, uint32_t* depth, k3fmt* format)
{
    *width = *height = *depth = 0;
    *format = k3fmt::UNKNOWN;

    const uint8_t* m = static_cast<const uint8_t*>(mem);
    Image img;
    if (!m || mem_size < HEADER_SIZE || !ParseHeader(m, img)) return 0;

    k3fmt fmt = img.info->fmt;
    if (img.kvd_length && img.kvd_offset >= HEADER_SIZE &&
        uint64_t(img.kvd_offset) + img.kvd_length <= mem_size)
        fmt = ResolveFromMem(fmt, m + img.kvd_offset, img.kvd_length);

    *width = img.width; *height = img.height;
    *depth = img.level_count > 1 ? 0 : img.depth;
    *format = fmt;
    return HEADER_SIZE;
}

// mem = original buffer + 80, mem_size = original size - 80.
void K3CALLBACK k3ktx2_LoadDataFromMem(void* mem, uint32_t mem_size, uint32_t pitch, uint32_t slice_pitch, void* data)
{
    if (!mem || !data) return;
    const uint8_t* m = static_cast<const uint8_t*>(mem);
    Image img;
    if (!ParseHeader(m - HEADER_SIZE, img) || mem_size < img.level_count * LEVEL_ENTRY) return;

    uint8_t* out = static_cast<uint8_t*>(data);
    for (uint32_t i = 0; i < img.level_count; i++) {
        Image lv = Level(img, i);
        size_t p = pitch, sp = img.level_count > 1 ? 0 : slice_pitch;
        const uint8_t* entry = m + i * LEVEL_ENTRY;
        uint64_t offset = Get64(entry), length = Get64(entry + 8);
        if (!CheckPitches(lv, p, sp) || !CheckEntry(entry, lv) || offset < HEADER_SIZE) return;
        offset -= HEADER_SIZE;                          // make relative to mem
        if (offset > mem_size || length > mem_size - offset) return;

        LevelReader in(nullptr, m + offset, length, lv.scheme);
        if (!LoadLevel(in, lv, out, p, sp)) return;
        out += p * lv.rows;                             // start of the next mip
    }
}
