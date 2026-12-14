#pragma once

#include <cstdint>
#include <cstring>

namespace Synaptix::Renderer {

enum class PixelFormat : uint32_t {
    Unknown = 0,
    B8G8R8A8_UNORM,
    B8G8R8X8_UNORM,
    R8G8B8A8_UNORM,
    R8G8B8X8_UNORM,
    B5G6R5_UNORM,
    B5G5R5X1_UNORM,
    B5G5R5A1_UNORM,
    B4G4R4A4_UNORM,
    A8_UNORM,
    L8_UNORM,
    A8L8_UNORM,
    BC1_UNORM,
    BC2_UNORM,
    BC3_UNORM,
    D16_UNORM,
    D24_UNORM_S8_UINT,
    D24_UNORM_X8_UINT,
    D32_FLOAT,
};

enum class TextureUsage : uint32_t {
    Default = 0,
    Dynamic = 1 << 0,
    RenderTarget = 1 << 1,
    DepthStencil = 1 << 2,
    Staging = 1 << 3,
    AutoGenMipMap = 1 << 4,
};

inline TextureUsage operator|(TextureUsage a, TextureUsage b) {
    return static_cast<TextureUsage>(static_cast<uint32_t>(a) | static_cast<uint32_t>(b));
}

inline bool HasUsage(TextureUsage flags, TextureUsage test) {
    return (static_cast<uint32_t>(flags) & static_cast<uint32_t>(test)) != 0;
}

enum class BufferBind : uint8_t {
    Vertex = 0,
    Index = 1,
};

enum class BufferUsage : uint8_t {
    Default = 0,
    Dynamic = 1,
    Immutable = 2,
};

enum class BufferLockMode : uint8_t {
    WriteDiscard = 0,
    WriteNoOverwrite = 1,
    ReadWrite = 2,
    ReadOnly = 3,
};

enum class PrimitiveType : uint8_t {
    PointList = 1,
    LineList = 2,
    LineStrip = 3,
    TriangleList = 4,
    TriangleStrip = 5,
    TriangleFan = 6,
};

enum class FillMode : uint8_t {
    Point = 1,
    Wireframe = 2,
    Solid = 3,
};

enum class CullMode : uint8_t {
    None = 1,
    CW = 2,
    CCW = 3,
};

enum class CompareFunc : uint8_t {
    Never = 1,
    Less = 2,
    Equal = 3,
    LessEqual = 4,
    Greater = 5,
    NotEqual = 6,
    GreaterEqual = 7,
    Always = 8,
};

enum class BlendFactor : uint8_t {
    Zero = 1,
    One = 2,
    SrcColor = 3,
    InvSrcColor = 4,
    SrcAlpha = 5,
    InvSrcAlpha = 6,
    DestAlpha = 7,
    InvDestAlpha = 8,
    DestColor = 9,
    InvDestColor = 10,
    SrcAlphaSat = 11,
    BlendFactor = 14,
    InvBlendFactor = 15,
};

enum class BlendOp : uint8_t {
    Add = 1,
    Subtract = 2,
    RevSubtract = 3,
    Min = 4,
    Max = 5,
};

enum class StencilOp : uint8_t {
    Keep = 1,
    Zero = 2,
    Replace = 3,
    IncrSat = 4,
    DecrSat = 5,
    Invert = 6,
    Incr = 7,
    Decr = 8,
};

enum class TextureAddress : uint8_t {
    Wrap = 1,
    Mirror = 2,
    Clamp = 3,
    Border = 4,
    MirrorOnce = 5,
};

enum class TextureFilter : uint8_t {
    None = 0,
    Point = 1,
    Linear = 2,
    Anisotropic = 3,
};

enum class TextureOp : uint8_t {
    Disable = 1,
    SelectArg1 = 2,
    SelectArg2 = 3,
    Modulate = 4,
    Modulate2X = 5,
    Modulate4X = 6,
    Add = 7,
    AddSigned = 8,
    AddSigned2X = 9,
    Subtract = 10,
    AddSmooth = 11,
    BlendDiffuseAlpha = 12,
    BlendTextureAlpha = 13,
    BlendFactorAlpha = 14,
    BlendCurrentAlpha = 16,
    DotProduct3 = 24,
    MultiplyAdd = 25,
    Lerp = 26,
};

enum class MaterialSource : uint8_t {
    Material = 0,
    Color1 = 1,
    Color2 = 2,
};

enum class LightType : uint8_t {
    Point = 1,
    Spot = 2,
    Directional = 3,
};

enum class FogMode : uint8_t {
    None = 0,
    Exp = 1,
    Exp2 = 2,
    Linear = 3,
};

struct Rect {
    int32_t left = 0;
    int32_t top = 0;
    int32_t right = 0;
    int32_t bottom = 0;

    bool operator==(const Rect& rhs) const {
        return left == rhs.left && top == rhs.top && right == rhs.right && bottom == rhs.bottom;
    }
};

struct ViewportDesc {
    uint32_t x = 0;
    uint32_t y = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    float minZ = 0.0f;
    float maxZ = 1.0f;
};

struct Float3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct Float4 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 0.0f;
};

struct Float4x4 {
    float m[4][4] = {
        {1.0f, 0.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f, 0.0f},
        {0.0f, 0.0f, 1.0f, 0.0f},
        {0.0f, 0.0f, 0.0f, 1.0f},
    };
};

inline Float4 UnpackArgbColor(uint32_t argb) {
    const float a = static_cast<float>((argb >> 24) & 0xFFu) / 255.0f;
    const float r = static_cast<float>((argb >> 16) & 0xFFu) / 255.0f;
    const float g = static_cast<float>((argb >> 8) & 0xFFu) / 255.0f;
    const float b = static_cast<float>(argb & 0xFFu) / 255.0f;
    return {r, g, b, a};
}

enum class VertexUsage : uint8_t {
    Position = 0,
    BlendWeight = 1,
    BlendIndices = 2,
    Normal = 3,
    PointSize = 4,
    TexCoord = 5,
    Tangent = 6,
    Binormal = 7,
    PositionT = 9,
    Color = 10,
};

enum class VertexElementType : uint8_t {
    Float1 = 0,
    Float2 = 1,
    Float3 = 2,
    Float4 = 3,
    ColorBgra8 = 4,
    UByte4 = 5,
    Short2 = 6,
    Short4 = 7,
    UByte4N = 8,
    Short2N = 9,
    Short4N = 10,
    UShort2N = 11,
    UShort4N = 12,
    Float16_2 = 15,
    Float16_4 = 16,
};

struct VertexElement {
    uint16_t stream = 0;
    uint16_t offset = 0;
    VertexElementType type = VertexElementType::Float3;
    VertexUsage usage = VertexUsage::Position;
    uint8_t usageIndex = 0;

    bool operator==(const VertexElement& rhs) const {
        return stream == rhs.stream && offset == rhs.offset && type == rhs.type &&
               usage == rhs.usage && usageIndex == rhs.usageIndex;
    }
};

static constexpr uint32_t kMaxVertexElements = 16;

struct VertexLayoutDesc {
    VertexElement elements[kMaxVertexElements]{};
    uint32_t count = 0;

    bool operator==(const VertexLayoutDesc& rhs) const {
        if (count != rhs.count) return false;
        for (uint32_t i = 0; i < count; ++i) {
            if (!(elements[i] == rhs.elements[i])) return false;
        }
        return true;
    }
};

static constexpr uint32_t kMaxTextureStages = 4;
static constexpr uint32_t kMaxSamplerSlots = 8;
static constexpr uint32_t kMaxLights = 8;

struct MaterialDesc {
    Float4 diffuse = {1.0f, 1.0f, 1.0f, 1.0f};
    Float4 ambient = {0.0f, 0.0f, 0.0f, 0.0f};
    Float4 specular = {0.0f, 0.0f, 0.0f, 0.0f};
    Float4 emissive = {0.0f, 0.0f, 0.0f, 0.0f};
    float power = 0.0f;
};

struct LightDesc {
    LightType type = LightType::Directional;
    Float4 diffuse = {1.0f, 1.0f, 1.0f, 1.0f};
    Float4 specular = {0.0f, 0.0f, 0.0f, 0.0f};
    Float4 ambient = {0.0f, 0.0f, 0.0f, 0.0f};
    Float3 position = {0.0f, 0.0f, 0.0f};
    Float3 direction = {0.0f, 0.0f, 1.0f};
    float range = 0.0f;
    float falloff = 1.0f;
    float attenuation0 = 1.0f;
    float attenuation1 = 0.0f;
    float attenuation2 = 0.0f;
    float theta = 0.0f;
    float phi = 0.0f;
};

struct TextureStageStateDesc {
    TextureOp colorOp = TextureOp::Disable;
    uint32_t colorArg1 = 2; // TA_TEXTURE
    uint32_t colorArg2 = 1; // TA_CURRENT
    uint32_t colorArg0 = 1;
    TextureOp alphaOp = TextureOp::Disable;
    uint32_t alphaArg1 = 2; // TA_TEXTURE
    uint32_t alphaArg2 = 1; // TA_CURRENT
    uint32_t alphaArg0 = 1;
    uint32_t texCoordIndex = 0;
    uint32_t texTransformFlags = 0;
    uint32_t resultArg = 1; // TA_CURRENT (or 5 = TA_TEMP)
};

struct FixedFunctionState {
    Float4x4 world{};
    Float4x4 view{};
    Float4x4 projection{};
    Float4x4 textureTransform[kMaxTextureStages]{};
    TextureStageStateDesc stages[kMaxTextureStages]{};
    uint32_t boundTextureMask = 0;
    uint32_t textureFactor = 0xFFFFFFFFu;

    bool lightingEnabled = true;
    bool colorVertexEnabled = true;
    bool specularEnabled = false;
    bool normalizeNormals = false;
    uint32_t ambientColor = 0;
    MaterialSource diffuseSource = MaterialSource::Color1;
    MaterialSource specularSource = MaterialSource::Color2;
    MaterialSource ambientSource = MaterialSource::Material;
    MaterialSource emissiveSource = MaterialSource::Material;
    MaterialDesc material{};
    LightDesc lights[kMaxLights]{};
    bool lightEnabled[kMaxLights]{};

    bool alphaTestEnabled = false;
    CompareFunc alphaFunc = CompareFunc::Always;
    uint8_t alphaRef = 0;

    bool fogEnabled = false;
    uint32_t fogColor = 0;
    FogMode fogVertexMode = FogMode::None;
    FogMode fogTableMode = FogMode::None;
    float fogStart = 0.0f;
    float fogEnd = 1.0f;
    float fogDensity = 1.0f;
    bool rangeFogEnabled = false;

    uint32_t shademode = 2; // GOURAUD
    bool clippingEnabled = true;
};

struct RasterStateDesc {
    FillMode fillMode = FillMode::Solid;
    CullMode cullMode = CullMode::CCW;
    bool scissorEnable = false;
    bool multisampleEnable = false;
    bool antialiasedLineEnable = false;
    int32_t depthBias = 0;
    float slopeScaledDepthBias = 0.0f;

    bool operator==(const RasterStateDesc& rhs) const {
        return fillMode == rhs.fillMode && cullMode == rhs.cullMode &&
               scissorEnable == rhs.scissorEnable && multisampleEnable == rhs.multisampleEnable &&
               antialiasedLineEnable == rhs.antialiasedLineEnable &&
               depthBias == rhs.depthBias && slopeScaledDepthBias == rhs.slopeScaledDepthBias;
    }
};

struct DepthStencilStateDesc {
    bool depthEnable = true;
    bool depthWriteEnable = true;
    CompareFunc depthFunc = CompareFunc::LessEqual;

    bool stencilEnable = false;
    uint8_t stencilReadMask = 0xFFu;
    uint8_t stencilWriteMask = 0xFFu;
    uint8_t stencilRef = 0;
    StencilOp stencilFail = StencilOp::Keep;
    StencilOp stencilZFail = StencilOp::Keep;
    StencilOp stencilPass = StencilOp::Keep;
    CompareFunc stencilFunc = CompareFunc::Always;

    bool twoSidedStencil = false;
    StencilOp ccwStencilFail = StencilOp::Keep;
    StencilOp ccwStencilZFail = StencilOp::Keep;
    StencilOp ccwStencilPass = StencilOp::Keep;
    CompareFunc ccwStencilFunc = CompareFunc::Always;

    bool operator==(const DepthStencilStateDesc& rhs) const {
        return depthEnable == rhs.depthEnable && depthWriteEnable == rhs.depthWriteEnable &&
               depthFunc == rhs.depthFunc && stencilEnable == rhs.stencilEnable &&
               stencilReadMask == rhs.stencilReadMask && stencilWriteMask == rhs.stencilWriteMask &&
               stencilFail == rhs.stencilFail && stencilZFail == rhs.stencilZFail &&
               stencilPass == rhs.stencilPass && stencilFunc == rhs.stencilFunc &&
               twoSidedStencil == rhs.twoSidedStencil && ccwStencilFail == rhs.ccwStencilFail &&
               ccwStencilZFail == rhs.ccwStencilZFail && ccwStencilPass == rhs.ccwStencilPass &&
               ccwStencilFunc == rhs.ccwStencilFunc;
    }
};

struct BlendStateDesc {
    bool blendEnable = false;
    BlendFactor srcBlend = BlendFactor::One;
    BlendFactor destBlend = BlendFactor::Zero;
    BlendOp blendOp = BlendOp::Add;
    bool separateAlphaBlend = false;
    BlendFactor srcBlendAlpha = BlendFactor::One;
    BlendFactor destBlendAlpha = BlendFactor::Zero;
    BlendOp blendOpAlpha = BlendOp::Add;
    uint8_t colorWriteMask = 0x0Fu;
    uint32_t blendFactorArgb = 0xFFFFFFFFu;

    bool operator==(const BlendStateDesc& rhs) const {
        return blendEnable == rhs.blendEnable && srcBlend == rhs.srcBlend &&
               destBlend == rhs.destBlend && blendOp == rhs.blendOp &&
               separateAlphaBlend == rhs.separateAlphaBlend &&
               srcBlendAlpha == rhs.srcBlendAlpha && destBlendAlpha == rhs.destBlendAlpha &&
               blendOpAlpha == rhs.blendOpAlpha && colorWriteMask == rhs.colorWriteMask;
    }
};

struct SamplerStateDesc {
    TextureAddress addressU = TextureAddress::Wrap;
    TextureAddress addressV = TextureAddress::Wrap;
    TextureAddress addressW = TextureAddress::Wrap;
    TextureFilter magFilter = TextureFilter::Point;
    TextureFilter minFilter = TextureFilter::Point;
    TextureFilter mipFilter = TextureFilter::None;
    float mipLodBias = 0.0f;
    uint32_t maxMipLevel = 0;
    uint32_t maxAnisotropy = 1;
    uint32_t borderColorArgb = 0;

    bool operator==(const SamplerStateDesc& rhs) const {
        return addressU == rhs.addressU && addressV == rhs.addressV && addressW == rhs.addressW &&
               magFilter == rhs.magFilter && minFilter == rhs.minFilter && mipFilter == rhs.mipFilter &&
               mipLodBias == rhs.mipLodBias && maxMipLevel == rhs.maxMipLevel &&
               maxAnisotropy == rhs.maxAnisotropy && borderColorArgb == rhs.borderColorArgb;
    }
};

struct TextureDesc {
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t mipLevels = 1;
    PixelFormat format = PixelFormat::B8G8R8A8_UNORM;
    TextureUsage usage = TextureUsage::Default;
    bool keepCpuShadow = false;
};

struct RendererInitParams {
    void* hwnd = nullptr;
    uint32_t width = 0;
    uint32_t height = 0;
    bool windowed = true;
    PixelFormat backBufferFormat = PixelFormat::B8G8R8X8_UNORM;
    bool autoDepthStencil = true;
    PixelFormat depthStencilFormat = PixelFormat::D24_UNORM_S8_UINT;
    bool enableDebugLayer = false;
    bool singleThreadedDevice = true;
    bool enableCommandRing = false;
};

struct RendererDiagnostics {
    uint32_t featureLevel = 0;
    bool usingFlipSwapEffect = false;
    bool allowTearing = false;
    bool debugLayerActive = false;
    uint32_t infoQueueErrors = 0;
    uint32_t infoQueueWarnings = 0;
    long lastHresult = 0;
    wchar_t adapterDescription[128]{};
};

enum class QueryType : uint8_t {
    Event = 0,
    Occlusion = 1,
    Timestamp = 2,
    TimestampDisjoint = 3,
};

struct TimestampDisjointData {
    uint64_t frequency = 0;
    uint32_t disjoint = 1;
};

enum DrawSyncMask : uint32_t {
    kSyncRaster   = 1u << 0,
    kSyncDepth    = 1u << 1,
    kSyncBlend    = 1u << 2,
    kSyncTextures = 1u << 3,
    kSyncSamplers = 1u << 4,
    kSyncViewport = 1u << 5,
    kSyncScissor  = 1u << 6,
    kSyncAll      = 0x7Fu,
};

struct RendererPerfCounters {
    uint64_t drawCalls = 0;
    uint64_t stretchRectExecuted = 0;
    uint64_t stretchRectCoalesced = 0;
    uint64_t srvSnapshotExecuted = 0;
    uint64_t srvSnapshotCoalesced = 0;
    uint64_t shaderCompiles = 0;

    // Draw mix & batching
    uint64_t drawDIP = 0;
    uint64_t drawDP = 0;
    uint64_t drawDPUP = 0;
    uint64_t drawDIPUP = 0;
    uint64_t drawFan = 0;
    uint64_t drawFF = 0;
    uint64_t drawProgVs = 0;
    uint64_t drawProgPs = 0;
    uint64_t dpupBatchedDraws = 0;
    uint64_t dpupBatchFlushes = 0;

    // Constant buffer uploads
    uint64_t ffWorldCbMaps = 0;
    uint64_t ffPassCbMaps = 0;
    uint64_t ffPsCbMaps = 0;
    uint64_t progVsCbMaps = 0;
    uint64_t progPsCbMaps = 0;
    uint64_t progVsCbBytes = 0;
    uint64_t progPsCbBytes = 0;
    uint64_t progVsRingDiscards = 0;
    uint64_t progVsRingMidFrameWraps = 0;
    uint64_t instancedCrowdDraws = 0;
    uint64_t instancedCrowdInstances = 0;
    uint64_t crowdFlushes = 0;
    uint64_t crowdFlushCycles = 0;
    uint64_t crowdMapCycles = 0;
    uint64_t crowdDrawCycles = 0;
    uint64_t crowdStageBytes = 0;
    uint64_t crowdBaseBytes = 0;
    uint64_t crowdBoneBytes = 0;
    uint64_t crowdBaseUploads = 0;
    uint64_t crowdBoneUploads = 0;
    uint64_t crowdInstBaseCbMaps = 0;
    uint32_t crowdLastBaseVecCount = 0;
    uint64_t presentSwapCycles = 0;
    uint64_t stateBlockApplies = 0;

    // Buffers & scratch
    uint64_t dynamicVbDirectMaps = 0;
    uint64_t shadowBufferLocks = 0;
    uint64_t shadowBufferUnlockBytes = 0;
    uint64_t scratchVbMaps = 0;
    uint64_t scratchVbDiscards = 0;
    uint64_t scratchIbMaps = 0;
    uint64_t scratchIbDiscards = 0;

    // StateCache & context bindings
    uint64_t rasterStateChanges = 0;
    uint64_t depthStateChanges = 0;
    uint64_t blendStateChanges = 0;
    uint64_t samplerStateChanges = 0;
    uint64_t srvBindChanges = 0;
    uint64_t shaderBindChanges = 0;
    uint64_t vbBindChanges = 0;
    uint64_t ibBindChanges = 0;
    uint64_t rtSwitches = 0;
    uint64_t clearCalls = 0;

    // Zero-overhead capture-only CPU cycle accumulators (gated on timingEnabled)
    bool timingEnabled = false;
    uint64_t cpuCyclesDraw = 0;
    uint64_t cpuCyclesState = 0;
    uint64_t cpuCyclesLock = 0;
    uint64_t cpuCyclesCopyClearRt = 0;
    uint64_t cpuCyclesPresent = 0;
    uint64_t cpuCyclesImGui = 0;
};

struct CrowdInstanceData {
    Float4x4 world{};
    uint32_t boneOffset = 0;
    uint32_t boneCount = 0;
    uint32_t tintArgb = 0xFFFFFFFFu;
    uint32_t flags = 0;
};

struct CrowdBatchDesc {
    PrimitiveType primType = PrimitiveType::TriangleList;
    int32_t baseVertexIndex = 0;
    uint32_t startIndex = 0;
    uint32_t primCount = 0;
    VertexLayoutDesc layout{};
    uint32_t vertexStride = 0;
    uint32_t vertexOffset = 0;
    bool indexIs32Bit = false;
    uint32_t boneWeightOffset = 0xFFFFFFFFu;
    uint32_t boneIndexOffset = 0xFFFFFFFFu;
    RasterStateDesc raster{};
    DepthStencilStateDesc depthStencil{};
    BlendStateDesc blend{};
    FixedFunctionState ffState{};
    ViewportDesc viewport{};
    Rect scissor{};
};

} // namespace Synaptix::Renderer
