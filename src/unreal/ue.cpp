#include "unreal/ue.h"

#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace ue {

Engine g_engine;

bool InObjectList(Obj o) {
    int i = at<int32_t>(o, O_INDEX);
    if (i < 0 || i >= NumObjs())
        return false;
    uint8_t* it = ItemAt(i);
    return ItemAlive(it) && *(Obj*)it == o;
}

static inline uint8_t* NameEntry(uint32_t id) {
    uint8_t* block = *(uint8_t**)(g_engine.names + 0x10 + 8 * (size_t)(id >> 16));
    return block ? block + 2 * (size_t)(id & 0xFFFF) : nullptr;
}

std::string NameStr(FName n) {
    uint8_t* e = NameEntry(n.id);
    if (!e)
        return "";
    uint16_t h = *(uint16_t*)e;
    int len = h >> 6;
    std::string s;
    if (h & 1)
        for (int i = 0; i < len; i++) {
            wchar_t c = ((wchar_t*)(e + 2))[i];
            s += c < 128 ? (char)c : '?';
        }
    else
        s.assign((char*)e + 2, len);
    if (n.num)
        s += "_" + std::to_string(n.num - 1);
    return s;
}

bool NameIs(FName n, const char* s, size_t len) {  // case-insensitive, like the engine
    if (n.num) {                                   // "Box_1" is stored as "Box" with the number 2
        char end[16];
        size_t k = (size_t)snprintf(end, sizeof(end), "_%d", n.num - 1);
        if (k >= len || memcmp(s + len - k, end, k) != 0)
            return false;
        len -= k;
    }
    uint8_t* e = NameEntry(n.id);
    if (!e)
        return false;
    uint16_t h = *(uint16_t*)e;
    return !(h & 1) && (size_t)(h >> 6) == len && _strnicmp((char*)e + 2, s, len) == 0;
}

bool IsAName(Obj o, const char* cls) {
    for (Obj c = ClassOf(o); c; c = at<Obj>(c, S_SUPER))
        if (NameIs(NameOf(c), cls))
            return true;
    return false;
}

Obj FindProp(Obj strct, const char* name, bool prefix) {
    size_t len = strlen(name);
    for (Obj s = strct; s; s = at<Obj>(s, S_SUPER))
        for (Obj p = at<Obj>(s, S_PROPS); p; p = at<Obj>(p, P_NEXT)) {
            FName n = at<FName>(p, P_NAME);
            if (prefix) {
                std::string ps = NameStr(n);
                if (ps.size() > len && ps[len] == '_' && !_strnicmp(ps.c_str(), name, len))
                    return p;
            }
            if (NameIs(n, name, len))
                return p;
        }
    return nullptr;
}

Obj FindFunc(Obj cls, const char* name) {
    for (Obj s = cls; s; s = at<Obj>(s, S_SUPER))
        for (Obj f = at<Obj>(s, S_CHILDREN); f; f = at<Obj>(f, F_NEXT))
            if (NameIs(NameOf(f), name))
                return f;
    return nullptr;
}

bool BoolGet(Obj p, uint8_t* base) {
    uint8_t* b = p + g_engine.typeData;  // FieldSize, ByteOffset, ByteMask, FieldMask
    return (base[PropOff(p) + b[1]] & b[3]) != 0;
}

void BoolSet(Obj p, uint8_t* base, bool v) {
    uint8_t* b = p + g_engine.typeData;
    uint8_t& t = base[PropOff(p) + b[1]];
    t = (uint8_t)((t & ~b[3]) | (v ? b[2] : 0));
}

bool GetBool(Obj o, const char* name, bool& out) {
    Obj p = FindProp(ClassOf(o), name);
    if (!p)
        return false;
    out = BoolGet(p, o);
    return true;
}

bool SetBool(Obj o, const char* name, bool v) {
    Obj p = FindProp(ClassOf(o), name);
    if (!p)
        return false;
    BoolSet(p, o, v);
    return true;
}

struct Pat {
    std::vector<int> b;

    Pat(const char* s) {
        while (*s) {
            if (*s == ' ') {
                s++;
                continue;
            }
            if (*s == '?') {
                b.push_back(-1);
                while (*s == '?')
                    s++;
            } else {
                b.push_back((int)strtol(s, (char**)&s, 16));
            }
        }
    }
};

template <class F>
static void Scan(uint8_t* t, size_t n, const char* pat, F f) {
    Pat p(pat);
    size_t L = p.b.size();
    for (uint8_t *c = t, *e = t + n - L; c < e;) {
        c = (uint8_t*)memchr(c, p.b[0], e - c);
        if (!c)
            return;
        size_t i = 1;
        while (i < L && (p.b[i] < 0 || p.b[i] == c[i]))
            i++;
        if (i == L)
            f(c);
        c++;
    }
}

static uint8_t* MostCommon(uint8_t* t, size_t n, const char* pat, int minCount) {
    std::map<uint8_t*, int> c;
    Scan(t, n, pat, [&](uint8_t* m) { c[m + 7 + *(int32_t*)(m + 3)]++; });
    uint8_t* best = nullptr;
    int bn = 0;
    for (auto& k : c)
        if (k.second > bn) {
            bn = k.second;
            best = k.first;
        }
    return bn >= minCount ? best : nullptr;
}

bool Readable(const void* p, size_t n) {
    std::vector<uint8_t> tmp(n);
    SIZE_T got = 0;
    return ReadProcessMemory(GetCurrentProcess(), p, tmp.data(), n, &got) && got == n;
}

bool Init(std::string& err) {
    uint8_t* base = (uint8_t*)GetModuleHandleW(nullptr);
    auto* nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    auto* sec = IMAGE_FIRST_SECTION(nt);
    uint8_t* t = nullptr;
    size_t n = 0;
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++)
        if (!strncmp((char*)sec[i].Name, ".text", sizeof(sec[i].Name))) {
            t = base + sec[i].VirtualAddress;
            n = sec[i].Misc.VirtualSize;
        }
    if (!t) {
        err = "Code section not found";
        return false;
    }
    g_engine.objects = MostCommon(t, n, "48 8B 05 ? ? ? ? 48 8B 0C C8 48 8D 04 D1", 20);
    if (!g_engine.objects) {
        err = "Object list not found";
        return false;
    }
    g_engine.names = MostCommon(t, n, "48 8D 0D ? ? ? ? E8 ? ? ? ? C6 05 ? ? ? ? 01", 3);
    if (!g_engine.names) {
        err = "Name table not found";
        return false;
    }
    if (!Readable(g_engine.objects, 0x20) || NumObjs() < 1000 || NumObjs() > 20000000 ||
        !Readable(*(void**)g_engine.objects, 8)) {
        err = "Object list not plausible";
        return false;
    }
    if (!Readable(g_engine.names, 0x18) || !Readable(*(void**)(g_engine.names + 0x10), 64) ||
        NameStr(FName{0, 0}) != "None") {
        err = "Name table not plausible";
        return false;
    }
    // ProcessEvent: the match must be part of the vtable of a real UObject.
    Obj probe = nullptr;
    for (int i = 0; i < 200 && !probe; i++) {
        uint8_t* it = ItemAt(i);
        if (ItemAlive(it))
            probe = *(Obj*)it;
    }
    if (!probe || !Readable(probe, 0x30)) {
        err = "No readable object";
        return false;
    }
    void** vt = *(void***)probe;
    if (!Readable(vt, 0x60 * sizeof(void*))) {
        err = "Vtable not plausible";
        return false;
    }
    int hits = 0;
    Scan(t, n, "40 55 56 57 41 54 41 55 41 56 41 57 48 81 EC ? ? ? ? 48 8D 6C 24 ? 48 89 9D", [&](uint8_t* m) {
        for (int i = 0x40; i < 0x58; i++)
            if (vt[i] == m) {
                g_engine.processEvent = (ProcessEvent_t)(void*)m;
                hits++;
                break;
            }
    });
    if (hits != 1) {
        g_engine.processEvent = nullptr;
        err = "ProcessEvent is ambiguous (" + std::to_string(hits) + ")";
        return false;
    }
    return true;
}

bool Calibrate(Obj boolProp) {
    static const uint8_t want[4] = {1, 0, 1, 0xFF};
    for (size_t o : {(size_t)0x70, (size_t)0x78})
        if (!memcmp(boolProp + o, want, 4)) {
            g_engine.typeData = o;
            return true;
        }
    return false;
}

}  // namespace ue
