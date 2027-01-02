#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace telegraph {

constexpr size_t MAX_TEXT_BYTES = 16384;
constexpr float PULSE_SEC = 0.001f;
constexpr uint32_t IDLE = 0xffffffffu;

enum Tag : uint8_t { TAG_FIGS = 1, TAG_LTRS = 2, TAG_CR = 3, TAG_LF = 4 };
struct Frame { uint8_t code, tag; };
struct Segment {
    uint8_t ticks;       // 1/3 signal; 1/3/7 gap
    uint8_t tag;         // character shown on display
    uint8_t pattern;     // dash=1, bit 0 is first element
    uint8_t count;
    uint8_t element;
    bool high;
};
struct Program {
    std::vector<Frame> frames;
    std::vector<Segment> segments;
    size_t substitutions = 0;
    Program* retiredNext = nullptr;
};

// UTF-8 decoding and useful transliterations for pasted Spanish/European text.
// Unknown characters become '?' rather than silently vanishing.
inline uint32_t nextCodepoint(const std::string& s, size_t& i) {
    unsigned char a = static_cast<unsigned char>(s[i++]);
    if (a < 128) return a;
    unsigned n = a >= 0xf0 && a <= 0xf4 ? 3 : a >= 0xe0 && a <= 0xef ? 2 : a >= 0xc2 && a <= 0xdf ? 1 : 0;
    if (!n || i+n>s.size()) return 0xfffd;
    uint32_t cp = a & (0x7fu >> (n+1));
    for (unsigned j=0; j<n; ++j) {
        auto b=static_cast<unsigned char>(s[i]);
        if ((b&0xc0)!=0x80) return 0xfffd;
        ++i;
        cp=(cp<<6)|(b&0x3f);
    }
    return cp;
}
inline char normalize(uint32_t cp) {
    if (cp >= 'a' && cp <= 'z') return static_cast<char>(cp-'a'+'A');
    if (cp < 128) return static_cast<char>(cp);
    if (cp==0xa0) return ' ';
    if (cp==0x2018 || cp==0x2019 || cp==0x02bc) return '\'';
    if (cp==0x201c || cp==0x201d) return '"';
    if (cp==0x2013 || cp==0x2014 || cp==0x2212) return '-';
    if (cp==0x00d7) return 'X';
    switch(cp) {
    case 0xc0: case 0xc1: case 0xc2: case 0xc3: case 0xc4: case 0xc5:
    case 0xe0: case 0xe1: case 0xe2: case 0xe3: case 0xe4: case 0xe5: return 'A';
    case 0xc7: case 0xe7: return 'C';
    case 0xc8: case 0xc9: case 0xca: case 0xcb:
    case 0xe8: case 0xe9: case 0xea: case 0xeb: return 'E';
    case 0xcc: case 0xcd: case 0xce: case 0xcf:
    case 0xec: case 0xed: case 0xee: case 0xef: return 'I';
    case 0xd1: case 0xf1: return 'N';
    case 0xd2: case 0xd3: case 0xd4: case 0xd5: case 0xd6:
    case 0xf2: case 0xf3: case 0xf4: case 0xf5: case 0xf6: return 'O';
    case 0xd9: case 0xda: case 0xdb: case 0xdc:
    case 0xf9: case 0xfa: case 0xfb: case 0xfc: return 'U';
    case 0xdd: case 0xfd: case 0xff: return 'Y';
    default: return '?';
    }
}
inline std::string limitText(std::string s) {
    if (s.size()<=MAX_TEXT_BYTES) return s;
    size_t cut=MAX_TEXT_BYTES;
    while (cut && (static_cast<unsigned char>(s[cut]) & 0xc0)==0x80) --cut;
    s.resize(cut);
    return s;
}

// ITU S.1 ITA2 numeric codes, serial order is LSB first.
// F/G figure slots are national extensions for ! and &, respectively.
inline int baudotLetter(char c) {
    static const uint8_t codes[] = {
        3,25,14,9,1,13,26,20,6,11,15,18,28,12,24,22,23,10,5,16,7,30,19,29,21,17
    };
    return c>='A' && c<='Z' ? codes[c-'A'] : -1;
}
inline int baudotFigure(char c) {
    switch(c) {
    case '0':return 22; case '1':return 23; case '2':return 19;
    case '3':return 1; case '4':return 10; case '5':return 16;
    case '6':return 21; case '7':return 7; case '8':return 6; case '9':return 24;
    case '-':return 3; case '?':return 25; case ':':return 14;
    case '\'':return 5; case '(':return 15; case ')':return 18;
    case '.':return 28; case ',':return 12; case '=':return 30;
    case '/':return 29; case '+':return 17; case '!':return 13; case '&':return 26;
    default:return -1;
    }
}
inline Program* encodeBaudot(const std::string& source) {
    auto* p = new Program;
    bool figures=false;
    auto shift = [&](bool f) {
        if (figures==f) return;
        p->frames.push_back({static_cast<uint8_t>(f?27:31), static_cast<uint8_t>(f?TAG_FIGS:TAG_LTRS)});
        figures=f;
    };
    for(size_t i=0; i<source.size();) {
        uint32_t cp=nextCodepoint(source,i);
        char c=normalize(cp);
        if(c=='?' && cp!='?') ++p->substitutions;
        if(c==' ' || c=='\t') {p->frames.push_back({4,' '}); continue;}
        if(c=='\r') {p->frames.push_back({8,TAG_CR}); continue;}
        if(c=='\n') {
            // LF, with CR as a teleprinter line break if not already present.
            if (p->frames.empty() || p->frames.back().tag!=TAG_CR) p->frames.push_back({8,TAG_CR});
            p->frames.push_back({2,TAG_LF}); continue;
        }
        int code=baudotLetter(c);
        if(code>=0) {shift(false); p->frames.push_back({static_cast<uint8_t>(code),static_cast<uint8_t>(c)}); continue;}
        code=baudotFigure(c);
        if(code<0) {c='?'; code=25; ++p->substitutions;}
        shift(true);
        p->frames.push_back({static_cast<uint8_t>(code),static_cast<uint8_t>(c)});
    }
    // Always return a FIGS-ending text to LTRS for a self-consistent cyclic stream.
    if(figures) shift(false);
    return p;
}

inline const char* morse(char c) {
    static const char* letters[] = {
        ".-","-...","-.-.","-..",".","..-.","--.","....","..",".---",
        "-.-",".-..","--","-.","---",".--.","--.-",".-.","...","-",
        "..-","...-",".--","-..-","-.--","--.."
    };
    static const char* digits[] = {
        "-----",".----","..---","...--","....-",".....","-....","--...","---..","----."
    };
    if(c>='A'&&c<='Z') return letters[c-'A'];
    if(c>='0'&&c<='9') return digits[c-'0'];
    switch(c) {
    case '.':return ".-.-.-"; case ',':return "--..--"; case ':':return "---...";
    case '?':return "..--.."; case '\'':return ".----."; case '-':return "-....-";
    case '/':return "-..-."; case '(':return "-.--."; case ')':return "-.--.-";
    case '"':return ".-..-."; case '=':return "-...-"; case '+':return ".-.-.";
    case '@':return ".--.-."; case '!':return "-.-.--"; case '&':return ".-...";
    case ';':return "-.-.-."; case '_':return "..--.-"; case '$':return "...-..-";
    default:return nullptr;
    }
}
inline Program* encodeMorse(const std::string& source) {
    auto* p=new Program;
    bool wordGap=false;
    bool haveSignal=false;
    uint8_t previousTag=0;
    for(size_t i=0;i<source.size();) {
        uint32_t cp=nextCodepoint(source,i);
        char c=normalize(cp);
        if(c==' '||c=='\t'||c=='\n'||c=='\r') {if(haveSignal) wordGap=true;continue;}
        if (c=='?' && cp!='?') ++p->substitutions;
        const char* pattern=morse(c);
        if(!pattern) {pattern=morse('?');c='?';++p->substitutions;}
        if(haveSignal) p->segments.push_back({static_cast<uint8_t>(wordGap?7:3),previousTag,0,0,0,false});
        wordGap=false;
        haveSignal=true;
        previousTag=static_cast<uint8_t>(c);
        uint8_t mask=0,count=0;
        while(pattern[count]) {if(pattern[count]=='-') mask|=static_cast<uint8_t>(1u<<count);++count;}
        for(uint8_t j=0;j<count;++j) {
            if(j) p->segments.push_back({1,static_cast<uint8_t>(c),mask,count,j,false});
            p->segments.push_back({static_cast<uint8_t>((mask&(1u<<j))?3:1),static_cast<uint8_t>(c),mask,count,j,true});
        }
    }
    if(haveSignal) p->segments.push_back({7,previousTag,0,0,0,false});  // loop-boundary word gap
    return p;
}

inline float effectiveGate(float knob, float cv, float amount) {
    return std::max(.01f,std::min(1.f,knob+cv*amount*.1f));
}
inline bool bitAt(const Program& p, size_t bit) {
    return (p.frames[bit/5].code & (1u<<(bit%5)))!=0;
}

struct BaudotTick {
    bool valid=false, high=false, hold=false;
    uint8_t code=0,tag=0,bit=0;
};
struct BaudotTransport {
    size_t next=0;
    bool started=false;
    void reset(){next=0;started=false;}
    bool boundary(const Program& p) const {return started && next>=p.frames.size()*5;}
    BaudotTick advance(const Program& p,bool tie,bool tieAcrossLoop=true) {
        const size_t size=p.frames.size()*5;
        if(!size){reset();return {};}
        if(next>=size)next=0;
        size_t idx=next++;
        const Frame& f=p.frames[idx/5];
        bool high=bitAt(p,idx);
        bool hold=tie && high && ((next<size && bitAt(p,next)) || (next==size && tieAcrossLoop && bitAt(p,0)));
        started=true;
        return {true,high,hold,f.code,f.tag,static_cast<uint8_t>(idx%5)};
    }
};

struct MorseTick {
    bool valid=false, high=false, trigger=false,dash=false;
    Segment segment{};
    int elapsed=0,total=0;
};
struct MorseTransport {
    size_t next=0;
    int remaining=0,total=0;
    Segment current{};
    bool started=false;
    void reset(){next=0;remaining=0;total=0;current={};started=false;}
    bool boundary(const Program& p) const {return started && remaining==0 && next>=p.segments.size();}
    MorseTick advance(const Program& p) {
        if(p.segments.empty()){reset();return {};}
        bool entry=false;
        if(remaining>0) --remaining;
        else {
            if(next>=p.segments.size())next=0;
            current=p.segments[next++];
            total=current.ticks;
            remaining=total-1;
            entry=true;
        }
        started=true;
        return {true,current.high,entry&&current.high,current.high&&current.ticks==3,current,total-remaining,total};
    }
};

// Single producer (UI/patch load, serialized by module's text mutex),
// single consumer (audio thread). No allocations, deletion, or locks in audio.
struct Mailbox {
    Program* active=nullptr;  // audio-thread owned
    std::atomic<Program*> pending{nullptr};
    std::atomic<Program*> retired{nullptr};
    Mailbox()=default;
    Mailbox(const Mailbox&)=delete;
    Mailbox& operator=(const Mailbox&)=delete;
    void collect() {
        auto* p=retired.exchange(nullptr,std::memory_order_acq_rel);
        while(p){auto* next=p->retiredNext;delete p;p=next;}
    }
    void publish(Program* p) {
        delete pending.exchange(p,std::memory_order_acq_rel);
        collect();
    }
    bool hasPending() const {return pending.load(std::memory_order_acquire)!=nullptr;}
    void apply() {
        auto* p=pending.exchange(nullptr,std::memory_order_acq_rel);
        if(!p)return;
        auto* previous=active;
        active=p;
        if(previous){
            auto* head=retired.load(std::memory_order_relaxed);
            do {previous->retiredNext=head;} while(!retired.compare_exchange_weak(head,previous,std::memory_order_release,std::memory_order_relaxed));
        }
    }
    ~Mailbox() {
        delete active;
        delete pending.exchange(nullptr);
        collect();
    }
};

} // namespace telegraph

