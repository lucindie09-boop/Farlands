#ifndef FARLANDS_TOOLS_SAVE_DUMP_FORMAT_CHUNKNAME_HPP
#define FARLANDS_TOOLS_SAVE_DUMP_FORMAT_CHUNKNAME_HPP

// Chunk edit-file name parsing (`chunk_<x>_<y>_<z>.edit[.bak]`) for the save
// digest's directory listing. Included INSIDE `namespace save_dump` by
// save_dump_format.hpp; not meant to be included anywhere else.

// A file name of the form `chunk_<x>_<y>_<z>.edit`, or `<nothing>` when it is not one.
// The game's listing rule, kept identical: a name that does not parse as a
// number is 0.
struct ChunkName {
    bool matches = false;
    int32_t x = 0;
    int32_t y = 0;
    int32_t z = 0;
    bool backup = false;
};

inline int32_t parse_int(const std::string& text) {
    size_t i = 0;
    bool negative = false;
    if (i < text.size() && (text[i] == '+' || text[i] == '-')) {
        negative = text[i] == '-';
        ++i;
    }
    int64_t value = 0;
    bool any = false;
    while (i < text.size() && text[i] >= '0' && text[i] <= '9') {
        value = value * 10 + (text[i] - '0');
        ++i;
        any = true;
    }
    if (!any) return 0;
    return static_cast<int32_t>(negative ? -value : value);
}

inline ChunkName parse_chunk_name(const std::string& name) {
    ChunkName out;
    if (name.rfind("chunk_", 0) != 0) return out;
    std::string base = name.substr(6);
    if (base.size() > 4 && base.compare(base.size() - 4, 4, ".bak") == 0) {
        out.backup = true;
        base = base.substr(0, base.size() - 4);
    }
    if (base.size() < 5 || base.compare(base.size() - 5, 5, ".edit") != 0) return out;
    base = base.substr(0, base.size() - 5);
    std::vector<std::string> parts;
    size_t start = 0;
    while (true) {
        const size_t next = base.find('_', start);
        parts.push_back(base.substr(start, next == std::string::npos ? std::string::npos
                                                                    : next - start));
        if (next == std::string::npos) break;
        start = next + 1;
    }
    if (parts.size() != 3) return out;
    out.matches = true;
    out.x = parse_int(parts[0]);
    out.y = parse_int(parts[1]);
    out.z = parse_int(parts[2]);
    return out;
}

#endif // FARLANDS_TOOLS_SAVE_DUMP_FORMAT_CHUNKNAME_HPP
