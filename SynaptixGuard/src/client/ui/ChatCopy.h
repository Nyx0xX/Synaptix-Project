#pragma once
#include <cstddef>
#include <string>

// Assemble a native displayed line from bounded text segments. The native
// client owns the source buffers; this helper never reads or logs game memory.
namespace UI { namespace ChatCopy {
struct Segment { const char* data; size_t size; };
inline bool Compose(const Segment* segments,size_t count,size_t firstOffset,
                    size_t lastInclusive,std::string& out) {
    out.clear();
    if(!segments || !count || count>64) return false;
    constexpr size_t MaxLineBytes=2048;
    for(size_t i=0;i<count;++i) {
        const Segment& s=segments[i];
        if(!s.data || s.size>MaxLineBytes) { out.clear();return false; }
        const size_t begin=i==0?firstOffset:0;
        const size_t end=i+1==count?lastInclusive+1:s.size;
        if((i+1==count && lastInclusive>=s.size) || begin>end || end>s.size ||
           end-begin>MaxLineBytes-out.size()) { out.clear();return false; }
        for(size_t k=begin;k<end;++k) {
            const char c=s.data[k];
            if(c=='\0') { out.clear();return false; }
            if(c!='\r' && c!='\n') out.push_back(c);
        }
    }
    return !out.empty();
}
} }
