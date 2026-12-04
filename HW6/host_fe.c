#include "host_fe.h"
#include "helper.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Work-group shape. A wide group lets neighbouring work-items read neighbouring bytes.
#define LOCAL_X 32
#define LOCAL_Y 8

// Round up to a multiple of 16 bytes, so float4 and float data stay aligned.
static size_t align16(size_t n)
{
    return (n + 15) & ~(size_t)15;
}

// OpenCL objects kept between calls. Creating and releasing them on every call costs
// more than the convolution itself, so they are made once and reused. They are made
// again if the context or program changes, and the buffers grow if a call needs more.
static cl_context cached_context = NULL;
static cl_program cached_program = NULL;
static cl_command_queue queue = NULL;
static cl_kernel kernel = NULL;
static cl_mem d_buffer = NULL;
static size_t d_capacity = 0;
// Host staging area in pinned (page-locked) memory, mapped once and kept mapped.
// Copies from and to pinned memory go straight over DMA, without the extra copy the
// driver makes for ordinary malloc() memory.
static cl_mem pinned = NULL;
static unsigned char *host = NULL;
static size_t host_capacity = 0;

void host_fe(int filter_width,
             float *filter,
             int image_height,
             int image_width,
             float *input_image,
             float *output_image,
             cl_device_id *device,
             cl_context *context,
             cl_program *program)
{
    cl_int status;
    int filter_size = filter_width * filter_width;
    int pixels = image_height * image_width;
    int half_width = filter_width / 2;

    // Count the non-zero filter entries. Zero entries add nothing, and the course
    // filters are mostly zeros (filter1: 6 of 49).
    int num_taps = 0;
    for (int i = 0; i < filter_size; i++)
        num_taps += filter[i] != 0.0f;

    // With integer weights, every result is an integer with |result| <= 255 * sum|w|.
    // If that fits in a short, the GPU can send 2 bytes per pixel instead of 4 and the
    // result is still exact. Any other filter falls back to float output.
    int use_short = 1;
    float abs_sum = 0.0f;
    for (int i = 0; i < filter_size; i++)
    {
        if (filter[i] != floorf(filter[i]))
            use_short = 0;
        abs_sum += fabsf(filter[i]);
    }
    if (abs_sum * 255.0f > 32767.0f)
        use_short = 0;
    size_t out_bytes = (size_t)pixels * (use_short ? sizeof(short) : sizeof(float));

    // One buffer holds input, taps and output (see kernel.cl). Only the input and
    // taps part is uploaded.
    size_t taps_offset = align16(pixels);
    size_t out_offset = align16(taps_offset + (size_t)(num_taps + 1) * sizeof(cl_float4));
    size_t total_bytes = out_offset + out_bytes;

    // Make the queue and kernel once per context and program.
    if (*context != cached_context || *program != cached_program)
    {
        if (pinned)
        {
            clEnqueueUnmapMemObject(queue, pinned, host, 0, NULL, NULL);
            clFinish(queue);
            clReleaseMemObject(pinned);
            pinned = NULL;
        }
        host = NULL;
        host_capacity = 0;
        if (kernel)
            clReleaseKernel(kernel);
        if (d_buffer)
            clReleaseMemObject(d_buffer);
        if (queue)
            clReleaseCommandQueue(queue);
        queue = clCreateCommandQueue(*context, *device, 0, &status);
        kernel = clCreateKernel(*program, "convolution", &status);
        d_buffer = NULL;
        d_capacity = 0;
        cached_context = *context;
        cached_program = *program;
    }
    // Grow the device and host buffers only when this call needs more room.
    if (total_bytes > d_capacity)
    {
        if (d_buffer)
            clReleaseMemObject(d_buffer);
        d_buffer = clCreateBuffer(*context, CL_MEM_READ_WRITE, total_bytes, NULL, &status);
        d_capacity = total_bytes;
    }
    if (total_bytes > host_capacity)
    {
        if (pinned)
        {
            clEnqueueUnmapMemObject(queue, pinned, host, 0, NULL, NULL);
            clFinish(queue);
            clReleaseMemObject(pinned);
        }
        pinned = clCreateBuffer(*context, CL_MEM_READ_WRITE | CL_MEM_ALLOC_HOST_PTR, total_bytes,
                                NULL, &status);
        host = (unsigned char *)clEnqueueMapBuffer(queue, pinned, CL_TRUE,
                                                   CL_MAP_READ | CL_MAP_WRITE, 0, total_bytes, 0,
                                                   NULL, NULL, &status);
        host_capacity = total_bytes;
    }

    // read_image() builds input_image from 8-bit BMP pixels, so every value is an
    // integer in [0, 255]. One byte per pixel loses nothing.
    for (int i = 0; i < pixels; i++)
        host[i] = (unsigned char)input_image[i];

    cl_float4 *taps = (cl_float4 *)(host + taps_offset);
    int t = 0;
    for (int k = 0; k < filter_width; k++)
    {
        for (int l = 0; l < filter_width; l++)
        {
            float w = filter[k * filter_width + l];
            if (w != 0.0f)
            {
                cl_float4 tap = {{(float)(l - half_width), (float)(k - half_width), w, 0.0f}};
                taps[t++] = tap;
            }
        }
    }

    // Every call uploads its own input and filter, runs the kernel and reads the result.
    clEnqueueWriteBuffer(queue, d_buffer, CL_FALSE, 0, out_offset, host, 0, NULL, NULL);

    int taps_offset_arg = (int)taps_offset;
    int out_offset_arg = (int)out_offset;
    clSetKernelArg(kernel, 0, sizeof(cl_mem), &d_buffer);
    clSetKernelArg(kernel, 1, sizeof(int), &taps_offset_arg);
    clSetKernelArg(kernel, 2, sizeof(int), &out_offset_arg);
    clSetKernelArg(kernel, 3, sizeof(int), &num_taps);
    clSetKernelArg(kernel, 4, sizeof(int), &use_short);
    clSetKernelArg(kernel, 5, sizeof(int), &image_height);
    clSetKernelArg(kernel, 6, sizeof(int), &image_width);

    // One work-item per pixel; round the global size up to whole work-groups.
    size_t local[2] = {LOCAL_X, LOCAL_Y};
    size_t global[2] = {(image_width + LOCAL_X - 1) / LOCAL_X * LOCAL_X,
                        (image_height + LOCAL_Y - 1) / LOCAL_Y * LOCAL_Y};
    clEnqueueNDRangeKernel(queue, kernel, 2, NULL, global, local, 0, NULL, NULL);

    // Blocking read of the result part: waits for the upload and the kernel first.
    clEnqueueReadBuffer(queue, d_buffer, CL_TRUE, out_offset, out_bytes, host + out_offset, 0,
                        NULL, NULL);
    if (use_short)
    {
        short *output16 = (short *)(host + out_offset);
        for (int i = 0; i < pixels; i++)
            output_image[i] = (float)output16[i];
    }
    else
    {
        memcpy(output_image, host + out_offset, out_bytes);
    }
}