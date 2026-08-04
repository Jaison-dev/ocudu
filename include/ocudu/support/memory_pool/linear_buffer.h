// SPDX-FileCopyrightText: ...
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI

#pragma once

#include "ocudu/support/memory_pool/memory_pool_utils.h"
#include "ocudu/support/error_handling.h"

namespace ocudu {

/// \brief Linear buffer
///
/// Allocates an aligned linear memory space with support for huge page backing.
class linear_buffer
{
public:
    linear_buffer(std::size_t raw_block_size, std::size_t number_of_blocks, std::size_t block_batch_size, bool use_hugepages = false, hugepage_size hp_size = OCUDU_HUGEPAGE_2MB, bool cache_aligned_block = true) :
        alloc_size(raw_block_size * number_of_blocks),
        hugepages_enabled(use_hugepages)
    {
        if (raw_block_size == 0)
            report_error("Bad argument value - raw_block_size is zero.\n");

        if (number_of_blocks == 0)
            report_error("Bad argument value - number_of_blocks is zero.\n");
        
        if (block_batch_size == 0)
            report_error("Bad argument value - block_batch_size is zero.\n");

        if (hugepages_enabled) {
            // Calculate aligned size in bytes
            std::size_t aligned_size = align_to_hugepage(raw_block_size, number_of_blocks, hp_size, cache_aligned_block);

            // Try to map to huge page region
            ptr = static_cast<uint8_t*>(map_to_hugepage_region(aligned_size));
            
            // Successfully mapped to huge pages
            if (ptr != nullptr) {
                // Update the allocated size after alignment
                alloc_size = aligned_size;
            }
            // Handle unsuccessful mapping and proceed to fallback
            else {
                // Print error message
                fmt::print(stderr, "Failed to map to huge page(s), fallback to malloc() style.\n");

                // Unset the flag
                hugepages_enabled = false;
            }
        }

        // The fallback section or default allocation - huge page backing not requested (flag not set)
        if (ptr == nullptr) {
            // Calculate optimized size in bytes
            std::size_t optimized_size = optimize_blocks(raw_block_size, number_of_blocks, block_batch_size);
            
            // Standard allocation in the malloc() style
            ptr = new uint8_t[optimized_size];

            // Update the allocated size after alignment
            alloc_size = optimized_size;
        }
    }

    ~linear_buffer()
    {
        if (ptr != nullptr) {
            if (hugepages_enabled) {
                // Attempt to unmap from huge pages
                int ret = unmap_from_hugepage_region(ptr, alloc_size);

                // Unmap failure
                if (ret != 0) {
                    report_fatal_error("Failed to unmap from huge page(s).\n");
                }
            }
            else {
                // Deallocate
                delete[] ptr;
            }
        }
    }

    linear_buffer(const linear_buffer&)            = delete;
    linear_buffer(linear_buffer&&)                 = delete;
    linear_buffer& operator=(const linear_buffer&) = delete;
    linear_buffer& operator=(linear_buffer&&)      = delete;

    // Access data
    uint8_t*       data()       noexcept { return ptr; }
    const uint8_t* data() const noexcept { return ptr; }

    // Get the number of allocated bytes.
    std::size_t size() const noexcept { return alloc_size; }

private:
    uint8_t*    ptr{nullptr};
    std::size_t alloc_size{0};
    bool        hugepages_enabled{false};
};

} // namespace ocudu
