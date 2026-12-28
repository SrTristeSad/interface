#pragma once
#include "model.hpp"
#include <cstdint>
#include <string>
#include <tuple>
#include <vector>

namespace paint {
// Video projects use integer 60 Hz ticks. Audio is sampled at 48 kHz,
// so a tick always corresponds to exactly 800 stereo samples.
constexpr int videoFps=60, videoLimit=36000, maxVideoTracks=12, maxAudioClips=240;
template<class C> int durationTicks(const Timeline<C>& t) {
    int total=0;for(const auto& frame:t.frames)total+=frame.duration;return total;
}
template<class C> int frameStart(const Timeline<C>& t,int index){
    int tick=0;for(int i=0;i<index&&i<int(t.frames.size());++i)tick+=t.frames[i].duration;return tick;
}
template<class C> int frameAt(const Timeline<C>& t,int tick){
    if(tick<0)return -1;
    for(int i=0;i<int(t.frames.size());++i){if(tick<t.frames[i].duration)return i;tick-=t.frames[i].duration;}
    return -1;
}
template<class C> bool toVideo(Timeline<C>& t){
    // Round cumulative boundaries, not each individual duration. This avoids
    // accumulated drift at rates such as 24 FPS.
    if(t.frames.empty()||durationTicks(t)*60.0/t.fps>videoLimit)return false;
    int old=0,previous=0;
    for(auto& f:t.frames){old+=f.duration;const int next=std::max(previous+1,int(std::lround(old*60.0/t.fps)));f.duration=next-previous;previous=next;}
    t.fps=videoFps;if(t.playback==PlaybackMode::PingPong)t.playback=PlaybackMode::Loop;return true;
}
struct AudioClip{
    std::string file;
    int start=0,length=1,offset=0,sourceLength=1,volume=100;
    bool loop=false;
    bool operator==(const AudioClip& x)const{
        return std::tie(file,start,length,offset,sourceLength,volume,loop)==std::tie(x.file,x.start,x.length,x.offset,x.sourceLength,x.volume,x.loop);
    }
};
struct AudioTrack{
    std::string name;int volume=100;bool mute=false;std::vector<AudioClip> clips;
    bool operator==(const AudioTrack& x)const{return std::tie(name,volume,mute,clips)==std::tie(x.name,x.volume,x.mute,x.clips);}
};
struct VideoAudio{
    int volume=100;std::vector<AudioTrack> tracks;
    bool operator==(const VideoAudio& x)const{return volume==x.volume&&tracks==x.tracks;}
    int end()const{int n=0;for(const auto& t:tracks)for(const auto& c:t.clips)n=std::max(n,c.start+c.length);return n;}
    int clipCount()const{int n=0;for(const auto& t:tracks)n+=int(t.clips.size());return n;}
    static bool valid(const AudioClip& c){
        return !c.file.empty()&&c.start>=0&&c.start<videoLimit&&c.length>=1&&c.length<=videoLimit-c.start&&
            c.sourceLength>=1&&c.sourceLength<=videoLimit&&c.offset>=0&&c.offset<c.sourceLength&&
            (c.loop||c.length<=c.sourceLength-c.offset)&&c.volume>=0&&c.volume<=100;
    }
    bool fits(int lane,const AudioClip& c,int except=-1)const{
        if(lane<0||lane>=int(tracks.size())||!valid(c))return false;
        const auto& clips=tracks[lane].clips;for(int i=0;i<int(clips.size());++i)if(i!=except&&c.start<clips[i].start+clips[i].length&&clips[i].start<c.start+c.length)return false;
        return true;
    }
    bool addTrack(std::string name){if(tracks.size()>=maxVideoTracks)return false;tracks.push_back({std::move(name),100,false,{}});return true;}
    // New clips go on the requested track when free, otherwise create a new track.
    int add(int lane,AudioClip c){
        if(!valid(c)||clipCount()>=maxAudioClips)return -1;
        if(!fits(lane,c)){if(!addTrack("Áudio "+std::to_string(tracks.size()+1)))return -1;lane=int(tracks.size())-1;}
        tracks[lane].clips.push_back(std::move(c));return lane;
    }
    bool change(int lane,int index,int target,AudioClip c){
        if(lane<0||lane>=int(tracks.size())||index<0||index>=int(tracks[lane].clips.size())||!fits(target,c,lane==target?index:-1))return false;
        if(lane==target)tracks[lane].clips[index]=std::move(c);
        else{tracks[target].clips.push_back(std::move(c));tracks[lane].clips.erase(tracks[lane].clips.begin()+index);}return true;
    }
    bool erase(int lane,int index){
        if(lane<0||lane>=int(tracks.size())||index<0||index>=int(tracks[lane].clips.size()))return false;
        tracks[lane].clips.erase(tracks[lane].clips.begin()+index);return true;
    }
};
}
