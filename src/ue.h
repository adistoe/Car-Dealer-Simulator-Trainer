// Minimal access to the reflection system of Unreal Engine 5.4 (Shipping).
// Classes, fields and functions are looked up by name at runtime, there are no
// hard-coded addresses. Use on the game's main thread only.
#pragma once
#include <windows.h>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace ue {

typedef uint8_t* Obj;  // UObject*, UStruct*, UFunction*, FProperty* ...

struct FName {
    uint32_t id;
    uint32_t num;
};

struct FArray {
    uint8_t* data;
    int32_t num, max;
};

struct FString {
    const wchar_t* data;
    int32_t num, max;
};

struct FVector {
    double x, y, z;
};

template <class T>
static inline T& at(Obj o, size_t off) {
    return *(T*)(o + off);
}

// UObject
static const size_t O_CLASS = 0x10, O_NAME = 0x18, O_INDEX = 0x0C, O_FLAGS = 0x08;
// UField / UStruct / UFunction
static const size_t F_NEXT = 0x28, S_SUPER = 0x40, S_CHILDREN = 0x48, S_PROPS = 0x50, FN_PARMSIZE = 0xB6;
// FField / FProperty
static const size_t P_NEXT = 0x18, P_NAME = 0x20, P_SIZE = 0x34, P_FLAGS = 0x38, P_OFFSET = 0x44;

static uint8_t* g_objs;   // FChunkedFixedUObjectArray
static uint8_t* g_names;  // FNamePool
typedef void (*ProcessEvent_t)(Obj, Obj, void*);
static ProcessEvent_t g_processEvent;
static size_t g_ext;  // start of the type-specific data behind FProperty (0x70 or 0x78)

static inline int NumObjs() {
    return *(int32_t*)(g_objs + 0x14);
}

static inline uint8_t* ItemAt(int i) {
    uint8_t* chunk = (*(uint8_t***)g_objs)[i >> 16];
    return chunk ? chunk + (size_t)(i & 0xFFFF) * 24 : nullptr;
}

static inline bool ItemAlive(uint8_t* it) {
    // Item: Garbage (1<<21). Object: MirroredGarbage, BeginDestroyed, FinishDestroyed
    if (!it || !*(Obj*)it || (*(uint32_t*)(it + 8) & (1u << 21)))
        return false;
    return !(*(uint32_t*)(*(Obj*)it + 8) & 0x40018000u);
}

static bool Alive(Obj o) {
    if (!o)
        return false;
    int i = at<int32_t>(o, O_INDEX);
    if (i < 0 || i >= NumObjs())
        return false;
    uint8_t* it = ItemAt(i);
    return ItemAlive(it) && *(Obj*)it == o;
}

// Reference that can be checked later without touching a possibly freed object.
struct Weak {
    Obj o = nullptr;
    int index = -1;

    void set(Obj v) {
        o = v;
        index = v ? at<int32_t>(v, O_INDEX) : -1;
    }

    bool alive() const {
        if (!o || index < 0 || index >= NumObjs())
            return false;
        uint8_t* it = ItemAt(index);
        return it && *(Obj*)it == o && ItemAlive(it);
    }
};

static inline uint8_t* NameEntry(uint32_t id) {
    uint8_t* block = *(uint8_t**)(g_names + 0x10 + 8 * (size_t)(id >> 16));
    return block ? block + 2 * (size_t)(id & 0xFFFF) : nullptr;
}

static std::string NameStr(FName n) {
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

static bool NameIs(FName n, const char* s, size_t len) {  // case-insensitive, like the engine
    if (n.num) {                                          // "Box_1" is stored as "Box" with the number 2
        char end[16];
        size_t k = (size_t)snprintf(end, sizeof(end), "_%d", n.num - 1);
        if (k >= len || memcmp(s + len - k, end, k))
            return false;
        len -= k;
    }
    uint8_t* e = NameEntry(n.id);
    if (!e)
        return false;
    uint16_t h = *(uint16_t*)e;
    return !(h & 1) && (size_t)(h >> 6) == len && _strnicmp((char*)e + 2, s, len) == 0;
}

static inline bool NameIs(FName n, const char* s) {
    return NameIs(n, s, strlen(s));
}

static inline FName NameOf(Obj o) {
    return at<FName>(o, O_NAME);
}

static inline Obj ClassOf(Obj o) {
    return at<Obj>(o, O_CLASS);
}

static bool IsA(Obj o, Obj cls) {
    for (Obj c = ClassOf(o); c; c = at<Obj>(c, S_SUPER))
        if (c == cls)
            return true;
    return false;
}

static bool IsAName(Obj o, const char* cls) {
    for (Obj c = ClassOf(o); c; c = at<Obj>(c, S_SUPER))
        if (NameIs(NameOf(c), cls))
            return true;
    return false;
}

// Finds a property; prefix=true for Blueprint structs ("Durability_5_E5CE...").
static Obj FindProp(Obj strct, const char* name, bool prefix = false) {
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

static Obj FindFunc(Obj cls, const char* name) {
    for (Obj s = cls; s; s = at<Obj>(s, S_SUPER))
        for (Obj f = at<Obj>(s, S_CHILDREN); f; f = at<Obj>(f, F_NEXT))
            if (NameIs(NameOf(f), name))
                return f;
    return nullptr;
}

static inline int PropOff(Obj p) {
    return at<int32_t>(p, P_OFFSET);
}

static inline int PropSize(Obj p) {
    return at<int32_t>(p, P_SIZE);
}

static bool BoolGet(Obj p, uint8_t* base) {
    uint8_t* b = p + g_ext;  // FieldSize, ByteOffset, ByteMask, FieldMask
    return (base[PropOff(p) + b[1]] & b[3]) != 0;
}

static void BoolSet(Obj p, uint8_t* base, bool v) {
    uint8_t* b = p + g_ext;
    uint8_t& t = base[PropOff(p) + b[1]];
    t = (uint8_t)((t & ~b[3]) | (v ? b[2] : 0));
}

// Field of an object
template <class T>
static bool Get(Obj o, const char* name, T& out) {
    Obj p = FindProp(ClassOf(o), name);
    if (!p || PropSize(p) != (int)sizeof(T))
        return false;
    out = at<T>(o, PropOff(p));
    return true;
}

template <class T>
static bool Set(Obj o, const char* name, T v) {
    Obj p = FindProp(ClassOf(o), name);
    if (!p || PropSize(p) != (int)sizeof(T))
        return false;
    at<T>(o, PropOff(p)) = v;
    return true;
}

static bool GetBool(Obj o, const char* name, bool& out) {
    Obj p = FindProp(ClassOf(o), name);
    if (!p)
        return false;
    out = BoolGet(p, o);
    return true;
}

static bool SetBool(Obj o, const char* name, bool v) {
    Obj p = FindProp(ClassOf(o), name);
    if (!p)
        return false;
    BoolSet(p, o, v);
    return true;
}

// Function call through ProcessEvent. Nothing is called if the function or a parameter is missing.
struct Call {
    Obj obj, fn;
    std::vector<uint64_t> buf;
    bool ok;
    std::string err;

    Call(Obj o, const char* name) : obj(o), fn(nullptr), ok(false) {
        if (!o) {
            err = std::string(name) + ": no object";
            return;
        }
        fn = FindFunc(ClassOf(o), name);
        if (!fn) {
            err = std::string("Missing function: ") + name;
            return;
        }
        buf.assign(at<uint16_t>(fn, FN_PARMSIZE) / 8 + 4, 0);
        ok = true;
    }

    uint8_t* mem() { return (uint8_t*)buf.data(); }

    Obj param(const char* n) {
        if (!ok)
            return nullptr;
        Obj p = FindProp(fn, n);
        if (!p || !(at<uint64_t>(p, P_FLAGS) & 0x80) || PropOff(p) + PropSize(p) > at<uint16_t>(fn, FN_PARMSIZE)) {
            ok = false;
            err = "Missing parameter: " + NameStr(NameOf(fn)) + "." + n;
            return nullptr;
        }
        return p;
    }

    template <class T>
    Call& in(const char* n, T v) {
        Obj p = param(n);
        if (!p)
            return *this;
        if (PropSize(p) != (int)sizeof(T)) {
            ok = false;
            err = "Parameter type: " + NameStr(NameOf(fn)) + "." + n;
            return *this;
        }
        memcpy(mem() + PropOff(p), &v, sizeof(T));
        return *this;
    }

    Call& in(const char* n, bool v) {
        Obj p = param(n);
        if (p)
            BoolSet(p, mem(), v);
        return *this;
    }

    bool run() {
        if (ok)
            g_processEvent(obj, fn, mem());
        return ok;
    }

    template <class T>
    T out(const char* n) {
        T v{};
        Obj p = param(n);
        if (p && PropSize(p) == (int)sizeof(T))
            memcpy(&v, mem() + PropOff(p), sizeof(T));
        else
            ok = false;
        return v;
    }

    bool outBool(const char* n) {
        Obj p = param(n);
        return p && BoolGet(p, mem());
    }
};

// Reads a TMap
struct MapView {
    bool ok = false;
    Obj keyProp = nullptr, valProp = nullptr;
    std::vector<std::pair<uint8_t*, uint8_t*>> items;  // pointers to key and value

    MapView(Obj mapProp, uint8_t* base) {
        if (!mapProp || PropSize(mapProp) != 0x50)
            return;
        keyProp = at<Obj>(mapProp, g_ext);
        valProp = at<Obj>(mapProp, g_ext + 8);
        int32_t* lay = (int32_t*)(mapProp + g_ext + 0x10);  // ValueOffset, HashNextId, HashIndex, Size
        if (!keyProp || !valProp)
            return;
        int vo = lay[0], stride = lay[3];
        if (vo < PropSize(keyProp) || vo > PropSize(keyProp) + 16 || lay[1] < vo + PropSize(valProp) ||
            lay[1] > vo + PropSize(valProp) + 8 || lay[2] != lay[1] + 4 || stride < lay[2] + 4 || stride > lay[2] + 20)
            return;
        ok = true;
        uint8_t* m = base + PropOff(mapProp);
        FArray& d = *(FArray*)m;
        if (!d.data)
            return;
        uint32_t* sec = *(uint32_t**)(m + 0x20);
        uint32_t* bits = sec ? sec : (uint32_t*)(m + 0x10);
        int nbits = *(int32_t*)(m + 0x28);
        for (int i = 0; i < d.num && i < nbits; i++)
            if (bits[i >> 5] >> (i & 31) & 1)
                items.push_back({d.data + (size_t)i * stride, d.data + (size_t)i * stride + vo});
    }
};

// ------------------------------------------------------------------ Entry points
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

static bool Readable(const void* p, size_t n) {
    std::vector<uint8_t> tmp(n);
    SIZE_T got = 0;
    return ReadProcessMemory(GetCurrentProcess(), p, tmp.data(), n, &got) && got == n;
}

static bool Init(std::string& err) {
    uint8_t* base = (uint8_t*)GetModuleHandleW(nullptr);
    auto* nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    auto* sec = IMAGE_FIRST_SECTION(nt);
    uint8_t* t = nullptr;
    size_t n = 0;
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++)
        if (!strncmp((char*)sec[i].Name, ".text", 6)) {
            t = base + sec[i].VirtualAddress;
            n = sec[i].Misc.VirtualSize;
        }
    if (!t) {
        err = "Code section not found";
        return false;
    }
    g_objs = MostCommon(t, n, "48 8B 05 ? ? ? ? 48 8B 0C C8 48 8D 04 D1", 20);
    if (!g_objs) {
        err = "Object list not found";
        return false;
    }
    g_names = MostCommon(t, n, "48 8D 0D ? ? ? ? E8 ? ? ? ? C6 05 ? ? ? ? 01", 3);
    if (!g_names) {
        err = "Name table not found";
        return false;
    }
    if (!Readable(g_objs, 0x20) || NumObjs() < 1000 || NumObjs() > 20000000 || !Readable(*(void**)g_objs, 8)) {
        err = "Object list not plausible";
        return false;
    }
    if (!Readable(g_names, 0x18) || !Readable(*(void**)(g_names + 0x10), 64) || NameStr(FName{0, 0}) != "None") {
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
    if (!Readable(vt, 0x60 * 8)) {
        err = "Vtable not plausible";
        return false;
    }
    int hits = 0;
    Scan(t, n, "40 55 56 57 41 54 41 55 41 56 41 57 48 81 EC ? ? ? ? 48 8D 6C 24 ? 48 89 9D", [&](uint8_t* m) {
        for (int i = 0x40; i < 0x58; i++)
            if (vt[i] == m) {
                g_processEvent = (ProcessEvent_t)(void*)m;
                hits++;
                break;
            }
    });
    if (hits != 1) {
        g_processEvent = nullptr;
        err = "ProcessEvent is ambiguous (" + std::to_string(hits) + ")";
        return false;
    }
    return true;
}

// Determines the position of the type-specific data using a known native bool field.
static bool Calibrate(Obj boolProp) {
    static const uint8_t want[4] = {1, 0, 1, 0xFF};
    for (size_t o : {(size_t)0x70, (size_t)0x78})
        if (!memcmp(boolProp + o, want, 4)) {
            g_ext = o;
            return true;
        }
    return false;
}

}  // namespace ue
