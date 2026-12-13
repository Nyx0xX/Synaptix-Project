#pragma once
#include <cctype>
#include <istream>
#include <string>
namespace UI { namespace RadarMapRegistry {
struct Bounds { int left=0,top=0,right=0,bottom=0; };
inline bool SafeName(const std::string& s) {
    if(s.empty() || s.size()>63 || s=="." || s=="..")return false;
    for(unsigned char c:s)if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='-'||c=='.'))return false;
    return s.find("..") == std::string::npos;
}
inline bool EqualIgnoreCase(const std::string& a,const std::string& b) {
    if(a.size()!=b.size())return false;for(size_t i=0;i<a.size();++i)if(std::tolower(static_cast<unsigned char>(a[i]))!=std::tolower(static_cast<unsigned char>(b[i])))return false;return true;
}
// Rows: internal-map-name left top right bottom sprite-filename.
// Same bounds can only provide an unnamed fallback if every matching row uses the same asset.
inline std::string Select(std::istream& input,const std::string& name,Bounds wanted) {
    std::string id,file,exact,fallback;Bounds b;bool conflict=false,ambiguous=false;unsigned rows=0;
    while(rows++<1024 && input>>id>>b.left>>b.top>>b.right>>b.bottom>>file) {
        if(!SafeName(id)||!SafeName(file)||file.size()<5||!EqualIgnoreCase(file.substr(file.size()-4),".spr") || b.right<=b.left || b.bottom<=b.top)continue;
        if(b.left!=wanted.left||b.top!=wanted.top||b.right!=wanted.right||b.bottom!=wanted.bottom)continue;
        if(fallback.empty())fallback=file;else if(!EqualIgnoreCase(fallback,file))ambiguous=true;
        if(EqualIgnoreCase(id,name)){if(exact.empty())exact=file;else if(!EqualIgnoreCase(exact,file))conflict=true;}
    }
    if(conflict)return {};if(!exact.empty())return exact;return ambiguous?std::string{}:fallback;
}
} }
