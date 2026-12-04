// Everything lives in one buffer to save buffer creation and release on every call:
//   [0, pixels)                 the 8-bit input image
//   [taps_offset, ...)          num_taps entries of (dx, dy, weight, unused): only the
//                               non-zero filter entries, in row-major order
//   [out_offset, ...)           the result, as short (2 bytes) or float (4 bytes)
// One work-item computes one output pixel, with zero padding at the borders.
// The host sets use_short only when every result is an exact integer that fits in a short.
__kernel void convolution(__global uchar *buffer,
                          int taps_offset,
                          int out_offset,
                          int num_taps,
                          int use_short,
                          int image_height,
                          int image_width)
{
    int x = get_global_id(0);
    int y = get_global_id(1);
    if (x >= image_width || y >= image_height)
        return;

    __global const uchar *input = buffer;
    __global const float4 *taps = (__global const float4 *)(buffer + taps_offset);

    float sum = 0.0f;
    for (int t = 0; t < num_taps; t++)
    {
        float4 tap = taps[t];
        int xx = x + (int)tap.x;
        int yy = y + (int)tap.y;
        if (xx >= 0 && xx < image_width && yy >= 0 && yy < image_height)
            sum += input[yy * image_width + xx] * tap.z; // outside the image counts as 0
    }

    if (use_short)
        ((__global short *)(buffer + out_offset))[y * image_width + x] = convert_short_sat_rte(sum);
    else
        ((__global float *)(buffer + out_offset))[y * image_width + x] = sum;
}