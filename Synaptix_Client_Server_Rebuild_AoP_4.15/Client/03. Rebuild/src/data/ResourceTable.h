#pragma once

#include "core/Result.h"
#include "data/EdfContainer.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string_view>

namespace synaptix::data
{
// Resource.edf (sub_5E43C0, RF_Online_415.bin.c:390599): nine groups in this order, each
// [u32 nBone][nBone x 260][u32 nMesh][nMesh x 328][u32 nAni][nAni x 244]. Native reads group 0's mesh block
// with type argument 5 (:390619); the bytes are the same layout. Payload must be consumed exactly.
enum class ResourceGroup : std::uint8_t
{
    Player,
    Monster,
    Animus,
    GuardTower,
    Npc,
    Item,
    Unit,
    Skill,
    Force,
};
inline constexpr std::size_t kResourceGroupCount = 9;
inline constexpr std::size_t kResourceBoneStride = 260;
inline constexpr std::size_t kResourceMeshStride = 328;
inline constexpr std::size_t kResourceAniStride = 244;
inline constexpr std::size_t kResourceAniLinkSlots = 10;

[[nodiscard]] std::string_view ResourceGroupName(ResourceGroup group) noexcept;

struct ResourceBone
{
    float scale = 0.0f; // @0, meaning not established
    std::string_view directory; // @4 char[128]
    std::string_view boneFile; // @132 char[64]
    std::string_view boxFile; // @196 char[64]
};

struct ResourceMesh
{
    std::uint32_t id = 0; // @0
    std::int32_t link = 0; // @4
    std::string_view directory; // @8 char[128]
    std::string_view meshFile; // @136 char[64]
    std::string_view textureDirectory; // @200 char[128]
};

struct ResourceAni
{
    std::uint32_t id = 0; // @0
    std::uint8_t flag = 0; // @4
    std::string_view directory; // @8 char[128]
    std::string_view aniFile; // @136 char[64]
    std::uint8_t linkCount = 0; // @200
    std::array<std::uint32_t, kResourceAniLinkSlots> links{}; // @204
};

// Views point into the payload given to Parse, which must outlive this object.
class ResourceTable
{
public:
    [[nodiscard]] static core::Result<ResourceTable> Parse(std::span<const std::uint8_t> payload);

    [[nodiscard]] std::size_t BoneCount(ResourceGroup group) const noexcept { return Group(group).bones.count; }
    [[nodiscard]] std::size_t MeshCount(ResourceGroup group) const noexcept { return Group(group).meshes.count; }
    [[nodiscard]] std::size_t AniCount(ResourceGroup group) const noexcept { return Group(group).anis.count; }
    [[nodiscard]] ResourceBone Bone(ResourceGroup group, std::size_t index) const noexcept;
    [[nodiscard]] ResourceMesh Mesh(ResourceGroup group, std::size_t index) const noexcept;
    [[nodiscard]] ResourceAni Ani(ResourceGroup group, std::size_t index) const noexcept;

private:
    struct Block
    {
        std::size_t count = 0;
        std::span<const std::uint8_t> bytes;
    };
    struct GroupBlocks
    {
        Block bones;
        Block meshes;
        Block anis;
    };
    [[nodiscard]] const GroupBlocks& Group(ResourceGroup group) const noexcept
    {
        return groups_[static_cast<std::size_t>(group) % kResourceGroupCount];
    }

    std::array<GroupBlocks, kResourceGroupCount> groups_{};
};

struct LoadedResourceTable
{
    EdfDecoded edf;
    ResourceTable table;
};

[[nodiscard]] core::Result<std::unique_ptr<LoadedResourceTable>> LoadResourceTable(const std::filesystem::path& path);
} // namespace synaptix::data
