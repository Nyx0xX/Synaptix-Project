#include "app/ClientApp.h"

#include "app/AppStateMachine.h"
#include "app/CrowdSim.h"
#include "app/InteractivePlaySession.h"
#include "app/RuntimeHardening.h"
#include "app/Window.h"
#include "audio/AudioEngine.h"
#include "assets/MapFiles.h"
#include "assets/ModelFiles.h"
#include "assets/RfsArchive.h"
#include "core/BuildInfo.h"
#include "core/Clock.h"
#include "core/EngineConfig.h"
#include "core/FrameArena.h"
#include "core/FrameLimiter.h"
#include "core/JobSystem.h"
#include "core/Log.h"
#include "core/File.h"
#include "core/MathTypes.h"
#include "core/Profiler.h"
#include "core/Text.h"
#include "data/MapTable.h"
#include "data/ResourceTable.h"
#include "net/DefaultSet.h"
#include "net/LoginClient.h"
#include "net/TcpTransport.h"
#include "net/ZoneSession.h"
#include "render/AssetPreviewScene.h"
#include "render/BatchedVfxRenderer.h"
#include "render/ModularCharacterRenderer.h"
#include "render/UiQuadRenderer.h"
#include "ui/UiSystem.h"
#include "world/BspCollision.h"
#include "world/CombatSystem.h"
#include "world/EndgameSystems.h"
#include "world/EntityStore.h"
#include "world/NetWorldSync.h"
#include "world/RpgSystems.h"
#include "world/SynaptixMods.h"
#include "world/SpatialGrid.h"
#include "world/Visibility.h"
#include "render/GpuTimer.h"
#include "render/InstancedProxyRenderer.h"
#include "render/PngWriter.h"
#include "render/PresentDiagnostics.h"
#include "render/RenderDevice.h"
#include "render/SceneTarget.h"
#include "render/TestScene.h"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>


#include "app/modes/ClientAppInternal.h"
#include "app/modes/PlayerAssetLoader.h"

namespace synaptix::app
{
namespace detail
{
bool CaptureLiveWorldScreenshot(const AppOptions& options, core::Log& log, const std::string& mapSpec,
                                const world::EntityStore& store, const core::Vec3& localPos,
                                std::uint32_t& outDebugErrors, std::uint32_t& outDebugWarnings)
{
    if (!options.assetsPath.has_value() || !options.screenshotPath.has_value())
    {
        return false;
    }

    WindowDesc windowDesc;
    windowDesc.clientWidth = options.width;
    windowDesc.clientHeight = options.height;
    windowDesc.hidden = true;
    windowDesc.borderless = true;
    auto windowRes = Window::Create(windowDesc);
    if (!windowRes)
    {
        log.Write(core::LogLevel::Error, "netprobe", windowRes.GetError().message);
        return false;
    }
    std::unique_ptr<Window> window = std::move(windowRes).TakeValue();

    render::RenderDeviceDesc deviceDesc;
    deviceDesc.nativeWindow = window->NativeHandle();
    deviceDesc.width = std::max<std::uint32_t>(1, window->ClientWidth());
    deviceDesc.height = std::max<std::uint32_t>(1, window->ClientHeight());
    deviceDesc.enableDebugLayer = options.d3dDebug;
    deviceDesc.useWarp = options.warp;
    deviceDesc.allowTearing = false;
    auto deviceRes = render::RenderDevice::Create(deviceDesc, log);
    if (!deviceRes)
    {
        log.Write(core::LogLevel::Error, "netprobe", deviceRes.GetError().message);
        return false;
    }
    std::unique_ptr<render::RenderDevice> device = std::move(deviceRes).TakeValue();

    auto scene = std::make_unique<render::SceneTarget>(*device, options.renderScale);
    auto preview = std::make_unique<render::AssetPreviewScene>(*device);
    auto proxies = std::make_unique<render::InstancedProxyRenderer>();
    if (auto r = scene->Initialize(); !r)
    {
        log.Write(core::LogLevel::Error, "netprobe", r.GetError().message);
        return false;
    }
    if (auto r = preview->LoadMap(*options.assetsPath, mapSpec); !r)
    {
        log.Write(core::LogLevel::Error, "netprobe", r.GetError().message);
        return false;
    }
    if (auto r = preview->LoadCharacter(*options.assetsPath, "belmale"); !r)
    {
        log.Write(core::LogLevel::Warn, "netprobe", "LoadCharacter warning: " + r.GetError().message);
    }
    if (auto r = preview->Initialize(); !r)
    {
        log.Write(core::LogLevel::Error, "netprobe", r.GetError().message);
        return false;
    }
    if (auto r = proxies->Initialize(*device); !r)
    {
        log.Write(core::LogLevel::Error, "netprobe", r.GetError().message);
        return false;
    }

    std::vector<render::ProxyInstance> instances;
    const world::ConstEntityColumns cols = store.ConstColumns();
    instances.reserve(store.Count());
    for (std::uint32_t i = 0; i < store.Count(); ++i)
    {
        std::uint32_t color = 0xFF33AAFFu;
        float scale = 12.0f;
        if ((cols.flags[i] & world::EntityFlag::LocalAvatar) != 0)
        {
            color = 0xFF00FF66u;
            scale = 18.0f;
        }
        else if (cols.kind[i] == world::EntityKind::Monster)
        {
            color = 0xFFFF4444u;
        }
        instances.push_back({cols.x[i], cols.y[i] + 10.0f, cols.z[i], scale, cols.yaw[i], color});
    }

    const core::Vec3 eye{localPos.x + 250.0f, localPos.y + 180.0f, localPos.z + 250.0f};
    const float aspect = static_cast<float>(device->BackBufferWidth()) /
                         static_cast<float>(std::max<std::uint32_t>(1, device->BackBufferHeight()));
    const core::Mat4 viewProj = core::Multiply(core::LookAtLH(eye, localPos, core::Vec3{0.0f, 1.0f, 0.0f}),
                                               core::PerspectiveFovLH(1.0471976f, aspect, 1.0f, 20000.0f));

    const float clearColor[4] = {0.02f, 0.03f, 0.06f, 1.0f};
    device->BeginFrame(clearColor);
    bool captured = false;
    if (scene->Begin(clearColor))
    {
        const float camOverride = options.customCameraDistance ? static_cast<float>(options.cameraDistance) : 0.0f;
        preview->Draw(*scene, 0.5, camOverride);
        if (!instances.empty())
        {
            proxies->Draw(instances, viewProj);
        }
        scene->ResolveToBackBuffer();

        std::uint32_t w = 0;
        std::uint32_t h = 0;
        if (auto pixels = device->CaptureBackBufferRgba(w, h))
        {
            if (auto written = render::WritePng(*options.screenshotPath, w, h, pixels.Value()))
            {
                captured = true;
                log.Format(core::LogLevel::Info, "netprobe",
                           "captured live D3D11 world screenshot {}x{} ({} live entities) -> '{}'", w, h,
                           instances.size(), options.screenshotPath->string());
            }
            else
            {
                log.Write(core::LogLevel::Error, "netprobe", written.GetError().message);
            }
        }
    }
    (void)device->Present(false);

    const auto dbg = device->DrainDebugMessages();
    outDebugErrors = dbg.corruption + dbg.error;
    outDebugWarnings = dbg.warning;
    log.Format(core::LogLevel::Info, "netprobe", "live D3D11 debug summary: errors={} warnings={}", outDebugErrors,
               outDebugWarnings);
    return captured && outDebugErrors == 0 && outDebugWarnings == 0;
}

} // namespace detail

void LoadModularRacesFromInstall(const std::filesystem::path& clientRoot, render::ModularCharacterRenderer& renderer,
                                 std::uint32_t& outRacesLoaded, std::uint32_t& outPartsLoaded, core::Log& log)
{
    outRacesLoaded = 0;
    outPartsLoaded = 0;
    std::error_code ec;

    // Load Resource.edf for item & actor skeleton/mesh/texture IDs.
    std::unique_ptr<data::LoadedResourceTable> resTable;
    if (auto rt = data::LoadResourceTable(clientRoot / "DataTable" / "Resource.edf"))
    {
        resTable = std::move(rt).TakeValue();
    }

    LoadPlayerRacesFromInstall(clientRoot, resTable.get(), renderer, outRacesLoaded, outPartsLoaded, &log);

    const auto registerActorCategory = [&](std::uint8_t raceCode, const char* label, data::ResourceGroup group,
                                           const std::filesystem::path& dir, std::string_view preferredStem,
                                           bool multiPart, const char* idleAni, const char* moveAni,
                                           const char* atkAni)
    {
        render::ModularRaceAsset actorAsset;
        actorAsset.name = label;
        std::vector<assets::RfsArchive> catArchives;
        if (std::filesystem::exists(dir, ec))
        {
            for (const auto& entry : std::filesystem::recursive_directory_iterator(
                     dir, std::filesystem::directory_options::skip_permission_denied, ec))
            {
                if (entry.is_regular_file(ec) && core::EqualsIgnoreCaseAscii(entry.path().extension().string(), ".rfs"))
                {
                    if (auto ar = assets::RfsArchive::Open(entry.path()))
                    {
                        catArchives.push_back(std::move(ar).TakeValue());
                    }
                }
            }
        }

        const auto loadActorAni = [&](const char* aniName, assets::AnimationFile& outAni)
        {
            if (aniName == nullptr || *aniName == '\0')
            {
                return;
            }
            const std::filesystem::path looseAni = dir / "Ani" / aniName;
            if (std::filesystem::exists(looseAni, ec))
            {
                if (auto f = core::MappedFile::Open(looseAni))
                {
                    if (auto a = assets::ParseAnimation(f.Value().Bytes()))
                    {
                        outAni = std::move(a).TakeValue();
                        return;
                    }
                }
            }
            for (const assets::RfsArchive& ar : catArchives)
            {
                if (const auto idx = ar.Find(aniName))
                {
                    if (auto a = assets::ParseAnimation(ar.Data(*idx)))
                    {
                        outAni = std::move(a).TakeValue();
                        return;
                    }
                }
            }
        };
        loadActorAni(idleAni, actorAsset.animations[0]);
        loadActorAni(moveAni, actorAsset.animations[1]);
        loadActorAni(atkAni, actorAsset.animations[2]);

        const auto loadLooseOrArchiveMesh = [&](std::string_view meshName, std::string_view relDir,
                                                assets::MeshFile& outMesh) -> bool
        {
            if (!relDir.empty())
            {
                const std::filesystem::path p = clientRoot / relDir / meshName;
                if (std::filesystem::exists(p, ec))
                {
                    if (auto f = core::MappedFile::Open(p))
                    {
                        if (auto m = assets::ParseMesh(f.Value().Bytes()))
                        {
                            outMesh = std::move(m).TakeValue();
                            return !outMesh.objects.empty();
                        }
                    }
                }
            }
            const std::filesystem::path pMesh = dir / "Mesh" / meshName;
            if (std::filesystem::exists(pMesh, ec))
            {
                if (auto f = core::MappedFile::Open(pMesh))
                {
                    if (auto m = assets::ParseMesh(f.Value().Bytes()))
                    {
                        outMesh = std::move(m).TakeValue();
                        return !outMesh.objects.empty();
                    }
                }
            }
            for (const assets::RfsArchive& ar : catArchives)
            {
                if (const auto idx = ar.Find(meshName))
                {
                    if (auto m = assets::ParseMesh(ar.Data(*idx)))
                    {
                        outMesh = std::move(m).TakeValue();
                        return !outMesh.objects.empty();
                    }
                }
            }
            return false;
        };

        // Pass 0: Direct stem-matched .bn + .msh loading from Bone/, Mesh/, and .RFS archives.
        {
            std::vector<std::filesystem::path> bnFiles;
            const std::filesystem::path boneSub = dir / "Bone";
            if (std::filesystem::exists(boneSub, ec))
            {
                for (const auto& entry : std::filesystem::directory_iterator(boneSub, ec))
                {
                    if (entry.is_regular_file(ec) &&
                        core::EqualsIgnoreCaseAscii(entry.path().extension().string(), ".bn"))
                    {
                        bnFiles.push_back(entry.path());
                    }
                }
            }
            if (!preferredStem.empty())
            {
                std::stable_partition(bnFiles.begin(), bnFiles.end(),
                                      [&](const std::filesystem::path& p)
                                      {
                                          return core::ToLowerAscii(p.stem().string()).find(preferredStem) !=
                                                 std::string::npos;
                                      });
            }

            const std::size_t maxParts = multiPart ? 6u : 1u;
            for (const std::filesystem::path& bnPath : bnFiles)
            {
                const std::string bnStem = core::ToLowerAscii(bnPath.stem().string());
                std::string prefix;
                std::string suffix;
                if (const std::size_t us = bnStem.rfind('_'); us != std::string::npos)
                {
                    prefix = bnStem.substr(0u, us);
                    suffix = bnStem.substr(us);
                }
                const auto stemMatches = [&](std::string_view mshStem) -> bool
                {
                    if (mshStem == bnStem)
                    {
                        return true;
                    }
                    if (multiPart && !prefix.empty() && !suffix.empty() && mshStem.starts_with(prefix + "_") &&
                        mshStem.ends_with(suffix))
                    {
                        return true;
                    }
                    return mshStem.size() >= 6u &&
                           (mshStem.find(bnStem) != std::string_view::npos ||
                            bnStem.find(mshStem) != std::string_view::npos);
                };

                assets::Skeleton skel;
                if (auto f = core::MappedFile::Open(bnPath))
                {
                    if (auto parsedSkel = assets::ParseSkeleton(f.Value().Bytes()))
                    {
                        skel = std::move(parsedSkel).TakeValue();
                    }
                }
                if (skel.bones.empty())
                {
                    continue;
                }

                // Collect matching loose .msh files and RFS .msh entries.
                const std::filesystem::path meshSub = dir / "Mesh";
                if (std::filesystem::exists(meshSub, ec))
                {
                    for (const auto& entry : std::filesystem::directory_iterator(meshSub, ec))
                    {
                        if (actorAsset.parts.size() >= maxParts)
                        {
                            break;
                        }
                        if (entry.is_regular_file(ec) &&
                            core::EqualsIgnoreCaseAscii(entry.path().extension().string(), ".msh"))
                        {
                            const std::string mStem = core::ToLowerAscii(entry.path().stem().string());
                            if (!stemMatches(mStem))
                            {
                                continue;
                            }
                            if (auto mf = core::MappedFile::Open(entry.path()))
                            {
                                if (auto pm = assets::ParseMesh(mf.Value().Bytes()))
                                {
                                    if (!pm.Value().objects.empty())
                                    {
                                        render::ModularPartAsset part{};
                                        part.itemId = static_cast<std::uint16_t>(actorAsset.parts.size() + 1u);
                                        part.slot = static_cast<std::uint8_t>(actorAsset.parts.size());
                                        part.mesh = std::move(pm).TakeValue();
                                        (void)ResolveTextureForMesh(part.mesh, catArchives, dir / "Tex", part);
                                        actorAsset.defaultPartIndices[part.slot] =
                                            static_cast<std::int32_t>(actorAsset.parts.size());
                                        actorAsset.parts.push_back(std::move(part));
                                        ++outPartsLoaded;
                                    }
                                }
                            }
                        }
                    }
                }
                for (const assets::RfsArchive& ar : catArchives)
                {
                    if (actorAsset.parts.size() >= maxParts)
                    {
                        break;
                    }
                    for (std::size_t k = 0; k < ar.EntryCount() && actorAsset.parts.size() < maxParts; ++k)
                    {
                        const auto entry = ar.Entry(k);
                        const std::string ename = core::ToLowerAscii(entry.name);
                        if (!ename.ends_with(".msh"))
                        {
                            continue;
                        }
                        const std::string mStem = core::ToLowerAscii(std::filesystem::path(entry.name).stem().string());
                        if (!stemMatches(mStem))
                        {
                            continue;
                        }
                        if (auto pm = assets::ParseMesh(ar.Data(k)))
                        {
                            if (!pm.Value().objects.empty())
                            {
                                render::ModularPartAsset part{};
                                part.itemId = static_cast<std::uint16_t>(actorAsset.parts.size() + 1u);
                                part.slot = static_cast<std::uint8_t>(actorAsset.parts.size());
                                part.mesh = std::move(pm).TakeValue();
                                (void)ResolveTextureForMesh(part.mesh, catArchives, dir / "Tex", part);
                                actorAsset.defaultPartIndices[part.slot] =
                                    static_cast<std::int32_t>(actorAsset.parts.size());
                                actorAsset.parts.push_back(std::move(part));
                                ++outPartsLoaded;
                            }
                        }
                    }
                }

                if (!actorAsset.parts.empty())
                {
                    actorAsset.skeleton = std::move(skel);
                    break;
                }
            }
        }

        // Use Resource.edf exact link (ResourceMesh::link -> ResourceBone index) so skeleton & mesh match 1:1.
        if (actorAsset.parts.empty() && resTable)
        {
            const std::size_t boneCount = resTable->table.BoneCount(group);
            const std::size_t meshCount = resTable->table.MeshCount(group);
            std::int32_t selectedBoneIdx = -1;

            // Pass 1: find preferred actor skeleton + mesh (e.g. bluepig, catapult_048, hecate_flare)
            for (std::size_t mi = 0; mi < meshCount; ++mi)
            {
                const data::ResourceMesh rm = resTable->table.Mesh(group, mi);
                if (rm.meshFile.empty() || rm.link < 0 || static_cast<std::size_t>(rm.link) >= boneCount)
                {
                    continue;
                }
                const std::string lm = core::ToLowerAscii(rm.meshFile);
                if (!preferredStem.empty() && lm.find(preferredStem) == std::string::npos)
                {
                    continue;
                }
                const data::ResourceBone rb = resTable->table.Bone(group, static_cast<std::size_t>(rm.link));
                const std::filesystem::path bnPath1 =
                    !rb.directory.empty() ? (clientRoot / rb.directory / rb.boneFile) : (dir / "Bone" / rb.boneFile);
                const std::filesystem::path bnPath2 = dir / "Bone" / rb.boneFile;
                const std::filesystem::path bnPath = std::filesystem::exists(bnPath1, ec) ? bnPath1 : bnPath2;
                assets::Skeleton skel;
                if (auto f = core::MappedFile::Open(bnPath))
                {
                    if (auto parsedSkel = assets::ParseSkeleton(f.Value().Bytes()))
                    {
                        skel = std::move(parsedSkel).TakeValue();
                    }
                }
                if (skel.bones.empty())
                {
                    continue;
                }
                render::ModularPartAsset part{};
                part.itemId = static_cast<std::uint16_t>(rm.id);
                if (loadLooseOrArchiveMesh(rm.meshFile, rm.directory, part.mesh))
                {
                    const std::filesystem::path texDir =
                        !rm.textureDirectory.empty() ? (clientRoot / rm.textureDirectory) : (dir / "Tex");
                    (void)ResolveTextureForMesh(part.mesh, catArchives, texDir, part);
                    actorAsset.skeleton = std::move(skel);
                    selectedBoneIdx = rm.link;
                    actorAsset.defaultPartIndices[0] = 0;
                    actorAsset.parts.push_back(std::move(part));
                    ++outPartsLoaded;
                    break;
                }
            }

            // Pass 2 (for multi-part actors like Unit/MAU): load remaining parts linked to the same skeleton!
            if (multiPart && selectedBoneIdx >= 0)
            {
                for (std::size_t mi = 0; mi < meshCount && actorAsset.parts.size() < 6; ++mi)
                {
                    const data::ResourceMesh rm = resTable->table.Mesh(group, mi);
                    if (rm.link != selectedBoneIdx || rm.meshFile.empty())
                    {
                        continue;
                    }
                    const std::string lm = core::ToLowerAscii(rm.meshFile);
                    if (!preferredStem.empty() && lm.find(preferredStem) == std::string::npos)
                    {
                        continue;
                    }
                    if (static_cast<std::uint16_t>(rm.id) == actorAsset.parts[0].itemId)
                    {
                        continue;
                    }
                    render::ModularPartAsset part{};
                    part.itemId = static_cast<std::uint16_t>(rm.id);
                    part.slot = static_cast<std::uint8_t>(actorAsset.parts.size());
                    if (loadLooseOrArchiveMesh(rm.meshFile, rm.directory, part.mesh))
                    {
                        const std::filesystem::path texDir =
                            !rm.textureDirectory.empty() ? (clientRoot / rm.textureDirectory) : (dir / "Tex");
                        (void)ResolveTextureForMesh(part.mesh, catArchives, texDir, part);
                        actorAsset.defaultPartIndices[part.slot] = static_cast<std::int32_t>(actorAsset.parts.size());
                        actorAsset.parts.push_back(std::move(part));
                        ++outPartsLoaded;
                    }
                }
            }
        }

        if (actorAsset.skeleton.bones.empty() || actorAsset.parts.empty())
        {
            renderer.RegisterSyntheticTestRace(raceCode);
        }
        else
        {
            renderer.RegisterRace(raceCode, std::move(actorAsset));
            ++outRacesLoaded;
        }
    };
    registerActorCategory(5u, "Monster", data::ResourceGroup::Monster, clientRoot / "Character" / "Monster", "bluepig",
                          false, "BLUEPIG_PEACESTAND_01_00.ANI", "BLUEPIG_PEACEWALK_01_00.ANI",
                          "BLUEPIG_WARATTACK_02_00.ANI");
    registerActorCategory(6u, "Npc", data::ResourceGroup::Npc, clientRoot / "Character" / "Npc", "guildstore", false,
                          "ACCGSD_GUILDSTORE_000_PEACESTAND_01_00.ANI", "ACCGSD_GUILDSTORE_000_PEACEIDLE_02_00.ANI",
                          "ACCGSD_GUILDSTORE_000_PEACESTAND_01_00.ANI");
    registerActorCategory(7u, "Unit", data::ResourceGroup::Unit, clientRoot / "Character" / "Unit", "catapult_048",
                          true, "CATAPULT_COMBAT_STAND_ARMS_48_01_00.ANI", "CATAPULT_COMBAT_WALK_ARMS_48_01_00.ANI",
                          "CATAPULT_COMBAT_ATTACK_ARMS_48_03_00.ANI");
    registerActorCategory(8u, "Animus", data::ResourceGroup::Animus, clientRoot / "Character" / "Animus",
                          "hecate_flare", false, "HECATE_FLARE_STAND_01_00.ANI", "HECATE_FLARE_WALK_01_00.ANI",
                          "HECATE_FLARE_ATTACK_05_00.ANI");
    registerActorCategory(9u, "GuardTower", data::ResourceGroup::GuardTower, clientRoot / "Character" / "GuardTower",
                          "bellato_guardtower", false, "BELLATO_GUARDTOWER_000_STAND_01_00.ANI",
                          "BELLATO_GUARDTOWER_000_IDLE_01_00.ANI", "BELLATO_GUARDTOWER_000_ATTACK_01_00.ANI");

    log.Format(core::LogLevel::Info, "netprobe", "loaded {} modular race skeletons, {} modular mesh parts ({} textures)",
               outRacesLoaded, outPartsLoaded, renderer.LoadedTextureCount());
}
} // namespace synaptix::app
