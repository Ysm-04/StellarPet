#include "CharacterZipArchive.h"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QSet>
#include <QStringDecoder>
#include <QStringList>
#include <QVector>

#include <algorithm>
#include <array>
#include <cstring>

namespace
{
constexpr quint32 SignatureEocd = 0x06054b50U;
constexpr quint32 SignatureCentralDir = 0x02014b50U;
constexpr quint32 SignatureLocalHeader = 0x04034b50U;

constexpr quint16 FlagEncrypted = 0x0001U;
constexpr quint16 FlagUtf8 = 0x0800U;

constexpr quint16 MethodStore = 0U;
constexpr quint16 MethodDeflate = 8U;

constexpr int MaxHuffmanBits = 15;
constexpr int MaxLitLenCodes = 288;
constexpr int MaxDistCodes = 32;

struct ZipEntry
{
    QString relativePath;
    bool isDirectory = false;
    bool isSystemMetadata = false;
    quint16 compressionMethod = 0;
    quint32 crc32 = 0;
    qint64 compressedSize = 0;
    qint64 uncompressedSize = 0;
    qint64 localHeaderOffset = 0;
};

bool setError(QString *errorMessage, const QString &message)
{
    if (errorMessage != nullptr)
    {
        *errorMessage = message;
    }
    return false;
}

quint16 readLe16(const char *data)
{
    return static_cast<quint16>(static_cast<unsigned char>(data[0]))
        | (static_cast<quint16>(static_cast<unsigned char>(data[1])) << 8);
}

quint32 readLe32(const char *data)
{
    return static_cast<quint32>(static_cast<unsigned char>(data[0]))
        | (static_cast<quint32>(static_cast<unsigned char>(data[1])) << 8)
        | (static_cast<quint32>(static_cast<unsigned char>(data[2])) << 16)
        | (static_cast<quint32>(static_cast<unsigned char>(data[3])) << 24);
}

quint32 computeCrc32(const QByteArray &data)
{
    quint32 crc = 0xFFFFFFFFU;
    for (const char ch : data)
    {
        crc ^= static_cast<quint8>(ch);
        for (int bit = 0; bit < 8; ++bit)
        {
            const quint32 mask = (crc & 1U) ? 0xEDB88320U : 0U;
            crc = (crc >> 1) ^ mask;
        }
    }
    return crc ^ 0xFFFFFFFFU;
}

QString decodeEntryName(const QByteArray &rawBytes, bool forceUtf8)
{
    if (rawBytes.contains('\0'))
    {
        return {};
    }

    QStringDecoder utf8Decoder(QStringDecoder::Utf8);
    const QString utf8Text = utf8Decoder.decode(rawBytes);
    if (forceUtf8)
    {
        return utf8Decoder.hasError() ? QString() : utf8Text;
    }

    if (!utf8Decoder.hasError())
    {
        return utf8Text;
    }

    return QString::fromLocal8Bit(rawBytes);
}

bool normalizeZipRelativePath(
    const QString &decodedPath,
    bool declaredDirectory,
    QString *normalizedPathOut,
    bool *isDirectoryOut,
    QString *errorMessage)
{
    QString path = decodedPath;
    path.replace(QLatin1Char('\\'), QLatin1Char('/'));

    for (const QChar ch : path)
    {
        if (ch.unicode() < 0x20U)
        {
            return setError(errorMessage, QStringLiteral("压缩包包含非法控制字符路径。"));
        }
    }

    const bool hasTrailingSlash = path.endsWith(QLatin1Char('/'));
    while (path.endsWith(QLatin1Char('/')))
    {
        path.chop(1);
    }

    if (path.isEmpty())
    {
        if (declaredDirectory || hasTrailingSlash)
        {
            *normalizedPathOut = QString();
            *isDirectoryOut = true;
            return true;
        }
        return setError(errorMessage, QStringLiteral("压缩包包含空文件名条目。"));
    }

    if (path.startsWith(QLatin1Char('/')) || path.contains(QLatin1Char(':')))
    {
        return setError(errorMessage, QStringLiteral("压缩包包含不允许的绝对路径或盘符路径：") + decodedPath);
    }

    const QStringList segments = path.split(QLatin1Char('/'), Qt::KeepEmptyParts);
    if (segments.size() > CharacterZipArchive::MaxPathDepth)
    {
        return setError(errorMessage, QStringLiteral("压缩包目录层级超过安全限制（最多 %1 层）。")
            .arg(CharacterZipArchive::MaxPathDepth));
    }

    for (const QString &segment : segments)
    {
        if (segment.isEmpty() || segment == QStringLiteral(".") || segment == QStringLiteral(".."))
        {
            return setError(errorMessage, QStringLiteral("压缩包包含越界或非法路径段：") + decodedPath);
        }
    }

    *normalizedPathOut = path;
    *isDirectoryOut = declaredDirectory || hasTrailingSlash;
    return true;
}

bool isSymlinkEntry(quint16 versionMadeBy, quint32 externalAttr)
{
    const quint8 hostOs = static_cast<quint8>((versionMadeBy >> 8) & 0xFFU);
    if (hostOs == 3U || hostOs == 19U)
    {
        const quint32 unixType = (externalAttr >> 16) & 0170000U;
        if (unixType == 0120000U)
        {
            return true;
        }
    }

    if (hostOs == 0U || hostOs == 10U || hostOs == 11U || hostOs == 14U)
    {
        if ((externalAttr & 0x0400U) != 0U)
        {
            return true;
        }
    }

    return false;
}

struct HuffmanTable
{
    std::array<int, MaxHuffmanBits + 1> counts{};
    std::vector<int> symbols;
};

bool buildHuffmanTable(const int *lengths, int symbolCount, HuffmanTable *tableOut)
{
    tableOut->counts.fill(0);
    for (int i = 0; i < symbolCount; ++i)
    {
        const int len = lengths[i];
        if (len < 0 || len > MaxHuffmanBits)
        {
            return false;
        }
        ++tableOut->counts[len];
    }

    if (tableOut->counts[0] == symbolCount)
    {
        tableOut->symbols.clear();
        return true;
    }

    int left = 1;
    for (int len = 1; len <= MaxHuffmanBits; ++len)
    {
        left <<= 1;
        left -= tableOut->counts[len];
        if (left < 0)
        {
            return false;
        }
    }

    std::array<int, MaxHuffmanBits + 1> offsets{};
    for (int len = 1; len < MaxHuffmanBits; ++len)
    {
        offsets[len + 1] = offsets[len] + tableOut->counts[len];
    }

    tableOut->symbols.assign(symbolCount, 0);
    for (int symbol = 0; symbol < symbolCount; ++symbol)
    {
        const int len = lengths[symbol];
        if (len != 0)
        {
            tableOut->symbols[offsets[len]++] = symbol;
        }
    }

    return true;
}

class BitReader
{
public:
    BitReader(const char *data, qint64 size)
        : m_data(reinterpret_cast<const quint8 *>(data))
        , m_size(size)
    {
    }

    bool readBit(int *bitOut)
    {
        if (m_bitCount == 0)
        {
            if (m_bytePos >= m_size)
            {
                return false;
            }
            m_bitBuffer = m_data[m_bytePos++];
            m_bitCount = 8;
        }

        *bitOut = static_cast<int>(m_bitBuffer & 1U);
        m_bitBuffer >>= 1;
        --m_bitCount;
        return true;
    }

    bool readBits(int count, quint32 *valueOut)
    {
        quint32 value = 0;
        for (int i = 0; i < count; ++i)
        {
            int bit = 0;
            if (!readBit(&bit))
            {
                return false;
            }
            value |= (static_cast<quint32>(bit) << i);
        }
        *valueOut = value;
        return true;
    }

    void alignToByte()
    {
        m_bitBuffer = 0;
        m_bitCount = 0;
    }

    bool readBytes(qint64 count, const quint8 **ptrOut)
    {
        alignToByte();
        if (count < 0 || m_bytePos + count > m_size)
        {
            return false;
        }
        *ptrOut = m_data + m_bytePos;
        m_bytePos += count;
        return true;
    }

private:
    const quint8 *m_data = nullptr;
    qint64 m_size = 0;
    qint64 m_bytePos = 0;
    quint32 m_bitBuffer = 0;
    int m_bitCount = 0;
};

int decodeHuffmanSymbol(BitReader &reader, const HuffmanTable &table)
{
    int code = 0;
    int first = 0;
    int index = 0;
    for (int len = 1; len <= MaxHuffmanBits; ++len)
    {
        int bit = 0;
        if (!reader.readBit(&bit))
        {
            return -1;
        }
        code |= bit;
        const int count = table.counts[len];
        if (code - count < first)
        {
            const int symIndex = index + (code - first);
            if (symIndex < 0 || symIndex >= static_cast<int>(table.symbols.size()))
            {
                return -1;
            }
            return table.symbols[symIndex];
        }
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    return -1;
}

const std::array<int, 29> LengthBases = {
    3, 4, 5, 6, 7, 8, 9, 10, 11, 13,
    15, 17, 19, 23, 27, 31, 35, 43, 51, 59,
    67, 83, 99, 115, 131, 163, 195, 227, 258
};
const std::array<int, 29> LengthExtraBits = {
    0, 0, 0, 0, 0, 0, 0, 0, 1, 1,
    1, 1, 2, 2, 2, 2, 3, 3, 3, 3,
    4, 4, 4, 4, 5, 5, 5, 5, 0
};
const std::array<int, 30> DistBases = {
    1, 2, 3, 4, 5, 7, 9, 13, 17, 25,
    33, 49, 65, 97, 129, 193, 257, 385, 513, 769,
    1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577
};
const std::array<int, 30> DistExtraBits = {
    0, 0, 0, 0, 1, 1, 2, 2, 3, 3,
    4, 4, 5, 5, 6, 6, 7, 7, 8, 8,
    9, 9, 10, 10, 11, 11, 12, 12, 13, 13
};
const std::array<int, 19> CodeLengthOrder = {
    16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15
};

bool buildFixedHuffmanTables(HuffmanTable *litLenOut, HuffmanTable *distOut)
{
    std::array<int, MaxLitLenCodes> litLengths{};
    for (int i = 0; i <= 143; ++i) litLengths[i] = 8;
    for (int i = 144; i <= 255; ++i) litLengths[i] = 9;
    for (int i = 256; i <= 279; ++i) litLengths[i] = 7;
    for (int i = 280; i <= 287; ++i) litLengths[i] = 8;

    std::array<int, MaxDistCodes> distLengths{};
    distLengths.fill(5);

    return buildHuffmanTable(litLengths.data(), MaxLitLenCodes, litLenOut)
        && buildHuffmanTable(distLengths.data(), MaxDistCodes, distOut);
}

bool buildDynamicHuffmanTables(BitReader &reader, HuffmanTable *litLenOut, HuffmanTable *distOut)
{
    quint32 hlitBits = 0;
    quint32 hdistBits = 0;
    quint32 hclenBits = 0;
    if (!reader.readBits(5, &hlitBits)
        || !reader.readBits(5, &hdistBits)
        || !reader.readBits(4, &hclenBits))
    {
        return false;
    }

    const int nlen = static_cast<int>(hlitBits) + 257;
    const int ndist = static_cast<int>(hdistBits) + 1;
    const int ncode = static_cast<int>(hclenBits) + 4;
    if (nlen > MaxLitLenCodes || ndist > MaxDistCodes || ncode > 19)
    {
        return false;
    }

    std::array<int, 19> clLengths{};
    for (int i = 0; i < ncode; ++i)
    {
        quint32 val = 0;
        if (!reader.readBits(3, &val))
        {
            return false;
        }
        clLengths[CodeLengthOrder[i]] = static_cast<int>(val);
    }

    HuffmanTable codeLenTable;
    if (!buildHuffmanTable(clLengths.data(), 19, &codeLenTable))
    {
        return false;
    }

    std::vector<int> lengths(static_cast<size_t>(nlen + ndist), 0);
    int index = 0;
    while (index < nlen + ndist)
    {
        const int sym = decodeHuffmanSymbol(reader, codeLenTable);
        if (sym < 0)
        {
            return false;
        }
        if (sym < 16)
        {
            lengths[index++] = sym;
            continue;
        }

        int repeat = 0;
        int fillValue = 0;
        quint32 extra = 0;
        if (sym == 16)
        {
            if (index == 0 || !reader.readBits(2, &extra))
            {
                return false;
            }
            fillValue = lengths[index - 1];
            repeat = 3 + static_cast<int>(extra);
        }
        else if (sym == 17)
        {
            if (!reader.readBits(3, &extra))
            {
                return false;
            }
            repeat = 3 + static_cast<int>(extra);
        }
        else if (sym == 18)
        {
            if (!reader.readBits(7, &extra))
            {
                return false;
            }
            repeat = 11 + static_cast<int>(extra);
        }
        else
        {
            return false;
        }

        if (index + repeat > nlen + ndist)
        {
            return false;
        }
        for (int r = 0; r < repeat; ++r)
        {
            lengths[index++] = fillValue;
        }
    }

    if (lengths[256] == 0)
    {
        return false;
    }

    return buildHuffmanTable(lengths.data(), nlen, litLenOut)
        && buildHuffmanTable(lengths.data() + nlen, ndist, distOut);
}

bool appendOutputByte(
    char byteValue,
    qint64 maxEntryBytes,
    qint64 remainingTotalQuota,
    QByteArray *output,
    QString *errorMessage)
{
    if (output->size() >= maxEntryBytes || output->size() >= remainingTotalQuota)
    {
        return setError(errorMessage, QStringLiteral("压缩包解压体积超过安全配额上限。"));
    }
    output->append(byteValue);
    return true;
}

bool inflateDeflateStream(
    const QByteArray &compressed,
    qint64 declaredUncompressedSize,
    qint64 remainingTotalQuota,
    QByteArray *outputOut,
    QString *errorMessage)
{
    if (declaredUncompressedSize < 0
        || declaredUncompressedSize > CharacterZipArchive::MaxSingleEntryBytes
        || declaredUncompressedSize > remainingTotalQuota)
    {
        return setError(errorMessage, QStringLiteral("压缩包条目解压尺寸超出安全上限。"));
    }

    QByteArray output;
    if (declaredUncompressedSize > 0 && declaredUncompressedSize <= 32LL * 1024 * 1024)
    {
        output.reserve(static_cast<qsizetype>(declaredUncompressedSize));
    }

    BitReader reader(compressed.constData(), compressed.size());
    bool isFinalBlock = false;
    while (!isFinalBlock)
    {
        int bfinal = 0;
        quint32 btype = 0;
        if (!reader.readBit(&bfinal) || !reader.readBits(2, &btype))
        {
            return setError(errorMessage, QStringLiteral("压缩包 DEFLATE 数据流意外截断。"));
        }
        isFinalBlock = (bfinal != 0);

        if (btype == 0U)
        {
            const quint8 *hdr = nullptr;
            if (!reader.readBytes(4, &hdr))
            {
                return setError(errorMessage, QStringLiteral("压缩包非压缩块头损坏。"));
            }
            const quint16 len = readLe16(reinterpret_cast<const char *>(hdr));
            const quint16 nlen = readLe16(reinterpret_cast<const char *>(hdr + 2));
            if (static_cast<quint16>(len ^ 0xFFFFU) != nlen)
            {
                return setError(errorMessage, QStringLiteral("压缩包非压缩块长度校验失败。"));
            }

            if (output.size() + len > declaredUncompressedSize
                || output.size() + len > CharacterZipArchive::MaxSingleEntryBytes
                || output.size() + len > remainingTotalQuota)
            {
                return setError(errorMessage, QStringLiteral("压缩包实际解压长度超出声明或安全上限。"));
            }

            const quint8 *raw = nullptr;
            if (!reader.readBytes(len, &raw))
            {
                return setError(errorMessage, QStringLiteral("压缩包非压缩块数据截断。"));
            }
            output.append(reinterpret_cast<const char *>(raw), len);
            continue;
        }

        if (btype != 1U && btype != 2U)
        {
            return setError(errorMessage, QStringLiteral("压缩包包含保留或不支持的 DEFLATE 块类型。"));
        }

        HuffmanTable litLenTable;
        HuffmanTable distTable;
        const bool built = (btype == 1U)
            ? buildFixedHuffmanTables(&litLenTable, &distTable)
            : buildDynamicHuffmanTables(reader, &litLenTable, &distTable);
        if (!built)
        {
            return setError(errorMessage, QStringLiteral("压缩包 Huffman 码表损坏。"));
        }

        while (true)
        {
            const int sym = decodeHuffmanSymbol(reader, litLenTable);
            if (sym < 0)
            {
                return setError(errorMessage, QStringLiteral("压缩包字符编码流损坏。"));
            }

            if (sym < 256)
            {
                if (!appendOutputByte(
                        static_cast<char>(sym),
                        qMin(declaredUncompressedSize, CharacterZipArchive::MaxSingleEntryBytes),
                        remainingTotalQuota,
                        &output,
                        errorMessage))
                {
                    return false;
                }
                continue;
            }

            if (sym == 256)
            {
                break;
            }

            if (sym > 285)
            {
                return setError(errorMessage, QStringLiteral("压缩包包含无效长度符号。"));
            }

            const int lenIndex = sym - 257;
            quint32 lenExtra = 0;
            if (LengthExtraBits[lenIndex] > 0 && !reader.readBits(LengthExtraBits[lenIndex], &lenExtra))
            {
                return setError(errorMessage, QStringLiteral("压缩包长度扩展位截断。"));
            }
            const int matchLength = LengthBases[lenIndex] + static_cast<int>(lenExtra);

            const int distSym = decodeHuffmanSymbol(reader, distTable);
            if (distSym < 0 || distSym >= static_cast<int>(DistBases.size()))
            {
                return setError(errorMessage, QStringLiteral("压缩包距离编码无效。"));
            }
            quint32 distExtra = 0;
            if (DistExtraBits[distSym] > 0 && !reader.readBits(DistExtraBits[distSym], &distExtra))
            {
                return setError(errorMessage, QStringLiteral("压缩包距离扩展位截断。"));
            }
            const qsizetype distance = DistBases[distSym] + static_cast<qsizetype>(distExtra);
            if (distance <= 0 || distance > output.size())
            {
                return setError(errorMessage, QStringLiteral("压缩包回溯距离越界。"));
            }

            const qint64 maxAllowed = qMin(declaredUncompressedSize, CharacterZipArchive::MaxSingleEntryBytes);
            if (output.size() + matchLength > maxAllowed || output.size() + matchLength > remainingTotalQuota)
            {
                return setError(errorMessage, QStringLiteral("压缩包实际解压大小超过安全配额。"));
            }

            for (int k = 0; k < matchLength; ++k)
            {
                const char ch = output.at(output.size() - distance);
                output.append(ch);
            }
        }
    }

    if (output.size() != declaredUncompressedSize)
    {
        return setError(errorMessage, QStringLiteral("压缩包解压字节数与声明不一致。"));
    }

    *outputOut = std::move(output);
    return true;
}

bool readZipDirectory(
    QFile &file,
    QVector<ZipEntry> *entriesOut,
    qint64 *centralDirectoryOffsetOut,
    QString *errorMessage)
{
    const qint64 fileSize = file.size();
    if (fileSize < 22)
    {
        return setError(errorMessage, QStringLiteral("不是有效的 ZIP 压缩包（文件过小）。"));
    }
    if (fileSize > CharacterZipArchive::MaxArchiveFileBytes)
    {
        return setError(errorMessage, QStringLiteral("角色压缩包文件超过 256 MiB 上限。"));
    }

    const qint64 tailScanSize = qMin<qint64>(fileSize, 65557LL);
    if (!file.seek(fileSize - tailScanSize))
    {
        return setError(errorMessage, QStringLiteral("无法定位 ZIP 目录结束标志。"));
    }
    const QByteArray tail = file.read(tailScanSize);
    if (tail.size() != tailScanSize)
    {
        return setError(errorMessage, QStringLiteral("读取 ZIP 结尾失败。"));
    }

    qint64 eocdPosInTail = -1;
    for (qint64 i = tailScanSize - 22; i >= 0; --i)
    {
        if (readLe32(tail.constData() + i) == SignatureEocd)
        {
            const quint16 commentLength = readLe16(tail.constData() + i + 20);
            if (i + 22 + commentLength == tailScanSize)
            {
                eocdPosInTail = i;
                break;
            }
        }
    }
    if (eocdPosInTail < 0)
    {
        return setError(errorMessage, QStringLiteral("未找到有效的 ZIP 结束记录。"));
    }

    const char *eocd = tail.constData() + eocdPosInTail;
    const quint16 diskNo = readLe16(eocd + 4);
    const quint16 cdStartDisk = readLe16(eocd + 6);
    const quint16 entriesOnDisk = readLe16(eocd + 8);
    const quint16 totalEntries = readLe16(eocd + 10);
    const quint32 cdSize = readLe32(eocd + 12);
    const quint32 cdOffset = readLe32(eocd + 16);

    if (diskNo != 0U || cdStartDisk != 0U || entriesOnDisk != totalEntries)
    {
        return setError(errorMessage, QStringLiteral("暂不支持分卷 ZIP 压缩包。"));
    }
    if (totalEntries == 0xFFFFU || cdSize == 0xFFFFFFFFU || cdOffset == 0xFFFFFFFFU)
    {
        return setError(errorMessage, QStringLiteral("暂不支持 Zip64 超大压缩包。"));
    }
    if (totalEntries > CharacterZipArchive::MaxEntryCount)
    {
        return setError(errorMessage, QStringLiteral("压缩包条目数量超过安全限制（最多 %1 项）。")
            .arg(CharacterZipArchive::MaxEntryCount));
    }

    const qint64 eocdFileOffset = (fileSize - tailScanSize) + eocdPosInTail;
    const qint64 cdOffset64 = static_cast<qint64>(cdOffset);
    const qint64 cdSize64 = static_cast<qint64>(cdSize);
    if (cdOffset64 < 0 || cdOffset64 + cdSize64 > eocdFileOffset)
    {
        return setError(errorMessage, QStringLiteral("ZIP 中央目录偏移或尺寸越界。"));
    }

    if (!file.seek(cdOffset64))
    {
        return setError(errorMessage, QStringLiteral("无法读取 ZIP 中央目录。"));
    }
    const QByteArray cdBytes = file.read(cdSize64);
    if (cdBytes.size() != cdSize64)
    {
        return setError(errorMessage, QStringLiteral("读取 ZIP 中央目录不完整。"));
    }

    QVector<ZipEntry> entries;
    entries.reserve(totalEntries);
    qint64 cursor = 0;
    qint64 declaredTotalUncompressed = 0;

    for (int i = 0; i < totalEntries; ++i)
    {
        if (cursor + 46 > cdSize64)
        {
            return setError(errorMessage, QStringLiteral("ZIP 中央目录条目头截断。"));
        }
        const char *hdr = cdBytes.constData() + cursor;
        if (readLe32(hdr) != SignatureCentralDir)
        {
            return setError(errorMessage, QStringLiteral("ZIP 中央目录签名损坏。"));
        }

        const quint16 versionMadeBy = readLe16(hdr + 4);
        const quint16 gpFlags = readLe16(hdr + 8);
        const quint16 method = readLe16(hdr + 10);
        const quint32 crc32 = readLe32(hdr + 16);
        const quint32 compressedSize = readLe32(hdr + 20);
        const quint32 uncompressedSize = readLe32(hdr + 24);
        const quint16 nameLen = readLe16(hdr + 28);
        const quint16 extraLen = readLe16(hdr + 30);
        const quint16 commentLen = readLe16(hdr + 32);
        const quint16 diskStart = readLe16(hdr + 34);
        const quint32 externalAttr = readLe32(hdr + 38);
        const quint32 localOffset = readLe32(hdr + 42);

        const qint64 recordLen = 46LL + nameLen + extraLen + commentLen;
        if (cursor + recordLen > cdSize64)
        {
            return setError(errorMessage, QStringLiteral("ZIP 中央目录变长字段越界。"));
        }

        if (diskStart != 0U)
        {
            return setError(errorMessage, QStringLiteral("暂不支持跨卷 ZIP 压缩包。"));
        }
        if ((gpFlags & FlagEncrypted) != 0U)
        {
            return setError(errorMessage, QStringLiteral("不支持导入加密或带密码的角色压缩包。"));
        }
        if (compressedSize == 0xFFFFFFFFU || uncompressedSize == 0xFFFFFFFFU || localOffset == 0xFFFFFFFFU)
        {
            return setError(errorMessage, QStringLiteral("暂不支持 Zip64 条目。"));
        }
        if (isSymlinkEntry(versionMadeBy, externalAttr))
        {
            return setError(errorMessage, QStringLiteral("角色压缩包中不允许包含符号链接或目录联接。"));
        }

        const QByteArray rawName = cdBytes.mid(static_cast<qsizetype>(cursor + 46), nameLen);
        const QString decodedName = decodeEntryName(rawName, (gpFlags & FlagUtf8) != 0U);
        if (decodedName.isEmpty() && nameLen > 0)
        {
            return setError(errorMessage, QStringLiteral("压缩包包含无法识别或非法的文件名编码。"));
        }

        const bool declaredDir = rawName.endsWith('/') || rawName.endsWith('\\')
            || ((externalAttr & 0x10U) != 0U && uncompressedSize == 0U && compressedSize == 0U && method == MethodStore);
        QString normalizedPath;
        bool isDirectory = false;
        if (!normalizeZipRelativePath(decodedName, declaredDir, &normalizedPath, &isDirectory, errorMessage))
        {
            return false;
        }

        cursor += recordLen;

        if (normalizedPath.isEmpty())
        {
            continue;
        }

        const bool systemMetadata = CharacterZipArchive::isSystemMetadataPath(normalizedPath);
        if (!isDirectory && !systemMetadata)
        {
            if (method != MethodStore && method != MethodDeflate)
            {
                return setError(errorMessage, QStringLiteral("压缩包使用了不支持的压缩算法（仅支持 Store 与 Deflate）。"));
            }
            if (static_cast<qint64>(uncompressedSize) > CharacterZipArchive::MaxSingleEntryBytes)
            {
                return setError(errorMessage, QStringLiteral("压缩包内单文件超过 128 MiB 上限：") + normalizedPath);
            }
            declaredTotalUncompressed += static_cast<qint64>(uncompressedSize);
            if (declaredTotalUncompressed > CharacterZipArchive::MaxTotalUncompressedBytes)
            {
                return setError(errorMessage, QStringLiteral("压缩包声明的解压总大小超过 512 MiB 上限。"));
            }
        }

        ZipEntry entry;
        entry.relativePath = normalizedPath;
        entry.isDirectory = isDirectory;
        entry.isSystemMetadata = systemMetadata;
        entry.compressionMethod = method;
        entry.crc32 = crc32;
        entry.compressedSize = static_cast<qint64>(compressedSize);
        entry.uncompressedSize = static_cast<qint64>(uncompressedSize);
        entry.localHeaderOffset = static_cast<qint64>(localOffset);
        entries.append(entry);
    }

    if (cursor != cdSize64)
    {
        return setError(errorMessage, QStringLiteral("ZIP 中央目录长度不匹配。"));
    }

    *entriesOut = std::move(entries);
    if (centralDirectoryOffsetOut != nullptr)
    {
        *centralDirectoryOffsetOut = cdOffset64;
    }
    return true;
}

bool readEntryPayload(
    QFile &file,
    const ZipEntry &entry,
    qint64 centralDirectoryOffset,
    qint64 remainingTotalQuota,
    QByteArray *dataOut,
    QString *errorMessage)
{
    if (entry.localHeaderOffset < 0 || entry.localHeaderOffset + 30 > centralDirectoryOffset)
    {
        return setError(errorMessage, QStringLiteral("ZIP 本地文件头偏移越界：") + entry.relativePath);
    }

    if (!file.seek(entry.localHeaderOffset))
    {
        return setError(errorMessage, QStringLiteral("无法定位 ZIP 条目数据：") + entry.relativePath);
    }
    const QByteArray localHeader = file.read(30);
    if (localHeader.size() != 30 || readLe32(localHeader.constData()) != SignatureLocalHeader)
    {
        return setError(errorMessage, QStringLiteral("ZIP 本地文件头损坏：") + entry.relativePath);
    }

    const quint16 localNameLen = readLe16(localHeader.constData() + 26);
    const quint16 localExtraLen = readLe16(localHeader.constData() + 28);
    const qint64 dataStart = entry.localHeaderOffset + 30LL + localNameLen + localExtraLen;
    if (dataStart < 0 || dataStart + entry.compressedSize > centralDirectoryOffset)
    {
        return setError(errorMessage, QStringLiteral("ZIP 条目压缩数据区越界：") + entry.relativePath);
    }

    if (!file.seek(dataStart))
    {
        return setError(errorMessage, QStringLiteral("无法读取 ZIP 条目数据：") + entry.relativePath);
    }
    const QByteArray compressed = file.read(entry.compressedSize);
    if (compressed.size() != entry.compressedSize)
    {
        return setError(errorMessage, QStringLiteral("读取 ZIP 条目压缩数据不完整：") + entry.relativePath);
    }

    QByteArray uncompressed;
    if (entry.compressionMethod == MethodStore)
    {
        if (entry.compressedSize != entry.uncompressedSize)
        {
            return setError(errorMessage, QStringLiteral("ZIP Store 条目长度异常：") + entry.relativePath);
        }
        if (entry.uncompressedSize > CharacterZipArchive::MaxSingleEntryBytes
            || entry.uncompressedSize > remainingTotalQuota)
        {
            return setError(errorMessage, QStringLiteral("压缩包解压体积超过安全配额上限。"));
        }
        uncompressed = compressed;
    }
    else if (entry.compressionMethod == MethodDeflate)
    {
        if (!inflateDeflateStream(
                compressed,
                entry.uncompressedSize,
                remainingTotalQuota,
                &uncompressed,
                errorMessage))
        {
            return false;
        }
    }
    else
    {
        return setError(errorMessage, QStringLiteral("不支持的压缩方式：") + entry.relativePath);
    }

    if (computeCrc32(uncompressed) != entry.crc32)
    {
        return setError(errorMessage, QStringLiteral("角色压缩包文件校验损坏（CRC32 不匹配）：") + entry.relativePath);
    }

    *dataOut = std::move(uncompressed);
    return true;
}
}

bool CharacterZipArchive::isSystemMetadataPath(const QString &normalizedRelativePath)
{
    QString path = normalizedRelativePath;
    path.replace(QLatin1Char('\\'), QLatin1Char('/'));
    if (path == QStringLiteral("__MACOSX") || path.startsWith(QStringLiteral("__MACOSX/")))
    {
        return true;
    }

    const qsizetype slash = path.lastIndexOf(QLatin1Char('/'));
    const QString fileName = (slash >= 0) ? path.mid(slash + 1) : path;
    return fileName.compare(QStringLiteral(".DS_Store"), Qt::CaseInsensitive) == 0
        || fileName.compare(QStringLiteral("Thumbs.db"), Qt::CaseInsensitive) == 0
        || fileName.compare(QStringLiteral("desktop.ini"), Qt::CaseInsensitive) == 0;
}

bool CharacterZipArchive::containsCharacterManifest(const QString &zipFilePath, QString *errorMessage)
{
    if (errorMessage != nullptr)
    {
        errorMessage->clear();
    }

    const QFileInfo archiveInfo(zipFilePath);
    if (!archiveInfo.exists() || !archiveInfo.isFile())
    {
        return setError(errorMessage, QStringLiteral("压缩包文件不存在。"));
    }

    QFile file(archiveInfo.absoluteFilePath());
    if (!file.open(QIODevice::ReadOnly))
    {
        return setError(errorMessage, QStringLiteral("无法打开压缩包文件。"));
    }

    QVector<ZipEntry> entries;
    if (!readZipDirectory(file, &entries, nullptr, errorMessage))
    {
        return false;
    }

    bool hasTopLevelManifest = false;
    bool hasTopLevelRegularFile = false;
    QSet<QString> topLevelDirs;
    QSet<QString> topLevelDirManifests;

    for (const ZipEntry &entry : entries)
    {
        if (entry.isSystemMetadata)
        {
            continue;
        }

        const QStringList parts = entry.relativePath.split(QLatin1Char('/'));
        if (parts.isEmpty())
        {
            continue;
        }

        if (parts.size() == 1)
        {
            if (entry.isDirectory)
            {
                topLevelDirs.insert(parts.first());
            }
            else
            {
                hasTopLevelRegularFile = true;
                if (parts.first() == QStringLiteral("character.json"))
                {
                    hasTopLevelManifest = true;
                }
            }
            continue;
        }

        topLevelDirs.insert(parts.first());
        if (parts.size() == 2 && !entry.isDirectory && parts.at(1) == QStringLiteral("character.json"))
        {
            topLevelDirManifests.insert(parts.first());
        }
    }

    if (hasTopLevelManifest)
    {
        return true;
    }

    return !hasTopLevelRegularFile && topLevelDirs.size() == 1 && topLevelDirManifests.size() == 1;
}

bool CharacterZipArchive::extractToDirectory(
    const QString &zipFilePath,
    const QString &destinationRootPath,
    QString *errorMessage)
{
    if (errorMessage != nullptr)
    {
        errorMessage->clear();
    }

    const QFileInfo archiveInfo(zipFilePath);
    if (!archiveInfo.exists() || !archiveInfo.isFile())
    {
        return setError(errorMessage, QStringLiteral("压缩包文件不存在。"));
    }
    if (archiveInfo.isSymLink() || archiveInfo.isJunction())
    {
        return setError(errorMessage, QStringLiteral("不支持从符号链接压缩包导入。"));
    }

    QFile file(archiveInfo.absoluteFilePath());
    if (!file.open(QIODevice::ReadOnly))
    {
        return setError(errorMessage, QStringLiteral("无法打开压缩包文件。"));
    }

    QVector<ZipEntry> entries;
    qint64 centralDirOffset = 0;
    if (!readZipDirectory(file, &entries, &centralDirOffset, errorMessage))
    {
        return false;
    }

    const QString cleanRoot = QDir::cleanPath(QFileInfo(destinationRootPath).absoluteFilePath());
    QDir rootDir(cleanRoot);
    if (!rootDir.exists() && !QDir().mkpath(cleanRoot))
    {
        return setError(errorMessage, QStringLiteral("无法创建临时解压目录。"));
    }

    const QString rootPrefix = cleanRoot + QLatin1Char('/');
    qint64 cumulativeExtractedBytes = 0;

    for (const ZipEntry &entry : entries)
    {
        if (entry.isSystemMetadata)
        {
            continue;
        }

        const QString targetPath = QDir::cleanPath(rootDir.filePath(entry.relativePath));
        if (!targetPath.startsWith(rootPrefix, Qt::CaseInsensitive))
        {
            return setError(errorMessage, QStringLiteral("压缩包解压路径越界：") + entry.relativePath);
        }

        if (entry.isDirectory)
        {
            if (!QDir().mkpath(targetPath))
            {
                return setError(errorMessage, QStringLiteral("无法创建解压子目录：") + entry.relativePath);
            }
            continue;
        }

        const qint64 remainingQuota = MaxTotalUncompressedBytes - cumulativeExtractedBytes;
        QByteArray fileData;
        if (!readEntryPayload(file, entry, centralDirOffset, remainingQuota, &fileData, errorMessage))
        {
            return false;
        }
        cumulativeExtractedBytes += fileData.size();

        const QString parentDir = QFileInfo(targetPath).absolutePath();
        if (!QDir().mkpath(parentDir))
        {
            return setError(errorMessage, QStringLiteral("无法创建解压父目录：") + entry.relativePath);
        }

        QSaveFile outFile(targetPath);
        if (!outFile.open(QIODevice::WriteOnly))
        {
            return setError(errorMessage, QStringLiteral("无法写入解压文件：") + entry.relativePath);
        }
        if (!fileData.isEmpty() && outFile.write(fileData) != fileData.size())
        {
            outFile.cancelWriting();
            return setError(errorMessage, QStringLiteral("写入解压文件失败：") + entry.relativePath);
        }
        if (!outFile.commit())
        {
            return setError(errorMessage, QStringLiteral("提交解压文件失败：") + entry.relativePath);
        }
    }

    return true;
}
