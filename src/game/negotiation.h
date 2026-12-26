// Negotiations with customers and sellers.
#pragma once
#include <cstdint>

#include "game/types.h"

namespace game {

struct NegotiationOut {
    bool open = false;
    int accepted = 0;
    double price = 0;
};

void TalkTick(const World& w, double f, bool buying, bool selling, NegotiationOut& out);

// Elements of a TArray of structs; the position of FArrayProperty::Inner differs between engine builds
Obj ArrayStruct(Obj prop, int& size);

void OnlineTick(const World& w, double f, bool buying, bool selling, NegotiationOut& out);

struct Rows {
    uint8_t* data = nullptr;
    int num = 0, size = 0;
    Obj type = nullptr;

    Rows(Obj prop, uint8_t* base) {
        if (!prop || PropSize(prop) != 16)
            return;
        type = ArrayStruct(prop, size);
        FArray& a = *(FArray*)(base + PropOff(prop));
        if (type && size > 0 && a.data && a.num < 10000) {
            data = a.data;
            num = a.num;
        }
    }

    template <class T>
    T* field(int row, const char* name) {
        Obj p = FindProp(type, name, true);
        return data && p && PropSize(p) == (int)sizeof(T) ? (T*)(data + (size_t)row * size + PropOff(p)) : nullptr;
    }
};

}  // namespace game
