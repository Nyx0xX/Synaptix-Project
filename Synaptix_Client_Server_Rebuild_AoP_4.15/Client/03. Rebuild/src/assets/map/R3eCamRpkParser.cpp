#include "assets/MapFiles.h"

#include "assets/SkeletalPose.h"
#include "assets/map/MapParserInternal.h"
#include "core/ByteReader.h"
#include "core/Text.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstring>
#include <format>
#include <string>
#include <string_view>

namespace synaptix::assets
{
using detail::FindKeyBracket;
using detail::FixedString;
using detail::KeyBracket;
using detail::ReadPodArray;
using detail::RotationMatFromQuat4;
using detail::SlerpQuat4;
using detail::ValidateAniObjects;
using detail::ValidateFacesAndGroups;

namespace
{
bool TryParseFloat(std::string_view token, float& out) noexcept
{
    if (token.empty())
    {
        return false;
    }
    const char* begin = token.data();
    const char* end = token.data() + token.size();
    const auto res = std::from_chars(begin, end, out);
    return res.ec == std::errc{} && res.ptr == end && std::isfinite(out);
}

bool TryParseInt32(std::string_view token, std::int32_t& out) noexcept
{
    if (token.empty())
    {
        return false;
    }
    const char* begin = token.data();
    const char* end = token.data() + token.size();
    const auto res = std::from_chars(begin, end, out, 10);
    return res.ec == std::errc{} && res.ptr == end;
}

bool TryParseUInt32(std::string_view token, std::uint32_t& out) noexcept
{
    if (token.empty())
    {
        return false;
    }
    const char* begin = token.data();
    const char* end = token.data() + token.size();
    const auto res = std::from_chars(begin, end, out, 10);
    return res.ec == std::errc{} && res.ptr == end;
}

std::vector<std::string> TokenizeSemicolonStripped(std::span<const std::uint8_t> bytes)
{
    const std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    std::vector<std::string> tokens;
    std::size_t lineStart = 0;
    while (lineStart < text.size())
    {
        std::size_t lineEnd = text.find('\n', lineStart);
        if (lineEnd == std::string_view::npos)
        {
            lineEnd = text.size();
        }
        std::string_view line = text.substr(lineStart, lineEnd - lineStart);
        const std::size_t comment = line.find(';');
        if (comment != std::string_view::npos)
        {
            line = line.substr(0, comment);
        }
        std::size_t pos = 0;
        while (pos < line.size())
        {
            while (pos < line.size() &&
                   (line[pos] == ' ' || line[pos] == '\t' || line[pos] == '\r'))
            {
                ++pos;
            }
            if (pos >= line.size())
            {
                break;
            }
            const std::size_t start = pos;
            while (pos < line.size() && line[pos] != ' ' && line[pos] != '\t' && line[pos] != '\r')
            {
                ++pos;
            }
            tokens.emplace_back(line.substr(start, pos - start));
        }
        lineStart = lineEnd + 1;
    }
    return tokens;
}

} // namespace

core::Result<R3eFile> ParseR3e(std::span<const std::uint8_t> file)
{
    core::ByteReader reader(file);
    R3eFile r3e;
    r3e.version = reader.ReadOr<std::uint32_t>();
    r3e.identity = reader.ReadOr<std::uint32_t>();
    if (reader.Failed() || r3e.version != kR3eVersion)
    {
        return core::MakeError(std::format("R3E: invalid version {} (expected {})", r3e.version, kR3eVersion));
    }

    std::array<DirectoryEntry, kR3eDirectoryCount> dir{};
    for (std::size_t i = 0; i < kR3eDirectoryCount; ++i)
    {
        if (!reader.Read(dir[i]))
        {
            return core::MakeError("R3E: truncated directory");
        }
    }

    std::array<std::span<const std::uint8_t>, kR3eDirectoryCount> sections{};
    for (std::size_t i = 0; i < kR3eDirectoryCount; ++i)
    {
        sections[i] = reader.ReadBytes(dir[i].size);
        if (reader.Failed())
        {
            return core::MakeError(std::format("R3E: entry {} ({} B) exceeds file size {}", i, dir[i].size, file.size()));
        }
    }
    if (reader.Remaining() != 0)
    {
        return core::MakeError(std::format("R3E: {} trailing bytes", reader.Remaining()));
    }

    if (sections[0].size() != sizeof(R3eCompHeader))
    {
        return core::MakeError(
            std::format("R3E: CompHeader size {} != {}", sections[0].size(), sizeof(R3eCompHeader)));
    }
    std::memcpy(&r3e.compHeader, sections[0].data(), sizeof(R3eCompHeader));

    // Decode vertices according to CompHeader.type (0x8000 = i8[3], 0x4000 = i16[3], else f32[3])
    if (r3e.compHeader.type == 0x8000u)
    {
        if (sections[1].size() % 3 != 0)
        {
            return core::MakeError("R3E: char vertex section not multiple of 3");
        }
        const std::size_t n = sections[1].size() / 3;
        r3e.vertices.resize(n);
        for (std::size_t i = 0; i < n; ++i)
        {
            const std::int8_t x = static_cast<std::int8_t>(sections[1][i * 3 + 0]);
            const std::int8_t y = static_cast<std::int8_t>(sections[1][i * 3 + 1]);
            const std::int8_t z = static_cast<std::int8_t>(sections[1][i * 3 + 2]);
            r3e.vertices[i] = {
                (static_cast<float>(x) / 127.0f) * r3e.compHeader.scale + r3e.compHeader.pos[0],
                (static_cast<float>(y) / 127.0f) * r3e.compHeader.scale + r3e.compHeader.pos[1],
                (static_cast<float>(z) / 127.0f) * r3e.compHeader.scale + r3e.compHeader.pos[2],
            };
        }
    }
    else if (r3e.compHeader.type == 0x4000u)
    {
        if (sections[1].size() % 6 != 0)
        {
            return core::MakeError("R3E: short vertex section not multiple of 6");
        }
        const std::size_t n = sections[1].size() / 6;
        r3e.vertices.resize(n);
        for (std::size_t i = 0; i < n; ++i)
        {
            std::int16_t raw[3]{};
            std::memcpy(raw, sections[1].data() + i * 6, 6);
            r3e.vertices[i] = {
                (static_cast<float>(raw[0]) / 32767.0f) * r3e.compHeader.scale + r3e.compHeader.pos[0],
                (static_cast<float>(raw[1]) / 32767.0f) * r3e.compHeader.scale + r3e.compHeader.pos[1],
                (static_cast<float>(raw[2]) / 32767.0f) * r3e.compHeader.scale + r3e.compHeader.pos[2],
            };
        }
    }
    else
    {
        auto verts = ReadPodArray<core::Vec3>(sections[1], "R3E float vertices");
        if (!verts)
        {
            return verts.GetError();
        }
        r3e.vertices = std::move(verts).TakeValue();
    }

    auto vcols = ReadPodArray<std::uint32_t>(sections[2], "R3E VColor");
    if (!vcols) return vcols.GetError();
    r3e.vColors = std::move(vcols).TakeValue();
    if (r3e.vColors.size() != r3e.vertices.size())
    {
        return core::MakeError(
            std::format("R3E: VColor({}) != vertices({})", r3e.vColors.size(), r3e.vertices.size()));
    }

    if (sections[3].size() % 4 != 0)
    {
        return core::MakeError("R3E: UV size not multiple of 4");
    }
    const std::size_t uvCount = sections[3].size() / 4;
    r3e.uvs.resize(uvCount);
    const float uvScale = (r3e.compHeader.uvMax - r3e.compHeader.uvMin) * 0.5f;
    const float uvPos = r3e.compHeader.uvMin + uvScale;
    for (std::size_t i = 0; i < uvCount; ++i)
    {
        std::int16_t raw[2]{};
        std::memcpy(raw, sections[3].data() + i * 4, 4);
        r3e.uvs[i] = {
            (static_cast<float>(raw[0]) / 32767.0f) * uvScale + uvPos,
            (static_cast<float>(raw[1]) / 32767.0f) * uvScale + uvPos,
        };
    }

    auto faces = ReadPodArray<BspFace>(sections[4], "R3E Face");
    if (!faces) return faces.GetError();
    r3e.faces = std::move(faces).TakeValue();

    auto faceIds = ReadPodArray<std::uint16_t>(sections[5], "R3E FaceId");
    if (!faceIds) return faceIds.GetError();
    r3e.faceIds = std::move(faceIds).TakeValue();

    auto vertexIds = ReadPodArray<std::uint16_t>(sections[6], "R3E VertexId");
    if (!vertexIds) return vertexIds.GetError();
    r3e.vertexIds = std::move(vertexIds).TakeValue();

    auto matGroups = ReadPodArray<R3eMatGroup>(sections[7], "R3E MatGroup");
    if (!matGroups) return matGroups.GetError();
    r3e.matGroups = std::move(matGroups).TakeValue();

    auto objects = ReadPodArray<BspAniObject>(sections[8], "R3E Object");
    if (!objects) return objects.GetError();
    r3e.objects = std::move(objects).TakeValue();

    r3e.track.assign(sections[9].begin(), sections[9].end());

    if (r3e.uvs.size() != r3e.vertexIds.size())
    {
        return core::MakeError(
            std::format("R3E: UV({}) != VertexId({})", r3e.uvs.size(), r3e.vertexIds.size()));
    }
    if (auto r = ValidateFacesAndGroups(r3e.faces, std::span<const std::uint16_t>(r3e.faceIds),
                                        std::span<const std::uint16_t>(r3e.vertexIds), r3e.vertices.size(), "R3E");
        !r)
    {
        return r.GetError();
    }
    for (std::size_t i = 0; i < r3e.matGroups.size(); ++i)
    {
        const R3eMatGroup& mg = r3e.matGroups[i];
        std::size_t end = 0;
        if (!core::CheckedAdd(mg.faceStartId, mg.faceNum, end) || end > r3e.faceIds.size())
        {
            return core::MakeError(std::format("R3E: matGroup {} face range out of bounds", i));
        }
        if (mg.objectId > r3e.objects.size())
        {
            return core::MakeError(std::format("R3E: matGroup {} objectId out of bounds", i));
        }
    }
    if (auto r = ValidateAniObjects(r3e.objects, r3e.track.size(), "R3E"); !r)
    {
        return r.GetError();
    }
    return r3e;
}

core::Result<CamFile> ParseCam(std::span<const std::uint8_t> file)
{
    core::ByteReader reader(file);
    CamFile cam;
    cam.version = reader.ReadOr<float>();
    const std::uint32_t camCount = reader.ReadOr<std::uint32_t>();
    cam.startFrame = reader.ReadOr<std::uint32_t>();
    cam.endFrame = reader.ReadOr<std::uint32_t>();
    if (reader.Failed() || std::fabs(cam.version - 1.2f) > 0.01f)
    {
        return core::MakeError(std::format("CAM: invalid header or version {:.3f}", cam.version));
    }

    const auto readKeyTracks = [&](std::vector<BspPosKey>& posKeys, std::vector<BspRotKey>& rotKeys,
                                   std::uint32_t posCount, std::uint32_t rotCount) -> bool
    {
        const std::span<const std::uint8_t> pBytes = reader.ReadArrayBytes(posCount, sizeof(BspPosKey));
        const std::span<const std::uint8_t> rBytes = reader.ReadArrayBytes(rotCount, sizeof(BspRotKey));
        if (reader.Failed())
        {
            return false;
        }
        posKeys.resize(posCount);
        if (!pBytes.empty()) std::memcpy(posKeys.data(), pBytes.data(), pBytes.size());
        rotKeys.resize(rotCount);
        if (!rBytes.empty()) std::memcpy(rotKeys.data(), rBytes.data(), rBytes.size());
        return true;
    };

    cam.cameras.resize(camCount);
    for (std::uint32_t i = 0; i < camCount; ++i)
    {
        CamTrack& track = cam.cameras[i];
        track.name = FixedString(reader.ReadBytes(64));
        track.fov = reader.ReadOr<float>();
        track.tdist = reader.ReadOr<float>();
        const std::uint32_t nodeCount = reader.ReadOr<std::uint32_t>();
        if (reader.Failed() || nodeCount > 1024)
        {
            return core::MakeError(std::format("CAM: camera {} header invalid", i));
        }
        track.nodes.resize(nodeCount);
        for (std::uint32_t j = 0; j < nodeCount; ++j)
        {
            CamNode& node = track.nodes[j];
            (void)reader.Read(node.matrix);
            (void)reader.Read(node.pos);
            (void)reader.Read(node.quat);
            const std::uint32_t posCount = reader.ReadOr<std::uint32_t>();
            const std::uint32_t rotCount = reader.ReadOr<std::uint32_t>();
            if (reader.Failed() || !readKeyTracks(node.posKeys, node.rotKeys, posCount, rotCount))
            {
                return core::MakeError(std::format("CAM: camera {} node {} runs past end", i, j));
            }
        }
    }

    const std::uint32_t dummyCount = reader.ReadOr<std::uint32_t>();
    if (reader.Failed() || dummyCount > 16384)
    {
        return core::MakeError("CAM: invalid dummy count");
    }
    cam.dummies.resize(dummyCount);
    for (std::uint32_t i = 0; i < dummyCount; ++i)
    {
        CamDummy& dummy = cam.dummies[i];
        dummy.objectName = FixedString(reader.ReadBytes(64));
        dummy.parentName = FixedString(reader.ReadBytes(64));
        (void)reader.Read(dummy.matrix);
        (void)reader.Read(dummy.pos);
        (void)reader.Read(dummy.quat);
        const std::uint32_t posCount = reader.ReadOr<std::uint32_t>();
        const std::uint32_t rotCount = reader.ReadOr<std::uint32_t>();
        if (reader.Failed() || !readKeyTracks(dummy.posKeys, dummy.rotKeys, posCount, rotCount))
        {
            return core::MakeError(std::format("CAM: dummy {} runs past end", i));
        }
    }

    if (reader.Remaining() != 0)
    {
        return core::MakeError(std::format("CAM: {} trailing bytes", reader.Remaining()));
    }
    return cam;
}

namespace
{
CamPoseSample EvaluateCamTrackAtFrame(const CamTrack& track, float evalFrame) noexcept
{
    CamPoseSample out{};
    if (track.nodes.empty())
    {
        return out;
    }

    const auto evalNode = [evalFrame](const CamNode& node) noexcept -> core::Mat4
    {
        std::array<float, 4> q = node.quat;
        if (!node.rotKeys.empty())
        {
            const KeyBracket br = FindKeyBracket(std::span<const BspRotKey>(node.rotKeys), evalFrame);
            q = SlerpQuat4(node.rotKeys[br.idx0].quat, node.rotKeys[br.idx1].quat, br.alpha);
        }
        core::Mat4 m = RotationMatFromQuat4(q);
        core::Vec3 p = node.pos;
        if (!node.posKeys.empty())
        {
            const KeyBracket br = FindKeyBracket(std::span<const BspPosKey>(node.posKeys), evalFrame);
            const BspPosKey& k0 = node.posKeys[br.idx0];
            const BspPosKey& k1 = node.posKeys[br.idx1];
            p = {
                k0.pos[0] + (k1.pos[0] - k0.pos[0]) * br.alpha,
                k0.pos[1] + (k1.pos[1] - k0.pos[1]) * br.alpha,
                k0.pos[2] + (k1.pos[2] - k0.pos[2]) * br.alpha,
            };
        }
        m.m[12] = p.x;
        m.m[13] = p.y;
        m.m[14] = p.z;
        return m;
    };

    out.worldMatrix = evalNode(track.nodes[0]);
    out.position = {out.worldMatrix.m[12], out.worldMatrix.m[13], out.worldMatrix.m[14]};
    out.fov = track.fov;
    if (track.nodes.size() >= 2u)
    {
        const core::Mat4 targetMat = evalNode(track.nodes[1]);
        out.target = {targetMat.m[12], targetMat.m[13], targetMat.m[14]};
    }
    else
    {
        const float dist = (track.tdist > 1e-3f) ? track.tdist : 100.0f;
        out.target = {
            out.position.x + out.worldMatrix.m[8] * dist,
            out.position.y + out.worldMatrix.m[9] * dist,
            out.position.z + out.worldMatrix.m[10] * dist,
        };
    }
    out.valid = true;
    return out;
}
} // namespace

CamPoseSample EvaluateCamTrack(const CamFile& cam, std::size_t cameraIndex, float frame) noexcept
{
    if (cameraIndex >= cam.cameras.size() || cam.cameras[cameraIndex].nodes.empty())
    {
        return {};
    }

    float clampedFrame = frame;
    if (cam.endFrame > cam.startFrame)
    {
        const float span = static_cast<float>(cam.endFrame - cam.startFrame);
        clampedFrame = static_cast<float>(cam.startFrame) + std::fmod((std::max)(0.0f, frame), span);
    }
    return EvaluateCamTrackAtFrame(cam.cameras[cameraIndex], clampedFrame);
}

std::int32_t FindCamTrackIndexByName(const CamFile& cam, std::string_view cameraName) noexcept
{
    for (std::size_t i = 0; i < cam.cameras.size(); ++i)
    {
        if (core::EqualsIgnoreCaseAscii(cam.cameras[i].name, cameraName))
        {
            return static_cast<std::int32_t>(i);
        }
    }
    return -1;
}

namespace
{
bool TrackHasKeyframes(const CamTrack& track) noexcept
{
    for (const CamNode& node : track.nodes)
    {
        if (!node.posKeys.empty() || !node.rotKeys.empty())
        {
            return true;
        }
    }
    return false;
}

std::pair<float, float> ResolveCamTrackFrameRange(const CamFile& cam, const CamTrack& track) noexcept
{
    float minF = 1.0e30f;
    float maxF = -1.0e30f;
    bool hasKey = false;
    for (const CamNode& node : track.nodes)
    {
        for (const BspPosKey& k : node.posKeys)
        {
            minF = (std::min)(minF, k.frame);
            maxF = (std::max)(maxF, k.frame);
            hasKey = true;
        }
        for (const BspRotKey& k : node.rotKeys)
        {
            minF = (std::min)(minF, k.frame);
            maxF = (std::max)(maxF, k.frame);
            hasKey = true;
        }
    }
    if (hasKey && maxF > minF + 1e-4f)
    {
        return {minF, maxF};
    }
    const float sf = static_cast<float>(cam.startFrame);
    const float ef = (cam.endFrame > cam.startFrame) ? static_cast<float>(cam.endFrame) : (sf + 30.0f);
    return {sf, ef};
}
} // namespace

std::vector<CamSequenceSegment> BuildCamSequenceSegments(const CamFile& cam,
                                                         std::span<const std::string_view> preferredCameraNames,
                                                         float fps)
{
    const float safeFps = (std::isfinite(fps) && fps > 1e-4f) ? fps : kDefaultCamFps;
    std::vector<std::size_t> indices;
    if (!preferredCameraNames.empty())
    {
        indices.reserve(preferredCameraNames.size());
        for (const std::string_view name : preferredCameraNames)
        {
            const std::int32_t idx = FindCamTrackIndexByName(cam, name);
            if (idx >= 0)
            {
                indices.push_back(static_cast<std::size_t>(idx));
            }
        }
    }
    else
    {
        indices.reserve(cam.cameras.size());
        for (std::size_t i = 0; i < cam.cameras.size(); ++i)
        {
            if (TrackHasKeyframes(cam.cameras[i]))
            {
                indices.push_back(i);
            }
        }
        if (indices.empty())
        {
            for (std::size_t i = 0; i < cam.cameras.size(); ++i)
            {
                indices.push_back(i);
            }
        }
    }

    std::vector<CamSequenceSegment> segments;
    segments.reserve(indices.size());
    for (const std::size_t idx : indices)
    {
        const CamTrack& track = cam.cameras[idx];
        const auto [sf, ef] = ResolveCamTrackFrameRange(cam, track);
        CamSequenceSegment seg{};
        seg.cameraIndex = idx;
        seg.cameraName = track.name;
        seg.startFrame = sf;
        seg.endFrame = ef;
        seg.durationSec = (std::max)(1e-3f, (ef - sf) / safeFps);
        segments.push_back(seg);
    }
    return segments;
}

CamSequenceSample SampleLobbyCameraSequence(const CamFile& cam, float elapsedSec,
                                            std::span<const std::string_view> cameraOrder, float fps, bool loop,
                                            float blendSeconds)
{
    CamSequenceSample out{};
    const std::vector<CamSequenceSegment> segments = BuildCamSequenceSegments(cam, cameraOrder, fps);
    if (segments.empty())
    {
        return out;
    }

    float totalDur = 0.0f;
    for (const CamSequenceSegment& seg : segments)
    {
        totalDur += seg.durationSec;
    }
    if (totalDur <= 1e-6f)
    {
        return out;
    }

    const float safeElapsed = (std::isfinite(elapsedSec) && elapsedSec > 0.0f) ? elapsedSec : 0.0f;
    const float t = loop ? std::fmod(safeElapsed, totalDur) : (std::min)(safeElapsed, totalDur);

    std::size_t segIdx = segments.size() - 1u;
    float segLocalSec = segments.back().durationSec;
    float cursor = 0.0f;
    for (std::size_t i = 0; i < segments.size(); ++i)
    {
        if (t < cursor + segments[i].durationSec || i + 1u == segments.size())
        {
            segIdx = i;
            segLocalSec = std::clamp(t - cursor, 0.0f, segments[i].durationSec);
            break;
        }
        cursor += segments[i].durationSec;
    }

    const CamSequenceSegment& seg = segments[segIdx];
    const float progress = std::clamp(segLocalSec / seg.durationSec, 0.0f, 1.0f);
    const float localFrame = seg.startFrame + (seg.endFrame - seg.startFrame) * progress;

    CamPoseSample pose = EvaluateCamTrackAtFrame(cam.cameras[seg.cameraIndex], localFrame);
    if (!pose.valid)
    {
        return out;
    }

    const float remaining = seg.durationSec - segLocalSec;
    const float effBlend = (std::min)((std::max)(0.0f, blendSeconds), 0.5f * seg.durationSec);
    if (effBlend > 1e-5f && remaining < effBlend && segments.size() > 1u && (loop || segIdx + 1u < segments.size()))
    {
        const std::size_t nextSegIdx = (segIdx + 1u) % segments.size();
        const CamSequenceSegment& nextSeg = segments[nextSegIdx];
        const CamPoseSample nextPose = EvaluateCamTrackAtFrame(cam.cameras[nextSeg.cameraIndex], nextSeg.startFrame);
        if (nextPose.valid)
        {
            const float u = std::clamp(1.0f - (remaining / effBlend), 0.0f, 1.0f);
            const float w = u * u * (3.0f - 2.0f * u);
            pose.position = {
                pose.position.x + (nextPose.position.x - pose.position.x) * w,
                pose.position.y + (nextPose.position.y - pose.position.y) * w,
                pose.position.z + (nextPose.position.z - pose.position.z) * w,
            };
            pose.target = {
                pose.target.x + (nextPose.target.x - pose.target.x) * w,
                pose.target.y + (nextPose.target.y - pose.target.y) * w,
                pose.target.z + (nextPose.target.z - pose.target.z) * w,
            };
            pose.fov = pose.fov + (nextPose.fov - pose.fov) * w;
        }
    }

    out.segmentIndex = segIdx;
    out.cameraIndex = seg.cameraIndex;
    out.cameraName = seg.cameraName;
    out.localFrame = localFrame;
    out.segmentProgress = progress;
    out.totalDurationSec = totalDur;
    out.pose = pose;
    out.valid = true;
    return out;
}

bool MapHelperRecord::ContainsPoint(const core::Vec3& worldPos) const noexcept
{
    core::Mat4 tm{};
    std::memcpy(tm.m, transform.data(), sizeof(tm.m));
    const core::Mat4 invTm = InvertRigidOrAffine(tm);
    const float lx = worldPos.x * invTm.m[0] + worldPos.y * invTm.m[4] + worldPos.z * invTm.m[8] + invTm.m[12];
    const float ly = worldPos.x * invTm.m[1] + worldPos.y * invTm.m[5] + worldPos.z * invTm.m[9] + invTm.m[13];
    const float lz = worldPos.x * invTm.m[2] + worldPos.y * invTm.m[6] + worldPos.z * invTm.m[10] + invTm.m[14];
    const float minX = std::min(bbMin.x, bbMax.x);
    const float maxX = std::max(bbMin.x, bbMax.x);
    const float minY = std::min(bbMin.y, bbMax.y);
    const float maxY = std::max(bbMin.y, bbMax.y);
    const float minZ = std::min(bbMin.z, bbMax.z);
    const float maxZ = std::max(bbMin.z, bbMax.z);
    return lx >= minX && lx <= maxX && ly >= minY && ly <= maxY && lz >= minZ && lz <= maxZ;
}

core::Result<MapHelperSpt> ParseMapHelperSpt(std::span<const std::uint8_t> file)
{
    const std::vector<std::string> tokens = TokenizeSemicolonStripped(file);
    std::size_t idx = 0;
    while (idx < tokens.size() && !core::EqualsIgnoreCaseAscii(tokens[idx], "script_begin"))
    {
        ++idx;
    }
    if (idx >= tokens.size())
    {
        return core::MakeError("MapHelperSpt: missing script_begin");
    }
    ++idx;

    MapHelperSpt result;
    MapHelperRecord current;
    bool hasRecord = false;
    bool foundEnd = false;

    while (idx < tokens.size())
    {
        const std::string& tok = tokens[idx++];
        if (core::EqualsIgnoreCaseAscii(tok, "script_end"))
        {
            foundEnd = true;
            break;
        }
        if (core::EqualsIgnoreCaseAscii(tok, "[HelperObjectBegin]") ||
            core::EqualsIgnoreCaseAscii(tok, "[HelperObjectEnd]"))
        {
            continue;
        }
        if (tok.starts_with('*'))
        {
            if (hasRecord)
            {
                result.records.push_back(std::move(current));
            }
            current = MapHelperRecord{};
            current.name = tok.substr(1); // Strip leading '*' matching native sub_8F4050
            if (idx + 6 > tokens.size())
            {
                return core::MakeError(std::format("MapHelperSpt: truncated bounding box for '{}'", current.name));
            }
            if (!TryParseFloat(tokens[idx + 0], current.bbMin.x) ||
                !TryParseFloat(tokens[idx + 1], current.bbMin.y) ||
                !TryParseFloat(tokens[idx + 2], current.bbMin.z) ||
                !TryParseFloat(tokens[idx + 3], current.bbMax.x) ||
                !TryParseFloat(tokens[idx + 4], current.bbMax.y) ||
                !TryParseFloat(tokens[idx + 5], current.bbMax.z))
            {
                return core::MakeError(std::format("MapHelperSpt: invalid bounding box floats for '{}'", current.name));
            }
            idx += 6;
            hasRecord = true;
            continue;
        }
        if (!hasRecord)
        {
            continue;
        }
        if (core::EqualsIgnoreCaseAscii(tok, "-music"))
        {
            current.flags |= kMapHelperMusic;
        }
        else if (core::EqualsIgnoreCaseAscii(tok, "-interior"))
        {
            current.flags |= kMapHelperInterior;
        }
        else if (core::EqualsIgnoreCaseAscii(tok, "-id"))
        {
            if (idx >= tokens.size() || !TryParseInt32(tokens[idx++], current.id))
            {
                return core::MakeError(std::format("MapHelperSpt: invalid -id for '{}'", current.name));
            }
        }
        else if (core::EqualsIgnoreCaseAscii(tok, "-fog_color"))
        {
            if (idx + 3 > tokens.size())
            {
                return core::MakeError(std::format("MapHelperSpt: truncated -fog_color for '{}'", current.name));
            }
            std::uint32_t r = 0, g = 0, b = 0;
            if (!TryParseUInt32(tokens[idx + 0], r) || !TryParseUInt32(tokens[idx + 1], g) ||
                !TryParseUInt32(tokens[idx + 2], b))
            {
                return core::MakeError(std::format("MapHelperSpt: invalid -fog_color for '{}'", current.name));
            }
            idx += 3;
            current.flags |= kMapHelperFogColor;
            // Native sub_8F4050 packs D3DCOLOR_XRGB(r, g, b) = 0xFFRRGGBB.
            current.fogColor =
                0xFF000000u | ((r & 0xFFu) << 16u) | ((g & 0xFFu) << 8u) | (b & 0xFFu);
        }
        else if (core::EqualsIgnoreCaseAscii(tok, "-fog_start"))
        {
            if (idx >= tokens.size() || !TryParseFloat(tokens[idx++], current.fogStart))
            {
                return core::MakeError(std::format("MapHelperSpt: invalid -fog_start for '{}'", current.name));
            }
        }
        else if (core::EqualsIgnoreCaseAscii(tok, "-fog_end"))
        {
            if (idx >= tokens.size() || !TryParseFloat(tokens[idx++], current.fogEnd))
            {
                return core::MakeError(std::format("MapHelperSpt: invalid -fog_end for '{}'", current.name));
            }
        }
        else if (core::EqualsIgnoreCaseAscii(tok, "-node_tm"))
        {
            if (idx + 16 > tokens.size())
            {
                return core::MakeError(std::format("MapHelperSpt: truncated -node_tm for '{}'", current.name));
            }
            for (std::size_t m = 0; m < 16; ++m)
            {
                if (!TryParseFloat(tokens[idx + m], current.transform[m]))
                {
                    return core::MakeError(std::format("MapHelperSpt: invalid -node_tm float for '{}'", current.name));
                }
            }
            idx += 16;
        }
    }

    if (hasRecord)
    {
        result.records.push_back(std::move(current));
    }
    if (!foundEnd)
    {
        return core::MakeError("MapHelperSpt: missing script_end");
    }
    return result;
}

core::Result<RpkFile> ParseRpk(std::span<const std::uint8_t> bytes)
{
    core::ByteReader reader(bytes);
    const float version = reader.ReadOr<float>();
    const std::uint32_t count = reader.ReadOr<std::uint32_t>();
    if (reader.Failed() || !(version >= 0.5f && version <= 2.0f) || count == 0 || count > 200000u)
    {
        return core::MakeError(std::format("RPK: invalid header (version {:.3f}, count {})", version, count));
    }

    std::vector<std::uint32_t> sortedIndices(count);
    std::vector<std::int32_t> dataOffsets(count);
    for (std::uint32_t i = 0; i < count; ++i)
    {
        sortedIndices[i] = reader.ReadOr<std::uint32_t>();
    }
    for (std::uint32_t i = 0; i < count; ++i)
    {
        dataOffsets[i] = reader.ReadOr<std::int32_t>();
    }
    if (reader.Failed())
    {
        return core::MakeError("RPK: truncated index arrays");
    }

    struct RawRpkNode
    {
        std::string name;
        std::uint16_t childCount = 0;
        std::uint32_t childStart = 0;
    };
    std::vector<RawRpkNode> nodes(count);
    for (std::uint32_t i = 0; i < count; ++i)
    {
        const std::span<const std::uint8_t> rec = reader.ReadBytes(64);
        if (reader.Failed() || rec.size() != 64)
        {
            return core::MakeError("RPK: truncated node table");
        }
        std::string rawName = FixedString(rec.subspan(0, 52));
        for (char& ch : rawName)
        {
            if (ch == '\\')
            {
                ch = '/';
            }
            else if (ch >= 'A' && ch <= 'Z')
            {
                ch = static_cast<char>(ch - 'A' + 'a');
            }
        }
        std::uint16_t childCount = 0;
        std::uint32_t childStart = 0;
        std::memcpy(&childCount, rec.data() + 58, sizeof(childCount));
        std::memcpy(&childStart, rec.data() + 60, sizeof(childStart));
        nodes[i].name = std::move(rawName);
        nodes[i].childCount = childCount;
        nodes[i].childStart = childStart;
    }

    const std::size_t dataBase = reader.Position();
    if (dataBase > bytes.size())
    {
        return core::MakeError("RPK: header exceeds file size");
    }
    const std::size_t dataRegionSize = bytes.size() - dataBase;

    std::vector<std::pair<std::size_t, std::uint32_t>> fileOrder;
    fileOrder.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i)
    {
        if (dataOffsets[i] >= 0)
        {
            const auto rel = static_cast<std::size_t>(dataOffsets[i]);
            if (rel > dataRegionSize)
            {
                return core::MakeError(std::format("RPK: node {} offset {} exceeds data region", i, rel));
            }
            fileOrder.emplace_back(rel, i);
        }
    }
    std::sort(fileOrder.begin(), fileOrder.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });

    std::vector<std::size_t> fileSizes(count, 0);
    for (std::size_t k = 0; k < fileOrder.size(); ++k)
    {
        const std::size_t curOff = fileOrder[k].first;
        const std::uint32_t nodeIdx = fileOrder[k].second;
        const std::size_t nextOff = (k + 1 < fileOrder.size()) ? fileOrder[k + 1].first : dataRegionSize;
        if (nextOff < curOff)
        {
            return core::MakeError("RPK: unsorted/overlapping file offsets");
        }
        fileSizes[nodeIdx] = nextOff - curOff;
    }

    RpkFile out;
    out.version = version;
    out.files.reserve(fileOrder.size());
    std::vector<bool> visited(count, false);

    const auto walk = [&](auto& self, std::uint32_t nodeIdx, const std::string& prefix, int depth) -> void
    {
        if (depth > 64 || nodeIdx >= count || visited[nodeIdx])
        {
            return;
        }
        visited[nodeIdx] = true;

        const RawRpkNode& node = nodes[nodeIdx];
        std::string curPath;
        const bool isRootDot =
            (nodeIdx == 0) && (node.name == "./" || node.name == "." || node.name.empty());
        if (isRootDot)
        {
            curPath = prefix;
        }
        else if (prefix.empty())
        {
            curPath = node.name;
        }
        else
        {
            curPath = prefix + "/" + node.name;
        }

        if (dataOffsets[nodeIdx] >= 0)
        {
            const std::size_t absOff = dataBase + static_cast<std::size_t>(dataOffsets[nodeIdx]);
            const std::size_t sz = fileSizes[nodeIdx];
            if (absOff <= bytes.size() && sz <= bytes.size() - absOff && !curPath.empty())
            {
                out.files.push_back(RpkEntry{std::move(curPath), absOff, sz});
            }
            return;
        }

        for (std::uint16_t c = 0; c < node.childCount; ++c)
        {
            const std::size_t idxPos = static_cast<std::size_t>(node.childStart) + c;
            if (idxPos >= count)
            {
                break;
            }
            self(self, sortedIndices[idxPos], curPath, depth + 1);
        }
    };

    walk(walk, 0u, "", 0);
    out.pathIndex.reserve(out.files.size());
    for (std::size_t i = 0; i < out.files.size(); ++i)
    {
        out.pathIndex.try_emplace(out.files[i].path, i);
    }
    return out;
}

const RpkEntry* RpkFile::Find(std::string_view relativePath) const
{
    if (relativePath.empty() || pathIndex.empty())
    {
        return nullptr;
    }
    std::string norm = core::ToLowerAscii(relativePath);
    std::replace(norm.begin(), norm.end(), '\\', '/');
    while (norm.starts_with("./"))
    {
        norm.erase(0, 2);
    }
    while (!norm.empty() && norm.front() == '/')
    {
        norm.erase(0, 1);
    }
    if (norm.empty())
    {
        return nullptr;
    }
    const auto it = pathIndex.find(norm);
    if (it == pathIndex.end() || it->second >= files.size())
    {
        return nullptr;
    }
    return &files[it->second];
}
} // namespace synaptix::assets
