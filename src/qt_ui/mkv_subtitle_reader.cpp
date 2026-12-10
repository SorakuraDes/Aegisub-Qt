#include "mkv_subtitle_reader.h"

#include "../ass_file.h"
#include "../ass_parser.h"
#include "../options.h"

#include <libaegisub/ass/time.h>
#include <libaegisub/background_runner.h>
#include <libaegisub/exception.h>
#include <libaegisub/file_mapping.h>
#include <libaegisub/format.h>

#include <zlib.h>

#include <algorithm>
#include <boost/algorithm/string/replace.hpp>
#include <boost/lexical_cast.hpp>
#include <boost/tokenizer.hpp>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace aegisub_qt {
namespace {

constexpr uint64_t kUnknownSize = std::numeric_limits<uint64_t>::max();

bool readBytes(agi::read_file_mapping &file, uint64_t pos, size_t count, const char **out) {
    if (pos > file.size() || count > file.size() - pos)
        return false;
    *out = file.read(pos, count);
    return true;
}

bool readVint(agi::read_file_mapping &file,
              uint64_t &pos,
              uint64_t limit,
              bool keepLeadingBit,
              uint64_t &value,
              bool *isUnknown = nullptr) {
    if (pos >= limit)
        return false;
    const char *firstPtr = nullptr;
    if (!readBytes(file, pos, 1, &firstPtr))
        return false;
    const uint8_t first = static_cast<uint8_t>(*firstPtr);
    if (first == 0)
        return false;

    int len = 1;
    uint8_t mask = 0x80;
    while ((first & mask) == 0 && len < 8) {
        mask >>= 1;
        ++len;
    }
    if ((first & mask) == 0 || pos + uint64_t(len) > limit)
        return false;

    const char *buf = nullptr;
    if (!readBytes(file, pos, size_t(len), &buf))
        return false;
    pos += uint64_t(len);

    uint64_t val = keepLeadingBit ? first : (first & ~mask);
    uint64_t allOnes = keepLeadingBit ? first : (uint64_t(1) << (7 * len)) - 1;
    for (int i = 1; i < len; ++i)
        val = (val << 8) | static_cast<uint8_t>(buf[i]);

    if (isUnknown)
        *isUnknown = (!keepLeadingBit && val == allOnes);
    value = val;
    return true;
}

bool readElementHeader(agi::read_file_mapping &file,
                       uint64_t &pos,
                       uint64_t limit,
                       uint64_t &id,
                       uint64_t &size,
                       uint64_t &endPos) {
    if (!readVint(file, pos, limit, true, id, nullptr))
        return false;
    bool unknown = false;
    if (!readVint(file, pos, limit, false, size, &unknown))
        return false;
    if (unknown) {
        size = kUnknownSize;
        endPos = limit;
    } else {
        endPos = (size > limit - pos) ? limit : (pos + size);
    }
    return true;
}

uint64_t readUIntPayload(agi::read_file_mapping &file, uint64_t pos, uint64_t size) {
    if (size == 0 || size > 8)
        return 0;
    const char *buf = nullptr;
    if (!readBytes(file, pos, size_t(size), &buf))
        return 0;
    uint64_t v = 0;
    for (uint64_t i = 0; i < size; ++i)
        v = (v << 8) | static_cast<uint8_t>(buf[i]);
    return v;
}

std::string readStringPayload(agi::read_file_mapping &file, uint64_t pos, uint64_t size) {
    if (size == 0)
        return {};
    const char *buf = nullptr;
    if (!readBytes(file, pos, size_t(size), &buf))
        return {};
    size_t len = size_t(size);
    while (len > 0 && buf[len - 1] == '\0')
        --len;
    return std::string(buf, len);
}

bool isSupportedSubtitleCodec(std::string const &codec) {
    return codec == "S_TEXT/SSA" || codec == "S_TEXT/ASS" || codec == "S_TEXT/UTF8";
}

struct ParsedTrack {
    int id = -1; // 1-based TrackNumber (matches Matroska track number)
    int type = 0;
    std::string codec;
    std::string language = "und";
    std::string name;
    std::string codecPrivate;
    uint64_t defaultDuration = 0;
    bool compressedZlib = false;
    std::string headerStripPrefix;
    bool unsupportedCompression = false;
};

struct MkvContainerInfo {
    uint64_t timecodeScale = 1000000;
    uint64_t segmentDataStart = 0;
    uint64_t segmentEnd = 0;
    std::vector<ParsedTrack> tracks;
};

void parseContentEncoding(agi::read_file_mapping &file, uint64_t pos, uint64_t end, ParsedTrack &track) {
    while (pos < end) {
        uint64_t id = 0, size = 0, elemEnd = 0;
        if (!readElementHeader(file, pos, end, id, size, elemEnd))
            break;
        if (id == 0x5034) { // ContentCompression
            int algo = 0; // Matroska default is 0 (zlib)
            std::string settings;
            uint64_t p = pos;
            while (p < elemEnd) {
                uint64_t cid = 0, csize = 0, cend = 0;
                if (!readElementHeader(file, p, elemEnd, cid, csize, cend))
                    break;
                if (cid == 0x4254)
                    algo = int(readUIntPayload(file, p, csize));
                else if (cid == 0x4255)
                    settings = readStringPayload(file, p, csize);
                p = cend;
            }
            if (algo == 0)
                track.compressedZlib = true;
            else if (algo == 3)
                track.headerStripPrefix = std::move(settings);
            else
                track.unsupportedCompression = true;
        }
        pos = elemEnd;
    }
}

void parseTrackEntry(agi::read_file_mapping &file, uint64_t pos, uint64_t end, ParsedTrack &track) {
    while (pos < end) {
        uint64_t id = 0, size = 0, elemEnd = 0;
        if (!readElementHeader(file, pos, end, id, size, elemEnd))
            break;
        switch (id) {
        case 0xD7: track.id = int(readUIntPayload(file, pos, size)); break;
        case 0x83: track.type = int(readUIntPayload(file, pos, size)); break;
        case 0x86: track.codec = readStringPayload(file, pos, size); break;
        case 0x22B59C: track.language = readStringPayload(file, pos, size); break;
        case 0x536E: track.name = readStringPayload(file, pos, size); break;
        case 0x63A2: {
            if (size > 0) {
                const char *buf = nullptr;
                if (readBytes(file, pos, size_t(size), &buf))
                    track.codecPrivate.assign(buf, size_t(size));
            }
            break;
        }
        case 0x23E383: track.defaultDuration = readUIntPayload(file, pos, size); break;
        case 0x6D80: { // ContentEncodings
            uint64_t p = pos;
            while (p < elemEnd) {
                uint64_t cid = 0, csize = 0, cend = 0;
                if (!readElementHeader(file, p, elemEnd, cid, csize, cend))
                    break;
                if (cid == 0x6240)
                    parseContentEncoding(file, p, cend, track);
                p = cend;
            }
            break;
        }
        default: break;
        }
        pos = elemEnd;
    }
}

bool parseContainerHeader(agi::read_file_mapping &file, MkvContainerInfo &info, std::string *error) {
    uint64_t pos = 0;
    const uint64_t fileSize = file.size();

    uint64_t id = 0, size = 0, elemEnd = 0;
    if (!readElementHeader(file, pos, fileSize, id, size, elemEnd) || id != 0x1A45DFA3u) {
        if (error)
            *error = "Not a valid Matroska/EBML file.";
        return false;
    }
    pos = elemEnd;

    bool foundSegment = false;
    while (pos < fileSize) {
        if (!readElementHeader(file, pos, fileSize, id, size, elemEnd))
            break;
        if (id == 0x18538067u) { // Segment
            foundSegment = true;
            info.segmentDataStart = pos;
            info.segmentEnd = elemEnd;
            break;
        }
        pos = elemEnd;
    }
    if (!foundSegment) {
        if (error)
            *error = "Matroska Segment not found.";
        return false;
    }

    pos = info.segmentDataStart;
    bool sawTracks = false;
    while (pos < info.segmentEnd) {
        if (!readElementHeader(file, pos, info.segmentEnd, id, size, elemEnd))
            break;
        if (id == 0x1549A966u) { // Info
            uint64_t p = pos;
            while (p < elemEnd) {
                uint64_t iid = 0, isize = 0, iend = 0;
                if (!readElementHeader(file, p, elemEnd, iid, isize, iend))
                    break;
                if (iid == 0x2AD7B1u) {
                    const uint64_t scale = readUIntPayload(file, p, isize);
                    if (scale > 0)
                        info.timecodeScale = scale;
                }
                p = iend;
            }
        } else if (id == 0x1654AE6Bu) { // Tracks
            sawTracks = true;
            uint64_t p = pos;
            while (p < elemEnd) {
                uint64_t tid = 0, tsize = 0, tend = 0;
                if (!readElementHeader(file, p, elemEnd, tid, tsize, tend))
                    break;
                if (tid == 0xAEu) {
                    ParsedTrack t;
                    parseTrackEntry(file, p, tend, t);
                    if (t.type == 0x11 && isSupportedSubtitleCodec(t.codec))
                        info.tracks.push_back(std::move(t));
                }
                p = tend;
            }
            break;
        } else if (id == 0x1F43B675u && sawTracks) {
            break;
        }
        pos = elemEnd;
    }
    return true;
}

bool decompressZlib(const char *data, size_t len, std::vector<char> &out) {
    z_stream strm{};
    if (inflateInit(&strm) != Z_OK)
        return false;
    strm.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(data));
    strm.avail_in = uInt(len);

    out.clear();
    char chunk[4096];
    int ret = Z_OK;
    do {
        strm.next_out = reinterpret_cast<Bytef *>(chunk);
        strm.avail_out = sizeof(chunk);
        ret = inflate(&strm, Z_NO_FLUSH);
        if (ret != Z_OK && ret != Z_STREAM_END) {
            inflateEnd(&strm);
            return false;
        }
        const size_t have = sizeof(chunk) - strm.avail_out;
        out.insert(out.end(), chunk, chunk + have);
    } while (ret != Z_STREAM_END);

    inflateEnd(&strm);
    return true;
}

bool decodeBlockPayload(agi::read_file_mapping &file,
                        uint64_t blockPos,
                        uint64_t blockSize,
                        const ParsedTrack &track,
                        uint64_t clusterTimecode,
                        uint64_t timecodeScale,
                        uint64_t durationUnits,
                        bool srt,
                        std::vector<std::pair<int, std::string>> &subList) {
    uint64_t p = blockPos;
    const uint64_t end = blockPos + blockSize;
    uint64_t trackNum = 0;
    if (!readVint(file, p, end, false, trackNum, nullptr))
        return true;
    if (int(trackNum) != track.id)
        return true;
    if (p + 3 > end)
        return true;

    const char *hdr = nullptr;
    if (!readBytes(file, p, 3, &hdr))
        return false;
    p += 3;

    const int16_t relTime = int16_t((uint16_t(static_cast<uint8_t>(hdr[0])) << 8) |
                                    static_cast<uint8_t>(hdr[1]));
    const int64_t startRaw = int64_t(clusterTimecode) + int64_t(relTime);
    const int64_t startNs = std::max<int64_t>(0, startRaw) * int64_t(timecodeScale);
    int64_t durNs = int64_t(durationUnits) * int64_t(timecodeScale);
    if (durNs <= 0 && track.defaultDuration > 0)
        durNs = int64_t(track.defaultDuration);
    const int64_t endNs = startNs + std::max<int64_t>(0, durNs);

    const agi::Time subStart = int(startNs / 1000000);
    const agi::Time subEnd = int(endNs / 1000000);

    const size_t payloadLen = size_t(end - p);
    if (payloadLen == 0)
        return true;
    const char *rawPtr = nullptr;
    if (!readBytes(file, p, payloadLen, &rawPtr))
        return false;

    std::string payload;
    if (track.compressedZlib) {
        std::vector<char> decomp;
        if (!decompressZlib(rawPtr, payloadLen, decomp))
            return false;
        payload.assign(decomp.data(), decomp.size());
    } else if (!track.headerStripPrefix.empty()) {
        payload = track.headerStripPrefix;
        payload.append(rawPtr, payloadLen);
    } else {
        payload.assign(rawPtr, payloadLen);
    }

    const char *readBuf = payload.data();
    const char *readBufEnd = readBuf + payload.size();
    using str_range = boost::iterator_range<const char *>;

    if (!srt) {
        const auto *first = std::find(readBuf, readBufEnd, ',');
        if (first == readBufEnd)
            return true;
        const auto *second = std::find(first + 1, readBufEnd, ',');
        if (second == readBufEnd)
            return true;

        subList.emplace_back(
            boost::lexical_cast<int>(str_range(readBuf, first)),
            agi::format("Dialogue: %d,%s,%s,%s",
                        boost::lexical_cast<int>(str_range(first + 1, second)),
                        subStart.GetAssFormatted(),
                        subEnd.GetAssFormatted(),
                        str_range(second + 1, readBufEnd)));
    } else {
        auto line = agi::format("Dialogue: 0,%s,%s,Default,,0,0,0,,%s",
                                subStart.GetAssFormatted(),
                                subEnd.GetAssFormatted(),
                                str_range(readBuf, readBufEnd));
        boost::replace_all(line, "\r\n", "\\N");
        boost::replace_all(line, "\r", "\\N");
        boost::replace_all(line, "\n", "\\N");
        subList.emplace_back(int(subList.size()), std::move(line));
    }
    return true;
}

bool readClusters(agi::ProgressSink *ps,
                  agi::read_file_mapping &file,
                  const MkvContainerInfo &info,
                  const ParsedTrack &track,
                  bool srt,
                  AssParser *parser,
                  bool *cancelled) {
    std::vector<std::pair<int, std::string>> subList;
    uint64_t pos = info.segmentDataStart;
    const uint64_t fileSize = file.size();

    while (pos < info.segmentEnd) {
        if (ps && ps->IsCancelled()) {
            *cancelled = true;
            return true;
        }

        uint64_t id = 0, size = 0, elemEnd = 0;
        if (!readElementHeader(file, pos, info.segmentEnd, id, size, elemEnd))
            break;

        if (id == 0x1F43B675u) { // Cluster
            uint64_t clusterTime = 0;
            uint64_t cp = pos;
            while (cp < elemEnd) {
                if (ps && ps->IsCancelled()) {
                    *cancelled = true;
                    return true;
                }
                uint64_t cid = 0, csize = 0, cend = 0;
                if (!readElementHeader(file, cp, elemEnd, cid, csize, cend))
                    break;
                if (cid == 0xE7u) { // Timecode
                    clusterTime = readUIntPayload(file, cp, csize);
                } else if (cid == 0xA3u && csize != kUnknownSize) { // SimpleBlock
                    if (!decodeBlockPayload(file, cp, csize, track, clusterTime,
                                            info.timecodeScale, 0, srt, subList))
                        return false;
                } else if (cid == 0xA0u) { // BlockGroup
                    uint64_t blockPos = 0;
                    uint64_t blockSize = 0;
                    uint64_t duration = 0;
                    uint64_t bp = cp;
                    while (bp < cend) {
                        uint64_t bid = 0, bsize = 0, bend = 0;
                        if (!readElementHeader(file, bp, cend, bid, bsize, bend))
                            break;
                        if (bid == 0xA1u && bsize != kUnknownSize) {
                            blockPos = bp;
                            blockSize = bsize;
                        } else if (bid == 0x9Bu) {
                            duration = readUIntPayload(file, bp, bsize);
                        }
                        bp = bend;
                    }
                    if (blockSize > 0 &&
                        !decodeBlockPayload(file, blockPos, blockSize, track, clusterTime,
                                            info.timecodeScale, duration, srt, subList))
                        return false;
                }
                cp = cend;
            }
        }

        if (ps && fileSize > 0)
            ps->SetProgress(int64_t(elemEnd), int64_t(fileSize));
        pos = elemEnd;
    }

    std::sort(subList.begin(), subList.end());
    for (auto const &entry : subList)
        parser->AddLine(entry.second);
    return true;
}

} // namespace

bool HasMkvSubtitles(agi::fs::path const &filename) {
    return !ProbeMkvSubtitleTracks(filename, nullptr).empty();
}

std::vector<MkvSubtitleTrack> ProbeMkvSubtitleTracks(agi::fs::path const &filename,
                                                     std::string *error) {
    std::vector<MkvSubtitleTrack> result;
    try {
        agi::read_file_mapping file(filename);
        MkvContainerInfo info;
        if (!parseContainerHeader(file, info, error))
            return result;

        result.reserve(info.tracks.size());
        for (const auto &t : info.tracks) {
            MkvSubtitleTrack out;
            out.id = t.id;
            out.codec = t.codec;
            out.language = t.language;
            out.name = t.name;
            out.label = agi::format("%d (%s %s)", t.id, t.codec, t.language);
            if (!t.name.empty()) {
                out.label += ": ";
                out.label += t.name;
            }
            result.push_back(std::move(out));
        }
    } catch (agi::Exception const &e) {
        if (error)
            *error = e.GetMessage();
    } catch (std::exception const &e) {
        if (error)
            *error = e.what();
    } catch (...) {
        if (error)
            *error = "Failed to probe Matroska subtitle tracks.";
    }
    return result;
}

bool ReadMkvSubtitles(agi::fs::path const &filename,
                      AssFile *target,
                      int trackId,
                      agi::BackgroundRunner *br,
                      std::string *error) {
    if (!target) {
        if (error)
            *error = "Missing target AssFile.";
        return false;
    }

    try {
        agi::read_file_mapping file(filename);
        MkvContainerInfo info;
        if (!parseContainerHeader(file, info, error))
            return false;
        if (info.tracks.empty()) {
            if (error)
                *error = "File has no recognised subtitle tracks.";
            return false;
        }

        const ParsedTrack *chosen = &info.tracks.front();
        if (trackId >= 0) {
            auto it = std::find_if(info.tracks.begin(), info.tracks.end(),
                                   [trackId](const ParsedTrack &t) { return t.id == trackId; });
            if (it == info.tracks.end()) {
                if (error)
                    *error = "Selected subtitle track was not found in Matroska file.";
                return false;
            }
            chosen = &*it;
        }

        if (chosen->unsupportedCompression) {
            if (error)
                *error = "Unsupported Matroska subtitle compression algorithm.";
            return false;
        }

        const bool srt = chosen->codec == "S_TEXT/UTF8";
        const bool ssa = chosen->codec == "S_TEXT/SSA";

        AssParser parser(target, !ssa);
        if (!srt) {
            boost::char_separator<char> sep("\r\n");
            for (auto const &cur : boost::tokenizer<boost::char_separator<char>>(chosen->codecPrivate, sep))
                parser.AddLine(cur);
        } else {
            const auto catalog = config::opt
                ? OPT_GET("Subtitle Format/SRT/Default Style Catalog")->GetString()
                : std::string{};
            target->LoadDefault(false, catalog);
            const int playX = target->GetScriptInfoAsInt("PlayResX");
            const int playY = target->GetScriptInfoAsInt("PlayResY");
            if (playX > 0 && playY > 0) {
                if (target->GetScriptInfoAsInt("LayoutResX") <= 0)
                    target->SetScriptInfo("LayoutResX", std::to_string(playX));
                if (target->GetScriptInfoAsInt("LayoutResY") <= 0)
                    target->SetScriptInfo("LayoutResY", std::to_string(playY));
            }
        }
        parser.AddLine("[Events]");

        bool result = false;
        bool cancelled = false;
        if (br) {
            br->Run([&](agi::ProgressSink *ps) {
                if (ps) {
                    ps->SetTitle("Parsing Matroska");
                    ps->SetMessage("Reading subtitles from Matroska file.");
                }
                result = readClusters(ps, file, info, *chosen, srt, &parser, &cancelled);
            });
        } else {
            result = readClusters(nullptr, file, info, *chosen, srt, &parser, &cancelled);
        }

        if (cancelled) {
            if (error)
                error->clear();
            return false;
        }
        if (!result) {
            if (error)
                *error = "Failed to read subtitles from Matroska file.";
            return false;
        }
        return true;
    } catch (agi::UserCancelException const &) {
        if (error)
            error->clear();
        return false;
    } catch (agi::Exception const &e) {
        if (error)
            *error = e.GetMessage();
        return false;
    } catch (std::exception const &e) {
        if (error)
            *error = e.what();
        return false;
    } catch (...) {
        if (error)
            *error = "Failed to read subtitles from Matroska file.";
        return false;
    }
}

} // namespace aegisub_qt
