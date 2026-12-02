#pragma once
// Damaged-audio check shared by the library scanner and sync preparation.
// A song whose file no longer begins with an audio container (after any
// ID3v2 tags) is damaged: FFmpeg may still "read" it by its extension and
// decode from the first frame it can find, which produced partial songs on
// the Zune (the beginning missing, no tags). Such a file is never synced.

#include <QByteArray>
#include <QFile>
#include <QFileInfo>
#include <QString>

namespace AudioHeader {

// An MPEG audio frame header (Layers I-III) or an ADTS AAC header at i.
inline bool mpegFrameAt(const QByteArray &w, qsizetype i) {
    if (i < 0 || i + 4 > w.size())
        return false;
    const uchar b0 = uchar(w[i]), b1 = uchar(w[i + 1]), b2 = uchar(w[i + 2]);
    if (b0 != 0xFF || (b1 & 0xE0) != 0xE0)
        return false;
    const int layer = (b1 >> 1) & 3;
    if (layer == 0) // ADTS: 12 sync bits, layer 00, a valid sampling index
        return (b1 & 0xF0) == 0xF0 && ((b2 >> 2) & 0xF) < 13;
    return ((b1 >> 3) & 3) != 1 && (b2 >> 4) != 0xF && (b2 >> 4) != 0 && ((b2 >> 2) & 3) != 3;
}

// Known audio containers at offset i of the first bytes of the file.
inline bool containerAt(const QByteArray &w, qsizetype i) {
    const auto at = [&](qsizetype offset, const char *magic) {
        const qsizetype n = qsizetype(qstrlen(magic));
        return i + offset + n <= w.size() && w.mid(i + offset, n) == QByteArray(magic, n);
    };
    static const char asf[] = "\x30\x26\xB2\x75\x8E\x66\xCF\x11\xA6\xD9\x00\xAA\x00\x62\xCE\x6C";
    if (i + 16 <= w.size() && w.mid(i, 16) == QByteArray(asf, 16))
        return true;    // WMA / ASF
    if (at(0, "fLaC") || at(0, "OggS") || at(0, "MAC ") || at(0, "wvpk") || at(0, "ADIF")
        || at(0, "MPCK") || at(0, "MP+") || at(0, "TTA1"))
        return true;
    if ((at(0, "RIFF") || at(0, "RF64") || at(0, "BW64")) && at(8, "WAVE"))
        return true;
    if (at(0, "FORM") && (at(8, "AIFF") || at(8, "AIFC")))
        return true;
    if (at(4, "ftyp") || at(4, "moov") || at(4, "mdat") || at(4, "free") || at(4, "wide") || at(4, "skip"))
        return true;    // MP4 / M4A / ALAC
    return mpegFrameAt(w, i);
}

// Empty when the file starts like audio; otherwise the reason to show. An
// unreadable file is not proof of damage (a network share can fail), so read
// errors return empty and the probe's own failure stands. MPEG streams with
// junk before their first frame still play: an .mp3/.mp2/.aac file is kept
// when a frame header appears in its first 64 KiB and the probe found a
// duration.
// True for the reasons damageReason returns (stored as probe failures).
inline bool isDamageReason(const QString &error) {
    return error.startsWith(QLatin1String("This file is damaged"))
        || error.startsWith(QLatin1String("This file is empty"));
}

inline QString damageReason(const QString &path, qint64 probedDurationMs) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    if (f.size() == 0)
        return QStringLiteral("This file is empty, so it cannot be played or synced.");
    qint64 offset = 0;
    for (int tags = 0; tags < 4; ++tags) {
        if (!f.seek(offset))
            return {};
        const QByteArray h = f.read(10);
        if (h.size() < 10 || !h.startsWith("ID3"))
            break;
        offset += 10 + ((qint64(uchar(h[6]) & 0x7F) << 21) | ((uchar(h[7]) & 0x7F) << 14)
                        | ((uchar(h[8]) & 0x7F) << 7) | (uchar(h[9]) & 0x7F));
        if (uchar(h[5]) & 0x10)
            offset += 10;
    }
    if (!f.seek(qMin(offset, f.size())))
        return {};
    const QByteArray w = f.read(64 * 1024);
    if (f.error() != QFileDevice::NoError)
        return {};
    qsizetype i = 0;
    if (offset > 0)
        while (i < w.size() && w[i] == '\0')
            ++i;
    if (containerAt(w, i))
        return {};
    const QString suffix = QFileInfo(path).suffix().toLower();
    if ((suffix == QLatin1String("mp3") || suffix == QLatin1String("mp2") || suffix == QLatin1String("aac"))
        && probedDurationMs > 0) {
        for (qsizetype j = 0; j + 4 <= w.size(); ++j)
            if (mpegFrameAt(w, j))
                return {};
    }
    return QStringLiteral("This file is damaged: it does not begin with audio (its start is missing "
                          "or overwritten), so it cannot be played or synced. Replace the file to use it.");
}

} // namespace AudioHeader
