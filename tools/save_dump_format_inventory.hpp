#ifndef FARLANDS_TOOLS_SAVE_DUMP_FORMAT_INVENTORY_HPP
#define FARLANDS_TOOLS_SAVE_DUMP_FORMAT_INVENTORY_HPP

// The inventory half of the save digest: the v3 dictionary walk, the
// `inventory ...` header line and the `slot ...` lines. Included INSIDE
// `namespace save_dump` by save_dump_format.hpp at the point the section
// used to sit, so it relies on that header's includes and on the crc32 /
// read_u32 / fmt helpers defined above it; it is not meant to be included
// anywhere else.

// Where an inventory file's slot body starts and, for version 3, the id->name
// dictionary between the version and the body. False when either is truncated.
inline bool inventory_slots_at(const std::vector<uint8_t>& bytes, size_t& slots_at,
                               std::vector<std::pair<uint32_t, std::string>>& dict) {
    slots_at = 8;
    dict.clear();
    if (bytes.size() < 8) return false;
    const uint32_t version = read_u32(bytes.data() + 4);
    if (version != 3) return version == 1 || version == 2;
    if (bytes.size() < slots_at + 4) return false;
    const uint32_t dict_count = read_u32(bytes.data() + slots_at);
    slots_at += 4;
    for (uint32_t i = 0; i < dict_count; ++i) {
        if (slots_at + 6 > bytes.size()) return false;
        const uint32_t old_id = read_u32(bytes.data() + slots_at);
        const uint16_t name_len = static_cast<uint16_t>(bytes[slots_at + 4] |
                                                       (bytes[slots_at + 5] << 8));
        slots_at += 6;
        if (slots_at + name_len > bytes.size()) return false;
        dict.emplace_back(old_id,
            std::string(reinterpret_cast<const char*>(bytes.data() + slots_at), name_len));
        slots_at += name_len;
    }
    return true;
}

// `inventory ...` one line plus one `slot ...` line per filled slot, in slot order.
inline std::string format_inventory(const std::vector<uint8_t>& bytes) {
    if (bytes.size() < 8) {
        return fmt("inventory error=shorter_than_8 bytes=%zu", bytes.size());
    }
    const uint32_t magic = read_u32(bytes.data());
    const uint32_t version = read_u32(bytes.data() + 4);
    if (magic != 0x494E5645u) {
        return fmt("inventory error=bad_magic magic=0x%08X bytes=%zu", magic, bytes.size());
    }
    constexpr size_t kHotbar = 9;
    constexpr size_t kSlots = 27;
    const size_t body = (kHotbar + kSlots) * 8 + 4;
    if (version != 1 && version != 2 && version != 3) {
        return fmt("inventory error=unknown_version version=%u bytes=%zu", version, bytes.size());
    }
    size_t slots_at = 0;
    std::vector<std::pair<uint32_t, std::string>> dict;
    if (!inventory_slots_at(bytes, slots_at, dict)) {
        return fmt("inventory error=truncated version=%u bytes=%zu", version, bytes.size());
    }
    if (bytes.size() < slots_at + body || (version >= 2 && bytes.size() < slots_at + body + 4)) {
        return fmt("inventory error=truncated version=%u bytes=%zu", version, bytes.size());
    }
    uint32_t stored_crc = 0;
    bool crc_ok = true;
    if (version >= 2) {
        stored_crc = read_u32(bytes.data() + slots_at + body);
        crc_ok = crc32(bytes.data(), slots_at + body) == stored_crc;
    }
    const uint32_t selected = read_u32(bytes.data() + slots_at + body - 4);
    return fmt("inventory magic=INVE version=%u selected=%u crc=%s crc_ok=%s bytes=%zu",
               version, selected, version >= 2 ? fmt("0x%08X", stored_crc).c_str() : "none",
               crc_ok ? "yes" : "no", bytes.size());
}

// The `slot ...` lines for format_inventory, in slot order, filled slots only. A
// v3 slot prints the NAME its dictionary gives the id, like the edit lines do.
inline std::string format_inventory_slots(const std::vector<uint8_t>& bytes) {
    std::string out;
    constexpr size_t kHotbar = 9;
    constexpr size_t kSlots = 27;
    const size_t body = (kHotbar + kSlots) * 8 + 4;
    size_t slots_at = 0;
    std::vector<std::pair<uint32_t, std::string>> dict;
    if (bytes.size() < 8 || !inventory_slots_at(bytes, slots_at, dict)) return out;
    const uint32_t version = read_u32(bytes.data() + 4);
    if (bytes.size() < slots_at + body) return out;
    for (size_t i = 0; i < kHotbar + kSlots; ++i) {
        const uint32_t id = read_u32(bytes.data() + slots_at + i * 8);
        const uint32_t count = read_u32(bytes.data() + slots_at + i * 8 + 4);
        if (id == 0 && count == 0) continue;
        std::string token = fmt("id=%u", id);
        if (version == 3 && id != 0) {
            for (const auto& pair : dict) {
                if (pair.first == id && !pair.second.empty()) {
                    token = "name=" + pair.second;
                    break;
                }
            }
        }
        out += fmt("slot %s %zu %s count=%u\n", i < kHotbar ? "hotbar" : "bag",
                   i < kHotbar ? i : i - kHotbar, token.c_str(), count);
    }
    return out;
}

#endif // FARLANDS_TOOLS_SAVE_DUMP_FORMAT_INVENTORY_HPP
