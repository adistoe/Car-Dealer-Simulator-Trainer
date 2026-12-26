// Minimal access to the reflection system of Unreal Engine 5.4 (Shipping).
// Classes, fields and functions are looked up by name at runtime, there are no
// hard-coded addresses. Use on the game's main thread only.
#pragma once
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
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
T& at(Obj o, size_t off) {
    return *(T*)(o + off);
}

// UObject
inline constexpr size_t O_CLASS = 0x10, O_NAME = 0x18, O_INDEX = 0x0C, O_FLAGS = 0x08;

// UField / UStruct / UFunction
inline constexpr size_t F_NEXT = 0x28, S_SUPER = 0x40, S_CHILDREN = 0x48, S_PROPS = 0x50, FN_PARMSIZE = 0xB6;

// FField / FProperty
inline constexpr size_t P_NEXT = 0x18, P_NAME = 0x20, P_SIZE = 0x34, P_FLAGS = 0x38, P_OFFSET = 0x44;

typedef void (*ProcessEvent_t)(Obj, Obj, void*);

struct Engine {
    uint8_t* objects = nullptr;  // FChunkedFixedUObjectArray
    uint8_t* names = nullptr;    // FNamePool
    ProcessEvent_t processEvent = nullptr;
    size_t typeData = 0;  // start of the type-specific data behind FProperty (0x70 or 0x78)
};

extern Engine g_engine;

inline int NumObjs() {
    return *(int32_t*)(g_engine.objects + 0x14);
}

inline uint8_t* ItemAt(int i) {
    uint8_t* chunk = (*(uint8_t***)g_engine.objects)[i >> 16];
    return chunk ? chunk + (size_t)(i & 0xFFFF) * 24 : nullptr;
}

inline bool ItemAlive(uint8_t* it) {
    // Item: Garbage (1<<21). Object: MirroredGarbage, BeginDestroyed, FinishDestroyed
    if (!it || !*(Obj*)it || (*(uint32_t*)(it + 8) & (1u << 21)))
        return false;
    return !(*(uint32_t*)(*(Obj*)it + 8) & 0x40018000u);
}

bool InObjectList(Obj o);

inline bool Alive(Obj o) {
    return o && InObjectList(o);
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

std::string NameStr(FName n);
bool NameIs(FName n, const char* s, size_t len);

inline bool NameIs(FName n, const char* s) {
    return NameIs(n, s, strlen(s));
}

inline FName NameOf(Obj o) {
    return at<FName>(o, O_NAME);
}

inline Obj ClassOf(Obj o) {
    return at<Obj>(o, O_CLASS);
}

bool IsAName(Obj o, const char* cls);

// Finds a property; prefix=true for Blueprint structs ("Durability_5_E5CE...").
Obj FindProp(Obj strct, const char* name, bool prefix = false);

Obj FindFunc(Obj cls, const char* name);

inline int PropOff(Obj p) {
    return at<int32_t>(p, P_OFFSET);
}

inline int PropSize(Obj p) {
    return at<int32_t>(p, P_SIZE);
}

bool BoolGet(Obj p, uint8_t* base);
void BoolSet(Obj p, uint8_t* base, bool v);

// Field of an object
template <class T>
bool Get(Obj o, const char* name, T& out) {
    Obj p = FindProp(ClassOf(o), name);
    if (!p || PropSize(p) != (int)sizeof(T))
        return false;
    out = at<T>(o, PropOff(p));
    return true;
}

template <class T>
bool Set(Obj o, const char* name, T v) {
    Obj p = FindProp(ClassOf(o), name);
    if (!p || PropSize(p) != (int)sizeof(T))
        return false;
    at<T>(o, PropOff(p)) = v;
    return true;
}

bool GetBool(Obj o, const char* name, bool& out);
bool SetBool(Obj o, const char* name, bool v);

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
            g_engine.processEvent(obj, fn, mem());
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
        keyProp = at<Obj>(mapProp, g_engine.typeData);
        valProp = at<Obj>(mapProp, g_engine.typeData + 8);
        int32_t* lay = (int32_t*)(mapProp + g_engine.typeData + 0x10);  // ValueOffset, HashNextId, HashIndex, Size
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

bool Readable(const void* p, size_t n);
bool Init(std::string& err);

// Determines the position of the type-specific data using a known native bool field.
bool Calibrate(Obj boolProp);

}  // namespace ue
