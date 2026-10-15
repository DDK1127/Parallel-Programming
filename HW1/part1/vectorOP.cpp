#include "PPintrin.h"

// implementation of absSerial(), but it is vectorized using PP intrinsics
void absVector(float *values, float *output, int N)
{
  __pp_vec_float x;
  __pp_vec_float result;
  __pp_vec_float zero = _pp_vset_float(0.f);
  __pp_mask maskAll, maskIsNegative, maskIsNotNegative;

  //  Note: Take a careful look at this loop indexing.  This example
  //  code is not guaranteed to work when (N % VECTOR_WIDTH) != 0.
  //  Why is that the case?
  for (int i = 0; i < N; i += VECTOR_WIDTH)
  {

    // All ones
    maskAll = _pp_init_ones();

    // All zeros
    maskIsNegative = _pp_init_ones(0);

    // Load vector of values from contiguous memory addresses
    _pp_vload_float(x, values + i, maskAll); // x = values[i];

    // Set mask according to predicate
    _pp_vlt_float(maskIsNegative, x, zero, maskAll); // if (x < 0) {

    // Execute instruction using mask ("if" clause)
    _pp_vsub_float(result, zero, x, maskIsNegative); //   output[i] = -x;

    // Inverse maskIsNegative to generate "else" mask
    maskIsNotNegative = _pp_mask_not(maskIsNegative); // } else {

    // Execute instruction ("else" clause)
    _pp_vload_float(result, values + i, maskIsNotNegative); //   output[i] = x; }

    // Write results back to memory
    _pp_vstore_float(output + i, result, maskAll);
  }
}

void clampedExpVector(float *values, int *exponents, float *output, int N)
{
  __pp_mask validmask;
  __pp_mask activemask;
  __pp_mask clampmask;

  __pp_vec_float base;
  __pp_vec_int exp;
  __pp_vec_float result;
  __pp_vec_int zero = _pp_vset_int(0);
  __pp_vec_int one  = _pp_vset_int(1);
  __pp_vec_float limit = _pp_vset_float(9.999999f);

  int count;
  //
  // PP STUDENTS TODO: Implement your vectorized version of
  // clampedExpSerial() here.
  //
  // Your solution should work for any value of
  // N and VECTOR_WIDTH, not just when VECTOR_WIDTH divides N
  //

  for (int i = 0; i < N; i += VECTOR_WIDTH)
  {
    // Count valid elements in this batch.
    count = N - i;
    if(count > VECTOR_WIDTH) 
      count = VECTOR_WIDTH;
  
    // Enable valid lanes.
    validmask = _pp_init_ones(count);

    // Load bases & exponents to the vector
    _pp_vload_float(base, values + i, validmask);
    _pp_vload_int(exp, exponents + i, validmask);

    // Start each valid result at one.
    _pp_vset_float(result, 1.f, validmask);

    // Activate valid lanes with a positive exponents
    activemask = _pp_init_ones(0);
    _pp_vgt_int(activemask, exp, zero, validmask);

    // Repeat until every valid lanes has finished.
    while(_pp_cntbits(activemask) > 0)
    {
      // Multiply lanes that still have to work to do.
      _pp_vmult_float(result, result, base, activemask);

      // Decrease remaining multiplication counts.
      _pp_vsub_int(exp, exp, one, activemask);

      // Select lanes that still new another multiplication.
      _pp_vgt_int(activemask, exp, zero, validmask);
    }

    // Find valid results above the limit.
    clampmask = _pp_init_ones(0);
    _pp_vgt_float(clampmask, result, limit, validmask);

    // Replace result > limit
    _pp_vset_float(result, 9.999999f, clampmask);

    // Write valid result back to output array.
    _pp_vstore_float(output + i, result, validmask);

  }
}

// returns the sum of all elements in values
// You can assume N is a multiple of VECTOR_WIDTH
// You can assume VECTOR_WIDTH is a power of 2
float arraySumVector(float *values, int N)
{
  __pp_mask allmask = _pp_init_ones();

  __pp_vec_float data;
  __pp_vec_float sum = _pp_vset_float(0.f);
  __pp_vec_float temp;

  //
  // PP STUDENTS TODO: Implement your vectorized version of arraySumSerial here
  //

  // Accumulate partial sum of per lanes.
  for (int i = 0; i < N; i += VECTOR_WIDTH)
  {
    _pp_vload_float(data, values + i, allmask);
    _pp_vadd_float(sum, sum, data, allmask);
  }

  // Combine neighboring partial sum in log2 (VECTOR_WIDTH) steps.
  for (int width = VECTOR_WIDTH; width > 1; width /= 2)
  {
    _pp_hadd_float(temp, sum);
    _pp_interleave_float(sum, temp);
  }

  return sum.value[0];
}