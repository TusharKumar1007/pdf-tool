#include "engines/convert/ZipArchive.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <algorithm>
#include <array>
#include <cstring>

namespace pdfstudio {

namespace {

// Little-endian readers/writers
inline uint16_t readU16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

inline uint32_t readU32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

inline void writeU16(QByteArray& out, uint16_t v) {
    out.append(static_cast<char>(v & 0xFFu));
    out.append(static_cast<char>((v >> 8) & 0xFFu));
}

inline void writeU32(QByteArray& out, uint32_t v) {
    out.append(static_cast<char>(v & 0xFFu));
    out.append(static_cast<char>((v >> 8) & 0xFFu));
    out.append(static_cast<char>((v >> 16) & 0xFFu));
    out.append(static_cast<char>((v >> 24) & 0xFFu));
}

// ============================================================================
// RFC 1951 (DEFLATE) minimal, self-contained inflater (adapted from zlib puff)
// ============================================================================
struct BitReader {
    const uint8_t* data = nullptr;
    size_t len = 0;
    size_t pos = 0;
    uint32_t bitbuf = 0;
    int bitcnt = 0;

    int bits(int need) {
        uint32_t val = bitbuf;
        while (bitcnt < need) {
            if (pos >= len) return -1;
            val |= static_cast<uint32_t>(data[pos++]) << bitcnt;
            bitcnt += 8;
        }
        bitbuf = val >> need;
        bitcnt -= need;
        return static_cast<int>(val & ((1u << need) - 1u));
    }
};

struct Huffman {
    static constexpr int MAXBITS = 15;
    std::array<int16_t, MAXBITS + 1> count{};
    std::vector<int16_t> symbol;

    explicit Huffman(int maxSyms) : symbol(static_cast<size_t>(maxSyms), 0) {}

    int construct(const int16_t* lengths, int n) {
        count.fill(0);
        for (int s = 0; s < n; ++s) {
            if (lengths[s] < 0 || lengths[s] > MAXBITS) return -1;
            count[lengths[s]]++;
        }
        if (count[0] == n) return 0; // complete empty code

        int left = 1;
        for (int len = 1; len <= MAXBITS; ++len) {
            left <<= 1;
            left -= count[len];
            if (left < 0) return -1; // over-subscribed
        }

        std::array<int16_t, MAXBITS + 1> offs{};
        offs[1] = 0;
        for (int len = 1; len < MAXBITS; ++len) {
            offs[len + 1] = static_cast<int16_t>(offs[len] + count[len]);
        }
        for (int s = 0; s < n; ++s) {
            if (lengths[s] != 0) {
                symbol[static_cast<size_t>(offs[lengths[s]]++)] = static_cast<int16_t>(s);
            }
        }
        return left; // 0 = complete
    }

    int decode(BitReader& br) const {
        int code = 0;
        int first = 0;
        int index = 0;
        for (int len = 1; len <= MAXBITS; ++len) {
            const int b = br.bits(1);
            if (b < 0) return -1;
            code |= b;
            const int cnt = count[len];
            if (code - cnt < first) {
                return symbol[static_cast<size_t>(index + (code - first))];
            }
            index += cnt;
            first += cnt;
            first <<= 1;
            code <<= 1;
        }
        return -10;
    }
};

bool decodeCodes(BitReader& br, const Huffman& lencode, const Huffman& distcode, QByteArray& out) {
    static constexpr int16_t lens[29] = {
        3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
        35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258
    };
    static constexpr int16_t lext[29] = {
        0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
        3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0
    };
    static constexpr int16_t dists[30] = {
        1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
        257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577
    };
    static constexpr int16_t dext[30] = {
        0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
        7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13
    };

    // Guard against zip-bomb malformed streams (cap at 256 MB per entry)
    constexpr int MAX_OUT = 256 * 1024 * 1024;

    while (true) {
        int sym = lencode.decode(br);
        if (sym < 0) return false;
        if (sym < 256) {
            if (out.size() >= MAX_OUT) return false;
            out.append(static_cast<char>(sym));
        } else if (sym == 256) {
            return true;
        } else {
            sym -= 257;
            if (sym >= 29) return false;
            const int extraL = br.bits(lext[sym]);
            if (extraL < 0) return false;
            int length = lens[sym] + extraL;

            int dsym = distcode.decode(br);
            if (dsym < 0 || dsym >= 30) return false;
            const int extraD = br.bits(dext[dsym]);
            if (extraD < 0) return false;
            int dist = dists[dsym] + extraD;
            if (dist <= 0 || dist > out.size()) return false;
            if (out.size() + length > MAX_OUT) return false;

            while (length-- > 0) {
                const char c = out[out.size() - dist];
                out.append(c);
            }
        }
    }
}

bool decodeStored(BitReader& br, QByteArray& out) {
    br.bitbuf = 0;
    br.bitcnt = 0;
    if (br.pos + 4 > br.len) return false;
    const uint16_t blockLen = readU16(br.data + br.pos);
    const uint16_t nlen = readU16(br.data + br.pos + 2);
    if ((blockLen ^ 0xFFFFu) != nlen) return false;
    br.pos += 4;
    if (br.pos + blockLen > br.len) return false;
    out.append(reinterpret_cast<const char*>(br.data + br.pos), static_cast<int>(blockLen));
    br.pos += blockLen;
    return true;
}

bool decodeFixed(BitReader& br, QByteArray& out) {
    static const Huffman lencode = [] {
        std::array<int16_t, 288> lengths{};
        int s = 0;
        for (; s < 144; ++s) lengths[s] = 8;
        for (; s < 256; ++s) lengths[s] = 9;
        for (; s < 280; ++s) lengths[s] = 7;
        for (; s < 288; ++s) lengths[s] = 8;
        Huffman h(288);
        h.construct(lengths.data(), 288);
        return h;
    }();
    static const Huffman distcode = [] {
        std::array<int16_t, 30> lengths{};
        lengths.fill(5);
        Huffman h(30);
        h.construct(lengths.data(), 30);
        return h;
    }();
    return decodeCodes(br, lencode, distcode, out);
}

bool decodeDynamic(BitReader& br, QByteArray& out) {
    static constexpr int16_t order[19] = {
        16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15
    };
    const int nlen = br.bits(5) + 257;
    const int ndist = br.bits(5) + 1;
    const int ncode = br.bits(4) + 4;
    if (nlen > 286 || ndist > 30 || ncode > 19) return false;

    std::array<int16_t, 316> lengths{};
    for (int i = 0; i < ncode; ++i) {
        const int v = br.bits(3);
        if (v < 0) return false;
        lengths[order[i]] = static_cast<int16_t>(v);
    }
    Huffman codelen(19);
    if (codelen.construct(lengths.data(), 19) != 0) return false;

    int idx = 0;
    while (idx < nlen + ndist) {
        int sym = codelen.decode(br);
        if (sym < 0) return false;
        if (sym < 16) {
            lengths[idx++] = static_cast<int16_t>(sym);
        } else {
            int val = 0;
            int rep = 0;
            if (sym == 16) {
                if (idx == 0) return false;
                val = lengths[idx - 1];
                const int e = br.bits(2);
                if (e < 0) return false;
                rep = 3 + e;
            } else if (sym == 17) {
                const int e = br.bits(3);
                if (e < 0) return false;
                rep = 3 + e;
            } else {
                const int e = br.bits(7);
                if (e < 0) return false;
                rep = 11 + e;
            }
            if (idx + rep > nlen + ndist) return false;
            while (rep-- > 0) lengths[idx++] = static_cast<int16_t>(val);
        }
    }

    if (lengths[256] == 0) return false;
    Huffman lencode(286);
    if (lencode.construct(lengths.data(), nlen) < 0) return false;
    Huffman distcode(30);
    if (distcode.construct(lengths.data() + nlen, ndist) < 0) return false;

    return decodeCodes(br, lencode, distcode, out);
}

} // namespace

uint32_t ZipArchive::crc32(const uint8_t* data, size_t len) {
    static const std::array<uint32_t, 256> table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) {
                c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            }
            t[i] = c;
        }
        return t;
    }();
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        c = table[(c ^ data[i]) & 0xFFu] ^ (c >> 8);
    }
    return c ^ 0xFFFFFFFFu;
}

Result<QByteArray> ZipArchive::inflateRawDeflate(const QByteArray& compressed) {
    BitReader br;
    br.data = reinterpret_cast<const uint8_t*>(compressed.constData());
    br.len = static_cast<size_t>(compressed.size());

    QByteArray out;
    out.reserve(std::max<qsizetype>(1024, compressed.size() * 3));

    int last = 0;
    do {
        last = br.bits(1);
        if (last < 0) {
            return Result<QByteArray>::err("DEFLATE_EOF", "Unexpected end of DEFLATE stream.");
        }
        const int type = br.bits(2);
        bool ok = false;
        if (type == 0) {
            ok = decodeStored(br, out);
        } else if (type == 1) {
            ok = decodeFixed(br, out);
        } else if (type == 2) {
            ok = decodeDynamic(br, out);
        } else {
            return Result<QByteArray>::err("DEFLATE_BAD_BLOCK", "Invalid DEFLATE block type.");
        }
        if (!ok) {
            return Result<QByteArray>::err("DEFLATE_CORRUPT", "Failed to decompress ZIP entry.");
        }
    } while (!last);

    return Result<QByteArray>::ok(std::move(out));
}

QString ZipArchive::normalizeEntryName(const QString& name) {
    QString n = name;
    n.replace('\\', '/');
    while (n.startsWith('/')) n.remove(0, 1);
    return n;
}

Result<void> ZipArchive::loadFromFile(const QString& filePath) {
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly)) {
        return Result<void>::err("FILE_OPEN_FAILED", QString("Cannot open archive: %1").arg(filePath));
    }
    return loadFromBytes(f.readAll());
}

Result<void> ZipArchive::loadFromBytes(const QByteArray& zipBytes) {
    m_entries.clear();
    const auto* raw = reinterpret_cast<const uint8_t*>(zipBytes.constData());
    const size_t total = static_cast<size_t>(zipBytes.size());
    if (total < 22) {
        return Result<void>::err("ZIP_INVALID", "File is too small to be a valid ZIP/OpenXML archive.");
    }

    // Locate End of Central Directory (EOCD) record (signature 0x06054b50)
    const size_t maxSearch = std::min<size_t>(total, 65557);
    size_t eocd = std::string::npos;
    for (size_t i = total - 22; ; --i) {
        if (readU32(raw + i) == 0x06054b50u) {
            eocd = i;
            break;
        }
        if (i == 0 || (total - i) >= maxSearch) break;
    }
    if (eocd == std::string::npos) {
        return Result<void>::err("ZIP_NO_EOCD", "ZIP End of Central Directory record not found.");
    }

    const uint16_t entryCount = readU16(raw + eocd + 10);
    const uint32_t cdSize = readU32(raw + eocd + 12);
    const uint32_t cdOffset = readU32(raw + eocd + 16);
    if (static_cast<size_t>(cdOffset) + static_cast<size_t>(cdSize) > total) {
        return Result<void>::err("ZIP_BAD_CD", "ZIP Central Directory is out of bounds.");
    }

    size_t pos = cdOffset;
    for (uint16_t i = 0; i < entryCount; ++i) {
        if (pos + 46 > total || readU32(raw + pos) != 0x02014b50u) {
            return Result<void>::err("ZIP_BAD_CD_ENTRY", "Invalid ZIP Central Directory header.");
        }
        const uint16_t method = readU16(raw + pos + 10);
        const uint32_t compSize = readU32(raw + pos + 20);
        const uint16_t nameLen = readU16(raw + pos + 28);
        const uint16_t extraLen = readU16(raw + pos + 30);
        const uint16_t commentLen = readU16(raw + pos + 32);
        const uint32_t localOffset = readU32(raw + pos + 42);

        if (pos + 46 + nameLen + extraLen + commentLen > total) {
            return Result<void>::err("ZIP_BAD_CD_LEN", "Truncated ZIP Central Directory entry.");
        }
        const QString name = normalizeEntryName(
            QString::fromUtf8(reinterpret_cast<const char*>(raw + pos + 46), nameLen));
        pos += 46 + nameLen + extraLen + commentLen;

        // Skip directory entries
        if (name.endsWith('/')) continue;

        if (static_cast<size_t>(localOffset) + 30 > total ||
            readU32(raw + localOffset) != 0x04034b50u) {
            return Result<void>::err("ZIP_BAD_LOCAL_HDR", "Invalid ZIP local file header.");
        }
        const uint16_t lNameLen = readU16(raw + localOffset + 26);
        const uint16_t lExtraLen = readU16(raw + localOffset + 28);
        const size_t dataOffset = static_cast<size_t>(localOffset) + 30 + lNameLen + lExtraLen;
        if (dataOffset + compSize > total) {
            return Result<void>::err("ZIP_BAD_DATA", QString("Truncated ZIP entry data: %1").arg(name));
        }

        const QByteArray payload = zipBytes.mid(static_cast<int>(dataOffset), static_cast<int>(compSize));
        if (method == 0) {
            m_entries.insert(name, payload);
        } else if (method == 8) {
            auto inflated = inflateRawDeflate(payload);
            if (inflated.isErr()) {
                return Result<void>::err(inflated.error().code,
                                         QString("%1 (%2)").arg(inflated.error().message, name));
            }
            m_entries.insert(name, std::move(inflated.value()));
        } else {
            return Result<void>::err("ZIP_UNSUPPORTED_METHOD",
                                     QString("Unsupported ZIP compression method %1 in %2").arg(method).arg(name));
        }
    }

    return Result<void>::ok();
}

bool ZipArchive::contains(const QString& entryName) const {
    return m_entries.contains(normalizeEntryName(entryName));
}

QStringList ZipArchive::entries() const {
    return m_entries.keys();
}

QByteArray ZipArchive::readEntry(const QString& entryName) const {
    return m_entries.value(normalizeEntryName(entryName));
}

void ZipArchive::setEntry(const QString& entryName, const QByteArray& data) {
    m_entries.insert(normalizeEntryName(entryName), data);
}

void ZipArchive::removeEntry(const QString& entryName) {
    m_entries.remove(normalizeEntryName(entryName));
}

QByteArray ZipArchive::toBytes() const {
    QByteArray out;
    QByteArray centralDir;

    for (auto it = m_entries.constBegin(); it != m_entries.constEnd(); ++it) {
        const QByteArray nameUtf8 = it.key().toUtf8();
        const QByteArray& data = it.value();
        const uint32_t crc = crc32(reinterpret_cast<const uint8_t*>(data.constData()),
                                   static_cast<size_t>(data.size()));
        const uint32_t localOffset = static_cast<uint32_t>(out.size());
        const uint32_t sz = static_cast<uint32_t>(data.size());

        // Local file header (STORE, method 0, UTF-8 flag bit 11)
        writeU32(out, 0x04034b50u);
        writeU16(out, 20);          // version needed (2.0)
        writeU16(out, 0x0800u);     // UTF-8 filename flag
        writeU16(out, 0);           // compression method: STORE
        writeU16(out, 0);           // mod time
        writeU16(out, 0x5421u);     // mod date (2022-01-01)
        writeU32(out, crc);
        writeU32(out, sz);
        writeU32(out, sz);
        writeU16(out, static_cast<uint16_t>(nameUtf8.size()));
        writeU16(out, 0);           // extra len
        out.append(nameUtf8);
        out.append(data);

        // Central directory header
        writeU32(centralDir, 0x02014b50u);
        writeU16(centralDir, 20);      // version made by
        writeU16(centralDir, 20);      // version needed
        writeU16(centralDir, 0x0800u); // UTF-8 filename flag
        writeU16(centralDir, 0);       // method: STORE
        writeU16(centralDir, 0);       // mod time
        writeU16(centralDir, 0x5421u); // mod date
        writeU32(centralDir, crc);
        writeU32(centralDir, sz);
        writeU32(centralDir, sz);
        writeU16(centralDir, static_cast<uint16_t>(nameUtf8.size()));
        writeU16(centralDir, 0);       // extra len
        writeU16(centralDir, 0);       // comment len
        writeU16(centralDir, 0);       // disk number
        writeU16(centralDir, 0);       // internal attrs
        writeU32(centralDir, 0);       // external attrs
        writeU32(centralDir, localOffset);
        centralDir.append(nameUtf8);
    }

    const uint32_t cdOffset = static_cast<uint32_t>(out.size());
    const uint32_t cdSize = static_cast<uint32_t>(centralDir.size());
    const uint16_t count = static_cast<uint16_t>(m_entries.size());

    out.append(centralDir);

    // End of Central Directory (EOCD)
    writeU32(out, 0x06054b50u);
    writeU16(out, 0);
    writeU16(out, 0);
    writeU16(out, count);
    writeU16(out, count);
    writeU32(out, cdSize);
    writeU32(out, cdOffset);
    writeU16(out, 0);

    return out;
}

Result<void> ZipArchive::saveToFile(const QString& filePath) const {
    const QFileInfo fi(filePath);
    QDir().mkpath(fi.absolutePath());
    QFile f(filePath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return Result<void>::err("FILE_WRITE_FAILED", QString("Cannot write archive: %1").arg(filePath));
    }
    const QByteArray bytes = toBytes();
    if (f.write(bytes) != bytes.size()) {
        return Result<void>::err("FILE_WRITE_INCOMPLETE", QString("Incomplete write to: %1").arg(filePath));
    }
    f.close();
    return Result<void>::ok();
}

} // namespace pdfstudio
