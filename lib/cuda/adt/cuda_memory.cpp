// SPDX-FileCopyrightText: Copyright (C) 2021-2026 DeepSig Inc
// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI

#include "ocudu/cuda/adt/cuda_copy.h"
#include "ocudu/cuda/adt/device_vector.h"
#include <cuda_runtime.h>

using namespace ocudu;
using namespace ocudu::cuda;

cuda_expected<void*> ocudu::cuda::detail::device_allocate(std::size_t size)
{
  void*       ptr    = nullptr;
  cuda_result result = check_cuda_error(cudaMalloc(&ptr, size), "device allocation");
  if (!result.has_value()) {
    return make_unexpected(result.error());
  }

  return ptr;
}

void ocudu::cuda::detail::device_deallocate(void* ptr)
{
  if (ptr == nullptr) {
    return;
  }

  // The result of cudaFree() is ignored on purpose: this runs from a destructor which has no way
  // to report an error, and a failure here means the CUDA context is already unusable
  cudaFree(ptr);
}

cuda_result ocudu::cuda::detail::copy_to_device(void* dst, const void* src, std::size_t size)
{
  return check_cuda_error(cudaMemcpy(dst, src, size, cudaMemcpyHostToDevice), "host to device copy");
}

cuda_result ocudu::cuda::detail::copy_to_host(void* dst, const void* src, std::size_t size)
{
  return check_cuda_error(cudaMemcpy(dst, src, size, cudaMemcpyDeviceToHost), "device to host copy");
}

cuda_result
ocudu::cuda::detail::copy_to_device_async(void* dst, const void* src, std::size_t size, const cuda_stream& stream)
{
  if (!stream.is_valid()) {
    return make_unexpected(std::string("CUDA host to device copy failed: the stream is not valid"));
  }

  return check_cuda_error(
      cudaMemcpyAsync(dst, src, size, cudaMemcpyHostToDevice, static_cast<cudaStream_t>(stream.native())),
      "asynchronous host to device copy");
}

cuda_result
ocudu::cuda::detail::copy_to_host_async(void* dst, const void* src, std::size_t size, const cuda_stream& stream)
{
  if (!stream.is_valid()) {
    return make_unexpected(std::string("CUDA device to host copy failed: the stream is not valid"));
  }

  return check_cuda_error(
      cudaMemcpyAsync(dst, src, size, cudaMemcpyDeviceToHost, static_cast<cudaStream_t>(stream.native())),
      "asynchronous device to host copy");
}
