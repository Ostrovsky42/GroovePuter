#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
namespace FxBank {
// A/B delay mix and feedback, drum reverb and drive. No delay-line samples.
struct Patch { uint8_t v[6]{}; uint8_t flags{}; };
struct Slot { Patch patch{}; char name[13]{}; bool used=false; };
struct Bank {
    Slot slots[8]{};
    uint8_t selected=0;
    void store(int i,Patch p) {
        if(unsigned(i)>=8)return;
        auto& slot=slots[i];
        if(!slot.used)std::snprintf(slot.name,sizeof(slot.name),"SPACE %d",i+1);
        slot.used=true;slot.patch=p;
    }
    bool rename(int i,const char* name){
        if(unsigned(i)>=8 || !slots[i].used || !name || !*name || std::strlen(name)>12)return false;
        for(auto c=name;*c;++c)if(*c<32 || *c>126)return false;
        std::strcpy(slots[i].name,name);return true;
    }
    void copy(int i,int j){
        if(unsigned(i)<8 && unsigned(j)<8 && slots[i].used)slots[j]=slots[i];
    }
    std::string encode()const{
        std::string out;
        auto put=[&](uint8_t n){const char* h="0123456789ABCDEF";out+=h[n>>4];out+=h[n&15];};
        put(1);put(selected);
        for(auto& s:slots){
            put(s.used);
            if(!s.used)continue;
            for(auto v:s.patch.v)put(v);
            put(s.patch.flags);put(std::strlen(s.name));
            for(const char* c=s.name;*c;c++)put(*c);
        }
        return out.size()==20 ? std::string{}:out;
    }
    bool decode(const std::string& in){
        *this=Bank{};
        if(in.empty())return true;
        if(in.size()%2 || in.size()>340)return false;
        Bank b;
        size_t k=0;
        bool ok=true;
        auto nib=[&](){
            if(k<in.size()){
                char c=in[k++];
                if(c>='0' && c<='9')return c-'0';
                if(c>='A' && c<='F')return c-'A'+10;
            }
            ok=false;return 0;
        };
        auto get=[&](){int h=nib();return 16*h+nib();};
        if(get()!=1)return false;
        b.selected=get();if(b.selected>=8)return false;
        for(auto& s:b.slots){
            int use=get();if(use>1)return false;
            if(!use)continue;
            s.used=true;
            for(auto& v:s.patch.v){v=get();if(v>127)return false;}
            s.patch.flags=get();if(s.patch.flags>7)return false;
            int len=get();if(len<1 || len>12)return false;
            for(int j=0;j<len;j++){int c=get();if(c<32 || c>126)return false;s.name[j]=c;}
        }
        if(!ok || k!=in.size())return false;
        *this=b;return true;
    }
};
struct Ramp { Patch target{}; uint8_t left=0; };
inline Ramp ramp;
}
