#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cuda.h>

__global__ void mandel_kernel(int *img, float lower_x, float lower_y, float step_x, float step_y,
                              int res_x, int res_y, int max_iterations)
{
    // To avoid error caused by the floating number, use the following pseudo code
    //
    // float x = lowerX + thisX * stepX;
    // float y = lowerY + thisY * stepY;   
    int this_x = blockIdx.x * blockDim.x + threadIdx.x;
    int this_y = blockIdx.y * blockDim.y + threadIdx.y;
    if(this_x >= res_x || this_y >= res_y)
        return;

    float x = lower_x + this_x * step_x;
    float y = lower_y + this_y * step_y;

    // Same loop ans mandel() in mandelbrot_serial.cpp, so the result matches exactly.
    float z_re = x, z_im = y;
    int i;
    for(i = 0; i < max_iterations; i++)
    {
        if(z_re * z_re + z_im * z_im > 4.f)
            break;
        
        float new_re = (z_re * z_re) - (z_im * z_im);
        float new_im = 2.f * z_re * z_im;
        z_re = x + new_re;
        z_im = y + new_im;
    }
    img[this_y * res_x + this_x] = i;
}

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

    size_t size = (size_t)res_x * res_y * sizeof(int);

    // Method 1 : host memory from new, GPU memory from cudaMalloc.
    int *host_img = new int[(size_t)res_x * res_y];
    int *dev_img;
    cudaMalloc(&dev_img, size);

    // One thread per pixel, 16 x 16 threads per block.
    dim3 block(16, 16);
    dim3 grid((res_x + block.x - 1) / block.x, (res_y + block.y - 1) / block.y);
    mandel_kernel<<<grid, block>>>(dev_img, lower_x, lower_y, step_x, step_y, res_x, res_y, max_iterations);

    // cudaMalloc waits for the kernel to finish.
    cudaMemcpy(host_img, dev_img, size, cudaMemcpyDeviceToHost);
    memcpy(img, host_img, size);

    cudaFree(dev_img);
    delete[] host_img;
}
