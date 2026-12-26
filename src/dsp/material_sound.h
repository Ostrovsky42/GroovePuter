#pragma once
#include "swappable_synth_voice.h"
#include <cstdio>
#include <cstring>
#include <new>

enum class SoundMode : uint8_t { Follow, Lock, Live };

// Allocated only after STORE or loading a project that already uses sounds.
// A slot address is an index, never authority: a recycled slot has a new id.
struct MaterialSounds {
    struct Patch {
        char name[13]{};
        SynthVoiceState state{};
    } bank[16]{};
    struct Part {
        uint32_t ids[256]{};
        uint8_t links[256]{};  // 0 = none, otherwise 1..16
        SoundMode mode{};
        int lastSlot{-1};
        uint32_t lastId{};
        uint16_t overrides{};
        SynthVoiceState manual{}, base{};
        std::unique_ptr<SwappableSynthVoice> pool[8];
        bool error{};
        int lookup(int slot, uint32_t id) const {
            return unsigned(slot) < 256 && id && id == ids[slot] ? int(links[slot])-1 : -1;
        }
        bool prepare(SynthEngineType type, float rate) {
            // A manual engine change can leave a duplicate in the pool.
            // Reclaim it on the control thread before preparing another type.
            unsigned seen = 0;
            for (auto& voice : pool) if (voice) {
                const auto bit = 1u << unsigned(voice->engineType());
                if (!voice->activeVoice() || (seen & bit)) voice.reset();
                else seen |= bit;
            }
            if (seen & (1u << unsigned(type))) return true;
            for (auto& voice : pool) if (!voice) {
                voice.reset(new (std::nothrow) SwappableSynthVoice(rate, type));
                return voice && voice->activeVoice() && voice->engineType()==type;
            }
            return false;
        }
    } parts[2];

    // Explicit hex fields, no dependence on ABI padding or float endianness.
    std::string encode() const {
        std::string out = "01";
        auto put = [&](unsigned x, int n) {
            while (n--) out += "0123456789ABCDEF"[(x >> (4*n)) & 15];
        };
        for (auto& p : bank) {
            put(p.state.paramCount,2);
            if (!p.state.paramCount) continue;
            put(unsigned(p.state.engineType),1);
            for (int i=0;i<12;++i) put(uint8_t(p.name[i]),2);
            for (int i=0;i<p.state.paramCount;++i)
                put(unsigned(std::clamp(p.state.params[i],0.f,1.f)*65535.f+.5f),4);
        }
        for (auto& part : parts) {
            put(unsigned(part.mode),1);
            for (int i=0;i<256;++i) if (part.links[i]) {
                put(part.links[i],2); put(i,2); put(part.ids[i],8);
            }
            put(0,2);
        }
        return out;
    }
    bool decode(const std::string& in, float rate) {
        size_t pos = 0;
        bool valid = true;
        auto get = [&](unsigned n) -> uint32_t {
            uint32_t value = 0;
            while (n--) {
                if (pos >= in.size()) { valid=false; return 0u; }
                const char c = in[pos++];
                if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'))) valid=false;
                value = (value << 4) | unsigned(c <= '9' ? c-'0' : c-'A'+10);
            }
            return value;
        };
        if (in.size()>8192 || get(2)!=1) return false;
        for (auto& p : bank) {
            p.state.paramCount=get(2);
            if (!p.state.paramCount) continue;
            const unsigned t=get(1);
            if (p.state.paramCount>16 || t>7 || t==3) return false;
            p.state.engineType=SynthEngineType(t);
            for (int i=0;i<12;++i) {
                const unsigned c=get(2);
                if (c && (c<32 || c>126)) return false;
                p.name[i]=char(c);
            }
            for (int i=0;i<p.state.paramCount;++i) p.state.params[i]=get(4)/65535.f;
        }
        for (auto& part : parts) {
            const auto mode=get(1);
            if (mode>2) return false;
            part.mode=SoundMode(mode);
            while (auto link=get(2)) {
                const unsigned slot=get(2);
                const auto id=get(8);
                if (!valid || !id || link>16 || !bank[link-1].state.paramCount ||
                    part.links[slot] || !part.prepare(bank[link-1].state.engineType,rate)) return false;
                part.ids[slot]=id;
                part.links[slot]=link;
            }
        }
        return valid && pos == in.size();
    }
};
