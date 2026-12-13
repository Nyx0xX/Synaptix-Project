#pragma once
#include <algorithm>
#include <cmath>

namespace UI { namespace RadarMarkerGeometry {
struct Result { bool valid=false,inside=false; float edgeX=0,edgeY=0; };
// Coordinates are relative to the radar centre; margins include half an icon.
inline Result Classify(float dx,float dy,float boardWidth,float boardHeight,float markerHalfWidth,float markerHalfHeight) {
    Result r;
    if(!std::isfinite(dx)||!std::isfinite(dy)||!std::isfinite(boardWidth)||!std::isfinite(boardHeight)||
       !std::isfinite(markerHalfWidth)||!std::isfinite(markerHalfHeight)||markerHalfWidth<0||markerHalfHeight<0)return r;
    const float hx=boardWidth*.5f-markerHalfWidth,hy=boardHeight*.5f-markerHalfHeight;
    if(!(hx>0 && hy>0))return r;
    r.valid=true;r.inside=std::fabs(dx)<=hx && std::fabs(dy)<=hy;
    if(dx==0 && dy==0)return r;
    const float scale=1.0f/(std::max)(std::fabs(dx)/hx,std::fabs(dy)/hy);
    r.edgeX=dx*scale;r.edgeY=dy*scale;return r;
}
} }
