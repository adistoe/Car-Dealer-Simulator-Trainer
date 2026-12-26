#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "check.h"
#include "unreal/ue.h"

// A name table with one block, built like the one of the engine.
struct FakeNames {
    std::vector<uint16_t> block = std::vector<uint16_t>(256);
    std::vector<uint8_t*> pool = std::vector<uint8_t*>(3);
    uint32_t used = 0;
    uint8_t* before = ue::g_engine.names;

    FakeNames() {
        pool[2] = (uint8_t*)block.data();
        ue::g_engine.names = (uint8_t*)pool.data();
    }

    ~FakeNames() { ue::g_engine.names = before; }

    FakeNames(const FakeNames&) = delete;
    FakeNames& operator=(const FakeNames&) = delete;

    ue::FName add(const std::string& s, uint32_t num = 0) {
        uint32_t id = used;
        block[id] = (uint16_t)(s.size() << 6);
        memcpy(&block[id + 1], s.data(), s.size());
        used += 1 + (uint32_t)(s.size() + 1) / 2;
        return {id, num};
    }
};

TEST(unreal, names) {
    FakeNames names;
    ue::FName none = names.add("None"), box = names.add("Box", 2);
    EQUAL(ue::NameStr(none), "None");
    EQUAL(ue::NameStr(box), "Box_1");
    CHECK(ue::NameIs(none, "none"));  // case-insensitive
    CHECK(!ue::NameIs(none, "Non"));
    CHECK(ue::NameIs(box, "Box_1"));
    CHECK(!ue::NameIs(box, "Box"));
    CHECK(!ue::NameIs(box, "Box_2"));
    CHECK(!ue::NameIs(box, "_1"));
}

TEST(unreal, bool_fields) {
    size_t before = ue::g_engine.typeData;
    alignas(8) uint8_t prop[0x80] = {}, object[16] = {};
    *(int32_t*)(prop + ue::P_OFFSET) = 4;
    const uint8_t native[4] = {1, 0, 1, 0xFF};
    memcpy(prop + 0x78, native, 4);
    CHECK(ue::Calibrate(prop));
    EQUAL(ue::g_engine.typeData, (size_t)0x78);

    const uint8_t bit[4] = {1, 1, 4, 4};  // third bit of the second byte
    memcpy(prop + 0x78, bit, 4);
    object[5] = 0xF0;
    CHECK(!ue::BoolGet(prop, object));
    ue::BoolSet(prop, object, true);
    CHECK(ue::BoolGet(prop, object));
    EQUAL((int)object[5], 0xF4);  // the other bits stay
    ue::BoolSet(prop, object, false);
    EQUAL((int)object[5], 0xF0);
    CHECK(!ue::Calibrate(prop));
    ue::g_engine.typeData = before;
}
