// SPDX-FileCopyrightText: ...
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI

#pragma once

#include "ocudu/support/error_handling.h"
#include "ocudu/support/memory_pool/memory_pool_utils.h"
#include <sys/mman.h>
#include <fstream>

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
inline hugepage_size get_configured_hugepage_size()
{
  // Path to the sysfs file for the 1GB hugepages count
  const char* sysfs_nr_1gb_hugepages_file_path = "/sys/kernel/mm/hugepages/hugepages-1048576kB/nr_hugepages";

  // Get content of the file
  std::size_t nr_1gb_hugepages = 0;
  std::ifstream(sysfs_nr_1gb_hugepages_file_path) >> nr_1gb_hugepages;

  // Either 1GB or 2MB
  return (nr_1gb_hugepages > 0) ? OCUDU_HUGEPAGE_1GB : OCUDU_HUGEPAGE_2MB;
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

/// \brief Linear buffer.
///
/// Allocates an aligned contiguous memory region with optional huge page backing.
class linear_buffer
{
public:
  /// @brief Ctor of the linear buffer.
  ///
  /// If huge page backing is used, the total requested memory region is first aligned to cache line
  /// boundary (if OCUDU_ALIGN_TOTAL_TO_CACHE_LINE flag is set) and then to huge page boundary.
  ///
  /// @param size_bytes Requested size in bytes.
  /// @param use_hugepages Flag to enable huge page backing.
  linear_buffer(std::size_t size_bytes, bool use_hugepages = false) :
    alloc_size(size_bytes), hugepages_enabled(use_hugepages)
  {
    report_error_if_not(size_bytes > 0, "Memory region size in bytes must be greater than zero");

    if (hugepages_enabled) {
      // Get the configured huge page size.
      hugepage_size hp_size = get_configured_hugepage_size();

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

  /// @brief Ctor of the linear buffer (block-aware).
  ///
  /// If huge page backing is used, the raw_block_size is first aligned
  /// to cache line boundary (if OCUDU_ALIGN_BLOCK_TO_CACHE_LINE flag is set).
  /// Then, the total memory is calculated and aligned to huge page boundary.
  ///
  /// @param raw_block_size Requested raw block size in bytes.
  /// @param number_of_blocks Number of blocks.
  /// @param use_hugepages Flag to enable huge page backing.
  linear_buffer(std::size_t raw_block_size, std::size_t number_of_blocks, bool use_hugepages = false) :
    alloc_size(raw_block_size * number_of_blocks), hugepages_enabled(use_hugepages)
  {
    if (raw_block_size == 0)
      report_error("Bad argument value - raw_block_size is zero.\n");

    if (number_of_blocks == 0)
      report_error("Bad argument value - number_of_blocks is zero.\n");

    if (hugepages_enabled) {
      // Get the configured huge page size.
      hugepage_size hp_size = get_configured_hugepage_size();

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

  /// @brief Dtor of the linear_buffer.
  ~linear_buffer()
  {
    if (ptr != nullptr) {
      if (hugepages_enabled) {
        // Attempt to unmap from huge pages.
        int ret = unmap_from_hugepage_region(ptr, alloc_size);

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

  linear_buffer(const linear_buffer&)            = delete;
  linear_buffer(linear_buffer&&)                 = delete;
  linear_buffer& operator=(const linear_buffer&) = delete;
  linear_buffer& operator=(linear_buffer&&)      = delete;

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
