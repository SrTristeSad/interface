#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <vector>

namespace paint::raster {
using Mask = std::vector<std::uint8_t>;

// Select a 4-connected component of a soft passability mask. With gap recognition,
// first remove one-pixel passages, then restore the original soft edge locally.
// Never walk through pixels outside the original matching mask.
inline Mask component(const Mask& matching, int width, int height, int x, int y, bool closeGaps) {
    if (width <= 0 || height <= 0 || width > std::numeric_limits<int>::max()/height ||
        matching.size() != std::size_t(width)*height)
        return {};
    const int n = width*height;
    Mask output(n, 0);
    if(x<0||y<0||x>=width||y>=height||!matching[y*width+x]) return output;
    Mask core;
    if (closeGaps) {
        core = matching;
        for(int yy=0;yy<height;++yy) for(int xx=0;xx<width;++xx) {
            int i=yy*width+xx;
            if(!matching[i])continue;
            // Treat image borders as valid continuation, not as drawn barriers.
            if((xx>0&&!matching[i-1])||(xx+1<width&&!matching[i+1])||
               (yy>0&&!matching[i-width])||(yy+1<height&&!matching[i+width])) core[i]=0;
        }
    }
    const Mask& pass=closeGaps?core:matching;
    int start=y*width+x;
    if(!pass[start]){
        // If the seed lies on an anti-aliased or one-pixel-wide border, find
        // the nearest eroded pixel without jumping across a painted barrier.
        int nearest=-1,best=5;
        for(int dy=-1;dy<=1;++dy)for(int dx=-1;dx<=1;++dx){
            const int nx=x+dx,ny=y+dy,d=dx*dx+dy*dy;
            if(nx>=0&&ny>=0&&nx<width&&ny<height&&d<best&&pass[ny*width+nx]&&
               (dx==0||dy==0||matching[y*width+nx]||matching[ny*width+x])){
                nearest=ny*width+nx;best=d;
            }
        }
        if(nearest<0){output[start]=matching[start];return output;}
        start=nearest;
    }
    std::vector<int> queue;
    queue.reserve(std::min(n,65536));queue.push_back(start);output[start]=matching[start];
    const auto visit=[&](int i){if(pass[i]&&!output[i]){output[i]=matching[i];queue.push_back(i);}};
    for(std::size_t j=0;j<queue.size();++j){
        const int i=queue[j],xx=i%width,yy=i/width;
        if(xx>0)visit(i-1);if(xx+1<width)visit(i+1);
        if(yy>0)visit(i-width);if(yy+1<height)visit(i+width);
    }
    if(closeGaps)for(int i:queue){
        const int xx=i%width,yy=i/width;
        // Dilation uses only the original queue, so it cannot flood across
        // the sealed opening after the morphological operation.
        if(xx>0)output[i-1]=matching[i-1];
        if(xx+1<width)output[i+1]=matching[i+1];
        if(yy>0)output[i-width]=matching[i-width];
        if(yy+1<height)output[i+width]=matching[i+width];
    }
    return output;
}

inline bool any(const Mask& mask) {
    return std::any_of(mask.begin(),mask.end(),[](std::uint8_t v){return v!=0;});
}
} // namespace paint::raster
