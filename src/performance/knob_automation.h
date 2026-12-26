#pragma once
#include <cstdint>
#include <string>
#include <atomic>
#include "../midi/project_transport_timeline.h"

namespace KnobMotion {
constexpr unsigned capacity=256;
constexpr uint8_t empty=255;
inline bool validBars(int n){return n==1 || n==2 || n==4 || n==8;}
inline bool continuous(int p){return p<4 || p==6 || (p>=8 && p<=15) || p==17 || p==23;}
struct Point {uint16_t tick; uint8_t lane,value;};
static_assert(sizeof(Point)==4);
struct Take {
    uint16_t count{};
    uint8_t bars=1, address[4]={empty,empty,empty,empty};
    int at(unsigned lane,unsigned tick) const {
        if(lane>=4 || address[lane]==empty) return -1;
        const Point *prev=nullptr,*next=nullptr,*first=nullptr,*last=nullptr;
        for(unsigned i=0;i<count;i++){
            const Point& p=points[i];
            if(p.lane!=lane) continue;
            if(!first) first=&p;
            last=&p;
            if(p.tick<=tick) prev=&p;
            else if(!next) next=&p;
        }
        if(!last) return -1;
        int pos=tick, len=96*bars;
        int a=prev?prev->tick:last->tick-len, b=next?next->tick:first->tick+len;
        if(!prev) prev=last;
        if(!next) next=first;
        if(!continuous(address[lane]%24) || a==b) return prev->value;
        return prev->value+(int(next->value)-prev->value)*(pos-a)/(b-a);
    }
    bool insert(uint8_t lane,uint16_t tick,uint8_t v) {
        int a=-1,b=-1;
        for(int i=count-1;i>=0;--i) if(points[i].lane==lane) {
            if(points[i].tick==tick){points[i].value=v;return true;}
            if(points[i].tick>tick) continue;
            if(b<0)b=i;else{a=i;break;}
        }
        if(a>=0 && continuous(address[lane]%24) &&
            (int(points[b].value)-points[a].value)*(tick-points[b].tick)==
            (int(v)-points[b].value)*(points[b].tick-points[a].tick)){
            for(int j=b+1;j<count;j++) points[j-1]=points[j];
            --count;
        }
        if(count==capacity) return false;
        int i=count++;
        while(i && points[i-1].tick>tick){points[i]=points[i-1];--i;}
        points[i]={tick,lane,v};
        return true;
    }
    std::string encode() const {
        if(!count) return {};
        std::string s;
        s.reserve(12+8*count);
        auto add=[&](unsigned v){
            constexpr char hex[]="0123456789abcdef";
            s+=hex[(v>>4)&15];s+=hex[v&15];
        };
        add(1);add(bars);
        for(auto v:address)add(v);
        for(int i=0;i<count;++i){
            const auto& p=points[i];add(p.tick>>8);add(p.tick);add(p.lane);add(p.value);
        }
        return s;
    }
    bool decode(const std::string& s) {
        count=0;
        if(s.empty()){bars=1;for(auto& a:address)a=empty;return true;}
        if(s.size()<12 || s.size()>12+capacity*8 || (s.size()-12)%8) return false;
        for(char c:s) if(!(c>='0' && c<='9') && !(c>='a' && c<='f'))return false;
        unsigned off=0;
        auto nib=[&](){char c=s[off++];return c<='9'?c-'0':10+c-'a';};
        auto get=[&](){int hi=nib();return hi*16+nib();};
        if(get()!=1)return false;
        bars=get();if(!validBars(bars))return false;
        for(auto& a:address){a=get();if(a!=empty && (a>=48 || a%24==4))return false;}
        int n=0,last[4]={-1,-1,-1,-1};
        while(off<s.size()){
            Point& p=points[n++];int hi=get();p.tick=hi*256+get();p.lane=get();p.value=get();
            if(p.lane>3 || p.value>127 || p.tick>=96*bars || address[p.lane]==empty ||
               p.tick<=last[p.lane]) return false;
            last[p.lane]=p.tick;
        }
        count=n;return true;
    }
    Point points[capacity]{};
};

// Capture ordinary CC packets before coalescing while the take is armed.
inline std::atomic<bool> capturing{false}, overflow{false};
inline uint32_t tickOf(const GroovePuterMidi::ProjectTransportBlockSnapshot& s){
    return s.barCounter*96u+uint32_t(s.phaseQ16)*96u/65536u;
}
struct Recorder {
    Take take,work,previous;
    bool armed=false,rec=false,full=false,canUndo=false,play=true,dirty=false;
    uint8_t bars=1,mask=15;
    uint32_t origin=0,begin=0,now=0,epoch=0;
    bool running=false;
    uint8_t touched=0;
    int last[4]={-1,-1,-1,-1};
    void resetOutput(){for(int& v:last)v=-1;touched=0;}
    void cancel(){armed=rec=false;capturing=false;overflow=false;}
    bool recording()const{return rec;}
    void load(const std::string& s){
        cancel();full=canUndo=running=dirty=false;play=true;
        origin=now=0;
        if(!take.decode(s))take.decode("");
        bars=take.bars;resetOutput();
    }
    void arm(int length,uint8_t voice,const uint8_t* params,unsigned selected) {
        cancel();
        if(!validBars(length) || voice>1)return;
        mask=selected&15;work.count=0;work.bars=length;
        for(int i=0;i<4;++i){
            auto p=params[i];
            work.address[i]=(mask&(1u<<i)) ? (p==4||p>=24?empty:uint8_t(24*voice+p)) : take.address[i];
        }
        for(int i=0;i<take.count;i++){
            const auto& p=take.points[i];
            if(!(mask&(1u<<p.lane)) && p.tick<length*96) work.points[work.count++]=p;
        }
        begin=running?(now/96+1)*96:0;
        armed=true;full=false;capturing=true;
    }
    void clear(){cancel();full=false;previous=take;canUndo=true;take.count=0;dirty=true;resetOutput();}
    void undo(){cancel();full=false;if(canUndo){take=previous;bars=take.bars;canUndo=false;dirty=true;resetOutput();}}
    void fail(){cancel();full=true;}
    void advance(uint32_t t) {
        if(t/96!=now/96 && ((t-origin)/(96*take.bars)!=(now-origin)/(96*take.bars)))resetOutput();
        now=t;
        if(armed && t>=begin && (begin || t%96==0 || t<2)){
            begin=begin?begin:t-t%96;armed=false;rec=true;
        }
        if(rec && t-begin>=uint32_t(96*work.bars)){
            previous=take;take=work;origin=begin;cancel();canUndo=true;dirty=play=true;resetOutput();
        }
    }
    void manual(uint8_t voice,uint8_t param,uint8_t v,uint32_t t){
        if(voice>1 || param==4 || param>=24)return;
        auto addr=voice*24+param;
        for(int i=0;i<4;i++){
            if(take.address[i]==addr)touched|=1u<<i;
            if(rec && (mask&(1u<<i)) && work.address[i]==addr && t-begin<uint32_t(work.bars*96)){
                if(!work.insert(i,t-begin,v)) {fail();return;}
            }
        }
    }
    template<class Apply> void service(const GroovePuterMidi::ProjectTransportBlockSnapshot& s,Apply apply){
        if(!s.valid || !s.playing){if(rec)cancel();running=false;return;}
        if(!running || epoch!=s.transportEpoch){
            if(rec)cancel();
            if(s.restartedFromBeginning) {origin=0;if(armed)begin=0;}
            if(armed && s.restartedFromBeginning && tickOf(s)<96){
                begin=0;armed=false;rec=true;
            } else if(armed && !begin)begin=(tickOf(s)/96+1)*96;
            epoch=s.transportEpoch;running=true;resetOutput();
        }
        if(overflow.exchange(false))fail();
        advance(tickOf(s));
        if(!play || !take.count)return;
        for(int i=0;i<4;++i){
            if((touched&(1u<<i)) || (rec && (mask&(1u<<i))))continue;
            int v=take.at(i,(now-origin)%(96*take.bars));
            int a=take.address[i];
            if(v>=0 && last[i]!=v && apply(a/24,a%24,v))last[i]=v;
        }
    }
};
inline Recorder& recorder(){static Recorder r;return r;}
}
