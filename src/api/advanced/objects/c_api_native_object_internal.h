// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "objects/native_object.h"

/** Owned native object snapshot handle. */
struct uasset_native_object {
    /** Decoded native object snapshot backing the public C ABI. */
    libuasset::NativeObjectSnapshot snapshot;
};
