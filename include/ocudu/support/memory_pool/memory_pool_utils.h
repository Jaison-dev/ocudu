// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI

#pragma once

#include <cstdint>
#include <sys/mman.h>
#include <fstream>

#include <iostream> // <=== Delete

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

/// Cache line size expressions and related flags.
inline constexpr std::size_t OCUDU_CACHE_LINE = 64ULL;
inline constexpr bool OCUDU_ALIGN_BLOCK_TO_CACHE_LINE = true;
inline constexpr bool OCUDU_ALIGN_TOTAL_TO_CACHE_LINE = true;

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

/// Print the huge page size.
inline void print_hugepage_size(hugepage_size hp_size) // <=== Delete
{
  if (hp_size == OCUDU_HUGEPAGE_1GB)
  {
    std::cout << "Huge page size is 1GB!" << std::endl;
  }
  else if (hp_size == OCUDU_HUGEPAGE_2MB)
  {
    std::cout << "Huge page size is 2MB!" << std::endl;
  }
  else
  {
    std::cout << "Undefined huge page size!" << std::endl;
  }
}

/// Maps the requested size in bytes to the reserved huge page region.
inline void* map_to_hugepage_region(std::size_t aligned_size)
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
inline int unmap_from_hugepage_region(void *ptr, size_t aligned_size)
{
  return munmap(ptr, aligned_size);
}

} // namespace ocudu
