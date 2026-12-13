#include "assets/Wave8AssetParity.h"

#include "assets/map/MapParserInternal.h"
#include "core/Text.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstring>
#include <string_view>

namespace synaptix::assets
{
namespace
{
std::vector<std::string_view> SplitWsStripComment(std::string_view line)
{
    if (const std::size_t semi = line.find(';'); semi != std::string_view::npos)
    {
        line = line.substr(0, semi);
    }
    if (const std::size_t slash = line.find("//"); slash != std::string_view::npos)
    {
        line = line.substr(0, slash);
    }
    std::vector<std::string_view> out;
    std::size_t i = 0;
    while (i < line.size())
    {
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t' || line[i] == '\r' || line[i] == '\n'))
        {
            ++i;
        }
        if (i >= line.size())
        {
            break;
        }
        const std::size_t start = i;
        while (i < line.size() && line[i] != ' ' && line[i] != '\t' && line[i] != '\r' && line[i] != '\n')
        {
            ++i;
        }
        out.push_back(line.substr(start, i - start));
    }
    return out;
}

bool ParseF32(std::string_view s, float& out) noexcept
{
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
    return ec == std::errc{} && ptr == s.data() + s.size() && std::isfinite(out);
}

bool ParseU32(std::string_view s, std::uint32_t& out) noexcept
{
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
    return ec == std::errc{} && ptr == s.data() + s.size();
}

core::Mat4 EvaluateCamDummyAtFrame(const CamDummy& dummy, float frame) noexcept
{
    std::array<float, 4> q = dummy.quat;
    if (!dummy.rotKeys.empty())
    {
        const detail::KeyBracket br = detail::FindKeyBracket(std::span<const BspRotKey>(dummy.rotKeys), frame);
        q = detail::SlerpQuat4(dummy.rotKeys[br.idx0].quat, dummy.rotKeys[br.idx1].quat, br.alpha);
    }
    core::Mat4 m = detail::RotationMatFromQuat4(q);
    core::Vec3 p = dummy.pos;
    if (!dummy.posKeys.empty())
    {
        const detail::KeyBracket br = detail::FindKeyBracket(std::span<const BspPosKey>(dummy.posKeys), frame);
        const BspPosKey& k0 = dummy.posKeys[br.idx0];
        const BspPosKey& k1 = dummy.posKeys[br.idx1];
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
}
} // namespace

// Native RTMovie cutscene script parser (sub_8BEF40, RF_Online_415.bin.c:738154).
core::Result<RtMovieScript> ParseRtMovieScript(std::span<const std::uint8_t> bytes)
{
    if (bytes.empty())
    {
        return core::MakeError("RTMovie: empty script");
    }
    const std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    RtMovieScript script{};

    std::size_t pos = 0;
    while (pos < text.size())
    {
        std::size_t eol = text.find('\n', pos);
        if (eol == std::string_view::npos)
        {
            eol = text.size();
        }
        const std::vector<std::string_view> toks = SplitWsStripComment(text.substr(pos, eol - pos));
        pos = (eol < text.size()) ? (eol + 1u) : text.size();
        if (toks.size() < 2u)
        {
            continue;
        }
        const std::string_view cmd = toks[0];
        if (core::EqualsIgnoreCaseAscii(cmd, "camera") || core::EqualsIgnoreCaseAscii(cmd, "cam"))
        {
            script.cameraName = std::string(toks[1]);
        }
        else if (core::EqualsIgnoreCaseAscii(cmd, "actor"))
        {
            RtMovieActorTrack actor{};
            actor.actorName = std::string(toks[1]);
            actor.dummyName = (toks.size() >= 3u) ? std::string(toks[2]) : actor.actorName;
            if (toks.size() >= 4u)
            {
                actor.attachBone = std::string(toks[3]);
            }
            if (toks.size() >= 6u)
            {
                (void)ParseF32(toks[4], actor.startFrame);
                (void)ParseF32(toks[5], actor.endFrame);
            }
            script.actors.push_back(std::move(actor));
        }
        else if (core::EqualsIgnoreCaseAscii(cmd, "effect1") || core::EqualsIgnoreCaseAscii(cmd, "effect2") ||
                 core::EqualsIgnoreCaseAscii(cmd, "sound") || core::EqualsIgnoreCaseAscii(cmd, "subtrack") ||
                 core::EqualsIgnoreCaseAscii(cmd, "cameracut"))
        {
            RtMovieCue cue{};
            if (core::EqualsIgnoreCaseAscii(cmd, "effect1"))
                cue.kind = RtMovieCueKind::Effect1;
            else if (core::EqualsIgnoreCaseAscii(cmd, "effect2"))
                cue.kind = RtMovieCueKind::Effect2;
            else if (core::EqualsIgnoreCaseAscii(cmd, "sound"))
                cue.kind = RtMovieCueKind::Sound;
            else if (core::EqualsIgnoreCaseAscii(cmd, "subtrack"))
                cue.kind = RtMovieCueKind::SubTrack;
            else
                cue.kind = RtMovieCueKind::CameraCut;

            (void)ParseF32(toks[1], cue.triggerFrame);
            if (toks.size() >= 3u)
            {
                if (!ParseU32(toks[2], cue.resourceId))
                {
                    cue.targetName = std::string(toks[2]);
                }
            }
            if (toks.size() >= 4u && cue.targetName.empty())
            {
                cue.targetName = std::string(toks[3]);
            }
            if (toks.size() >= 7u)
            {
                (void)ParseF32(toks[4], cue.localOffset.x);
                (void)ParseF32(toks[5], cue.localOffset.y);
                (void)ParseF32(toks[6], cue.localOffset.z);
            }
            script.cues.push_back(std::move(cue));
        }
    }

    if (script.cameraName.empty() && script.actors.empty() && script.cues.empty())
    {
        return core::MakeError("RTMovie: no camera, actor, or cue entries parsed");
    }
    return script;
}

// Native RTMovie actor -> CamDummy binding (sub_8BDA70, RF_Online_415.bin.c:737233).
void BindRtMovieActorsToCam(RtMovieScript& script, const CamFile& cam) noexcept
{
    for (RtMovieActorTrack& actor : script.actors)
    {
        actor.dummyIndex = -1;
        for (std::size_t i = 0; i < cam.dummies.size(); ++i)
        {
            if (core::EqualsIgnoreCaseAscii(cam.dummies[i].objectName, actor.dummyName) ||
                core::EqualsIgnoreCaseAscii(cam.dummies[i].objectName, actor.actorName))
            {
                actor.dummyIndex = static_cast<std::int32_t>(i);
                break;
            }
        }
    }
}

// Native RTMovie frame orchestrator (sub_8BE550, RF_Online_415.bin.c:737799).
RtMovieFrameState StepRtMovieOrchestration(const RtMovieScript& script, const CamFile& cam, float prevFrame,
                                           float currFrame)
{
    RtMovieFrameState state{};
    state.frame = currFrame;

    // 1. Evaluate active camera (honoring latest CameraCut cue at or before currFrame).
    std::string_view activeCam = script.cameraName;
    float latestCutFrame = -1.0e30f;
    for (const RtMovieCue& cue : script.cues)
    {
        if (cue.kind == RtMovieCueKind::CameraCut && !cue.targetName.empty() && cue.triggerFrame <= currFrame &&
            cue.triggerFrame >= latestCutFrame)
        {
            latestCutFrame = cue.triggerFrame;
            activeCam = cue.targetName;
        }
    }
    std::int32_t camIdx = activeCam.empty() ? 0 : FindCamTrackIndexByName(cam, activeCam);
    if (camIdx < 0 && !cam.cameras.empty())
    {
        camIdx = 0;
    }
    if (camIdx >= 0)
    {
        state.cameraPose = EvaluateCamTrack(cam, static_cast<std::size_t>(camIdx), currFrame);
    }

    // 2. Evaluate bound actor poses from CamDummy keyframes.
    state.activeActors.reserve(script.actors.size());
    for (std::size_t i = 0; i < script.actors.size(); ++i)
    {
        const RtMovieActorTrack& actor = script.actors[i];
        const bool inWindow =
            (actor.endFrame <= actor.startFrame) || (currFrame >= actor.startFrame && currFrame <= actor.endFrame);
        if (!inWindow || actor.dummyIndex < 0 || static_cast<std::size_t>(actor.dummyIndex) >= cam.dummies.size())
        {
            continue;
        }
        const core::Mat4 world =
            EvaluateCamDummyAtFrame(cam.dummies[static_cast<std::size_t>(actor.dummyIndex)], currFrame);
        RtMovieActorPose pose{};
        pose.actorIndex = i;
        pose.actorName = actor.actorName;
        pose.attachBone = actor.attachBone;
        pose.worldMatrix = world;
        pose.position = {world.m[12], world.m[13], world.m[14]};
        pose.active = true;
        state.activeActors.push_back(pose);
    }

    // 3. Collect newly triggered effect1 / effect2 / sound / sub-track / camera-cut cues in (prevFrame, currFrame].
    for (std::size_t i = 0; i < script.cues.size(); ++i)
    {
        const float tf = script.cues[i].triggerFrame;
        if (tf > prevFrame && tf <= currFrame)
        {
            state.triggeredCueIndices.push_back(i);
        }
    }
    return state;
}
} // namespace synaptix::assets
