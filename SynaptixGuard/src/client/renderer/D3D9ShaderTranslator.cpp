#include "renderer/D3D9ShaderTranslator.h"
#include "renderer/D3D11Formats.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <unordered_map>

namespace Synaptix::Client::Renderer {

namespace {

using Synaptix::Renderer::VertexElement;
using Synaptix::Renderer::VertexElementType;
using Synaptix::Renderer::VertexUsage;
using Synaptix::Renderer::SemanticNameForUsage;

enum class InputFormatClass : uint8_t {
    Missing = 0,
    Float = 1,
    SInt = 2,
    UInt = 3,
};

struct RegRef {
    D3DSHADER_PARAM_REGISTER_TYPE type = D3DSPR_TEMP;
    uint32_t num = 0;
    uint32_t writeMask = 0xFu; // bits 0..3
    uint32_t dstMod = 0;       // D3DSP_DSTMOD_MASK shifted
    int32_t dstShift = 0;      // signed 4-bit shift from D3DSP_DSTSHIFT_MASK
    uint8_t swizzle[4] = {0, 1, 2, 3};
    uint32_t srcMod = 0;       // D3DSP_SRCMOD_MASK shifted
    bool relative = false;
    bool hasRelToken = false;
    D3DSHADER_PARAM_REGISTER_TYPE relType = D3DSPR_ADDR;
    uint32_t relNum = 0;
    uint8_t relComp = 0;
};

struct DefConst {
    uint32_t reg = 0;
    float v[4]{};
};

struct DeclItem {
    bool isSampler = false;
    uint32_t regNum = 0;
    D3DSHADER_PARAM_REGISTER_TYPE regType = D3DSPR_INPUT;
    uint8_t usage = 0;
    uint8_t usageIndex = 0;
    D3DSAMPLER_TEXTURE_TYPE samplerType = D3DSTT_2D;
};

struct ParsedInst {
    DWORD op = 0;
    uint32_t control = 0; // bits 16..23
    bool coissue = false;
    bool predicated = false;
    RegRef dst{};
    bool hasDst = false;
    RegRef src[4]{};
    uint32_t srcCount = 0;
    RegRef pred{};
};

uint32_t DecodeRegType(DWORD tok) {
    return ((tok & D3DSP_REGTYPE_MASK) >> D3DSP_REGTYPE_SHIFT) |
           ((tok & D3DSP_REGTYPE_MASK2) >> D3DSP_REGTYPE_SHIFT2);
}

int32_t DecodeDstShift(DWORD tok) {
    const uint32_t raw = (tok & D3DSP_DSTSHIFT_MASK) >> D3DSP_DSTSHIFT_SHIFT;
    return (raw & 0x8u) ? static_cast<int32_t>(raw) - 16 : static_cast<int32_t>(raw);
}

RegRef ParseRegToken(DWORD tok, const DWORD* relTok) {
    RegRef r{};
    r.type = static_cast<D3DSHADER_PARAM_REGISTER_TYPE>(DecodeRegType(tok));
    r.num = tok & D3DSP_REGNUM_MASK;
    r.writeMask = (tok & D3DSP_WRITEMASK_ALL) >> 16u;
    if (r.writeMask == 0u) r.writeMask = 0xFu;
    r.dstMod = (tok & D3DSP_DSTMOD_MASK);
    r.dstShift = DecodeDstShift(tok);
    for (uint32_t c = 0; c < 4u; ++c) {
        r.swizzle[c] = static_cast<uint8_t>((tok >> (D3DSP_SWIZZLE_SHIFT + c * 2u)) & 0x3u);
    }
    r.srcMod = tok & D3DSP_SRCMOD_MASK;
    r.relative = (tok & D3DVS_ADDRESSMODE_MASK) != 0;
    if (r.relative && relTok) {
        r.hasRelToken = true;
        r.relType = static_cast<D3DSHADER_PARAM_REGISTER_TYPE>(DecodeRegType(*relTok));
        r.relNum = (*relTok) & D3DSP_REGNUM_MASK;
        r.relComp = static_cast<uint8_t>(((*relTok) >> D3DSP_SWIZZLE_SHIFT) & 0x3u);
    }
    return r;
}

std::string WriteMaskSuffix(uint32_t mask) {
    if ((mask & 0xFu) == 0xFu) return "";
    std::string out = ".";
    if (mask & 1u) out += 'x';
    if (mask & 2u) out += 'y';
    if (mask & 4u) out += 'z';
    if (mask & 8u) out += 'w';
    return out.size() > 1 ? out : "";
}

uint32_t MaskChannelCount(uint32_t mask) {
    uint32_t n = 0;
    for (uint32_t c = 0; c < 4u; ++c) {
        if (mask & (1u << c)) ++n;
    }
    return n ? n : 4u;
}

std::string SwizzleSuffix(const uint8_t sw[4]) {
    if (sw[0] == 0 && sw[1] == 1 && sw[2] == 2 && sw[3] == 3) return "";
    static const char kCh[] = {'x', 'y', 'z', 'w'};
    std::string out = ".";
    out += kCh[sw[0] & 3u];
    out += kCh[sw[1] & 3u];
    out += kCh[sw[2] & 3u];
    out += kCh[sw[3] & 3u];
    return out;
}

std::string FormatFloatLit(float v) {
    char buf[48]{};
    if (v == 0.0f) return "0.0f";
    std::snprintf(buf, sizeof(buf), "%.9g", static_cast<double>(v));
    std::string s(buf);
    if (s.find('.') == std::string::npos && s.find('e') == std::string::npos && s.find('E') == std::string::npos) {
        s += ".0";
    }
    s += 'f';
    return s;
}

const char* HlslCompChar(uint8_t c) {
    static const char* kComp[] = {"x", "y", "z", "w"};
    return kComp[c & 3u];
}

const char* DclSemanticName(uint8_t d3dUsage, uint8_t& inOutIndex) {
    switch (d3dUsage) {
    case D3DDECLUSAGE_POSITION:
    case D3DDECLUSAGE_POSITIONT:
        inOutIndex = 0;
        return "POSITION";
    case D3DDECLUSAGE_BLENDWEIGHT: return "BLENDWEIGHT";
    case D3DDECLUSAGE_BLENDINDICES: return "BLENDINDICES";
    case D3DDECLUSAGE_NORMAL:
        inOutIndex = 0;
        return "NORMAL";
    case D3DDECLUSAGE_PSIZE: return "PSIZE";
    case D3DDECLUSAGE_TEXCOORD: return "TEXCOORD";
    case D3DDECLUSAGE_TANGENT: return "TANGENT";
    case D3DDECLUSAGE_BINORMAL: return "BINORMAL";
    case D3DDECLUSAGE_COLOR: return "COLOR";
    default: return "TEXCOORD";
    }
}

bool SameLayoutUsage(const VertexElement& e, uint8_t dclUsage, uint8_t dclIdx) {
    const uint8_t elemUsage = static_cast<uint8_t>(e.usage);
    const uint8_t normDclUsage = (dclUsage == D3DDECLUSAGE_POSITIONT) ? D3DDECLUSAGE_POSITION : dclUsage;
    const uint8_t normElemUsage = (elemUsage == D3DDECLUSAGE_POSITIONT) ? D3DDECLUSAGE_POSITION : elemUsage;
    if (normElemUsage != normDclUsage) return false;
    if (normDclUsage == D3DDECLUSAGE_POSITION || normDclUsage == D3DDECLUSAGE_NORMAL) {
        return true;
    }
    return e.usageIndex == dclIdx;
}

InputFormatClass ClassifyElementFormat(VertexElementType t) {
    switch (t) {
    case VertexElementType::Short2:
    case VertexElementType::Short4:
        return InputFormatClass::SInt;
    case VertexElementType::UByte4:
        return InputFormatClass::UInt;
    default:
        return InputFormatClass::Float;
    }
}

struct ParsedShader {
    bool isPs = false;
    bool crowdInstanced = false;
    uint32_t major = 0;
    uint32_t minor = 0;
    std::vector<DefConst> defs;
    std::vector<DeclItem> dcls;
    std::vector<ParsedInst> insts;
    std::unordered_map<uint32_t, DefConst> defMap;
    std::array<bool, 32> tempUsed{};
    std::array<bool, 16> inputUsed{};
    std::array<bool, 8> samplerUsed{};
    std::array<D3DSAMPLER_TEXTURE_TYPE, 8> samplerTypes{};
    std::array<bool, 8> texCoordPsUsed{};
    std::array<bool, 4> colorOutUsed{};
    bool usesAddr = false;
    bool usesLoop = false;
    bool usesPred = false;
    bool usesVPos = false;
    bool usesVFace = false;
    bool writesDepth = false;
};

void TrackRegUsage(ParsedShader& ps, const RegRef& r, bool isWrite) {
    (void)isWrite;
    switch (r.type) {
    case D3DSPR_TEMP:
        if (r.num < ps.tempUsed.size()) ps.tempUsed[r.num] = true;
        break;
    case D3DSPR_INPUT:
        if (r.num < ps.inputUsed.size()) ps.inputUsed[r.num] = true;
        break;
    case D3DSPR_ADDR: // same enum as D3DSPR_TEXTURE in PS!
        if (ps.isPs) {
            if (r.num < ps.texCoordPsUsed.size()) ps.texCoordPsUsed[r.num] = true;
        } else {
            ps.usesAddr = true;
        }
        break;
    case D3DSPR_SAMPLER:
        if (r.num < ps.samplerUsed.size()) ps.samplerUsed[r.num] = true;
        break;
    case D3DSPR_COLOROUT:
        if (r.num < ps.colorOutUsed.size()) ps.colorOutUsed[r.num] = true;
        break;
    case D3DSPR_DEPTHOUT:
        ps.writesDepth = true;
        break;
    case D3DSPR_LOOP:
        ps.usesLoop = true;
        break;
    case D3DSPR_PREDICATE:
        ps.usesPred = true;
        break;
    case D3DSPR_MISCTYPE:
        if (r.num == D3DSMO_POSITION) ps.usesVPos = true;
        else if (r.num == D3DSMO_FACE) ps.usesVFace = true;
        break;
    default:
        break;
    }
    if (r.relative) {
        if (!ps.isPs) ps.usesAddr = true;
        if (r.hasRelToken && r.relType == D3DSPR_LOOP) ps.usesLoop = true;
    }
}

bool ParseBytecode(const DWORD* tokens, size_t dwordCount, ParsedShader& out, std::string* outError) {
    if (!tokens || dwordCount < 2) {
        if (outError) *outError = "Empty shader token stream";
        return false;
    }
    const DWORD ver = tokens[0];
    const DWORD prefix = ver >> 16u;
    if (prefix != 0xFFFEu && prefix != 0xFFFFu) {
        if (outError) *outError = "Invalid D3D9 shader version token";
        return false;
    }
    out.isPs = (prefix == 0xFFFFu);
    out.major = D3DSHADER_VERSION_MAJOR(ver);
    out.minor = D3DSHADER_VERSION_MINOR(ver);
    out.samplerTypes.fill(D3DSTT_2D);

    size_t i = 1;
    while (i < dwordCount) {
        const DWORD inst = tokens[i];
        const DWORD op = inst & D3DSI_OPCODE_MASK;
        if (op == D3DSIO_END) break;
        if (op == D3DSIO_COMMENT) {
            const size_t cLen = (inst & D3DSI_COMMENTSIZE_MASK) >> D3DSI_COMMENTSIZE_SHIFT;
            if (i + 1 + cLen > dwordCount) break;
            i += 1 + cLen;
            continue;
        }

        size_t paramWords = 0;
        if (out.major >= 2) {
            paramWords = (inst & D3DSI_INSTLENGTH_MASK) >> D3DSI_INSTLENGTH_SHIFT;
        } else {
            if (op == D3DSIO_DEF) paramWords = 5;
            else if (op == D3DSIO_DCL) paramWords = 2;
            else if (op == D3DSIO_PHASE) paramWords = 0;
            else {
                size_t j = i + 1;
                while (j < dwordCount && (tokens[j] & 0x80000000u) != 0) ++j;
                paramWords = j - (i + 1);
            }
        }
        if (i + 1 + paramWords > dwordCount) {
            if (outError) *outError = "Truncated shader instruction parameters";
            return false;
        }

        if (op == D3DSIO_DEF && paramWords >= 5) {
            DefConst dc{};
            dc.reg = tokens[i + 1] & D3DSP_REGNUM_MASK;
            for (int c = 0; c < 4; ++c) {
                std::memcpy(&dc.v[c], &tokens[i + 2 + c], sizeof(float));
            }
            out.defs.push_back(dc);
            out.defMap[dc.reg] = dc;
            i += 1 + paramWords;
            continue;
        }

        if (op == D3DSIO_DCL && paramWords >= 2) {
            const DWORD info = tokens[i + 1];
            const DWORD dstTok = tokens[i + 2];
            const uint32_t rt = DecodeRegType(dstTok);
            DeclItem d{};
            d.regType = static_cast<D3DSHADER_PARAM_REGISTER_TYPE>(rt);
            d.regNum = dstTok & D3DSP_REGNUM_MASK;
            if (d.regType == D3DSPR_SAMPLER) {
                d.isSampler = true;
                d.samplerType = static_cast<D3DSAMPLER_TEXTURE_TYPE>(info & D3DSP_TEXTURETYPE_MASK);
                if (d.samplerType == D3DSTT_UNKNOWN) d.samplerType = D3DSTT_2D;
                if (d.regNum < out.samplerTypes.size()) {
                    out.samplerTypes[d.regNum] = d.samplerType;
                }
            } else {
                d.usage = static_cast<uint8_t>((info & D3DSP_DCL_USAGE_MASK) >> D3DSP_DCL_USAGE_SHIFT);
                d.usageIndex = static_cast<uint8_t>((info & D3DSP_DCL_USAGEINDEX_MASK) >> D3DSP_DCL_USAGEINDEX_SHIFT);
            }
            out.dcls.push_back(d);
            i += 1 + paramWords;
            continue;
        }

        if (op == D3DSIO_NOP || op == D3DSIO_PHASE) {
            i += 1 + paramWords;
            continue;
        }

        ParsedInst pi{};
        pi.op = op;
        pi.control = (inst & D3DSP_OPCODESPECIFICCONTROL_MASK) >> D3DSP_OPCODESPECIFICCONTROL_SHIFT;
        pi.coissue = (inst & D3DSI_COISSUE) != 0;
        pi.predicated = (inst & D3DSHADER_INSTRUCTION_PREDICATED) != 0;

        std::vector<RegRef> regs;
        size_t k = i + 1;
        const size_t endParam = i + 1 + paramWords;
        while (k < endParam) {
            const DWORD p = tokens[k++];
            const bool isRel = (p & D3DVS_ADDRESSMODE_MASK) != 0;
            const DWORD* relPtr = nullptr;
            if (isRel && out.major >= 2 && k < endParam) {
                relPtr = &tokens[k++];
            }
            regs.push_back(ParseRegToken(p, relPtr));
        }

        const bool noDst =
            (op == D3DSIO_TEXKILL || op == D3DSIO_IF || op == D3DSIO_IFC ||
             op == D3DSIO_ELSE || op == D3DSIO_ENDIF || op == D3DSIO_REP ||
             op == D3DSIO_ENDREP || op == D3DSIO_LOOP || op == D3DSIO_ENDLOOP ||
             op == D3DSIO_BREAK || op == D3DSIO_BREAKC || op == D3DSIO_BREAKP ||
             op == D3DSIO_CALL || op == D3DSIO_CALLNZ || op == D3DSIO_LABEL ||
             op == D3DSIO_RET);

        // In ps_1_1..1_3 D3DSIO_TEX has single register operand tN (treated as dst & sampler N).
        size_t regCursor = 0;
        if (!noDst && regCursor < regs.size()) {
            pi.hasDst = true;
            pi.dst = regs[regCursor++];
            TrackRegUsage(out, pi.dst, true);
        }
        if (pi.predicated && regCursor < regs.size()) {
            pi.pred = regs[regCursor++];
            TrackRegUsage(out, pi.pred, false);
        }
        while (regCursor < regs.size() && pi.srcCount < 4u) {
            pi.src[pi.srcCount] = regs[regCursor++];
            TrackRegUsage(out, pi.src[pi.srcCount], false);
            ++pi.srcCount;
        }
        if (out.isPs && out.major == 1 && (op == D3DSIO_TEX) && pi.hasDst && pi.dst.num < out.samplerUsed.size()) {
            out.samplerUsed[pi.dst.num] = true;
            out.texCoordPsUsed[pi.dst.num] = true;
        }

        out.insts.push_back(pi);
        i += 1 + paramWords;
    }

    if (out.isPs && out.major == 1) {
        out.tempUsed[0] = true; // ps_1_x outputs r0
    }
    return true;
}

std::string ConstIndexExpr(const ParsedShader& ps, const RegRef& r, uint32_t extraOffset) {
    const uint32_t baseNum = r.num + extraOffset;
    if (r.relative) {
        std::string addr = "a0.x";
        if (r.hasRelToken) {
            addr = (r.relType == D3DSPR_LOOP) ? "aL" : (std::string("a0.") + HlslCompChar(r.relComp));
        }
        const uint32_t maxIdx = ps.isPs ? 223u : 255u;
        char buf[128]{};
        if (ps.crowdInstanced && !ps.isPs) {
            std::snprintf(buf, sizeof(buf), "FetchCrowdConst(clamp(%s + %u, 0, %u), _crowdOffs)", addr.c_str(), baseNum, maxIdx);
        } else {
            std::snprintf(buf, sizeof(buf), "c[clamp(%s + %u, 0, %u)]", addr.c_str(), baseNum, maxIdx);
        }
        return buf;
    }
    auto it = ps.defMap.find(baseNum);
    if (it != ps.defMap.end()) {
        char buf[32]{};
        std::snprintf(buf, sizeof(buf), "kDefC%u", baseNum);
        return buf;
    }
    const uint32_t maxIdx = ps.isPs ? 223u : 255u;
    const uint32_t clamped = (std::min)(baseNum, maxIdx);
    char buf[256]{};
    if (ps.crowdInstanced && !ps.isPs) {
        if (clamped >= 100u) {
            const uint32_t bi = clamped - 100u;
            const uint32_t base = (bi >> 2u) * 3u;
            const uint32_t row = bi & 3u;
            if (row < 3u) {
                std::snprintf(buf, sizeof(buf), "float4(gCrowdBoneRegs[_crowdOffs.y + %uu].xyz, 0.0f)", base + row);
            } else {
                std::snprintf(buf, sizeof(buf), "float4(gCrowdBoneRegs[_crowdOffs.y + %uu].w, gCrowdBoneRegs[_crowdOffs.y + %uu].w, gCrowdBoneRegs[_crowdOffs.y + %uu].w, 1.0f)", base, base + 1u, base + 2u);
            }
        } else {
            std::snprintf(buf, sizeof(buf), "gCrowdBoneRegs[_crowdOffs.x + %uu]", clamped);
        }
    } else {
        std::snprintf(buf, sizeof(buf), "c[%u]", clamped);
    }
    return buf;
}

std::string VsOutputExpr(const RegRef& r, const ParsedShader& ps) {
    if (ps.major >= 3 && r.type == D3DSPR_OUTPUT) {
        for (const auto& d : ps.dcls) {
            if (d.regType == D3DSPR_OUTPUT && d.regNum == r.num) {
                switch (d.usage) {
                case D3DDECLUSAGE_POSITION:
                case D3DDECLUSAGE_POSITIONT: return "vsOutPos";
                case D3DDECLUSAGE_COLOR: return d.usageIndex == 0 ? "vsOutDiffuse" : "vsOutSpecular";
                case D3DDECLUSAGE_TEXCOORD:
                    if (d.usageIndex < 8u) {
                        return "vsOutTex" + std::to_string(d.usageIndex);
                    }
                    break;
                case D3DDECLUSAGE_FOG: return "vsOutFog";
                default: break;
                }
            }
        }
        return "vsOutTex" + std::to_string((std::min)(r.num, 7u));
    }
    switch (r.type) {
    case D3DSPR_RASTOUT:
        if (r.num == D3DSRO_POSITION) return "vsOutPos";
        if (r.num == D3DSRO_FOG) return "vsOutFog";
        return "vs_pts";
    case D3DSPR_ATTROUT:
        return r.num == 0 ? "vsOutDiffuse" : "vsOutSpecular";
    case D3DSPR_TEXCRDOUT:
        return "vsOutTex" + std::to_string((std::min)(r.num, 7u));
    default:
        return "vs_discard";
    }
}

std::string RawRegBase(const ParsedShader& ps, const RegRef& r, uint32_t extraConstOff = 0) {
    switch (r.type) {
    case D3DSPR_TEMP:
        return "r" + std::to_string((std::min)(r.num, 31u));
    case D3DSPR_INPUT:
        if (ps.isPs && ps.major < 3) {
            return r.num == 0 ? "input.diffuse" : "input.specular";
        }
        return "v" + std::to_string((std::min)(r.num, 15u));
    case D3DSPR_CONST:
        return ConstIndexExpr(ps, r, extraConstOff);
    case D3DSPR_ADDR: // D3DSPR_TEXTURE in PS!
        if (ps.isPs) return "t" + std::to_string((std::min)(r.num, 7u));
        return "a0";
    case D3DSPR_RASTOUT:
    case D3DSPR_ATTROUT:
    case D3DSPR_TEXCRDOUT:
        return VsOutputExpr(r, ps);
    case D3DSPR_COLOROUT:
        return "oC" + std::to_string((std::min)(r.num, 3u));
    case D3DSPR_DEPTHOUT:
        return "oDepth";
    case D3DSPR_MISCTYPE:
        if (r.num == D3DSMO_POSITION) return "vPosReg";
        if (r.num == D3DSMO_FACE) return "vFaceReg";
        return "float4(0,0,0,0)";
    case D3DSPR_PREDICATE:
        return "p0";
    default:
        return "r0";
    }
}

std::string EvalSrc(const ParsedShader& ps, const RegRef& r, uint32_t extraConstOff = 0) {
    std::string e = RawRegBase(ps, r, extraConstOff);
    if (r.type == D3DSPR_ADDR && !ps.isPs) {
        e = "float4(a0)";
    }
    e += SwizzleSuffix(r.swizzle);
    switch (r.srcMod) {
    case D3DSPSM_NEG: e = "(-(" + e + "))"; break;
    case D3DSPSM_BIAS: e = "((" + e + ") - 0.5f)"; break;
    case D3DSPSM_BIASNEG: e = "(-( (" + e + ") - 0.5f ))"; break;
    case D3DSPSM_SIGN: e = "(((" + e + ") - 0.5f) * 2.0f)"; break;
    case D3DSPSM_SIGNNEG: e = "(-(((" + e + ") - 0.5f) * 2.0f))"; break;
    case D3DSPSM_COMP: e = "(1.0f - (" + e + "))"; break;
    case D3DSPSM_X2: e = "((" + e + ") * 2.0f)"; break;
    case D3DSPSM_X2NEG: e = "(-((" + e + ") * 2.0f))"; break;
    case D3DSPSM_DZ: e = "((" + e + ") / ((" + RawRegBase(ps, r, extraConstOff) + ").z))"; break;
    case D3DSPSM_DW: e = "((" + e + ") / ((" + RawRegBase(ps, r, extraConstOff) + ").w))"; break;
    case D3DSPSM_ABS: e = "abs(" + e + ")"; break;
    case D3DSPSM_ABSNEG: e = "(-abs(" + e + "))"; break;
    case D3DSPSM_NOT: e = "(!" + e + ")"; break;
    default: break;
    }
    return e;
}

std::string ApplyDstMods(const RegRef& dst, const std::string& expr) {
    std::string out = expr;
    if (dst.dstShift != 0) {
        float scale = 1.0f;
        if (dst.dstShift == 1) scale = 2.0f;
        else if (dst.dstShift == 2) scale = 4.0f;
        else if (dst.dstShift == 3) scale = 8.0f;
        else if (dst.dstShift == -1) scale = 0.5f;
        else if (dst.dstShift == -2) scale = 0.25f;
        else if (dst.dstShift == -3) scale = 0.125f;
        if (scale != 1.0f) {
            out = "((" + out + ") * " + FormatFloatLit(scale) + ")";
        }
    }
    if ((dst.dstMod & D3DSPDM_SATURATE) != 0) {
        out = "saturate(" + out + ")";
    }
    return out;
}

std::string EmitAssign(const ParsedShader& ps, const RegRef& dst, const std::string& expr4, bool scalarExpr = false) {
    std::string val = scalarExpr ? ("float4((" + expr4 + "), (" + expr4 + "), (" + expr4 + "), (" + expr4 + "))") : expr4;
    val = ApplyDstMods(dst, val);

    if (dst.type == D3DSPR_DEPTHOUT ||
        (dst.type == D3DSPR_RASTOUT && dst.num == D3DSRO_FOG) ||
        RawRegBase(ps, dst) == "vsOutFog") {
        const std::string lhs = RawRegBase(ps, dst);
        if (scalarExpr) {
            return lhs + " = " + ApplyDstMods(dst, expr4) + ";\n";
        }
        return lhs + " = (" + val + ").x;\n";
    }
    if (dst.type == D3DSPR_ADDR && !ps.isPs) {
        const std::string mask = WriteMaskSuffix(dst.writeMask);
        const uint32_t cnt = mask.empty() ? 4u : MaskChannelCount(dst.writeMask);
        const char* intType = (cnt == 1u) ? "int" : (cnt == 2u ? "int2" : (cnt == 3u ? "int3" : "int4"));
        return std::string("a0") + mask + " = (" + intType + ")round((" + val + ")" + mask + ");\n";
    }
    const std::string lhs = RawRegBase(ps, dst);
    if (lhs == "vs_discard" || lhs == "vs_pts") {
        return "";
    }
    const std::string mask = WriteMaskSuffix(dst.writeMask);
    return lhs + mask + " = (" + val + ")" + mask + ";\n";
}

const char* CompareOpStr(uint32_t cmp) {
    switch (cmp) {
    case D3DSPC_GT: return ">";
    case D3DSPC_EQ: return "==";
    case D3DSPC_GE: return ">=";
    case D3DSPC_LT: return "<";
    case D3DSPC_NE: return "!=";
    case D3DSPC_LE: return "<=";
    default: return "==";
    }
}

void EmitDefsAndTemps(const ParsedShader& ps, std::string& out) {
    for (const auto& dc : ps.defs) {
        char buf[256]{};
        std::snprintf(buf, sizeof(buf), "    const float4 kDefC%u = float4(%s, %s, %s, %s);\n",
                      dc.reg,
                      FormatFloatLit(dc.v[0]).c_str(),
                      FormatFloatLit(dc.v[1]).c_str(),
                      FormatFloatLit(dc.v[2]).c_str(),
                      FormatFloatLit(dc.v[3]).c_str());
        out += buf;
    }
    for (size_t t = 0; t < ps.tempUsed.size(); ++t) {
        if (ps.tempUsed[t]) {
            out += "    float4 r" + std::to_string(t) + " = float4(0.0f, 0.0f, 0.0f, 0.0f);\n";
        }
    }
    if (ps.usesAddr) out += "    int4 a0 = int4(0, 0, 0, 0);\n";
    if (ps.usesLoop) out += "    int aL = 0;\n";
    if (ps.usesPred) out += "    bool4 p0 = bool4(false, false, false, false);\n";
}

std::string TranslateInstBody(const ParsedShader& ps, const std::vector<ParsedInst>& insts) {
    std::string body;
    std::string indent = "    ";
    int loopSerial = 0;

    for (size_t idx = 0; idx < insts.size(); ++idx) {
        // Co-issue handling for ps_1_x: if next instruction(s) carry D3DSI_COISSUE, stage writes
        // to scratch temporaries so concurrent color+alpha pipes don't observe sibling writes.
        size_t groupEnd = idx + 1;
        while (groupEnd < insts.size() && insts[groupEnd].coissue) {
            ++groupEnd;
        }
        const bool isCoissueGroup = (groupEnd > idx + 1);
        std::vector<std::string> deferredAssigns;

        for (size_t gi = idx; gi < groupEnd; ++gi) {
            const ParsedInst& pi = insts[gi];
            auto emitAssign = [&](const RegRef& dst, const std::string& expr4, bool scalarExpr = false) {
                if (!isCoissueGroup) {
                    body += indent + EmitAssign(ps, dst, expr4, scalarExpr);
                    return;
                }
                const std::string tmpName = "_co" + std::to_string(gi);
                const std::string rhs = scalarExpr
                                            ? ("float4((" + expr4 + "), (" + expr4 + "), (" + expr4 + "), (" + expr4 + "))")
                                            : expr4;
                body += indent + "float4 " + tmpName + " = " + rhs + ";\n";
                deferredAssigns.push_back(indent + EmitAssign(ps, dst, tmpName, false));
            };

            const std::string s0 = (pi.srcCount > 0) ? EvalSrc(ps, pi.src[0]) : "float4(0,0,0,0)";
            const std::string s1 = (pi.srcCount > 1) ? EvalSrc(ps, pi.src[1]) : "float4(0,0,0,0)";
            const std::string s2 = (pi.srcCount > 2) ? EvalSrc(ps, pi.src[2]) : "float4(0,0,0,0)";

            switch (pi.op) {
            case D3DSIO_MOV:
            case D3DSIO_MOVA:
                emitAssign(pi.dst, s0);
                break;
            case D3DSIO_ADD:
                emitAssign(pi.dst, s0 + " + " + s1);
                break;
            case D3DSIO_SUB:
                emitAssign(pi.dst, s0 + " - " + s1);
                break;
            case D3DSIO_MUL:
                emitAssign(pi.dst, s0 + " * " + s1);
                break;
            case D3DSIO_MAD:
                emitAssign(pi.dst, s0 + " * " + s1 + " + " + s2);
                break;
            case D3DSIO_RCP:
                emitAssign(pi.dst, "d3d_rcp((" + s0 + ").x)", true);
                break;
            case D3DSIO_RSQ:
                emitAssign(pi.dst, "rsqrt(max(abs((" + s0 + ").x), 1e-20f))", true);
                break;
            case D3DSIO_DP3:
                emitAssign(pi.dst, "dot((" + s0 + ").xyz, (" + s1 + ").xyz)", true);
                break;
            case D3DSIO_DP4:
                emitAssign(pi.dst, "dot(" + s0 + ", " + s1 + ")", true);
                break;
            case D3DSIO_DP2ADD:
                emitAssign(pi.dst, "(dot((" + s0 + ").xy, (" + s1 + ").xy) + (" + s2 + ").x)", true);
                break;
            case D3DSIO_MIN:
                emitAssign(pi.dst, "min(" + s0 + ", " + s1 + ")");
                break;
            case D3DSIO_MAX:
                emitAssign(pi.dst, "max(" + s0 + ", " + s1 + ")");
                break;
            case D3DSIO_SLT:
                emitAssign(pi.dst, "d3d_slt(" + s0 + ", " + s1 + ")");
                break;
            case D3DSIO_SGE:
                emitAssign(pi.dst, "d3d_sge(" + s0 + ", " + s1 + ")");
                break;
            case D3DSIO_EXP:
            case D3DSIO_EXPP:
                emitAssign(pi.dst, "exp2((" + s0 + ").x)", true);
                break;
            case D3DSIO_LOG:
            case D3DSIO_LOGP:
                emitAssign(pi.dst, "log2(max(abs((" + s0 + ").x), 1e-20f))", true);
                break;
            case D3DSIO_POW:
                emitAssign(pi.dst, "d3d_pow((" + s0 + ").x, (" + s1 + ").x)", true);
                break;
            case D3DSIO_FRC:
                emitAssign(pi.dst, "frac(" + s0 + ")");
                break;
            case D3DSIO_LRP:
                emitAssign(pi.dst, "lerp(" + s2 + ", " + s1 + ", " + s0 + ")");
                break;
            case D3DSIO_ABS:
                emitAssign(pi.dst, "abs(" + s0 + ")");
                break;
            case D3DSIO_NRM:
                emitAssign(pi.dst, "d3d_nrm(" + s0 + ")");
                break;
            case D3DSIO_CRS:
                emitAssign(pi.dst, "float4(cross((" + s0 + ").xyz, (" + s1 + ").xyz), 0.0f)");
                break;
            case D3DSIO_LIT:
                emitAssign(pi.dst, "d3d_lit(" + s0 + ")");
                break;
            case D3DSIO_DST:
                emitAssign(pi.dst, "float4(1.0f, (" + s0 + ").y * (" + s1 + ").y, (" + s0 + ").z, (" + s1 + ").w)");
                break;
            case D3DSIO_SGN:
                emitAssign(pi.dst, "sign(" + s0 + ")");
                break;
            case D3DSIO_SINCOS:
                emitAssign(pi.dst, "float4(cos((" + s0 + ").x), sin((" + s0 + ").x), 0.0f, 1.0f)");
                break;
            case D3DSIO_CMP:
                emitAssign(pi.dst, "d3d_cmp(" + s0 + ", " + s1 + ", " + s2 + ")");
                break;
            case D3DSIO_CND:
                emitAssign(pi.dst, "d3d_cnd(" + s0 + ", " + s1 + ", " + s2 + ")");
                break;
            case D3DSIO_DSX:
                emitAssign(pi.dst, "ddx(" + s0 + ")");
                break;
            case D3DSIO_DSY:
                emitAssign(pi.dst, "ddy(" + s0 + ")");
                break;
            case D3DSIO_SETP:
                emitAssign(pi.dst, "((" + s0 + ") " + std::string(CompareOpStr(pi.control & 7u)) + " (" + s1 + "))");
                break;
            case D3DSIO_M4x4:
            case D3DSIO_M4x3:
            case D3DSIO_M3x4:
            case D3DSIO_M3x3:
            case D3DSIO_M3x2: {
                const uint32_t rows = (pi.op == D3DSIO_M4x4 || pi.op == D3DSIO_M3x4) ? 4u : ((pi.op == D3DSIO_M3x2) ? 2u : 3u);
                const bool useDp4 = (pi.op == D3DSIO_M4x4 || pi.op == D3DSIO_M4x3);
                std::string rowsExpr[4];
                for (uint32_t row = 0; row < 4u; ++row) {
                    if (row < rows) {
                        const std::string mc = EvalSrc(ps, pi.src[1], row);
                        rowsExpr[row] = useDp4 ? ("dot(" + s0 + ", " + mc + ")")
                                               : ("dot((" + s0 + ").xyz, (" + mc + ").xyz)");
                    } else {
                        rowsExpr[row] = "1.0f";
                    }
                }
                emitAssign(pi.dst, "float4(" + rowsExpr[0] + ", " + rowsExpr[1] + ", " + rowsExpr[2] + ", " + rowsExpr[3] + ")");
                break;
            }
            case D3DSIO_TEXCOORD:
                emitAssign(pi.dst, "float4(input.tex" + std::to_string((std::min)(pi.dst.num, 7u)) + ".xyz, 1.0f)");
                break;
            case D3DSIO_TEXKILL:
                body += indent + "clip((" + RawRegBase(ps, pi.srcCount ? pi.src[0] : pi.dst) + ").xyz);\n";
                break;
            case D3DSIO_TEX: {
                if (ps.isPs && ps.major == 1 && ps.minor < 4) {
                    const uint32_t sn = (std::min)(pi.dst.num, 7u);
                    const std::string tc = "t" + std::to_string(sn);
                    body += indent + tc + " = uTex" + std::to_string(sn) + ".Sample(uSamp" + std::to_string(sn) + ", " + tc + ".xy);\n";
                } else if (ps.isPs && ps.major == 1 && ps.minor == 4) {
                    const uint32_t sn = (std::min)(pi.dst.num, 7u);
                    emitAssign(pi.dst, "uTex" + std::to_string(sn) + ".Sample(uSamp" + std::to_string(sn) + ", (" + s0 + ").xy)");
                } else {
                    const uint32_t sn = (pi.srcCount >= 2) ? (std::min)(pi.src[1].num, 7u) : 0u;
                    const D3DSAMPLER_TEXTURE_TYPE st = ps.samplerTypes[sn];
                    const char* sampCoord = ".xy";
                    std::string coordExpr = "(" + s0 + ")";
                    if (st == D3DSTT_CUBE || st == D3DSTT_VOLUME) {
                        sampCoord = ".xyz";
                    }
                    std::string call;
                    if (pi.control == (D3DSI_TEXLD_PROJECT >> 16u)) {
                        call = "uTex" + std::to_string(sn) + ".Sample(uSamp" + std::to_string(sn) + ", " + coordExpr + sampCoord + " / (" + coordExpr + ").w)";
                    } else if (pi.control == (D3DSI_TEXLD_BIAS >> 16u)) {
                        call = "uTex" + std::to_string(sn) + ".SampleBias(uSamp" + std::to_string(sn) + ", " + coordExpr + sampCoord + ", (" + coordExpr + ").w)";
                    } else {
                        call = "uTex" + std::to_string(sn) + ".Sample(uSamp" + std::to_string(sn) + ", " + coordExpr + sampCoord + ")";
                    }
                    emitAssign(pi.dst, call);
                }
                break;
            }
            case D3DSIO_TEXLDL: {
                const uint32_t sn = (pi.srcCount >= 2) ? (std::min)(pi.src[1].num, 7u) : 0u;
                const D3DSAMPLER_TEXTURE_TYPE st = ps.samplerTypes[sn];
                const char* sampCoord = (st == D3DSTT_CUBE || st == D3DSTT_VOLUME) ? ".xyz" : ".xy";
                emitAssign(pi.dst, "uTex" + std::to_string(sn) + ".SampleLevel(uSamp" + std::to_string(sn) + ", (" + s0 + ")" + sampCoord + ", (" + s0 + ").w)");
                break;
            }
            case D3DSIO_IFC:
                body += indent + "if ((" + s0 + ").x " + std::string(CompareOpStr(pi.control & 7u)) + " (" + s1 + ").x) {\n";
                indent += "    ";
                break;
            case D3DSIO_IF:
                body += indent + "if (any((" + s0 + ") != 0.0f)) {\n";
                indent += "    ";
                break;
            case D3DSIO_ELSE:
                if (indent.size() >= 4) indent.resize(indent.size() - 4);
                body += indent + "} else {\n";
                indent += "    ";
                break;
            case D3DSIO_ENDIF:
                if (indent.size() >= 4) indent.resize(indent.size() - 4);
                body += indent + "}\n";
                break;
            case D3DSIO_REP: {
                const std::string lc = "_rep" + std::to_string(loopSerial++);
                body += indent + "for (int " + lc + " = 0; " + lc + " < 256; ++" + lc + ") {\n";
                indent += "    ";
                break;
            }
            case D3DSIO_ENDREP:
            case D3DSIO_ENDLOOP:
                if (indent.size() >= 4) indent.resize(indent.size() - 4);
                body += indent + "}\n";
                break;
            case D3DSIO_BREAK:
                body += indent + "break;\n";
                break;
            case D3DSIO_BREAKC:
                body += indent + "if ((" + s0 + ").x " + std::string(CompareOpStr(pi.control & 7u)) + " (" + s1 + ").x) break;\n";
                break;
            default:
                break;
            }
        }
        for (const auto& assignLine : deferredAssigns) {
            body += assignLine;
        }
        idx = groupEnd - 1;
    }
    return body;
}

const char* kCommonShaderHelpers = R"(
float d3d_rcp(float x) {
    return abs(x) > 1e-20f ? (1.0f / x) : (x < 0.0f ? -1e20f : 1e20f);
}
float4 d3d_nrm(float4 v) {
    float d = dot(v.xyz, v.xyz);
    return v * (d > 0.0f ? rsqrt(d) : 0.0f);
}
float d3d_pow(float b, float e) {
    float ab = abs(b);
    return (ab > 0.0f) ? pow(ab, e) : 0.0f;
}
float4 d3d_lit(float4 s) {
    float d = (s.x > 0.0f) ? s.x : 0.0f;
    float p = (s.x > 0.0f && s.y > 0.0f) ? pow(s.y, clamp(s.w, -128.0f, 128.0f)) : 0.0f;
    return float4(1.0f, d, p, 1.0f);
}
float4 d3d_slt(float4 a, float4 b) {
    return (a < b) ? float4(1.0f, 1.0f, 1.0f, 1.0f) : float4(0.0f, 0.0f, 0.0f, 0.0f);
}
float4 d3d_sge(float4 a, float4 b) {
    return (a >= b) ? float4(1.0f, 1.0f, 1.0f, 1.0f) : float4(0.0f, 0.0f, 0.0f, 0.0f);
}
float4 d3d_cmp(float4 c, float4 a, float4 b) {
    return (c >= float4(0.0f, 0.0f, 0.0f, 0.0f)) ? a : b;
}
float4 d3d_cnd(float4 c, float4 a, float4 b) {
    return (c > float4(0.5f, 0.5f, 0.5f, 0.5f)) ? a : b;
}
)";

InputFormatClass FindInputClassForVsReg(const ParsedShader& ps, uint32_t regNum, const VertexLayoutDesc& layout, uint8_t& outUsage, uint8_t& outIdx) {
    outUsage = D3DDECLUSAGE_TEXCOORD;
    outIdx = static_cast<uint8_t>(regNum);
    for (const auto& d : ps.dcls) {
        if (d.regType == D3DSPR_INPUT && d.regNum == regNum) {
            outUsage = d.usage;
            outIdx = d.usageIndex;
            for (uint32_t i = 0; i < layout.count; ++i) {
                if (SameLayoutUsage(layout.elements[i], d.usage, d.usageIndex)) {
                    return ClassifyElementFormat(layout.elements[i].type);
                }
            }
            return InputFormatClass::Missing;
        }
    }
    // Fallback for vs_1_1 bytecode generated without explicit dcl_
    switch (regNum) {
    case 0: outUsage = D3DDECLUSAGE_POSITION; outIdx = 0; break;
    case 1: outUsage = D3DDECLUSAGE_BLENDWEIGHT; outIdx = 0; break;
    case 2: outUsage = D3DDECLUSAGE_BLENDINDICES; outIdx = 0; break;
    case 3: outUsage = D3DDECLUSAGE_NORMAL; outIdx = 0; break;
    case 4: outUsage = D3DDECLUSAGE_PSIZE; outIdx = 0; break;
    case 5: outUsage = D3DDECLUSAGE_COLOR; outIdx = 0; break;
    case 6: outUsage = D3DDECLUSAGE_COLOR; outIdx = 1; break;
    default: outUsage = D3DDECLUSAGE_TEXCOORD; outIdx = static_cast<uint8_t>(regNum - 7u); break;
    }
    for (uint32_t i = 0; i < layout.count; ++i) {
        if (SameLayoutUsage(layout.elements[i], outUsage, outIdx)) {
            return ClassifyElementFormat(layout.elements[i].type);
        }
    }
    return InputFormatClass::Missing;
}

} // namespace

uint64_t ComputeShaderLayoutSignature(const VertexLayoutDesc& layout) {
    uint64_t h = 14695981039346656037ull;
    const auto mix = [&](uint64_t v) {
        h ^= v;
        h *= 1099511628211ull;
    };
    mix(layout.count);
    for (uint32_t i = 0; i < layout.count; ++i) {
        const VertexElement& e = layout.elements[i];
        uint8_t u = static_cast<uint8_t>(e.usage);
        if (u == static_cast<uint8_t>(VertexUsage::PositionT)) u = static_cast<uint8_t>(VertexUsage::Position);
        const uint8_t idx = (u == static_cast<uint8_t>(VertexUsage::Position) ||
                             u == static_cast<uint8_t>(VertexUsage::Normal))
                                ? 0u
                                : e.usageIndex;
        const InputFormatClass fc = ClassifyElementFormat(e.type);
        mix((static_cast<uint64_t>(u) << 16u) | (static_cast<uint64_t>(idx) << 8u) | static_cast<uint64_t>(fc));
    }
    return h ? h : 1ull;
}

uint64_t ComputeSemanticsHash(const std::vector<ShaderStageSemantic>& semantics) {
    uint64_t h = 14695981039346656037ull;
    const auto mix = [&](uint64_t v) {
        h ^= v;
        h *= 1099511628211ull;
    };
    mix(semantics.size());
    for (const auto& s : semantics) {
        mix((static_cast<uint64_t>(s.usage) << 8u) | static_cast<uint64_t>(s.usageIndex));
    }
    return h ? h : 1ull;
}

std::vector<ShaderStageSemantic> FixedFunctionPixelInputSemantics() {
    return {
        {D3DDECLUSAGE_COLOR, 0},
        {D3DDECLUSAGE_COLOR, 1},
        {D3DDECLUSAGE_TEXCOORD, 0},
        {D3DDECLUSAGE_TEXCOORD, 1},
        {D3DDECLUSAGE_TEXCOORD, 2},
        {D3DDECLUSAGE_TEXCOORD, 3},
        {D3DDECLUSAGE_TEXCOORD, 8}, // fogFactor
    };
}

bool ExtractD3D9PixelShaderInputs(const DWORD* tokens,
                                  size_t dwordCount,
                                  std::vector<ShaderStageSemantic>& outInputs,
                                  std::string* outError) {
    ParsedShader ps{};
    if (!ParseBytecode(tokens, dwordCount, ps, outError)) return false;
    if (!ps.isPs) {
        if (outError) *outError = "Expected pixel shader tokens, got vertex shader";
        return false;
    }
    outInputs.clear();
    if (ps.major < 3) {
        if (ps.inputUsed[0]) outInputs.push_back({D3DDECLUSAGE_COLOR, 0});
        if (ps.inputUsed[1]) outInputs.push_back({D3DDECLUSAGE_COLOR, 1});
        for (uint8_t t = 0; t < 8u; ++t) {
            if (ps.texCoordPsUsed[t]) outInputs.push_back({D3DDECLUSAGE_TEXCOORD, t});
        }
    } else {
        for (uint32_t r = 0; r < 16u; ++r) {
            if (!ps.inputUsed[r]) continue;
            uint8_t usage = D3DDECLUSAGE_TEXCOORD;
            uint8_t idx = static_cast<uint8_t>(r);
            for (const auto& d : ps.dcls) {
                if (d.regType == D3DSPR_INPUT && d.regNum == r) {
                    usage = d.usage;
                    idx = d.usageIndex;
                    break;
                }
            }
            outInputs.push_back({usage, idx});
        }
    }
    return true;
}

namespace {
uint32_t ScanMaxConstVecsInHlsl(const std::string& hlsl, size_t startOffset, uint32_t hardMax) {
    auto isIdentChar = [](char ch) -> bool {
        return (ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || ch == '_';
    };
    uint32_t maxUsed = 0;
    const size_t n = hlsl.size();
    for (size_t i = startOffset; i + 2 < n; ++i) {
        if (hlsl[i] == 'c' && hlsl[i + 1] == '[' && (i == 0 || !isIdentChar(hlsl[i - 1]))) {
            size_t j = i + 2;
            while (j < n && hlsl[j] == ' ') ++j;
            if (j >= n || hlsl[j] < '0' || hlsl[j] > '9') {
                return hardMax; // Dynamic/relative constant indexing
            }
            uint32_t reg = 0;
            while (j < n && hlsl[j] >= '0' && hlsl[j] <= '9') {
                reg = reg * 10u + static_cast<uint32_t>(hlsl[j] - '0');
                if (reg >= hardMax) return hardMax;
                ++j;
            }
            while (j < n && hlsl[j] == ' ') ++j;
            if (j >= n || hlsl[j] != ']') {
                return hardMax; // Composite expression inside c[...]
            }
            maxUsed = (std::max)(maxUsed, reg + 1u);
        }
    }
    return maxUsed;
}
} // namespace

static void BuildAndRemapCrowdBaseLayoutInHlsl(std::string& hlsl, size_t startPos, CrowdBaseLayout& outLayout) {
    outLayout = {};
    outLayout.count = 100u;
    outLayout.isIdentity = 1u;
    for (uint32_t i = 0; i < 100u; ++i) outLayout.regs[i] = static_cast<uint8_t>(i);
    outLayout.regMaskLo = ~0ull;
    outLayout.regMaskHi = 0xFFFFFFFFFull;

    // If any relative FetchCrowdConst has baseNum < 100, keep full identity layout [0..99].
    size_t pos = startPos;
    const std::string relNeedle = "FetchCrowdConst(clamp(";
    while ((pos = hlsl.find(relNeedle, pos)) != std::string::npos) {
        const size_t plusPos = hlsl.find(" + ", pos + relNeedle.size());
        const size_t commaPos = hlsl.find(',', pos + relNeedle.size());
        if (plusPos != std::string::npos && commaPos != std::string::npos && plusPos < commaPos) {
            const unsigned long baseNum = std::strtoul(hlsl.c_str() + plusPos + 3u, nullptr, 10);
            if (baseNum < 100ul) return;
        } else {
            return;
        }
        pos += relNeedle.size();
    }

    bool used[100]{};
    const std::string baseNeedle = "gCrowdBoneRegs[_crowdOffs.x + ";
    pos = startPos;
    while ((pos = hlsl.find(baseNeedle, pos)) != std::string::npos) {
        const size_t numStart = pos + baseNeedle.size();
        char* endPtr = nullptr;
        const unsigned long idx = std::strtoul(hlsl.c_str() + numStart, &endPtr, 10);
        if (!endPtr || idx >= 100ul) {
            return; // Unexpected expression; keep safe identity layout
        }
        const char* closePtr = (*endPtr == 'u' || *endPtr == 'U') ? (endPtr + 1) : endPtr;
        if (*closePtr != ']') {
            return; // Unexpected expression; keep safe identity layout
        }
        used[idx] = true;
        pos = static_cast<size_t>(closePtr - hlsl.c_str()) + 1u;
    }

    uint8_t compactCount = 0u;
    uint8_t origToCompact[100]{};
    uint64_t maskLo = 0ull;
    uint64_t maskHi = 0ull;
    bool isIdent = true;
    for (uint32_t r = 0; r < 100u; ++r) {
        if (!used[r]) continue;
        origToCompact[r] = compactCount;
        outLayout.regs[compactCount] = static_cast<uint8_t>(r);
        if (r != compactCount) isIdent = false;
        if (r < 64u) maskLo |= (1ull << r);
        else maskHi |= (1ull << (r - 64u));
        ++compactCount;
    }
    if (compactCount == 0u) {
        outLayout.count = 1u;
        outLayout.isIdentity = 1u;
        outLayout.regs[0] = 0u;
        outLayout.regMaskLo = 1ull;
        outLayout.regMaskHi = 0ull;
        return;
    }
    outLayout.count = compactCount;
    outLayout.isIdentity = isIdent ? 1u : 0u;
    outLayout.regMaskLo = maskLo;
    outLayout.regMaskHi = maskHi;
    if (isIdent) return;

    // Rewrite gCrowdBoneRegs[_crowdOffs.x + orig] -> gCrowdBoneRegs[_crowdOffs.x + compact]
    std::string rewritten;
    rewritten.reserve(hlsl.size());
    rewritten.append(hlsl, 0u, startPos);
    size_t cursor = startPos;
    while ((pos = hlsl.find(baseNeedle, cursor)) != std::string::npos) {
        const size_t numStart = pos + baseNeedle.size();
        char* endPtr = nullptr;
        const unsigned long idx = std::strtoul(hlsl.c_str() + numStart, &endPtr, 10);
        rewritten.append(hlsl, cursor, numStart - cursor);
        rewritten += std::to_string(static_cast<uint32_t>(origToCompact[idx]));
        cursor = static_cast<size_t>(endPtr - hlsl.c_str());
    }
    rewritten.append(hlsl, cursor, hlsl.size() - cursor);
    hlsl = std::move(rewritten);
}

bool TranslateD3D9VertexShaderToHlsl(const DWORD* tokens,
                                     size_t dwordCount,
                                     const VertexLayoutDesc& layout,
                                     const std::vector<ShaderStageSemantic>& psInputs,
                                     std::string& outHlsl,
                                     std::string* outError,
                                     uint32_t* outMaxConstVecs,
                                     bool mantaMaterial,
                                     bool crowdInstanced,
                                     CrowdBaseLayout* outCrowdBaseLayout) {
    ParsedShader ps{};
    if ((tokens || !mantaMaterial) && !ParseBytecode(tokens, dwordCount, ps, outError)) return false;
    if (ps.isPs) {
        if (outError) *outError = "Expected vertex shader tokens, got pixel shader";
        return false;
    }
    ps.crowdInstanced = crowdInstanced && !mantaMaterial;

    std::string hlsl;
    hlsl.reserve(4096);
    if (ps.crowdInstanced) {
        hlsl += "cbuffer VSClipConstants : register(b1) { float4 uClipOffset; };\n";
        hlsl += "StructuredBuffer<float4> gCrowdBoneRegs : register(t0);\n";
        hlsl += "float4 FetchCrowdConst(int idx, uint2 offs) { if (idx >= 100) { uint bi = (uint)(idx - 100); uint base = offs.y + (bi >> 2) * 3u; uint row = bi & 3u; if (row < 3u) return float4(gCrowdBoneRegs[base + row].xyz, 0.0f); return float4(gCrowdBoneRegs[base].w, gCrowdBoneRegs[base + 1u].w, gCrowdBoneRegs[base + 2u].w, 1.0f); } return gCrowdBoneRegs[offs.x + (uint)clamp(idx, 0, 99)]; }\n";
    } else {
        hlsl += "cbuffer VSProgConstants : register(b0) { float4 c[256]; };\n";
        hlsl += "cbuffer VSClipConstants : register(b1) { float4 uClipOffset; };\n";
    }
    hlsl += kCommonShaderHelpers;

    struct InputBinding {
        uint32_t reg = 0;
        uint8_t usage = 0;
        uint8_t idx = 0;
        InputFormatClass cls = InputFormatClass::Missing;
    };
    std::vector<InputBinding> inBindings;

    hlsl += "struct VSInput {\n";
    uint32_t emittedVsInCount = 0;
    for (uint32_t r = 0; r < 16u; ++r) {
        if (!ps.inputUsed[r]) continue;
        InputBinding b{};
        b.reg = r;
        b.cls = FindInputClassForVsReg(ps, r, layout, b.usage, b.idx);
        inBindings.push_back(b);
        if (b.cls != InputFormatClass::Missing) {
            uint8_t semIdx = b.idx;
            const char* semName = DclSemanticName(b.usage, semIdx);
            const char* typeStr = (b.cls == InputFormatClass::SInt)
                                      ? "int4"
                                      : ((b.cls == InputFormatClass::UInt) ? "uint4" : "float4");
            char buf[96]{};
            std::snprintf(buf, sizeof(buf), "    %s raw_v%u : %s%u;\n", typeStr, r, semName, semIdx);
            hlsl += buf;
            ++emittedVsInCount;
        }
    }
    // Keep at least one valid vertex element if the shader uses no declared inputs.
    if (!mantaMaterial && emittedVsInCount == 0 && layout.count > 0) {
        const VertexElement& e0 = layout.elements[0];
        const InputFormatClass fc = ClassifyElementFormat(e0.type);
        const char* typeStr = (fc == InputFormatClass::SInt) ? "int4" : ((fc == InputFormatClass::UInt) ? "uint4" : "float4");
        uint8_t si = e0.usageIndex;
        const char* sn = DclSemanticName(static_cast<uint8_t>(e0.usage), si);
        char buf[96]{};
        std::snprintf(buf, sizeof(buf), "    %s raw_dummy : %s%u;\n", typeStr, sn, si);
        hlsl += buf;
    }
    std::string position, uv, normal = "float4(0,0,0,0)", tangent = normal;
    if (mantaMaterial) {
        for (uint32_t i = 0; i < layout.count; ++i) {
            const auto& e = layout.elements[i];
            std::string* field = nullptr;
            if (e.usage == VertexUsage::TexCoord && e.usageIndex == 0) field = &uv;
            if (e.usage == VertexUsage::Position && e.usageIndex == 0) field = &position;
            if (e.usage == VertexUsage::Normal && e.usageIndex == 0) field = &normal;
            if (e.usage == VertexUsage::Tangent ||
                (e.usage == VertexUsage::TexCoord && e.offset == 52 && e.type == VertexElementType::Float3)) field = &tangent;
            if (!field) continue;
            const auto found = std::find_if(inBindings.begin(), inBindings.end(), [&](const InputBinding& b) {
                return b.cls != InputFormatClass::Missing && SameLayoutUsage(e, b.usage, b.idx);
            });
            if (found != inBindings.end()) {
                *field = "input.raw_v" + std::to_string(found->reg);
            } else {
                const std::string name = "material" + std::to_string(i);
                hlsl += "    float4 " + name + " : " + SemanticNameForUsage(e.usage) + std::to_string(e.usageIndex) + ";\n";
                *field = "input." + name;
            }
        }
        if (position.empty() || uv.empty()) return false;
    }
    if (ps.crowdInstanced) {
        hlsl += "    uint2 crowdOffs : CROWD_OFFS0;\n";
    }
    hlsl += "};\n\n";

    hlsl += "struct VSOutput {\n";
    if (mantaMaterial) hlsl += R"(
        float2 uv : TEXCOORD0;
        float3 local : TEXCOORD1;
        float3 normal : TEXCOORD2;
        float3 tangent : TEXCOORD3;
        float4 clipPos : TEXCOORD4;
    )";
    for (size_t si = 0; si < psInputs.size(); ++si) {
        uint8_t idx = psInputs[si].usageIndex;
        const char* semName = DclSemanticName(psInputs[si].usage, idx);
        const bool isFogSlot = (psInputs[si].usage == D3DDECLUSAGE_TEXCOORD && psInputs[si].usageIndex == 8);
        char buf[96]{};
        std::snprintf(buf, sizeof(buf), "    %s out%zu : %s%u;\n",
                      isFogSlot ? "float" : "float4", si, semName, idx);
        hlsl += buf;
    }
    hlsl += "    float4 pos : SV_POSITION;\n";
    hlsl += "};\n\n";

    hlsl += R"(VSOutput main(VSInput input) {
    VSOutput output = (VSOutput)0;
    float4 vsOutPos = float4(0.0f, 0.0f, 0.0f, 1.0f);
    float4 vsOutDiffuse = float4(1.0f, 1.0f, 1.0f, 1.0f);
    float4 vsOutSpecular = float4(0.0f, 0.0f, 0.0f, 0.0f);
    float4 vsOutTex0 = float4(0.0f, 0.0f, 0.0f, 0.0f);
    float4 vsOutTex1 = float4(0.0f, 0.0f, 0.0f, 0.0f);
    float4 vsOutTex2 = float4(0.0f, 0.0f, 0.0f, 0.0f);
    float4 vsOutTex3 = float4(0.0f, 0.0f, 0.0f, 0.0f);
    float4 vsOutTex4 = float4(0.0f, 0.0f, 0.0f, 0.0f);
    float4 vsOutTex5 = float4(0.0f, 0.0f, 0.0f, 0.0f);
    float4 vsOutTex6 = float4(0.0f, 0.0f, 0.0f, 0.0f);
    float4 vsOutTex7 = float4(0.0f, 0.0f, 0.0f, 0.0f);
    float vsOutFog = 1.0f;
)";
    if (ps.crowdInstanced) {
        hlsl += "    uint2 _crowdOffs = input.crowdOffs;\n";
    }

    for (const auto& b : inBindings) {
        char buf[128]{};
        if (b.cls != InputFormatClass::Missing) {
            std::snprintf(buf, sizeof(buf), "    float4 v%u = (float4)input.raw_v%u;\n", b.reg, b.reg);
        } else if (b.usage == D3DDECLUSAGE_BLENDWEIGHT || b.usage == D3DDECLUSAGE_BLENDINDICES) {
            std::snprintf(buf, sizeof(buf), "    float4 v%u = float4(0.0f, 0.0f, 0.0f, 0.0f);\n", b.reg);
        } else {
            std::snprintf(buf, sizeof(buf), "    float4 v%u = float4(0.0f, 0.0f, 0.0f, 1.0f);\n", b.reg);
        }
        hlsl += buf;
    }

    EmitDefsAndTemps(ps, hlsl);
    hlsl += TranslateInstBody(ps, ps.insts);
    if (mantaMaterial) {
        if (!tokens) hlsl += "    vsOutPos = mul(float4(" + position + ".xyz,1),float4x4(c[0],c[1],c[2],c[3]));\n";
        hlsl += "    output.local = " + position + ".xyz;\n";
        hlsl += "    output.normal = " + normal + ".xyz;\n";
        hlsl += "    output.tangent = " + tangent + ".xyz;\n";
        hlsl += "    output.uv = " + uv + ".xy;\n";
        hlsl += "    output.clipPos = vsOutPos;\n";
    }
    if (ps.major < 3) {
        hlsl += "    vsOutDiffuse = saturate(vsOutDiffuse);\n";
        hlsl += "    vsOutSpecular = saturate(vsOutSpecular);\n";
    }
    hlsl += "    output.pos = vsOutPos;\n";
    hlsl += "    output.pos.x += output.pos.w * uClipOffset.x;\n";
    hlsl += "    output.pos.y += output.pos.w * uClipOffset.y;\n";
    for (size_t si = 0; si < psInputs.size(); ++si) {
        const auto& s = psInputs[si];
        std::string srcVar = "float4(0.0f, 0.0f, 0.0f, 1.0f)";
        if (s.usage == D3DDECLUSAGE_COLOR) {
            srcVar = (s.usageIndex == 0) ? "vsOutDiffuse" : "vsOutSpecular";
        } else if (s.usage == D3DDECLUSAGE_TEXCOORD) {
            if (s.usageIndex == 8) srcVar = "vsOutFog";
            else if (s.usageIndex < 8) srcVar = "vsOutTex" + std::to_string(s.usageIndex);
        }
        char buf[128]{};
        std::snprintf(buf, sizeof(buf), "    output.out%zu = %s;\n", si, srcVar.c_str());
        hlsl += buf;
    }
    hlsl += "    return output;\n}\n";

    const size_t bodyPos = hlsl.find("VSOutput main");
    const size_t scanStart = (bodyPos == std::string::npos) ? 0u : bodyPos;
    if (outMaxConstVecs) {
        *outMaxConstVecs = ps.crowdInstanced
                               ? 0u
                               : ScanMaxConstVecsInHlsl(hlsl, scanStart, 256u);
    }
    if (outCrowdBaseLayout) {
        if (ps.crowdInstanced) {
            BuildAndRemapCrowdBaseLayoutInHlsl(hlsl, scanStart, *outCrowdBaseLayout);
        } else {
            *outCrowdBaseLayout = {};
            outCrowdBaseLayout->count = 0u;
        }
    }
    outHlsl = std::move(hlsl);
    return true;
}

bool TranslateD3D9PixelShaderToHlsl(const DWORD* tokens,
                                    size_t dwordCount,
                                    std::string& outHlsl,
                                    std::string* outError,
                                    uint32_t* outMaxConstVecs) {
    ParsedShader ps{};
    if (!ParseBytecode(tokens, dwordCount, ps, outError)) return false;
    if (!ps.isPs) {
        if (outError) *outError = "Expected pixel shader tokens, got vertex shader";
        return false;
    }

    std::string hlsl;
    hlsl.reserve(4096);
    hlsl += "cbuffer PSProgConstants : register(b0) { float4 c[224]; };\n";
    for (uint32_t s = 0; s < 8u; ++s) {
        if (!ps.samplerUsed[s]) continue;
        const char* texType = "Texture2D";
        if (ps.samplerTypes[s] == D3DSTT_CUBE) texType = "TextureCube";
        else if (ps.samplerTypes[s] == D3DSTT_VOLUME) texType = "Texture3D";
        char buf[128]{};
        std::snprintf(buf, sizeof(buf), "%s uTex%u : register(t%u);\nSamplerState uSamp%u : register(s%u);\n",
                      texType, s, s, s, s);
        hlsl += buf;
    }
    hlsl += kCommonShaderHelpers;

    hlsl += "struct PSInput {\n";
    if (ps.major < 3) {
        if (ps.inputUsed[0]) hlsl += "    float4 diffuse : COLOR0;\n";
        if (ps.inputUsed[1]) hlsl += "    float4 specular : COLOR1;\n";
        for (uint32_t t = 0; t < 8u; ++t) {
            if (ps.texCoordPsUsed[t]) {
                hlsl += "    float4 tex" + std::to_string(t) + " : TEXCOORD" + std::to_string(t) + ";\n";
            }
        }
    } else {
        for (uint32_t r = 0; r < 16u; ++r) {
            if (!ps.inputUsed[r]) continue;
            uint8_t usage = D3DDECLUSAGE_TEXCOORD;
            uint8_t idx = static_cast<uint8_t>(r);
            for (const auto& d : ps.dcls) {
                if (d.regType == D3DSPR_INPUT && d.regNum == r) {
                    usage = d.usage;
                    idx = d.usageIndex;
                    break;
                }
            }
            const char* semName = DclSemanticName(usage, idx);
            char buf[96]{};
            std::snprintf(buf, sizeof(buf), "    float4 v%u : %s%u;\n", r, semName, idx);
            hlsl += buf;
        }
        if (ps.usesVFace) {
            hlsl += "    bool isFrontFace : SV_IsFrontFace;\n";
        }
    }
    hlsl += "    float4 pos : SV_POSITION;\n";
    hlsl += "};\n\n";

    hlsl += "struct PSOutput {\n";
    if (ps.major == 1) {
        hlsl += "    float4 color0 : SV_TARGET0;\n";
    } else {
        bool anyColorOut = false;
        for (uint32_t i = 0; i < 4u; ++i) {
            if (ps.colorOutUsed[i]) {
                hlsl += "    float4 color" + std::to_string(i) + " : SV_TARGET" + std::to_string(i) + ";\n";
                anyColorOut = true;
            }
        }
        if (!anyColorOut) {
            hlsl += "    float4 color0 : SV_TARGET0;\n";
        }
        if (ps.writesDepth) {
            hlsl += "    float depth : SV_DEPTH;\n";
        }
    }
    hlsl += "};\n\n";

    hlsl += "PSOutput main(PSInput input) {\n";
    hlsl += "    PSOutput output = (PSOutput)0;\n";
    if (ps.major < 3) {
        for (uint32_t t = 0; t < 8u; ++t) {
            if (ps.texCoordPsUsed[t]) {
                hlsl += "    float4 t" + std::to_string(t) + " = input.tex" + std::to_string(t) + ";\n";
            }
        }
    } else {
        for (uint32_t r = 0; r < 16u; ++r) {
            if (ps.inputUsed[r]) {
                hlsl += "    float4 v" + std::to_string(r) + " = input.v" + std::to_string(r) + ";\n";
            }
        }
        if (ps.usesVPos) {
            hlsl += "    float4 vPosReg = float4(input.pos.xy - 0.5f, 0.0f, 1.0f);\n";
        }
        if (ps.usesVFace) {
            hlsl += "    float4 vFaceReg = float4(input.isFrontFace ? 1.0f : -1.0f, 0.0f, 0.0f, 0.0f);\n";
        }
    }
    if (ps.major >= 2) {
        for (uint32_t i = 0; i < 4u; ++i) {
            if (ps.colorOutUsed[i]) {
                hlsl += "    float4 oC" + std::to_string(i) + " = float4(0.0f, 0.0f, 0.0f, 0.0f);\n";
            }
        }
        if (ps.writesDepth) hlsl += "    float oDepth = 0.0f;\n";
    }

    EmitDefsAndTemps(ps, hlsl);
    hlsl += TranslateInstBody(ps, ps.insts);

    if (ps.major == 1) {
        hlsl += "    output.color0 = r0;\n";
    } else {
        for (uint32_t i = 0; i < 4u; ++i) {
            if (ps.colorOutUsed[i]) {
                hlsl += "    output.color" + std::to_string(i) + " = oC" + std::to_string(i) + ";\n";
            }
        }
        if (ps.writesDepth) {
            hlsl += "    output.depth = oDepth;\n";
        }
    }
    hlsl += "    return output;\n}\n";

    const size_t bodyPos = hlsl.find("PSOutput main");
    if (outMaxConstVecs) {
        *outMaxConstVecs = ScanMaxConstVecsInHlsl(hlsl, bodyPos == std::string::npos ? 0u : bodyPos, 224u);
    }
    outHlsl = std::move(hlsl);
    return true;
}

} // namespace Synaptix::Client::Renderer
