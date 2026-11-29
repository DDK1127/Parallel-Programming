#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cuda.h>

__global__ void mandel_kernel(int *img,
                              size_t pitch,
                              float lower_x,
                              float lower_y,
                              float step_x,
                              float step_y,
                              int res_x,
                              int res_y,
                              int max_iterations)
{
    // To avoid error caused by the floating number, use the following pseudo code
    //
    // float x = lowerX + thisX * stepX;
    // float y = lowerY + thisY * stepY;
    int this_x = blockIdx.x * blockDim.x + threadIdx.x;
    int this_y = blockIdx.y * blockDim.y + threadIdx.y;
    if (this_x >= res_x || this_y >= res_y)
    {
        return;
    }
    float x = lower_x + this_x * step_x;
    float y = lower_y + this_y * step_y;

    // Same loop as mandel() in mandelbrot_serial.cpp, so the result matches exactly.
    float z_re = x, z_im = y;
    int i;
    for (i = 0; i < max_iterations; ++i)
    {
        if (z_re * z_re + z_im * z_im > 4.f)
            break;

        float new_re = (z_re * z_re) - (z_im * z_im);
        float new_im = 2.f * z_re * z_im;
        z_re = x + new_re;
        z_im = y + new_im;
    }

    // Rows are pitch bytes apart, not res_x ints.
    int *row = (int *)((char *)img + this_y * pitch);
    row[this_x] = i;
}

// Host front-end function that allocates the memory and launches the GPU kernel
void host_fe(float upper_x,
             float upper_y,
             float lower_x,
             float lower_y,
             int *img,
             int res_x,
             int res_y,
             int max_iterations)
{
    float step_x = (upper_x - lower_x) / (float)res_x;
    float step_y = (upper_y - lower_y) / (float)res_y;

    size_t row_bytes = (size_t)res_x * sizeof(int);
    // Method 2: pinned host memory, pitched GPU memory.
    // Pinning is slow and grows with size, so pin only a small staging buffer.
    const int CHUNK_ROWS = 128;
    int *host_buf;
    cudaHostAlloc((void **)&host_buf, row_bytes * CHUNK_ROWS, cudaHostAllocDefault);
    int *dev_img;
    size_t pitch;
    cudaMallocPitch((void **)&dev_img, &pitch, row_bytes, res_y);

    // One thread per pixel, 16 x 16 threads per block.
    dim3 block(16, 16);
    dim3 grid((res_x + block.x - 1) / block.x, (res_y + block.y - 1) / block.y);
    mandel_kernel<<<grid, block>>>(dev_img, pitch, lower_x, lower_y, step_x, step_y, res_x, res_y,
                                   max_iterations);

    // Bring the image back CHUNK_ROWS rows at a time through the staging buffer.
    // cudaMemcpy2D skips the padding at the end of each GPU row.
    for (int y0 = 0; y0 < res_y; y0 += CHUNK_ROWS)
    {
        int rows = res_y - y0 < CHUNK_ROWS ? res_y - y0 : CHUNK_ROWS;
        cudaMemcpy2D(host_buf, row_bytes, (char *)dev_img + (size_t)y0 * pitch, pitch, row_bytes,
                     rows, cudaMemcpyDeviceToHost);
        memcpy(img + (size_t)y0 * res_x, host_buf, row_bytes * rows);
    }

    cudaFree(dev_img);
    cudaFreeHost(host_buf);
}