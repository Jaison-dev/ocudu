// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI

#pragma once

#include <cstdint>
#include <sys/mman.h>

namespace ocudu {

/// Checks if alignment is power of 2.
constexpr bool is_alignment_valid(std::size_t alignment)
{
  return alignment > 0 && (alignment & (alignment - 1U)) == 0U;
}

/// Checks whether the pointer is set with the correct alignment.
constexpr bool is_aligned(std::uintptr_t ptr, std::size_t alignment)
{
  return (ptr & (alignment - 1)) == 0;
}
inline bool is_aligned(void* ptr, std::size_t alignment)
{
  return is_aligned(reinterpret_cast<std::uintptr_t>(ptr), alignment);
}

/// \brief Moves the pointer by the given size in bytes.
constexpr void* advance_ptr(void* pos, std::size_t sz)
{
  return static_cast<char*>(pos) + sz;
}

/// Rounds the requested size in bytes to the next alignment boundary.
constexpr std::uintptr_t align_next(std::uintptr_t size, std::size_t alignment)
{
  return (size + (alignment - 1)) & ~(alignment - 1);
}

/// Moves the pointer to the next aligned position.
inline void* align_next(void* pos, std::size_t alignment)
{
  return reinterpret_cast<void*>(align_next(reinterpret_cast<std::uintptr_t>(pos), alignment));
}

/// Huge page related constants
inline constexpr std::size_t OCUDU_HUGE_PAGE_2MB    = 2ULL * 1024 * 1024;
inline constexpr std::size_t OCUDU_HUGE_PAGE_1GB    = 1024ULL * 1024 * 1024;
inline constexpr std::size_t OCUDU_HUGE_CACHE_LINE  = 64ULL;
inline constexpr std::size_t OCUDU_HUGE_PAGE_SIZE = OCUDU_HUGE_PAGE_1GB; // <=== Parse from sysfs (or set from YAML)

/// Aligns the requested size in bytes to the cache line boundary.
constexpr std::size_t align_to_cache_line(std::size_t size)
{
  return align_next(size, OCUDU_HUGE_CACHE_LINE);
}

/// Aligns the requested size in bytes to the configured huge page boundary.
constexpr std::size_t align_to_huge_page(std::size_t size)
{
  return align_next(size, OCUDU_HUGE_PAGE_SIZE);
}

/// Calculates aligned pool size (malloc)
inline std::size_t malloc_pool_aligned_size(std::size_t raw_block_size, std::size_t number_of_blocks, std::size_t block_batch_size)
{
  std::size_t mblock_size = align_next(raw_block_size, alignof(std::max_align_t));
  std::size_t nof_blocks = ceil(number_of_blocks / (double)block_batch_size) * block_batch_size;

  return mblock_size * nof_blocks;
}

/// Calculates aligned pool size (huge pages)
inline std::size_t huge_page_pool_aligned_size(std::size_t raw_block_size, std::size_t number_of_blocks, bool cache_aligned_block = true)
{
  std::size_t mblock_size = 0;
  std::size_t nof_blocks = number_of_blocks;

  if (cache_aligned_block) {
    mblock_size = align_to_cache_line(raw_block_size);
  }
  else {
    mblock_size = raw_block_size;
  }

  return align_to_huge_page(mblock_size * nof_blocks);
}

/// Maps the requested size in bytes to the reserved huge page region.
inline void* map_to_huge_page_region(std::size_t aligned_size)
{
  void *ptr = mmap(nullptr, aligned_size,
                   PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_HUGETLB | MAP_POPULATE,
                   -1, 0);

  if (ptr != MAP_FAILED) {
    return ptr;
  }

  return nullptr;
}

/// Unmaps the requested size in bytes from the reserved huge page region.
inline int unmap_from_huge_page_region(void *ptr, size_t aligned_size)
{
  return munmap(ptr, aligned_size);
}

} // namespace ocudu
