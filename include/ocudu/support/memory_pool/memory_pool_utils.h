// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI

#pragma once

#include <cstdint>

#ifdef ENABLE_HUGE_PAGE_BACKING
#include <sys/mman.h>
#endif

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

#ifdef ENABLE_HUGE_PAGE_BACKING
/// Huge page related constants
inline constexpr std::size_t OCUDU_HUGE_PAGE_2MB  =    2ULL * 1024 * 1024;
inline constexpr std::size_t OCUDU_HUGE_PAGE_1GB  = 1024ULL * 1024 * 1024;
inline constexpr std::size_t OCUDU_HUGE_CACHE_LINE  = 64ULL;

/// Huge page size
#ifdef ENABLE_HUGE_PAGE_SIZE_1GB
inline constexpr std::size_t OCUDU_HUGE_PAGE_SIZE = OCUDU_HUGE_PAGE_1GB;
#else
inline constexpr std::size_t OCUDU_HUGE_PAGE_SIZE = OCUDU_HUGE_PAGE_2MB;
#endif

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
#endif
} // namespace ocudu
