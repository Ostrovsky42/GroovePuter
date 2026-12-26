#pragma once

// Owned exclusively by the UI/control task. Persistence occurs only on
// configuration edits, never during pickup or normal parameter movement.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#ifdef ARDUINO
#include <Preferences.h>
#endif

namespace LiveLearn {
constexpr uint8_t kNone = 255, kMaster = 4;

struct Binding {
    uint8_t param=0, cc=kNone, source=1, channel=0, cable=0;
    bool matches(uint8_t src, uint8_t wire, uint8_t ch, uint8_t number) const {
        return cc==number && source==src && channel==ch && cable==wire;
    }
};

inline bool learnable(uint8_t cc) {
    return cc<120 && cc!=1 && cc!=64 && cc!=80 && cc!=81 && cc!=94;
}

constexpr uint8_t defaults[24]={0,1,2,3,5,6,7,8,9,10,11,kMaster,12,13,14,15,16,17,18,19,20,21,22,23};
constexpr uint8_t thirds(int value) { return value<43?0:value<85?1:2; }
inline const char* bankName(uint8_t b) {
    constexpr const char* names[]={"SOUND","GEN","MIX","FX","PERF","EUCLID"};
    return names[b%6];
}
namespace detail {
struct Profile {
    Binding rows[24]{};
    Profile(){for (int i=0;i<24;++i) rows[i].param=defaults[i];}
};
struct Settings {
    uint8_t version=2, selected=0, target=0, initialised=0, bank=0;
    Profile profiles[2]{};
    uint8_t check=0;
};
static_assert(sizeof(Settings)==246, "MIDI Learn settings must contain only bytes");

template<class T> inline uint8_t check(const T& data) {
    auto bytes=reinterpret_cast<const unsigned char*>(&data);
    uint8_t sum=0;
    for (unsigned i=0; i<sizeof(data)-1; ++i) {
        sum^=bytes[i];
        for (int bit=0;bit<8;++bit)
            sum=uint8_t((sum<<1)^((sum&128)?7:0));
    }
    return sum;
}

inline bool valid(const Settings& data) {
    if (data.version!=2 || data.bank>=6 || data.selected>1 || data.target>1 ||
        data.initialised>1 || data.check!=check(data)) return false;
    for (const auto& p:data.profiles) {
        for (unsigned i=0;i<24;++i) {
            const auto& b=p.rows[i];
            if (b.param>=24 || b.channel>15 || b.cable>15 ||
                b.source<1 || b.source>3) return false;
            if (b.cc==kNone) continue;
            if (!learnable(b.cc)) return false;
            for (unsigned j=(&p==data.profiles ? (i/4)*4 : 0);j<i;++j)
                if (p.rows[j].matches(b.source,b.cable,b.channel,b.cc)) return false;
        }
    }
    return true;
}

template<class T> inline bool transfer(T& data, bool write) {
#ifdef ARDUINO
    Preferences prefs;
    if (!prefs.begin("grooveputer",!write)) return false;
    const size_t n=write ? prefs.putBytes((sizeof(T)==45?"learn1":"learn2"),&data,sizeof(data))
                         : prefs.getBytes((sizeof(T)==45?"learn1":"learn2"),&data,sizeof(data));
    prefs.end();
    return n==sizeof(data);
#else
    const char* path=std::getenv("GROOVEPUTER_LEARN_PATH");
    if (!path) path="grooveputer-learn.dat";
    char tmp[1024];
    if (std::snprintf(tmp,sizeof(tmp),"%s.tmp",path)>=int(sizeof(tmp))) return false;
    auto f=std::fopen(write?tmp:path,write?"wb":"rb");
    if (!f) return false;
    const bool ok=write ? std::fwrite(&data,sizeof(data),1,f)==1
                       : std::fread(&data,sizeof(data),1,f)==1 && std::fgetc(f)==EOF;
    return std::fclose(f)==0 && ok && (!write || std::rename(tmp,path)==0);
#endif
}
}

class State {
public:
    void load() {
        if (loaded_) return;
        loaded_=true;
        detail::Settings saved{};
        if (detail::transfer(saved,false) && detail::valid(saved)) {data_=saved; return;}
        struct Legacy { uint8_t version,selected,target,init; Binding rows[2][4]; uint8_t crc; };
        Legacy old{};
        if (detail::transfer(old,false) && old.version==1 && old.selected<2 &&
            old.target<2 && old.init<=1 && old.crc==detail::check(old)) {
            select(1,1,0,0);
            for(int p=0;p<2;++p) for(int i=0;i<4;++i)
                if (!p || old.init) data_.profiles[p].rows[i]=old.rows[p][i];
            data_.selected=old.selected; data_.target=old.target;
            data_.check=detail::check(data_);
            if(!detail::valid(data_)) data_=detail::Settings{};
        }
    }
    uint8_t target() const { return data_.target; }
    bool groove() const { return data_.selected==1; }
    uint8_t profileId() const { return data_.selected; }
    uint8_t bank() const {return data_.bank;}
    int slot(unsigned row) const {return bank()*4+row%4;}
    void setBank(uint8_t b,bool persist=true) {
        if(b>=6 || b==bank()) return;
        disconnect(); data_.bank=b;
        if(persist) save();
    }
    const Binding& binding(unsigned row) const {return at(slot(row));}
    const Binding& at(unsigned row) const {
        static const detail::Profile empty{};
        return (fallback_ ? empty : data_.profiles[profileId()]).rows[row%24];
    }
    int armedRow() const { return armed_<0?-1:armed_%4; }
    bool waiting() const { return armed_>=0; }
    bool confirming() const { return waiting() && pending_.cc!=kNone; }
    bool masterLocked() const { return unlocked_==kNone; }
    int direction(unsigned row) const { return pickup_[slot(row)].direction; }
    const char* prompt() const {
        if (fallback_) return "NO PROFILE";
        if (confirming()) {
            if (pending_.param==kMaster) return conflict_>=0?"MOVE + MASTER? ENTER":"MASTER? ENTER";
            static constexpr const char* move[]={"MOVE K1? ENTER","MOVE K2? ENTER","MOVE K3? ENTER","MOVE K4? ENTER"};
            return conflict_>=0 ? move[conflict_%4] : "ENTER TO CONFIRM";
        }
        return waiting()?"WAITING FOR CC":(unsaved_?"UNSAVED":"");
    }
    void cancel() { armed_=-1; conflict_=-1; pending_=Binding{}; }
    void resetPickup() { for (auto& p:pickup_) p=Pickup{}; }
    void disconnect() {
        cancel();
        unlocked_=kNone;
        knownSources_=0;
        resetPickup();
    }
    void disconnectSource(uint8_t source) {
        if (source<1 || source>3) return;
        knownSources_ &= uint8_t(~(1u << source));
        if (waiting() && (!confirming() || pending_.source==source)) cancel();
        if (unlocked_!=kNone && at(unlocked_).source==source) {
            unlocked_=kNone;
            masterStamp_=0;
        }
        for (int i=0; i<24; ++i)
            if (at(i).source==source) pickup_[i]=Pickup{};
    }
    void session(uint8_t source,uint32_t generation) {
        if (source<1 || source>3) return;
        const auto bit=uint8_t(1u<<source);
        if ((knownSources_ & bit) && generations_[source]!=generation) disconnectSource(source);
        generations_[source]=generation;
        knownSources_ |= bit;
    }
    void setTarget(uint8_t t) {
        if (t>1 || t==target()) return;
        disconnect();
        data_.target=t;
        save();
    }
    void selectProjectProfile(uint8_t id) {
        disconnect();
        if (id>1) {
            data_.selected=0;
            fallback_=true;
        } else {
            fallback_=false;
            select(id,1,0,0);
        }
    }
    void setGroove(bool on,uint8_t source=1,uint8_t channel=0,uint8_t cable=0) {
        if (source<1 || source>3 || channel>15 || cable>15) return;
        disconnect();
        fallback_=false;
        select(on?1:0,source,channel,cable);
        // Explicitly reselecting GrooveFM can move factory controls from USB
        // to BLE. Leave learned overrides and the Master binding untouched.
        // A project recall never rewrites controller identities.
        if (on) {
            for (int i=0; i<11; ++i) {
                auto& b=edit(i);
                if (b.param!=defaults[i] || b.cc!=factoryCc[i]) continue;
                bool conflict=false;
                for (int j=0;j<24;++j)
                    if (j!=i && at(j).matches(source,cable,channel,b.cc)) conflict=true;
                if (!conflict) b={b.param,b.cc,source,channel,cable};
            }
        }
        save();
    }
    void setParam(unsigned row,uint8_t param) {
        if (fallback_ || row>=4 || param>=24 || binding(row).param==param) return;
        edit(slot(row))=Binding{param};
        disconnect();
        save();
    }
    void arm(unsigned row,uint32_t now,uint8_t param=kNone) {
        if (fallback_ || row>=4 || (param!=kNone && param>=24)) return;
        cancel();
        pending_.param=param==kNone ? binding(row).param : param;
        armed_=slot(row);
        since_=now;
    }
    void clear(unsigned row) {
        if (fallback_ || row>=4) return;
        edit(slot(row)).cc=kNone;
        disconnect();
        save();
    }
    void confirm() {
        if (!confirming()) return;
        if (conflict_>=0) edit(conflict_).cc=kNone;
        edit(armed_)=pending_;
        if (pending_.param==kMaster) {
            // Only one physical control may own Master per profile.
            for (int i=0;i<24;++i)
                if (i!=armed_ && at(i).param==kMaster) edit(i).cc=kNone;
            unlocked_=uint8_t(armed_);
            masterStamp_=0;
        } else if (armed_==unlocked_ || conflict_==unlocked_) {
            unlocked_=kNone;
        }
        resetPickup();
        cancel();
        save();
    }

    // Return true when a message belongs to Learn, including during pickup.
    // Read returns -1 for an unavailable parameter, otherwise MIDI units.
    template<class Read,class Apply>
    bool receive(uint8_t source,uint32_t generation,uint8_t cable,uint8_t channel,
                 uint8_t cc,uint8_t value,uint32_t stampUs,Read read,Apply apply) {
        if (source<1 || source>3 || cable>15 || channel>15 || !learnable(cc) ||
            value>127 || fallback_) return false;
        session(source,generation);
        int index=-1;
        for (int i=0;i<24;++i)
            if ((groove() || i/4==bank()) && at(i).matches(source,cable,channel,cc)) { index=i; break; }
        if (waiting()) {
            if (confirming() || (stampUs && int32_t(stampUs-since_)<=0)) return true;
            pending_={pending_.param,cc,source,channel,cable};
            conflict_=index==armed_ ? -1 : index;
            if (conflict_<0 && pending_.param!=kMaster) confirm();
            return true;
        }
        if (index<0) return false;
        if(groove()) data_.bank=index/4;
        const uint8_t param=at(index).param;
        if (param==kMaster && index!=unlocked_) return true;
        Pickup& p=pickup_[index];
        const int current=read(target(),param);
        if (current<0 || current>127) { p=Pickup{}; return true; }
        if (p.lastRead!=current) p=Pickup{};
        p.lastRead=current;
        if (!p.caught && (param==5 || param==7) && thirds(current)==thirds(value))
            p.caught=true;
        if (!p.caught) {
            const int diff=int(value)-current;
            if ((diff>1 || diff< -1) &&
                (!p.direction || (diff>0)==(p.direction<0))) {
                p.direction=diff>0 ? -1 : 1;
                return true;
            }
            p.direction=0;
            p.caught=true;
            if (param==kMaster) { masterStamp_=stampUs; return true; }
        }
        if (param==kMaster) {
            // At most four MIDI units per 20 ms. The first crossing above
            // arms the fader at the actual device level without a gain jump.
            if (stampUs && uint32_t(stampUs-masterStamp_)<20000) return true;
            masterStamp_=stampUs;
            if (int(value)>current+4) value=uint8_t(current+4);
            if (int(value)<current-4) value=uint8_t(current-4);
        }
        apply(target(),param,value);
        p.lastRead=read(target(),param);
        return true;
    }

private:
    struct Pickup { int lastRead=-1, direction=0; bool caught=false; };
    Binding& edit(unsigned row) { return data_.profiles[profileId()].rows[row]; }
    static constexpr uint8_t factoryCc[]={74,71,73,72,24,25,26,27,20,21,22};
    void select(uint8_t id,uint8_t src,uint8_t ch,uint8_t wire) {
        data_.selected=id;
        if (id==1 && !data_.initialised) {
            for (uint8_t i=0;i<11;++i) edit(i)={defaults[i],factoryCc[i],src,ch,wire};
            data_.initialised=1;
        }
    }
    void save() {
        data_.check=detail::check(data_);
        unsaved_=!detail::transfer(data_,true);
    }
    detail::Settings data_{};
    Pickup pickup_[24]{};
    Binding pending_{};
    int armed_=-1, conflict_=-1;
    uint8_t knownSources_=0, unlocked_=kNone;
    uint32_t since_=0, generations_[4]{}, masterStamp_=0;
    bool loaded_=false, unsaved_=false, fallback_=false;
};

inline State& state() {
    static State instance;
    instance.load();
    return instance;
}
}
