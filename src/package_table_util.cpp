#include "package_table_util.h"

#include "section_util.h"

#include <string>

namespace libuasset {

Status read_header_limited_reader(BinaryReader& source, std::uint64_t offset,
                                  std::uint64_t header_limit, std::string_view section,
                                  std::uint64_t minimum_size, BinaryReader& out) {
    return make_header_reader(source, offset, header_limit, section, minimum_size, out);
}

} // namespace libuasset
