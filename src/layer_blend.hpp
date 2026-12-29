#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace paint::blend {

// IDs are part of the project file format. Never reorder them.
enum Mode : int {
    Normal=0, Multiply, Screen, Overlay, Darken, Lighten, Add, Difference,
    ColorDodge, LinearDodge, DarkerColor, ColorBurn, LinearBurn, LighterColor,
    SoftLight, HardLight, VividLight, LinearLight, PinLight, HardMix, Invert,
    Exclusion, Subtract, Divide, Hue, Saturation, Color, Luminosity, ModeCount
};

struct RGB {
    double r=0,g=0,b=0;
};
inline double unit(double x){return std::clamp(x,0.0,1.0);}
inline RGB clamp(RGB c){return {unit(c.r),unit(c.g),unit(c.b)};}
inline double lum(RGB c){return .3*c.r+.59*c.g+.11*c.b;}
inline double sat(RGB c){return std::max({c.r,c.g,c.b})-std::min({c.r,c.g,c.b});}
inline double sum(RGB c){return c.r+c.g+c.b;}
inline RGB clipColor(RGB c){
    const double l=lum(c),n=std::min({c.r,c.g,c.b}),x=std::max({c.r,c.g,c.b});
    if(n<0&&l>n){const double k=l/(l-n);c={l+(c.r-l)*k,l+(c.g-l)*k,l+(c.b-l)*k};}
    if(x>1&&x>l){const double k=(1-l)/(x-l);c={l+(c.r-l)*k,l+(c.g-l)*k,l+(c.b-l)*k};}
    return clamp(c);
}
inline RGB setLum(RGB c,double l){
    const double d=l-lum(c);return clipColor({c.r+d,c.g+d,c.b+d});
}
inline RGB setSat(RGB c,double s){
    std::array<double,3> v{c.r,c.g,c.b};std::array<int,3> order{0,1,2};
    std::sort(order.begin(),order.end(),[&](int a,int b){return v[a]<v[b];});
    const int lo=order[0],mid=order[1],hi=order[2];const double range=v[hi]-v[lo];
    if(range>0){v[mid]=(v[mid]-v[lo])*s/range;v[hi]=s;}else{v[mid]=0;v[hi]=0;}
    v[lo]=0;return {v[0],v[1],v[2]};
}
inline double dodge(double b,double s){
    if(b<=0)return 0;if(s>=1)return 1;return std::min(1.0,b/(1-s));
}
inline double burn(double b,double s){
    if(b>=1)return 1;if(s<=0)return 0;return 1-std::min(1.0,(1-b)/s);
}
inline double vivid(double b,double s){return s<=.5?burn(b,2*s):dodge(b,2*s-1);}
inline double hardLight(double b,double s){return s<=.5?2*b*s:1-2*(1-b)*(1-s);}
inline double channel(int mode,double b,double s){
    switch(mode){
    case Multiply:return b*s;
    case Screen:return b+s-b*s;
    case Overlay:return hardLight(s,b);
    case Darken:return std::min(b,s);
    case Lighten:return std::max(b,s);
    case Add:case LinearDodge:return unit(b+s);
    case Difference:return std::abs(b-s);
    case ColorDodge:return dodge(b,s);
    case ColorBurn:return burn(b,s);
    case LinearBurn:return std::max(0.0,b+s-1);
    case SoftLight:{
        if(s<=.5)return b-(1-2*s)*b*(1-b);
        const double d=b<=.25?((16*b-12)*b+4)*b:std::sqrt(b);
        return b+(2*s-1)*(d-b);
    }
    case HardLight:return hardLight(b,s);
    case VividLight:return vivid(b,s);
    case LinearLight:return unit(b+2*s-1);
    case PinLight:return s<=.5?std::min(b,2*s):std::max(b,2*s-1);
    case HardMix:return vivid(b,s)<.5?0:1;
    case Invert:return 1-b;
    case Exclusion:return b+s-2*b*s;
    case Subtract:return std::max(0.0,b-s);
    case Divide:return b<=0?0:s<=0?1:unit(b/s);
    default:return s;
    }
}
inline RGB color(int mode,RGB b,RGB s){
    switch(mode){
    // Compare total channel intensity and keep all three channels from ONE color.
    case DarkerColor:return sum(s)<sum(b)?s:b;
    case LighterColor:return sum(s)>sum(b)?s:b;
    case Hue:return setLum(setSat(s,sat(b)),lum(b));
    case Saturation:return setLum(setSat(b,sat(s)),lum(b));
    case Color:return setLum(s,lum(b));
    case Luminosity:return setLum(b,lum(s));
    default:return clamp({channel(mode,b.r,s.r),channel(mode,b.g,s.g),channel(mode,b.b,s.b)});
    }
}

// Premultiplied 8-bit channels (same semantics as QImage::Format_ARGB32_Premultiplied).
struct Pixel{
    int r=0,g=0,b=0,a=0;
    bool operator==(const Pixel& o)const{return r==o.r&&g==o.g&&b==o.b&&a==o.a;}
};
inline Pixel compose(int mode,Pixel backdrop,Pixel source){
    if(source.a==0)return backdrop;
    if(backdrop.a==0)return source;
    const double as=source.a/255.0,ab=backdrop.a/255.0;
    const RGB b=clamp({double(backdrop.r)/backdrop.a,double(backdrop.g)/backdrop.a,double(backdrop.b)/backdrop.a});
    const RGB s=clamp({double(source.r)/source.a,double(source.g)/source.a,double(source.b)/source.a});
    const RGB mixed=color(mode,b,s);
    const int a=std::clamp(int(std::lround(255*(as+ab-as*ab))),0,255);
    const double coverage=255*as*ab;
    const auto mix=[&](int d,int c,double v){
        return std::clamp(int(std::lround((1-as)*d+(1-ab)*c+coverage*v)),0,a);
    };
    return {mix(backdrop.r,source.r,mixed.r),mix(backdrop.g,source.g,mixed.g),mix(backdrop.b,source.b,mixed.b),a};
}
} // namespace paint::blend
