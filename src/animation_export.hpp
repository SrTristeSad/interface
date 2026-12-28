#pragma once
#include <QBuffer>
#include <QImage>
#include <QSaveFile>
#include <QByteArray>
#include <QVector>
#include <functional>

namespace paint {
struct AnimatedPngFrame { int duration; };
namespace png_detail {
inline void u32(QByteArray& b,quint32 v){for(int i=3;i>=0;--i)b.append(char((v>>(i*8))&255));}
inline void u16(QByteArray& b,quint16 v){b.append(char(v>>8));b.append(char(v&255));}
inline quint32 read32(const QByteArray& b,qsizetype at){quint32 v=0;for(int i=0;i<4;++i)v=(v<<8)|quint8(b[at+i]);return v;}
inline quint32 crc(const QByteArray& b){quint32 c=0xffffffffu;for(unsigned char x:b){c^=x;for(int i=0;i<8;++i)c=(c&1)?(c>>1)^0xedb88320u:c>>1;}return c^0xffffffffu;}
inline bool chunk(QIODevice& out,const QByteArray& name,const QByteArray& data){
    QByteArray result;u32(result,quint32(data.size()));const QByteArray payload=name+data;result+=payload;u32(result,crc(payload));return out.write(result)==result.size();
}
struct PngData { QByteArray header;QVector<QByteArray> data; };
inline PngData encode(QImage image){
    PngData result;QByteArray buffer;QBuffer device(&buffer);device.open(QIODevice::WriteOnly);
    if(image.isNull()||!image.convertToFormat(QImage::Format_RGBA8888).save(&device,"PNG"))return result;
    for(qsizetype at=8;at+12<=buffer.size();){
        const quint32 len=read32(buffer,at);if(quint64(len)>quint64(buffer.size()-at-12))return {};
        const QByteArray type=buffer.mid(at+4,4),bytes=buffer.mid(at+8,len);
        if(type=="IHDR")result.header=bytes;else if(type=="IDAT")result.data.append(bytes);
        at+=qsizetype(len)+12;
    }return result;
}
}
// Each frame is rendered lazily: export memory is bounded by one PNG at a time.
inline bool writeAnimatedPng(const QString& path,const QVector<AnimatedPngFrame>& frames,int fps,bool loop,
                             const std::function<QImage(int)>& render){
    using namespace png_detail;
    if(frames.isEmpty()||fps<1||fps>60)return false;
    QSaveFile out(path);if(!out.open(QIODevice::WriteOnly))return false;
    if(out.write("\x89PNG\r\n\x1a\n",8)!=8)return false;
    QByteArray header;quint32 sequence=0;
    for(int i=0;i<frames.size();++i){
        auto png=encode(render(i));if(png.header.size()!=13||png.data.isEmpty())return false;
        if(i==0){header=png.header;if(!chunk(out,"IHDR",header))return false;QByteArray ctl;u32(ctl,quint32(frames.size()));u32(ctl,loop?0:1);if(!chunk(out,"acTL",ctl))return false;}
        else if(png.header!=header)return false;
        QByteArray control;u32(control,sequence++);u32(control,read32(header,0));u32(control,read32(header,4));u32(control,0);u32(control,0);
        u16(control,quint16(qBound(1,frames[i].duration,65535)));u16(control,quint16(fps));control.append(char(0));control.append(char(0)); // full-frame replacement
        if(!chunk(out,"fcTL",control))return false;
        for(const auto& data:png.data){if(i==0){if(!chunk(out,"IDAT",data))return false;}else{QByteArray fdat;u32(fdat,sequence++);fdat+=data;if(!chunk(out,"fdAT",fdat))return false;}}
    }
    return chunk(out,"IEND",{})&&out.commit();
}
}
