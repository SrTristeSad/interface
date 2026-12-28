#pragma once
#include "video_timeline.hpp"
#include <QAudioSink>
#include <QMediaDevices>
#include <QAudioDevice>
#include <QBuffer>
#include <QDataStream>
#include <QFileInfo>
#include <QCoreApplication>
#include <QDir>
#include <QProcess>
#include <QStandardPaths>
#include <QElapsedTimer>
#include <QSaveFile>
#include <QtEndian>
#include <QMap>
#include <QSet>
#include <memory>

namespace paint {
constexpr int samplesPerTick=800, bytesPerTick=samplesPerTick*4, sampleRate=48000;
inline QString ffmpegPath(){
    const QString local=QDir(QCoreApplication::applicationDirPath()).filePath(
#ifdef Q_OS_WIN
        "ffmpeg.exe"
#else
        "ffmpeg"
#endif
    );
    if(QFileInfo(local).isExecutable())return local;
    return QStandardPaths::findExecutable("ffmpeg");
}
inline bool decodeAudio(const QString& file,QByteArray& result){
    result.clear();const auto ffmpeg=ffmpegPath();
    if(ffmpeg.isEmpty()||!QFileInfo(file).isFile())return false;
    QProcess proc;proc.setProcessChannelMode(QProcess::SeparateChannels);
    proc.start(ffmpeg,{"-nostdin","-hide_banner","-loglevel","error","-protocol_whitelist","file,pipe",
        "-i",QFileInfo(file).absoluteFilePath(),"-map","0:a:0","-vn","-t","600","-ac","2","-ar","48000","-f","s16le","pipe:1"});
    if(!proc.waitForStarted(5000))return false;
    QElapsedTimer timer;timer.start();
    while(proc.state()!=QProcess::NotRunning){
        proc.waitForReadyRead(100);result+=proc.readAllStandardOutput();proc.readAllStandardError();
        if(result.size()>qint64(videoLimit)*bytesPerTick||timer.elapsed()>60000){proc.kill();proc.waitForFinished();result.clear();return false;}
    }
    result+=proc.readAllStandardOutput();
    if(proc.exitStatus()!=QProcess::NormalExit||proc.exitCode()!=0||result.size()<4||result.size()>qint64(videoLimit)*bytesPerTick){result.clear();return false;}
    result.truncate(result.size()/4*4);
    return true;
}
inline int decodedTicks(const QByteArray& pcm){return int((pcm.size()+bytesPerTick-1)/bytesPerTick);}
inline QByteArray mixAudio(const VideoAudio& audio,int ticks,QStringList* missing=nullptr){
    if(ticks<1||ticks>videoLimit)return {};
    QByteArray output(qsizetype(ticks)*bytesPerTick,'\0');
    QMap<QString,QByteArray> sources;QSet<QString> missingFiles;qint64 cacheBytes=0;
    for(const auto& t:audio.tracks)for(const auto& c:t.clips){
        auto path=QString::fromStdString(c.file);if(sources.contains(path)||missingFiles.contains(path))continue;
        QByteArray pcm;
        if(!decodeAudio(path,pcm)||decodedTicks(pcm)<c.sourceLength||cacheBytes+pcm.size()>256ll*1024*1024){missingFiles.insert(path);if(missing)missing->append(path);continue;}
        cacheBytes+=pcm.size();sources.insert(path,std::move(pcm));
    }
    // Accumulate in blocks using float gains, then saturate once; no per-track clipping.
    constexpr int block=4800;
    const int total=ticks*samplesPerTick;
    std::vector<float> sum(block*2);
    for(int begin=0;begin<total;begin+=block){
        const int count=std::min(block,total-begin);std::fill(sum.begin(),sum.end(),0.f);
        for(const auto& track:audio.tracks){if(track.mute||track.volume==0)continue;
            for(const auto& clip:track.clips){
                int lo=std::max(begin,clip.start*samplesPerTick),hi=std::min(begin+count,(clip.start+clip.length)*samplesPerTick);
                if(lo>=hi)continue;
                auto it=sources.constFind(QString::fromStdString(clip.file));if(it==sources.cend())continue;
                const auto& samples=it.value();const int sourceFrames=int(samples.size()/4),offset=clip.offset*samplesPerTick;
                const int available=sourceFrames-offset;if(available<=0)continue;
                const float gain=(audio.volume/100.f)*(track.volume/100.f)*(clip.volume/100.f);
                for(int f=lo;f<hi;++f){
                    int pos=f-clip.start*samplesPerTick;if(clip.loop)pos%=available;
                    pos+=offset;if(pos>=sourceFrames)break;
                    for(int ch=0;ch<2;++ch)sum[(f-begin)*2+ch]+=qFromLittleEndian<qint16>(reinterpret_cast<const uchar*>(samples.constData())+pos*4+ch*2)*gain;
                }
            }
        }
        for(int i=0;i<count*2;++i)qToLittleEndian<qint16>(qint16(std::clamp(std::lround(sum[i]),-32768L,32767L)),reinterpret_cast<uchar*>(output.data())+qsizetype(begin)*4+i*2);
    }
    return output;
}
inline bool writeWave(const QString& path,const QByteArray& pcm){
    QSaveFile file(path);if(!file.open(QIODevice::WriteOnly))return false;
    QDataStream out(&file);out.setByteOrder(QDataStream::LittleEndian);
    out.writeRawData("RIFF",4);out<<quint32(36+pcm.size());out.writeRawData("WAVEfmt ",8);
    out<<quint32(16)<<quint16(1)<<quint16(2)<<quint32(sampleRate)<<quint32(sampleRate*4)<<quint16(4)<<quint16(16);
    out.writeRawData("data",4);out<<quint32(pcm.size());
    return out.status()==QDataStream::Ok&&file.write(pcm)==pcm.size()&&file.commit();
}
class AudioPreview{
    std::unique_ptr<QBuffer> buffer;std::unique_ptr<QAudioSink> sink;
public:
    QByteArray pcm;
    void stop(){if(sink)sink->stop();sink.reset();buffer.reset();}
    bool start(int tick){
        stop();if(pcm.isEmpty())return false;
        QAudioFormat format;format.setSampleRate(sampleRate);format.setChannelCount(2);format.setSampleFormat(QAudioFormat::Int16);
        auto device=QMediaDevices::defaultAudioOutput();if(device.isNull()||!device.isFormatSupported(format))return false;
        buffer=std::make_unique<QBuffer>(&pcm);buffer->open(QIODevice::ReadOnly);buffer->seek(qsizetype(tick)*bytesPerTick);
        sink=std::make_unique<QAudioSink>(device,format);sink->start(buffer.get());return sink->error()==QAudio::NoError;
    }
    qint64 elapsedUs()const{return sink&&sink->state()==QAudio::ActiveState?sink->processedUSecs():-1;}
    ~AudioPreview(){stop();}
};
}
