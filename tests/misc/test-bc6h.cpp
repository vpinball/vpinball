// license:GPLv3+

#include "core/stdafx.h"
#include "../vpx-test.h"

#include "doctest.h"

#include <bc6h/basisu_bc6h.h>

TEST_CASE("BC6H encoder accepts the maximum half-float in a smooth block")
{
   basist::astc_6x6_hdr::fast_encode_bc6h_init();

   basist::half_float pixels[16 * 3] = {};
   for (int i = 0; i < 16; i++)
      pixels[i * 3] = 0x7BFF;
   pixels[1] = 1;

   basist::bc6h_block block;
   const basist::astc_6x6_hdr::fast_bc6h_params params;
   basist::astc_6x6_hdr::fast_encode_bc6h(pixels, &block, params);

   bool encoded = false;
   for (const uint8_t byte : block.m_bytes)
      encoded |= byte != 0;
   CHECK(encoded);
}
