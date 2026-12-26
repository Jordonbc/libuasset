#pragma once

#include "schema/schema_registry.h"

/** Owned external schema registry handle behind the public C ABI. */
struct uasset_schema_registry {
    /** Internal registry state. */
    libuasset::SchemaRegistry registry;
};
