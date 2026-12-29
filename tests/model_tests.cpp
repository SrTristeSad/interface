#include "model.hpp"
#include "raster_region.hpp"
#include "video_timeline.hpp"
#include <iostream>
#define CHECK(x) do { if(!(x)){std::cerr<<"Failed: " #x "\n";return 1;} }while(0)
int main(){
    paint::Gallery g; auto a=g.add(L"Pasta",true); g.enter(a);
    auto b=g.add(L"Subpasta",true); auto c=g.add(L"Tela",false,512,1024);
    CHECK(g.back()&&g.current==0);
    g.selected.insert(a); CHECK(!g.move(b)); CHECK(g.get(a).parent==0);
    g.enter(a); g.selected.insert(c); CHECK(g.move(0)); CHECK(g.get(c).parent==0);
    auto q=g.add(L"Obra",false,400,400);
    auto duplicate=g.duplicate(q);CHECK(duplicate&&g.get(duplicate).width==400&&g.get(duplicate).parent==g.current);
    CHECK(g.reorder(duplicate,-1));CHECK(g.remove(a)&&g.trashed(b)&&!g.trashed(c));
    CHECK(g.recover(a)&&!g.trashed(b));CHECK(g.remove(q)&&g.trashed(q));CHECK(g.recover(q));
    paint::Document d; int x=d.add(),y=d.add(); d.toggle(x);
    d.toggleSolo(x); CHECK(d.get(x).visible&&!d.get(y).visible);
    d.toggleSolo(y); CHECK(!d.get(x).visible&&d.get(y).visible);
    d.restore(); CHECK(!d.get(x).visible&&d.get(y).visible);
    d.erase(); CHECK(d.layers.size()==1&&d.active==x); d.erase(); CHECK(d.layers.size()==1);
    int copy=d.duplicate(); CHECK(d.layers.size()==2&&d.active==copy&&d.get(copy).name!=d.get(x).name);
    CHECK(d.moveLayer(copy,x)&&d.layers.front().id==copy&&d.layers.back().id==x);
    CHECK(!d.moveLayer(copy,9999));
    auto vector=d.add(paint::VectorLayer);CHECK(d.get(vector).kind==paint::VectorLayer);CHECK(d.get(d.duplicate()).kind==paint::VectorLayer);
    paint::Document stack;const auto bottom=stack.add(),top=stack.add();stack.active=bottom;
    const auto inserted=stack.add();CHECK(stack.layers[0].id==bottom&&stack.layers[1].id==inserted&&stack.layers[2].id==top&&stack.active==inserted);
    CHECK(paint::pixels(1754,300,150)==3508);
    paint::Timeline<int> timeline;CHECK(timeline.insert(10));CHECK(timeline.insert(20));timeline.setDuration(1,3);timeline.setFps(10);
    CHECK(timeline.frames.size()==2&&timeline.seconds()==0.4);CHECK(timeline.duplicate()&&timeline.frames[2].duration==3);
    CHECK(timeline.move(2,0)&&timeline.selected==0&&timeline.frames[0].cel==20);
    CHECK(timeline.erase()&&timeline.frames[0].cel==10);CHECK(timeline.select(1));CHECK(timeline.erase()&&!timeline.erase());
    CHECK(timeline.insert(30));CHECK(timeline.insert(40));
    int cursor=2,direction=1;timeline.playback=paint::PlaybackMode::PingPong;CHECK(timeline.advance(cursor,direction)&&cursor==1&&direction==-1);
    CHECK(timeline.exportOrder()==std::vector<int>({0,1,2,1}));
    timeline.playback=paint::PlaybackMode::Once;cursor=2;direction=1;CHECK(!timeline.advance(cursor,direction));
    timeline.playback=paint::PlaybackMode::Loop;CHECK(timeline.advance(cursor,direction)&&cursor==0);
    timeline.setFps(600);timeline.setDuration(0,0);CHECK(timeline.fps==60&&timeline.frames[0].duration==1);
    paint::Timeline<int> video;video.setFps(24);video.insert(1);video.insert(2);video.insert(3);video.insert(4);
    CHECK(paint::toVideo(video)&&video.fps==60&&paint::durationTicks(video)==10);
    CHECK(video.frames[0].duration==3&&video.frames[1].duration==2&&paint::frameAt(video,3)==1&&paint::frameAt(video,10)==-1);
    paint::VideoAudio audio;CHECK(audio.addTrack("Audio 1"));
    paint::AudioClip sound{"sound.wav",0,60,0,120,70,false};
    CHECK(audio.add(0,sound)==0);sound.start=30;CHECK(audio.add(0,sound)==1);
    CHECK(!audio.change(1,0,0,sound));sound.start=60;CHECK(audio.change(1,0,0,sound)&&audio.tracks[0].clips.size()==2);
    sound.start=120;sound.length=240;CHECK(!paint::VideoAudio::valid(sound));sound.loop=true;
    CHECK(audio.add(0,sound)==0&&audio.end()==360);CHECK(audio.erase(0,2)&&audio.end()==120);
    // A one-pixel interruption in a line leaks normally, but not in gap mode.
    paint::raster::Mask gap(15*11,255);
    for(int y=0;y<11;++y)if(y!=5)gap[y*15+7]=0;
    auto leak=paint::raster::component(gap,15,11,2,5,false);
    auto sealed=paint::raster::component(gap,15,11,2,5,true);
    CHECK(leak[5*15+12]==255&&sealed[5*15+12]==0&&sealed[5*15+2]==255);
    CHECK(sealed[4*15+7]==0&&sealed[5*15+6]==255);
    auto right=paint::raster::component(gap,15,11,12,5,true);
    CHECK(right[5*15+2]==0&&right[5*15+12]==255);
    paint::raster::Mask thin{0,1,128,255,0};
    CHECK(paint::raster::component(thin,5,1,2,0,false)==thin);
    CHECK(!paint::raster::any(paint::raster::component(thin,5,1,0,0,false)));
    CHECK(paint::raster::component(thin,4,1,2,0,false).empty());
    std::cout<<"Model OK\n";
}
