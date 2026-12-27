// SPDX-License-Identifier: MPL-2.0

#pragma once

// Test-only golden package fixtures built independently from the static
// specification in UnrealPackageFormat/Specifications/29-Test-Vectors.
// This file does not include or call production libuasset code.

#include <cstddef>
#include <cstdint>
#include <vector>

namespace test_fixtures {

inline constexpr std::size_t kF1Size = 664;
inline constexpr std::size_t kF5Size = 956;
inline constexpr std::size_t kF6Size = 729;
inline constexpr std::size_t kF6ModBSize = 732;

inline constexpr std::size_t kF1SummarySize = 308;
inline constexpr std::size_t kF1NameTableOffset = 308;
inline constexpr std::size_t kF1ImportOffset = 415;
inline constexpr std::size_t kF1ExportOffset = 495;
inline constexpr std::size_t kF1PayloadOffset = 647;
inline constexpr std::size_t kF1PayloadSize = 13;
inline constexpr std::size_t kF1BulkDataStartOffset = 660;
inline constexpr std::size_t kF1EndTagOffset = 660;

inline constexpr std::size_t kF5SummarySize = 308;
inline constexpr std::size_t kF5NameTableOffset = 308;
inline constexpr std::size_t kF5ImportOffset = 441;
inline constexpr std::size_t kF5ExportOffset = 521;
inline constexpr std::size_t kF5PayloadOffset = 913;
inline constexpr std::size_t kF5PayloadSize = 13;
inline constexpr std::size_t kF5BulkDataStartOffset = 952;
inline constexpr std::size_t kF5EndTagOffset = 952;

inline constexpr std::size_t kF6SummarySize = 308;
inline constexpr std::size_t kF6NameTableOffset = 308;
inline constexpr std::size_t kF6ImportOffset = 448;
inline constexpr std::size_t kF6ExportOffset = 528;
inline constexpr std::size_t kF6AssetRegistryOffset = 652;
inline constexpr std::size_t kF6PayloadOffset = 680;
inline constexpr std::size_t kF6PayloadSizeHi = 45;
inline constexpr std::size_t kF6PayloadSizeHello = 48;
inline constexpr std::size_t kF6BulkDataStartOffset = 725;
inline constexpr std::size_t kF6EndTagOffset = 725;

inline constexpr std::size_t kF6BulkDataStartFieldOffset = 268;
inline constexpr std::size_t kF6SerialSizeFieldOffset = 556;
inline constexpr std::size_t kF6ScriptEndFieldOffset = 632;
inline constexpr std::size_t kF6TagSizeFieldOffset = 701;
inline constexpr std::size_t kF6ValueCharsOffset = 710;
inline constexpr std::size_t kF6ModBEndTagOffset = 728;

// Example F1: minimal asset package (664 bytes).
std::vector<std::uint8_t> build_f1_package();

// Example F5: multiple exports package (956 bytes).
std::vector<std::uint8_t> build_f5_package();

// Example F6 base: tagged property package with Zeta = "Hi" (729 bytes).
std::vector<std::uint8_t> build_f6_base_package();

// Complete F6 export payload streams (root control byte + Zeta StrProperty
// tag/value + None terminator + lazy marker).
std::vector<std::uint8_t> build_f6_payload_hi();
std::vector<std::uint8_t> build_f6_payload_yo();
std::vector<std::uint8_t> build_f6_payload_hello();

// Apply the documented F6 Modification A deltas ("Hi" -> "Yo") to a base
// package. The SavedHash placeholder remains zero.
std::vector<std::uint8_t> build_f6_mod_a_package(const std::vector<std::uint8_t>& base);

// Apply the documented F6 Modification B deltas ("Hi" -> "Hello") to a base
// package. The SavedHash placeholder remains zero.
std::vector<std::uint8_t> build_f6_mod_b_package(const std::vector<std::uint8_t>& base);

} // namespace test_fixtures
