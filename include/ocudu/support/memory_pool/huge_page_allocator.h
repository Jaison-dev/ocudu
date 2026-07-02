// SPDX-FileCopyrightText: ...
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI

#pragma once

#ifndef ENABLE_HUGE_PAGE_BACKING
#include "ocudu/support/memory_pool/memory_pool_utils.h"

namespace ocudu {

/// \brief Huge page backing allocator
///
/// Allocated via mapping (mmap()) and deallocates via unmapping (munmap())
template<class T>
class huge_page_allocator
{
public:
    typedef T value_type;
    
    huge_page_allocator() = default;
    
    template<class U>
    constexpr huge_page_allocator(const huge_page_allocator <U>&) noexcept {}

    [[nodiscard]] T* allocate(std::size_t n) noexcept
    {
        // Requested size in bytes
        auto req_size = n * sizeof(T);

        // Try to map to huge page region
        auto p = static_cast<T*>(map_to_huge_page_region(req_size));

        // If not successful, exit here and report an error
        report_error_if_not(p != nullptr, "Failed to map to huge page(s)");

        // If successful, return the pointer
        report(p, n);
        return p;
    }

    void deallocate(T* p, std::size_t n) noexcept
    {
        // Try to unmap from huge page region
        report(p, n, 0);
        int ret = unmap_from_huge_page_region(p, n);

        // If not successful, exit here and report an error
        report_error_if_not(ret == 0, "Failed to unmap from huge page(s)");
    }
private:
    void report(T* p, std::size_t n, bool alloc = true) const
    {
        std::cout << (alloc ? "Alloc: " : "Dealloc: ") << sizeof(T) * n
                    << " bytes at " << std::hex << std::showbase
                    << reinterpret_cast<void*>(p) << std::dec << '\n';
    }
};

template<class T, class U>
bool operator==(const huge_page_allocator <T>&, const huge_page_allocator <U>&) { return true; }

template<class T, class U>
bool operator!=(const huge_page_allocator <T>&, const huge_page_allocator <U>&) { return false; }

} // namespace ocudu
#endif
