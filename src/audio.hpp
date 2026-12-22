#pragma once
#include "config.hpp"
#include <sapi.h>
#include <sapiddk.h>
#include <algorithm>
#include <cmath>

namespace bridge {
struct SkipSentences { long count; };
struct Output {
    ISpTTSEngineSite* site;
    USHORT volume=100;
    long rate=0;
    bool beforeAudio=false;
    void poll() {
        auto actions=site->GetActions();
        if (actions & SPVES_ABORT) throw HRESULT(S_OK);
        if (actions & SPVES_SKIP) {
            SPVSKIPTYPE type{};
            long count{};
            check(site->GetSkipInfo(&type,&count));
            if (beforeAudio && type==SPVST_SENTENCE && count>0) throw SkipSentences{count};
            check(site->CompleteSkip(0));
        }
        if (actions & SPVES_VOLUME) check(site->GetVolume(&volume));
        if (actions & SPVES_RATE) check(site->GetRate(&rate));
    }
    void write(const void* data,size_t bytes) {
        require(bytes%2==0);
        auto p=static_cast<const BYTE*>(data);
        while (bytes) {
            poll();
            short block[1024];
            auto n=ULONG(std::min(bytes,sizeof block));
            memcpy(block,p,n);
            for (ULONG i=0;i<n/2;++i) block[i]=short(block[i]*std::min<int>(100,volume)/100);
            ULONG done=0;
            check(site->Write(block,n,&done));
            if (!done || done>n || done%2) throw HRESULT(E_FAIL);
            beforeAudio=false;
            p+=done;
            bytes-=done;
        }
    }
};

// Buffer only the current read plus an incomplete header or sample.
class Decoder {
    enum Phase { Raw, Riff, Chunk, Format, Skip, Data, Pad } phase;
    std::vector<BYTE> buffer;
    Output& out;
    DWORD rate, left=0;
    uint64_t remaining=0;
    bool odd=false, formatted=false, played=false;
    static DWORD word(const BYTE* p) {
        DWORD n;
        memcpy(&n,p,4);
        return n;
    }
public:
    Decoder(const Config& cfg,Output& sink):phase(cfg.wav?Riff:Raw),out(sink),rate(cfg.rate){}
    void feed(const BYTE* data,size_t size) {
        buffer.insert(buffer.end(),data,data+size);
        size_t pos=0;
        while (pos<buffer.size()) {
            auto p=buffer.data()+pos;
            size_t n=buffer.size()-pos;
            if (phase==Raw && !played && !memcmp(p,"RIFF",std::min<size_t>(4,n))) {
                if (n<12) break;
                require(memcmp(p+8,"WAVE",4)!=0);
            }
            if (phase==Riff) {
                if (n<12) break;
                require(!memcmp(p,"RIFF",4) && !memcmp(p+8,"WAVE",4) && word(p+4)>=4);
                remaining=word(p+4)-4;
                pos+=12;
                phase=Chunk;
            } else if (phase==Chunk) {
                if (n<8) break;
                left=word(p+4);
                odd=(left&1)!=0;
                uint64_t total=uint64_t(left)+8+odd;
                require(total<=remaining);
                remaining-=total;
                phase=Skip;
                if (!memcmp(p,"fmt ",4)) {
                    require(!formatted && left>=16);
                    phase=Format;
                } else if (!memcmp(p,"data",4)) {
                    require(formatted && !odd);
                    phase=Data;
                }
                pos+=8;
                if (!left) phase=Chunk;
            } else if (phase==Format) {
                if (n<16) break;
                require(word(p)==0x00010001 && word(p+4)==rate && word(p+8)==rate*2 &&
                        word(p+12)==0x00100002);
                formatted=true;
                phase=Skip;
            } else if (phase==Pad) {
                ++pos;
                phase=Chunk;
            } else {
                if (phase!=Raw) n=std::min<size_t>(left,n);
                if (phase!=Skip) {
                    n-=n%2;
                    if (!n) break;
                    out.write(p,n);
                    played=true;
                }
                pos+=n;
                if (phase!=Raw && !(left-=DWORD(n))) phase=odd?Pad:Chunk;
            }
        }
        buffer.erase(buffer.begin(),buffer.begin()+pos);
    }
    void finish() {
        if (phase==Raw && !played && !buffer.empty() && buffer.size()%2==0) {
            out.write(buffer.data(),buffer.size());
            buffer.clear();
            played=true;
        }
        require(played && buffer.empty() && (phase==Raw || (phase==Chunk && !remaining)));
    }
};
}
