#include "render/scene/AssetPreviewSceneInternal.h"

namespace synaptix::render::scene_detail
{
R3mLayerAnim BuildLayerAnim(const assets::R3mLayer& layer, bool isOverlay) noexcept
{
    R3mLayerAnim a{};
    a.flags = layer.flags;
    a.alphaType = layer.alphaType;
    a.argb = layer.argb;
    a.scrollU = FixedShortToFloat(layer.scrollU) * 0.25f;
    a.scrollV = FixedShortToFloat(layer.scrollV) * 0.25f;
    a.rotateSpeed = FixedShortToFloat(layer.rotate);
    a.lavaWave = FixedShortToFloat(layer.lavaWave);
    a.lavaSpeed = FixedShortToFloat(static_cast<std::int16_t>(layer.lavaSpeed * 3));
    a.scaleStart = FixedShortToFloat(layer.scaleStart);
    a.scaleEnd = FixedShortToFloat(layer.scaleEnd);
    a.scaleSpeed = FixedShortToFloat(layer.scaleSpeed);
    a.alphaFlicker = FixedShortToFloat(layer.alphaFlicker);
    a.alphaFlickerMin = static_cast<float>((layer.alphaFlickerRange >> 8) & 0xFFu) / 255.0f;
    a.alphaFlickerMax = static_cast<float>(layer.alphaFlickerRange & 0xFFu) / 255.0f;
    if (a.alphaFlickerMax <= a.alphaFlickerMin)
    {
        a.alphaFlickerMin = 0.0f;
        a.alphaFlickerMax = 1.0f;
    }
    a.aniTexFrames = FixedShortToFloat(layer.aniTexFrame);
    a.aniTexSpeed = FixedShortToFloat(layer.aniTexSpeed);
    a.isOverlayLayer = isOverlay;
    a.texClamp = (layer.flags & assets::kR3mLayerTexClamp) != 0u;
    a.zWrite = (layer.alphaType & assets::kR3mAlphaZWrite) != 0u;
    a.alphaSort = (layer.alphaType & assets::kR3mAlphaSort) != 0u;
    a.uvEnv = (layer.flags & assets::kR3mLayerUvEnv) != 0u;
    return a;
}

MaterialAnimConstants ComputeMaterialAnimConstants(const R3mLayerAnim& anim, float elapsedSec,
                                                   bool useLightmap, bool hasDetail, float detailScale) noexcept
{
    MaterialAnimConstants out{};
    std::uint32_t animFlags = 0u;
    if ((anim.flags & (kR3mLayerScrollU | kR3mLayerScrollV | kR3mLayerRotate | kR3mLayerScale | kR3mLayerAniTexture)) != 0u)
    {
        animFlags |= 1u;
    }
    if ((anim.flags & kR3mLayerLava) != 0u)
    {
        animFlags |= 2u;
        out.lavaAndSheet[0] = anim.lavaWave;
        out.lavaAndSheet[1] = anim.lavaSpeed;
    }
    if (anim.isOverlayLayer)
    {
        animFlags |= 4u;
    }
    if ((anim.flags & assets::kR3mLayerWater) != 0u)
    {
        animFlags |= 8u;
    }
    if (anim.texClamp)
    {
        animFlags |= 16u;
    }
    if (hasDetail)
    {
        animFlags |= 32u;
    }
    if (useLightmap)
    {
        animFlags |= 64u;
    }
    if (anim.uvEnv)
    {
        animFlags |= 128u;
    }

    if ((anim.flags & kR3mLayerScrollU) != 0u)
    {
        out.uvOffsetRot[0] = anim.scrollU * elapsedSec;
    }
    if ((anim.flags & kR3mLayerScrollV) != 0u)
    {
        out.uvOffsetRot[1] = anim.scrollV * elapsedSec;
    }
    if ((anim.flags & kR3mLayerRotate) != 0u)
    {
        out.uvOffsetRot[2] = anim.rotateSpeed * elapsedSec;
    }
    if ((anim.flags & kR3mLayerScale) != 0u && std::abs(anim.scaleSpeed) > 1e-5f)
    {
        const float phase = elapsedSec * anim.scaleSpeed * 1.0471975f;
        out.uvOffsetRot[3] = anim.scaleStart + (anim.scaleEnd - anim.scaleStart) * (0.5f * std::sin(phase) + 0.5f);
    }

    if ((anim.flags & kR3mLayerAniTexture) != 0u && anim.aniTexFrames >= 1.0f)
    {
        const int frameCount = (std::max)(1, static_cast<int>(anim.aniTexFrames));
        const int divU = (frameCount <= 4) ? 2 : ((frameCount <= 16) ? 4 : ((frameCount <= 64) ? 8 : 16));
        const int divV = (frameCount <= 2) ? 1 : ((frameCount <= 8) ? 2 : ((frameCount <= 32) ? 4 : 8));
        const float t = (std::max)(0.0f, anim.aniTexSpeed * elapsedSec);
        const int frame = static_cast<int>(t) % frameCount;
        out.lavaAndSheet[2] = 1.0f / static_cast<float>(divU);
        out.lavaAndSheet[3] = 1.0f / static_cast<float>(divV);
        out.sheetOffsetTint[0] = static_cast<float>(frame % divU) / static_cast<float>(divU);
        out.sheetOffsetTint[1] = static_cast<float>(frame / divU) / static_cast<float>(divV);
    }

    if ((anim.flags & kR3mLayerAlphaFlicker) != 0u)
    {
        const float lo = anim.alphaFlickerMin;
        const float hi = anim.alphaFlickerMax;
        float alpha = hi;
        if (anim.alphaFlicker < 0.0f)
        {
            const float span = (std::max)(0.01f, hi - lo);
            const float ramp = std::fmod((std::max)(0.0f, elapsedSec * -anim.alphaFlicker * 0.78f), 1.0f);
            alpha = lo + ramp * span;
        }
        else
        {
            const float mid = 0.5f * (lo + hi);
            const float amp = 0.5f * (hi - lo);
            alpha = mid + amp * std::sin(elapsedSec * anim.alphaFlicker);
        }
        out.sheetOffsetTint[2] = std::clamp(alpha, 0.04f, 1.0f);
    }
    out.sheetOffsetTint[3] = static_cast<float>(animFlags);
    const std::uint32_t alphaMode = anim.alphaType & 0x0Fu;
    float alphaCutoff = 0.002f;
    if (alphaMode == 1u)
    {
        alphaCutoff = kAlphaTestRefNative;
    }
    else if (alphaMode == 0u && !anim.isOverlayLayer)
    {
        alphaCutoff = 0.0f;
    }
    out.layerColorDetail[0] = static_cast<float>((anim.argb >> 16u) & 0xFFu) / 255.0f;
    out.layerColorDetail[1] = static_cast<float>((anim.argb >> 8u) & 0xFFu) / 255.0f;
    out.layerColorDetail[2] = static_cast<float>(anim.argb & 0xFFu) / 255.0f;
    out.layerColorDetail[3] = alphaCutoff;
    out.extraParams[0] = (detailScale > 1e-4f) ? detailScale : 1.0f;
    out.extraParams[1] = static_cast<float>((anim.argb >> 24u) & 0xFFu) / 255.0f;
    return out;
}

sr::BlendStateDesc MakeBlendStateForAlphaType(bool transparent, std::uint32_t alphaType) noexcept
{
    sr::BlendStateDesc blend{};
    const std::uint32_t mode = alphaType & 0x0Fu;
    blend.blendEnable = transparent || (mode != 0u);
    if (!blend.blendEnable)
    {
        return blend;
    }
    switch (mode)
    {
    case 1u:
        blend.srcBlend = sr::BlendFactor::SrcAlpha;
        blend.destBlend = sr::BlendFactor::InvSrcAlpha;
        break;
    case 2u:
    case 14u: // _BLEND_DEFAULT / _BLEND_SHADOW
        blend.srcBlend = sr::BlendFactor::SrcAlpha;
        blend.destBlend = sr::BlendFactor::InvSrcColor;
        break;
    case 3u: // _BLEND_BRIGHT
        blend.srcBlend = sr::BlendFactor::SrcAlpha;
        blend.destBlend = sr::BlendFactor::One;
        break;
    case 4u:
        blend.srcBlend = sr::BlendFactor::Zero;
        blend.destBlend = sr::BlendFactor::InvSrcColor;
        break;
    case 5u: // _BLEND_INV_DEFAULT
        blend.srcBlend = sr::BlendFactor::SrcColor;
        blend.destBlend = sr::BlendFactor::InvSrcAlpha;
        break;
    case 6u:
        blend.srcBlend = sr::BlendFactor::InvDestColor;
        blend.destBlend = sr::BlendFactor::One;
        break;
    case 7u:
        blend.srcBlend = sr::BlendFactor::Zero;
        blend.destBlend = sr::BlendFactor::SrcColor;
        break;
    case 8u: // _BLEND_BACK_BRIGHT
        blend.srcBlend = sr::BlendFactor::One;
        blend.destBlend = sr::BlendFactor::InvSrcColor;
        break;
    default:
        blend.srcBlend = sr::BlendFactor::SrcAlpha;
        blend.destBlend = sr::BlendFactor::InvSrcAlpha;
        break;
    }
    return blend;
}

core::Mat4 IdentityMat() noexcept
{
    return core::Mat4{{1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f}};
}

core::Mat4 MatFromArray(const std::array<float, 16>& values) noexcept
{
    core::Mat4 out{};
    std::memcpy(out.m, values.data(), sizeof(out.m));
    return out;
}

core::Vec3 TransformPoint(const core::Vec3& p, const core::Mat4& m) noexcept
{
    return {
        p.x * m.m[0] + p.y * m.m[4] + p.z * m.m[8] + m.m[12],
        p.x * m.m[1] + p.y * m.m[5] + p.z * m.m[9] + m.m[13],
        p.x * m.m[2] + p.y * m.m[6] + p.z * m.m[10] + m.m[14],
    };
}

core::Vec3 TransformVector(const core::Vec3& v, const core::Mat4& m) noexcept
{
    return {
        v.x * m.m[0] + v.y * m.m[4] + v.z * m.m[8],
        v.x * m.m[1] + v.y * m.m[5] + v.z * m.m[9],
        v.x * m.m[2] + v.y * m.m[6] + v.z * m.m[10],
    };
}

core::Vec3 NormalizeSafe(const core::Vec3& v, const core::Vec3& fallback) noexcept
{
    const float len = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    if (len <= 1e-6f)
    {
        return fallback;
    }
    const float inv = 1.0f / len;
    return {v.x * inv, v.y * inv, v.z * inv};
}

// Gauss-Jordan 4x4 matrix inverse for row-major bone bind transforms.
bool InvertMatrix(const core::Mat4& src, core::Mat4& dst) noexcept
{
    float aug[4][8]{};
    for (int r = 0; r < 4; ++r)
    {
        for (int c = 0; c < 4; ++c)
        {
            aug[r][c] = src.m[r * 4 + c];
            aug[r][c + 4] = (r == c) ? 1.0f : 0.0f;
        }
    }
    for (int col = 0; col < 4; ++col)
    {
        int pivot = col;
        float best = std::abs(aug[col][col]);
        for (int row = col + 1; row < 4; ++row)
        {
            const float mag = std::abs(aug[row][col]);
            if (mag > best)
            {
                best = mag;
                pivot = row;
            }
        }
        if (best < 1e-8f)
        {
            dst = IdentityMat();
            return false;
        }
        if (pivot != col)
        {
            for (int c = 0; c < 8; ++c)
            {
                std::swap(aug[col][c], aug[pivot][c]);
            }
        }
        const float invDiag = 1.0f / aug[col][col];
        for (int c = 0; c < 8; ++c)
        {
            aug[col][c] *= invDiag;
        }
        for (int row = 0; row < 4; ++row)
        {
            if (row == col)
            {
                continue;
            }
            const float factor = aug[row][col];
            if (factor != 0.0f)
            {
                for (int c = 0; c < 8; ++c)
                {
                    aug[row][c] -= factor * aug[col][c];
                }
            }
        }
    }
    for (int r = 0; r < 4; ++r)
    {
        for (int c = 0; c < 4; ++c)
        {
            dst.m[r * 4 + c] = aug[r][c + 4];
        }
    }
    return true;
}

core::Mat4 MatrixFromQuaternion(const std::array<float, 4>& q) noexcept
{
    const float x = q[0];
    const float y = q[1];
    const float z = q[2];
    const float w = q[3];
    const float xx = x * x;
    const float yy = y * y;
    const float zz = z * z;
    const float xy = x * y;
    const float xz = x * z;
    const float yz = y * z;
    const float wx = w * x;
    const float wy = w * y;
    const float wz = w * z;

    core::Mat4 m = IdentityMat();
    m.m[0] = 1.0f - 2.0f * (yy + zz);
    m.m[1] = 2.0f * (xy + wz);
    m.m[2] = 2.0f * (xz - wy);
    m.m[4] = 2.0f * (xy - wz);
    m.m[5] = 1.0f - 2.0f * (xx + zz);
    m.m[6] = 2.0f * (yz + wx);
    m.m[8] = 2.0f * (xz + wy);
    m.m[9] = 2.0f * (yz - wx);
    m.m[10] = 1.0f - 2.0f * (xx + yy);
    return m;
}

core::Mat4 BuildBspObjectWorldMatrix(const std::vector<assets::BspAniObject>& objects, std::size_t index,
                                     std::vector<core::Mat4>& cache, std::vector<bool>& done)
{
    if (index >= objects.size())
    {
        return IdentityMat();
    }
    if (done[index])
    {
        return cache[index];
    }
    const assets::BspAniObject& obj = objects[index];
    core::Mat4 local = IdentityMat();
    // Row-vector TRS at rest pose: Scale -> Rot -> Pos
    core::Mat4 rot = MatrixFromQuaternionNegW(obj.quat[0], obj.quat[1], obj.quat[2], obj.quat[3]);
    for (int r = 0; r < 3; ++r)
    {
        rot.m[r * 4 + 0] *= obj.scale[0];
        rot.m[r * 4 + 1] *= obj.scale[1];
        rot.m[r * 4 + 2] *= obj.scale[2];
    }
    local = rot;
    local.m[12] = obj.pos[0];
    local.m[13] = obj.pos[1];
    local.m[14] = obj.pos[2];

    core::Mat4 combined = local;
    if (obj.parent > 0 && obj.parent <= objects.size() && static_cast<std::size_t>(obj.parent - 1) != index)
    {
        const core::Mat4 parentRaw = BuildBspObjectWorldMatrix(objects, obj.parent - 1, cache, done);
        combined = core::Multiply(local, parentRaw);
    }
    cache[index] = combined;
    done[index] = true;
    return combined;
}

core::Mat4 MatrixFromQuaternionNegW(float x, float y, float z, float w) noexcept
{
    // Matches R3Engine r3math.cpp:58-80 (row-vector quaternion rotation matrix)
    return MatrixFromQuaternion({x, y, z, -w});
}

std::array<float, 4> SlerpQuatR3(const std::array<float, 4>& a, const std::array<float, 4>& b, float alpha) noexcept
{
    float bx = b[0];
    float by = b[1];
    float bz = b[2];
    float bw = b[3];
    float cosTheta = a[0] * bx + a[1] * by + a[2] * bz + a[3] * bw;
    if (cosTheta < 0.0f)
    {
        bx = -bx;
        by = -by;
        bz = -bz;
        bw = -bw;
        cosTheta = -cosTheta;
    }
    float s0 = 1.0f - alpha;
    float s1 = alpha;
    if (cosTheta < 0.95f)
    {
        const float theta = std::acos(std::clamp(cosTheta, -1.0f, 1.0f));
        const float sinTheta = std::sin(theta);
        if (sinTheta > 1e-5f)
        {
            s0 = std::sin(theta * (1.0f - alpha)) / sinTheta;
            s1 = std::sin(theta * alpha) / sinTheta;
        }
    }
    float ox = s0 * a[0] + s1 * bx;
    float oy = s0 * a[1] + s1 * by;
    float oz = s0 * a[2] + s1 * bz;
    float ow = s0 * a[3] + s1 * bw;
    const float len = std::sqrt(ox * ox + oy * oy + oz * oz + ow * ow);
    if (len > 1e-6f)
    {
        const float inv = 1.0f / len;
        return {ox * inv, oy * inv, oz * inv, ow * inv};
    }
    return {0.0f, 0.0f, 0.0f, 1.0f};
}

template <typename KeyT>
std::pair<std::size_t, float> FindKeyPair(const std::vector<KeyT>& keys, float frame) noexcept
{
    if (keys.size() <= 1u)
    {
        return {0u, 0.0f};
    }
    if (frame <= keys.front().frame)
    {
        return {0u, 0.0f};
    }
    if (frame >= keys.back().frame)
    {
        return {keys.size() - 1u, 0.0f};
    }
    for (std::size_t i = 0; i + 1u < keys.size(); ++i)
    {
        if (keys[i].frame <= frame && keys[i + 1u].frame > frame)
        {
            const float span = keys[i + 1u].frame - keys[i].frame;
            const float alpha = (span > 1e-5f) ? ((frame - keys[i].frame) / span) : 0.0f;
            return {i, alpha};
        }
    }
    return {keys.size() - 1u, 0.0f};
}

core::Mat4 EvaluateSingleAniNode(const AnimatedTrackNode& node, float nowFrame) noexcept
{
    core::Mat4 rot = IdentityMat();
    if (node.rotKeys.empty())
    {
        rot = MatrixFromQuaternionNegW(node.quat[0], node.quat[1], node.quat[2], node.quat[3]);
    }
    else
    {
        const auto [idx, alpha] = FindKeyPair(node.rotKeys, nowFrame);
        const std::size_t next = (std::min)(idx + 1u, node.rotKeys.size() - 1u);
        const auto q = SlerpQuatR3(node.rotKeys[idx].quat, node.rotKeys[next].quat, alpha);
        rot = MatrixFromQuaternionNegW(q[0], q[1], q[2], q[3]);
    }

    core::Mat4 scaleMat = IdentityMat();
    if (node.scaleKeys.empty())
    {
        scaleMat.m[0] = node.scale[0];
        scaleMat.m[5] = node.scale[1];
        scaleMat.m[10] = node.scale[2];
    }
    else
    {
        const auto [idx, alpha] = FindKeyPair(node.scaleKeys, nowFrame);
        const std::size_t next = (std::min)(idx + 1u, node.scaleKeys.size() - 1u);
        const auto& a = node.scaleKeys[idx];
        const auto& b = node.scaleKeys[next];
        scaleMat.m[0] = a.scale[0] + (b.scale[0] - a.scale[0]) * alpha;
        scaleMat.m[5] = a.scale[1] + (b.scale[1] - a.scale[1]) * alpha;
        scaleMat.m[10] = a.scale[2] + (b.scale[2] - a.scale[2]) * alpha;
    }

    core::Mat4 mat = core::Multiply(scaleMat, rot);
    if (node.posKeys.empty())
    {
        mat.m[12] = node.pos[0];
        mat.m[13] = node.pos[1];
        mat.m[14] = node.pos[2];
    }
    else
    {
        const auto [idx, alpha] = FindKeyPair(node.posKeys, nowFrame);
        const std::size_t next = (std::min)(idx + 1u, node.posKeys.size() - 1u);
        const auto& a = node.posKeys[idx];
        const auto& b = node.posKeys[next];
        mat.m[12] = a.pos[0] + (b.pos[0] - a.pos[0]) * alpha;
        mat.m[13] = a.pos[1] + (b.pos[1] - a.pos[1]) * alpha;
        mat.m[14] = a.pos[2] + (b.pos[2] - a.pos[2]) * alpha;
    }
    return mat;
}

core::Mat4 EvaluateR3eHierarchySub(const std::vector<AnimatedTrackNode>& nodes, std::uint16_t id,
                                   float nowFrame, int depth) noexcept
{
    if (id == 0u || static_cast<std::size_t>(id) > nodes.size() || depth > 32)
    {
        return IdentityMat();
    }
    const AnimatedTrackNode& node = nodes[static_cast<std::size_t>(id) - 1u];
    const float localFrame = (node.frames > 0) ? std::fmod((std::max)(0.0f, nowFrame), static_cast<float>(node.frames)) : 0.0f;
    const core::Mat4 local = EvaluateSingleAniNode(node, localFrame);
    if (node.parent == 0u || node.parent == id)
    {
        return local;
    }
    const core::Mat4 parent = EvaluateR3eHierarchySub(nodes, node.parent, nowFrame, depth + 1);
    return core::Multiply(local, parent);
}

core::Mat4 SwapMaxColumns1And2(core::Mat4 m) noexcept
{
    // R3Engine r3math.cpp:169-178 GetMatrixFrom3DSMAXMatrix swaps column 1 and column 2
    for (int r = 0; r < 4; ++r)
    {
        std::swap(m.m[r * 4 + 1], m.m[r * 4 + 2]);
    }
    return m;
}

core::Mat4 EvaluateR3eObjectMatrix(const std::vector<AnimatedTrackNode>& nodes, std::uint16_t id, float frame30) noexcept
{
    return SwapMaxColumns1And2(EvaluateR3eHierarchySub(nodes, id, frame30, 0));
}

AnimatedTrackSet ParseR3eTrackNodes(const assets::R3eFile& r3e)
{
    AnimatedTrackSet out;
    out.nodes.resize(r3e.objects.size());
    const std::span<const std::uint8_t> trk = r3e.track;
    for (std::size_t i = 0; i < r3e.objects.size(); ++i)
    {
        const assets::BspAniObject& src = r3e.objects[i];
        AnimatedTrackNode& dst = out.nodes[i];
        dst.parent = src.parent;
        dst.frames = src.frames;
        dst.scale = src.scale;
        dst.scaleQuat = src.scaleQuat;
        dst.pos = src.pos;
        dst.quat = src.quat;
        if (src.posCount > 0)
        {
            const std::size_t bytes = static_cast<std::size_t>(src.posCount) * sizeof(assets::BspPosKey);
            if (src.posOffset <= trk.size() && bytes <= trk.size() - src.posOffset)
            {
                dst.posKeys.resize(static_cast<std::size_t>(src.posCount));
                std::memcpy(dst.posKeys.data(), trk.data() + src.posOffset, bytes);
            }
        }
        if (src.rotCount > 0)
        {
            const std::size_t bytes = static_cast<std::size_t>(src.rotCount) * sizeof(assets::BspRotKey);
            if (src.rotOffset <= trk.size() && bytes <= trk.size() - src.rotOffset)
            {
                dst.rotKeys.resize(static_cast<std::size_t>(src.rotCount));
                std::memcpy(dst.rotKeys.data(), trk.data() + src.rotOffset, bytes);
            }
        }
        if (src.scaleCount > 0)
        {
            const std::size_t bytes = static_cast<std::size_t>(src.scaleCount) * sizeof(assets::BspScaleKey);
            if (src.scaleOffset <= trk.size() && bytes <= trk.size() - src.scaleOffset)
            {
                dst.scaleKeys.resize(static_cast<std::size_t>(src.scaleCount));
                std::memcpy(dst.scaleKeys.data(), trk.data() + src.scaleOffset, bytes);
            }
        }
        dst.hasAnim = !dst.posKeys.empty() || !dst.rotKeys.empty() || !dst.scaleKeys.empty();
    }
    for (std::size_t i = 0; i < out.nodes.size(); ++i)
    {
        bool anim = out.nodes[i].hasAnim;
        std::uint16_t p = out.nodes[i].parent;
        for (int hop = 0; hop < 32 && p > 0u && static_cast<std::size_t>(p) <= out.nodes.size(); ++hop)
        {
            const auto& pn = out.nodes[static_cast<std::size_t>(p) - 1u];
            if (pn.hasAnim)
            {
                anim = true;
                break;
            }
            if (pn.parent == p)
            {
                break;
            }
            p = pn.parent;
        }
        out.nodes[i].chainAnimated = anim;
    }
    return out;
}
} // namespace synaptix::render::scene_detail
