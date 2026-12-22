#pragma once

#include <vector>

#include "schema_list.h"

/** Opaque C handle owning decoded schema nodes and metadata strings. */
struct lu_schema_list {
    /** Node records in depth-first order, starting with the root. */
    std::vector<libuasset::SchemaNodeRecord> nodes;
};
