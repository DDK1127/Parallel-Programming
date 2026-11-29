#include <cstdio>
#include <cstdlib>
#include <cuda.h>

// Same steps as mandel() in mandelbrot_serial.cpp, so every z matches the reference.
// If z comes back to a value it had before, the orbit repeats forever and never
// escapes, so the answer is count, the same as running all the iterations.
__device__ int mandel(float c_re, float c_im, int count)
{
    float z_re = c_re, z_im = c_im;
    // Brent's cycle check: remember z at steps 1, 2, 4, 8, ...
    float saved_re = z_re, saved_im = z_im;
    int span = 1, steps = 0;
    int i;
    for (i = 0; i < count; ++i)
    {
        if (z_re * z_re + z_im * z_im > 4.f)
            break;

        float new_re = (z_re * z_re) - (z_im * z_im);
        float new_im = 2.f * z_re * z_im;
        z_re = c_re + new_re;
        z_im = c_im + new_im;

        if (z_re == saved_re && z_im == saved_im)
        {
            return count;
        }
        if (++steps == span)
        {
            saved_re = z_re;
            saved_im = z_im;
            steps = 0;
            span *= 2;
        }
    }
    return i;
}

__global__ void mandel_kernel(int *img,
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
    img[this_y * res_x + this_x] = mandel(x, y, max_iterations);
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

    size_t size = (size_t)res_x * res_y * sizeof(int);
    int *dev_img;
    cudaMalloc(&dev_img, size);

    // One thread per pixel, 16 x 16 threads per block.
    dim3 block(16, 16);
    dim3 grid((res_x + block.x - 1) / block.x, (res_y + block.y - 1) / block.y);
    mandel_kernel<<<grid, block>>>(dev_img, lower_x, lower_y, step_x, step_y, res_x, res_y,
                                   max_iterations);

    // cudaMemcpy waits for the kernel, then copies straight into img.
    cudaMemcpy(img, dev_img, size, cudaMemcpyDeviceToHost);
    cudaFree(dev_img);
}