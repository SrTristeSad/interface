#pragma once
#include "layer_blend.hpp"
#include <QImage>
#include <QPainter>

namespace paint::blend {

// Keep native optimized Qt paths for established separable modes. Add/Linear Dodge
// deliberately use source-over alpha rather than Qt's additive alpha.
inline bool nativeMode(int mode,QPainter::CompositionMode& result){
    using P=QPainter;
    switch(mode){
    case Normal:result=P::CompositionMode_SourceOver;break;
    case Multiply:result=P::CompositionMode_Multiply;break;
    case Screen:result=P::CompositionMode_Screen;break;
    case Overlay:result=P::CompositionMode_Overlay;break;
    case Darken:result=P::CompositionMode_Darken;break;
    case Lighten:result=P::CompositionMode_Lighten;break;
    case Difference:result=P::CompositionMode_Difference;break;
    case ColorDodge:result=P::CompositionMode_ColorDodge;break;
    case ColorBurn:result=P::CompositionMode_ColorBurn;break;
    case SoftLight:result=P::CompositionMode_SoftLight;break;
    case HardLight:result=P::CompositionMode_HardLight;break;
    case Exclusion:result=P::CompositionMode_Exclusion;break;
    default:return false;
    }
    return true;
}
inline void apply(QImage& target,const QImage& source,int mode){
    if(target.isNull()||source.isNull()||target.size()!=source.size())return;
    if(mode<0||mode>=ModeCount)mode=Normal;
    QPainter::CompositionMode native;
    if(nativeMode(mode,native)){
        QPainter p(&target);p.setCompositionMode(native);p.drawImage(QPoint(),source);return;
    }
    // Caller supplies premultiplied surfaces from the layer compositor.
    // Retain the fast transparent-pixel cases and avoid allocating another output.
    if(target.format()!=QImage::Format_ARGB32_Premultiplied)target=target.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const QImage pixels=source.format()==QImage::Format_ARGB32_Premultiplied?source:source.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    if(target.isNull()||pixels.isNull())return;
    for(int y=0;y<target.height();++y){
        auto* d=reinterpret_cast<QRgb*>(target.scanLine(y));
        const auto* s=reinterpret_cast<const QRgb*>(pixels.constScanLine(y));
        for(int x=0;x<target.width();++x){
            const QRgb b=d[x],c=s[x];if(!qAlpha(c))continue;
            if(!qAlpha(b)){d[x]=c;continue;}
            const auto v=compose(mode,{qRed(b),qGreen(b),qBlue(b),qAlpha(b)},{qRed(c),qGreen(c),qBlue(c),qAlpha(c)});
            d[x]=qRgba(v.r,v.g,v.b,v.a);
        }
    }
}
} // namespace paint::blend
