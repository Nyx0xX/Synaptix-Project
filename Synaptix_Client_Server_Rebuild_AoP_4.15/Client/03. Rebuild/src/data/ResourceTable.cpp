#include "data/ResourceTable.h"

#include "core/ByteReader.h"
#include "data/TextField.h"

#include <cstring>
#include <format>

namespace synaptix::data
{
namespace
{
constexpr std::string_view kGroupNames[kResourceGroupCount] = {"Player", "Monster", "Animus", "GuardTower", "Npc",
                                                               "Item",   "Unit",    "Skill",  "Force"};

std::span<const std::uint8_t> Row(std::span<const std::uint8_t> bytes, std::size_t count, std::size_t stride,
                                  std::size_t index) noexcept
{
    return index < count ? bytes.subspan(index * stride, stride) : std::span<const std::uint8_t>{};
}
} // namespace

std::string_view ResourceGroupName(ResourceGroup group) noexcept
{
    const auto index = static_cast<std::size_t>(group);
    return index < kResourceGroupCount ? kGroupNames[index] : std::string_view("?");
}

core::Result<ResourceTable> ResourceTable::Parse(std::span<const std::uint8_t> payload)
{
    ResourceTable result;
    core::ByteReader reader(payload);
    for (std::size_t group = 0; group < kResourceGroupCount; ++group)
    {
        GroupBlocks& blocks = result.groups_[group];
        struct Step
        {
            Block* block;
            std::size_t stride;
            const char* kind;
        };
        for (const Step& step : {Step{&blocks.bones, kResourceBoneStride, "bone"},
                                 Step{&blocks.meshes, kResourceMeshStride, "mesh"},
                                 Step{&blocks.anis, kResourceAniStride, "ani"}})
        {
            const std::size_t start = reader.Position();
            const std::uint32_t count = reader.ReadOr<std::uint32_t>();
            step.block->bytes = reader.ReadArrayBytes(count, step.stride);
            step.block->count = count;
            if (reader.Failed())
            {
                return core::MakeError(
                    std::format("Resource.edf group {} {} block at offset {} (count {}) runs past the payload",
                                kGroupNames[group], step.kind, start, count));
            }
        }
    }
    if (reader.Remaining() != 0)
    {
        return core::MakeError(std::format("Resource.edf leaves {} bytes unread", reader.Remaining()));
    }
    return result;
}

ResourceBone ResourceTable::Bone(ResourceGroup group, std::size_t index) const noexcept
{
    const Block& block = Group(group).bones;
    const std::span<const std::uint8_t> row = Row(block.bytes, block.count, kResourceBoneStride, index);
    if (row.empty())
    {
        return {};
    }
    ResourceBone bone;
    std::memcpy(&bone.scale, row.data(), sizeof(float));
    bone.directory = FixedText(row.subspan(4, 128));
    bone.boneFile = FixedText(row.subspan(132, 64));
    bone.boxFile = FixedText(row.subspan(196, 64));
    return bone;
}

ResourceMesh ResourceTable::Mesh(ResourceGroup group, std::size_t index) const noexcept
{
    const Block& block = Group(group).meshes;
    const std::span<const std::uint8_t> row = Row(block.bytes, block.count, kResourceMeshStride, index);
    if (row.empty())
    {
        return {};
    }
    ResourceMesh mesh;
    mesh.id = LoadU32(row, 0);
    mesh.link = static_cast<std::int32_t>(LoadU32(row, 4));
    mesh.directory = FixedText(row.subspan(8, 128));
    mesh.meshFile = FixedText(row.subspan(136, 64));
    mesh.textureDirectory = FixedText(row.subspan(200, 128));
    return mesh;
}

ResourceAni ResourceTable::Ani(ResourceGroup group, std::size_t index) const noexcept
{
    const Block& block = Group(group).anis;
    const std::span<const std::uint8_t> row = Row(block.bytes, block.count, kResourceAniStride, index);
    if (row.empty())
    {
        return {};
    }
    ResourceAni ani;
    ani.id = LoadU32(row, 0);
    ani.flag = row[4];
    ani.directory = FixedText(row.subspan(8, 128));
    ani.aniFile = FixedText(row.subspan(136, 64));
    ani.linkCount = row[200];
    for (std::size_t i = 0; i < kResourceAniLinkSlots; ++i)
    {
        ani.links[i] = LoadU32(row, 204 + 4 * i);
    }
    return ani;
}

core::Result<std::unique_ptr<LoadedResourceTable>> LoadResourceTable(const std::filesystem::path& path)
{
    core::Result<EdfDecoded> edf = LoadEdf(path);
    if (!edf)
    {
        return edf.GetError();
    }
    auto loaded = std::make_unique<LoadedResourceTable>();
    loaded->edf = std::move(edf).TakeValue();
    core::Result<ResourceTable> table = ResourceTable::Parse(loaded->edf.payload);
    if (!table)
    {
        return table.GetError();
    }
    loaded->table = std::move(table).TakeValue();
    return loaded;
}
} // namespace synaptix::data
