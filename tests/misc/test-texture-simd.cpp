// license:GPLv3+

#include "core/stdafx.h"
#include "../vpx-test.h"

#include "doctest.h"

#include "renderer/Texture.h"
#include "utils/hash.h"

#include <random>

// The texture conversions have build dependent SIMD paths (SSE2, SSSE3, SSE4.1 for BGFX, NEON through sse2neon): compare them
// bit exact with per-pixel references, over sizes and output offsets covering the alignment prologue, SIMD loop and tail

namespace
{
   std::mt19937 rng(4710);

   template <typename T> std::vector<T> RandomData(const size_t count)
   {
      std::vector<T> v(count);
      std::uniform_int_distribution<unsigned int> d(0, 0xFFFFFFFFu);
      for (T& x : v)
         x = static_cast<T>(d(rng));
      return v;
   }

   uint32_t FloatBits(const float f) { uint32_t u; memcpy(&u, &f, sizeof(u)); return u; }
   float BitsFloat(const uint32_t u) { float f; memcpy(&f, &u, sizeof(f)); return f; }

   constexpr size_t maxPixels = 67; // > 4x the widest SIMD step (16 pixels), odd, so every tail length is covered
   constexpr size_t maxOffset = 4;  // output offsets (in elements) to vary the alignment of the destination
}

TEST_CASE("copy_bgra_rgba swaps R and B, optionally forcing opaque alpha")
{
   const std::vector<unsigned int> src = RandomData<unsigned int>(maxPixels);
   for (size_t off = 0; off < maxOffset; ++off)
      for (size_t n = 0; n <= maxPixels; ++n)
      {
         std::vector<unsigned int> dst(n + off), dstOpaque(n + off);
         copy_bgra_rgba<false>(dst.data() + off, src.data(), n);
         copy_bgra_rgba<true>(dstOpaque.data() + off, src.data(), n);
         for (size_t i = 0; i < n; ++i)
         {
            const unsigned int s = src[i];
            const unsigned int expected = (s & 0xFF00FF00u) | ((s >> 16) & 0xFFu) | ((s & 0xFFu) << 16);
            REQUIRE(dst[off + i] == expected);
            REQUIRE(dstOpaque[off + i] == (expected | 0xFF000000u));
         }
      }
}

TEST_CASE("copy_rgba_rgb and copy_rgb_rgba (8 bit) convert between 4 and 3 bytes per pixel")
{
   const std::vector<unsigned int> rgba = RandomData<unsigned int>(maxPixels);
   const std::vector<unsigned char> rgb = RandomData<unsigned char>(maxPixels * 3);
   for (size_t off = 0; off < maxOffset; ++off)
      for (size_t n = 0; n <= maxPixels; ++n)
      {
         std::vector<unsigned char> d3(n * 3 + off), d3bgr(n * 3 + off);
         copy_rgba_rgb<false>(d3.data() + off, rgba.data(), n);
         copy_rgba_rgb<true>(d3bgr.data() + off, rgba.data(), n);
         std::vector<unsigned int> d4(n + off), d4bgr(n + off);
         copy_rgb_rgba<false>(d4.data() + off, rgb.data(), n);
         copy_rgb_rgba<true>(d4bgr.data() + off, rgb.data(), n);
         for (size_t i = 0; i < n; ++i)
         {
            for (int c = 0; c < 3; ++c)
            {
               REQUIRE(d3[off + i * 3 + c] == ((rgba[i] >> (8 * c)) & 0xFF));
               REQUIRE(d3bgr[off + i * 3 + c] == ((rgba[i] >> (8 * (2 - c))) & 0xFF));
            }
            REQUIRE(d4[off + i] == (rgb[i * 3] | (rgb[i * 3 + 1] << 8) | (rgb[i * 3 + 2] << 16) | 0xFF000000u));
            REQUIRE(d4bgr[off + i] == (rgb[i * 3 + 2] | (rgb[i * 3 + 1] << 8) | (rgb[i * 3] << 16) | 0xFF000000u));
         }
      }
}

TEST_CASE("copy_bgr_rgb swaps R and B of 3 byte pixels")
{
   const std::vector<unsigned char> src = RandomData<unsigned char>(maxPixels * 3);
   for (size_t off = 0; off < maxOffset; ++off)
      for (size_t n = 0; n <= maxPixels; ++n)
      {
         std::vector<unsigned char> dst(n * 3 + off);
         copy_bgr_rgb(dst.data() + off, src.data(), n);
         for (size_t i = 0; i < n; ++i)
         {
            REQUIRE(dst[off + i * 3] == src[i * 3 + 2]);
            REQUIRE(dst[off + i * 3 + 1] == src[i * 3 + 1]);
            REQUIRE(dst[off + i * 3 + 2] == src[i * 3]);
         }
      }
}

TEST_CASE("copy_rgb_rgba (fp16 and fp32) adds an alpha of 1")
{
   const std::vector<uint16_t> h = RandomData<uint16_t>(maxPixels * 3);
   const std::vector<unsigned int> f = RandomData<unsigned int>(maxPixels * 3);
   for (size_t off = 0; off < maxOffset; ++off)
      for (size_t n = 0; n <= maxPixels; ++n)
      {
         std::vector<uint16_t> dh(n * 4 + off);
         copy_rgb_rgba(dh.data() + off, h.data(), n);
         std::vector<float> df(n * 4 + off);
         copy_rgb_rgba(df.data() + off, reinterpret_cast<const float*>(f.data()), n);
         for (size_t i = 0; i < n; ++i)
         {
            for (int c = 0; c < 3; ++c)
            {
               REQUIRE(dh[off + i * 4 + c] == h[i * 3 + c]);
               REQUIRE(FloatBits(df[off + i * 4 + c]) == f[i * 3 + c]);
            }
            REQUIRE(dh[off + i * 4 + 3] == 0x3C00);
            REQUIRE(df[off + i * 4 + 3] == 1.f);
         }
      }
}

TEST_CASE("half2float_rgb_rgba matches half2float for all 65536 halves")
{
   std::vector<uint16_t> src(65536 + 2); // multiple of 3 pixels, padded with zeros
   for (size_t i = 0; i < 65536; ++i)
      src[i] = static_cast<uint16_t>(i);
   const size_t n = src.size() / 3;
   std::vector<float> dst(n * 4);
   half2float_rgb_rgba(dst.data(), src.data(), n);
   for (size_t i = 0; i < n; ++i)
   {
      for (int c = 0; c < 3; ++c)
      {
         INFO("half 0x" << std::hex << src[i * 3 + c]);
         REQUIRE(FloatBits(dst[i * 4 + c]) == FloatBits(half2float(src[i * 3 + c])));
      }
      REQUIRE(dst[i * 4 + 3] == 1.f);
   }
}

TEST_CASE("float2half variants match float2half_noLUT")
{
   // Normal floats only (no float denormals, which depend on the FTZ/DAZ state), covering the fp16 normal and denormal
   // range, overflow, and for the full variant +-0, Inf and NaN
   std::uniform_real_distribution<float> exponent(-24.f, 17.f), mantissa(1.f, 2.f);
   std::vector<float> full, finite, positive;
   for (int i = 0; i < 4096; ++i)
   {
      const float v = std::ldexp(mantissa(rng), static_cast<int>(exponent(rng)));
      const float s = (i & 1) ? -v : v;
      full.push_back(s);
      if (v <= 65504.f)
      {
         finite.push_back(s);
         positive.push_back(v);
      }
   }
   for (const float special : { 0.f, -0.f, 65504.f, -65504.f, 65520.f, 1e10f, -1e10f, BitsFloat(0x7F800000u), BitsFloat(0xFF800000u), BitsFloat(0x7FC00001u) })
      full.push_back(special);

   const auto check = [](void (*convert)(uint16_t*, const float*, size_t), const std::vector<float>& src)
   {
      for (size_t off = 0; off < 8; ++off)
         for (const size_t n : { src.size(), src.size() - 1, src.size() - 7, static_cast<size_t>(15), static_cast<size_t>(8), static_cast<size_t>(1) })
         {
            std::vector<uint16_t> dst(n + off);
            convert(dst.data() + off, src.data(), n);
            for (size_t i = 0; i < n; ++i)
            {
               INFO("float bits 0x" << std::hex << FloatBits(src[i]) << " offset " << std::dec << off << " count " << n);
               REQUIRE(dst[off + i] == float2half_noLUT(src[i]));
            }
         }
   };
   check(float2half, full);
   check(float2half_noF16MaxInfNaN, finite);
   check(float2half_pos_noF16MaxInfNaN, positive);
}

TEST_CASE("StringHash is ASCII case insensitive, as StrCompareNoCase")
{
   std::uniform_int_distribution<int> byte(1, 255);
   for (size_t len = 0; len <= 50; ++len)
      for (int rep = 0; rep < 20; ++rep)
      {
         string s(len, ' ');
         for (char& c : s)
            c = static_cast<char>(byte(rng));
         string lower = s, upper = s;
         for (char& c : lower)
            c = cLower(c);
         for (char& c : upper)
            c = cUpper(c);
         REQUIRE(StrCompareNoCase(s, lower));
         REQUIRE(StringHash(s) == StringHash(lower));
         REQUIRE(StringHash(s) == StringHash(upper));
      }
   // the bytes next to the ASCII letter ranges, and non-ASCII letters, are not folded
   CHECK(StringHash("@[`{") != StringHash("`{@["));
   CHECK(StringHash("Wall001") == StringHash("WALL001"));
   CHECK(StringHash("Wall001") != StringHash("Wall002"));
   CHECK(StringHash(string("abc", 3)) != StringHash(string("abc\0", 4))); // the zero padded tail does not collide
}
