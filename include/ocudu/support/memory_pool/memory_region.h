// SPDX-FileCopyrightText: ...
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI

#pragma once

#include "ocudu/support/error_handling.h"
#include "ocudu/support/memory_pool/memory_pool_utils.h"
#include <fstream>
#include <sstream>
#include <sys/mman.h>

namespace ocudu {

/// Cache line size expressions and related flags.
inline constexpr std::size_t OCUDU_CACHE_LINE                = 64ULL;
inline constexpr bool        OCUDU_ALIGN_BLOCK_TO_CACHE_LINE = true;
inline constexpr bool        OCUDU_ALIGN_TOTAL_TO_CACHE_LINE = true;

/// Huge page size enum.
enum hugepage_size {
  OCUDU_HUGEPAGE_2MB = 2ULL * 1024 * 1024,
  OCUDU_HUGEPAGE_1GB = 1024ULL * 1024 * 1024,
};

/// Get the configured huge page size.
inline hugepage_size system_hugepage_size()
{
  const char* meminfo_file_path = "/proc/meminfo";
  const char* target_key        = "Hugepagesize:";

  // Open the /proc/meminfo file.
  std::ifstream meminfo(meminfo_file_path);
  if (!meminfo.is_open()) {
    // Could not open the /proc/meminfo file, fallback to 2MB.
    return OCUDU_HUGEPAGE_2MB;
  }

  // Read the /proc/meminfo file line by line.
  std::string line;
  while (std::getline(meminfo, line)) {
    // Find the target key.
    if (line.rfind(target_key, 0) == 0) {
      std::stringstream ss(line);
      std::string       key;
      std::size_t       size_kb = 0;

      // Parse the hugepage size.
      if (ss >> key >> size_kb) {
        return static_cast<hugepage_size>(size_kb * 1024);
      }
    }
  }

  // Did not manage to parse the value from the /proc/meminfo file, fallback to 2MB.
  return OCUDU_HUGEPAGE_2MB;
}

/// Maps the requested size in bytes to the reserved huge page region.
inline void* map_to_hugepage_region(std::size_t aligned_size)
{
  void* ptr = mmap(
      nullptr, aligned_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_HUGETLB | MAP_POPULATE, -1, 0);

  if (ptr != MAP_FAILED) {
    return ptr;
  }

  return nullptr;
}

/// Unmaps the requested size in bytes from the reserved huge page region.
inline int unmap_from_hugepage_region(void* ptr, size_t aligned_size)
{
  return munmap(ptr, aligned_size);
}

/// \brief Memory region.
///
/// Allocates an aligned contiguous memory region with optional huge page backing.
class memory_region
{
public:
  /// @brief Ctor of the memory region.
  ///
  /// If huge page backing is used, the total requested memory region is first aligned to cache line
  /// boundary (if OCUDU_ALIGN_TOTAL_TO_CACHE_LINE flag is set) and then to huge page boundary.
  ///
  /// @param size_bytes Requested size in bytes.
  /// @param use_hugepages Flag to enable huge page backing.
  memory_region(std::size_t size_bytes, bool use_hugepages = false) :
    alloc_size(size_bytes), hugepages_enabled(use_hugepages)
  {
    report_error_if_not(size_bytes > 0, "Memory region size in bytes must be greater than zero");

    if (hugepages_enabled) {
      // Get the configured huge page size.
      hugepage_size hp_size = system_hugepage_size();

      std::size_t aligned_size = 0;

      // Align total region to cache line boundary (if flag set).
      if (OCUDU_ALIGN_TOTAL_TO_CACHE_LINE) {
        aligned_size = align_next(size_bytes, OCUDU_CACHE_LINE);
      }

      // Align to the configured huge page boundary.
      aligned_size = align_next(aligned_size, hp_size);

      // Try to map to the huge page region.
      ptr = static_cast<uint8_t*>(map_to_hugepage_region(aligned_size));

      // Successfully mapped to huge pages.
      if (ptr != nullptr) {
        // Update the allocated size after alignment.
        alloc_size = aligned_size;
      }
      // Handle unsuccessful mapping and proceed to fallback.
      else {
        // Print error message.
        fmt::print(stderr, "Failed to map to huge page(s), fallback to malloc() style.\n");

        // Unset the flag.
        hugepages_enabled = false;
      }
    }

    // The fallback section or default allocation - huge page backing not requested (flag not set).
    if (ptr == nullptr) {
      // Standard allocation in the malloc() style.
      ptr = new uint8_t[alloc_size];
    }
  }

  /// @brief Ctor of the memory region (block-aware).
  ///
  /// If huge page backing is used, the raw_block_size is first aligned
  /// to cache line boundary (if OCUDU_ALIGN_BLOCK_TO_CACHE_LINE flag is set).
  /// Then, the total memory is calculated and aligned to huge page boundary.
  ///
  /// @param raw_block_size Requested raw block size in bytes.
  /// @param number_of_blocks Number of blocks.
  /// @param use_hugepages Flag to enable huge page backing.
  memory_region(std::size_t raw_block_size, std::size_t number_of_blocks, bool use_hugepages = false) :
    alloc_size(raw_block_size * number_of_blocks), hugepages_enabled(use_hugepages)
  {
    if (raw_block_size == 0)
      report_error("Bad argument value - raw_block_size is zero.\n");

    if (number_of_blocks == 0)
      report_error("Bad argument value - number_of_blocks is zero.\n");

    if (hugepages_enabled) {
      // Get the configured huge page size.
      hugepage_size hp_size = system_hugepage_size();

      std::size_t block_size = 0;

      // Align block to cache line boundary.
      if (OCUDU_ALIGN_BLOCK_TO_CACHE_LINE) {
        block_size = align_next(raw_block_size, OCUDU_CACHE_LINE);
      } else {
        block_size = raw_block_size;
      }

      // Align the total region to the configured huge page boundary.
      std::size_t aligned_size = align_next(block_size * number_of_blocks, hp_size);

      // Try to map to the huge page region.
      ptr = static_cast<uint8_t*>(map_to_hugepage_region(aligned_size));

      // Successfully mapped to huge pages.
      if (ptr != nullptr) {
        // Update the allocated size after alignment.
        alloc_size = aligned_size;
      }
      // Handle unsuccessful mapping and proceed to fallback.
      else {
        // Print error message.
        fmt::print(stderr, "Failed to map to huge page(s), fallback to malloc() style.\n");

        // Unset the flag.
        hugepages_enabled = false;
      }
    }

    // The fallback section or default allocation - huge page backing not requested (flag not set).
    if (ptr == nullptr) {
      // Standard allocation in the malloc() style.
      ptr = new uint8_t[alloc_size];
    }
  }

  /// @brief Dtor of the memory_region.
  ~memory_region()
  {
    if (ptr != nullptr) {
      if (hugepages_enabled) {
        // Attempt to unmap from huge pages.
        int ret = unmap_from_hugepage_region(ptr, size());

        // Unmap failure.
        if (ret != 0) {
          report_error("Failed to unmap from huge page(s).\n");
        }
      } else {
        // Deallocate.
        delete[] ptr;
      }
    }
  }

  memory_region(const memory_region&)            = delete;
  memory_region(memory_region&&)                 = delete;
  memory_region& operator=(const memory_region&) = delete;
  memory_region& operator=(memory_region&&)      = delete;

  // Access data.
  uint8_t*       data() noexcept { return ptr; }
  const uint8_t* data() const noexcept { return ptr; }

  // Get the number of allocated bytes.
  std::size_t size() const noexcept { return alloc_size; }

private:
  uint8_t*    ptr               = nullptr;
  std::size_t alloc_size        = 0;
  bool        hugepages_enabled = false;
};

} // namespace ocudu
