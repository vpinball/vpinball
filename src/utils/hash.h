// license:GPLv3+

#pragma once

#include "unordered_dense.h"

// ASCII case-insensitive string hash (as StrCompareNoCase), for in-memory maps only (values differ between builds):
// CRC32C where the build targets it (x86/x64 SSE4.2, i.e. BGFX; AArch64 with CRC32), else djb2 (with XOR)
#if defined(__SSE4_2__) && (defined(_M_X64) || defined(_M_IX86) || defined(__x86_64__) || defined(__i386__))
#define STRINGHASH_CRC32C
// CRC32C of 16 bytes lower cased as cLower, 'A'..'Z' ^ 32 (minus 0xC1, 'A'..'Z' are -128..-103: a signed compare finds them)
__forceinline uint32_t StringHashBlock(uint32_t crc, const char* const p)
{
   __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(p));
   v = _mm_xor_si128(v, _mm_and_si128(_mm_cmplt_epi8(_mm_sub_epi8(v, _mm_set1_epi8(static_cast<char>(0xC1))), _mm_set1_epi8(static_cast<char>(0x9A))), _mm_set1_epi8(32)));
#if defined(_M_X64) || defined(__x86_64__)
   crc = static_cast<uint32_t>(_mm_crc32_u64(crc, static_cast<uint64_t>(_mm_cvtsi128_si64(v))));
   return static_cast<uint32_t>(_mm_crc32_u64(crc, static_cast<uint64_t>(_mm_cvtsi128_si64(_mm_unpackhi_epi64(v, v)))));
#else
   crc = _mm_crc32_u32(crc, static_cast<uint32_t>(_mm_cvtsi128_si32(v)));
   crc = _mm_crc32_u32(crc, static_cast<uint32_t>(_mm_extract_epi32(v, 1)));
   crc = _mm_crc32_u32(crc, static_cast<uint32_t>(_mm_extract_epi32(v, 2)));
   return _mm_crc32_u32(crc, static_cast<uint32_t>(_mm_extract_epi32(v, 3)));
#endif
}
#elif defined(__ARM_FEATURE_CRC32) && (defined(_M_ARM64) || defined(__aarch64__))
#define STRINGHASH_CRC32C
#if defined(__clang__) || defined(__GNUC__)
#include <arm_acle.h>
#else
#include <intrin.h>
#endif
// CRC32C of 16 bytes lower cased as cLower, 'A'..'Z' ^ 32
__forceinline uint32_t StringHashBlock(const uint32_t crc, const char* const p)
{
   uint8x16_t v = vld1q_u8(reinterpret_cast<const uint8_t*>(p));
   v = veorq_u8(v, vandq_u8(vcltq_u8(vsubq_u8(v, vdupq_n_u8('A')), vdupq_n_u8(26)), vdupq_n_u8(32)));
   return __crc32cd(__crc32cd(crc, vgetq_lane_u64(vreinterpretq_u64_u8(v), 0)), vgetq_lane_u64(vreinterpretq_u64_u8(v), 1));
}
#endif

inline size_t StringHash(const string& str)
{
   const size_t l = str.length();
#ifdef STRINGHASH_CRC32C
   uint32_t crc = ~static_cast<uint32_t>(l); // length seeded, as the last block is zero padded
   size_t i = 0;
   for (; i + 16 <= l; i += 16)
      crc = StringHashBlock(crc, str.data() + i);
   if (i < l)
   {
      char tail[16] = {};
      memcpy(tail, str.data() + i, l - i);
      crc = StringHashBlock(crc, tail);
   }
   return crc;
#else
   unsigned int hash = 5381;
   for (size_t i = 0; i < l; ++i)
      hash = ((hash << 5) + hash) ^ cLower(str[i]); /* hash * 33 ^ str[i] */
   return hash;
#endif
}

// simple hash (FNV1-a), but good enough for the obj loader (i.e. hash gen speed matters!)
// in general a very good hash, but for large data blocks other ones (XXH3, etc) can be much faster and higher quality
template <size_t T>
size_t FloatHash(const float a[T])
{
   const unsigned char * __restrict in = reinterpret_cast<const unsigned char*>(a);
   unsigned int ret = 0x811c9dc5u;
   for (size_t i = 0; i < (T * sizeof(float)); ++i)
      ret = (ret ^ *in++) * 0x1000193u;

   /* optional post process scamble
   hash += hash << 13;
   hash ^= hash >> 7;
   hash += hash << 3;
   hash ^= hash >> 17;
   hash += hash << 5;
   */

   return ret;
}

struct StringHashFunctor
{
   size_t operator()(const string& str) const
   {
      // use case-insensitive hash because user can enter the names in lower case from the script
      return StringHash(str);
   }
};

struct StringComparator
{
   bool operator()(const string& str1, const string& str2) const
   {
      // use case-insensitive compare because user can enter the names in lower case from the script
      return StrCompareNoCase(str1, str2);
   }
};

//

// ignores Idx-int completely!
struct Vertex3D_NoTex2IdxHashFunctor
{
   size_t operator()(const std::pair<const Vertex3D_NoTex2*,const unsigned int>& a) const
   {
      return FloatHash<sizeof(Vertex3D_NoTex2)/sizeof(float)>((const float*)a.first);
   }
};

// ignores Idx-int completely!
struct Vertex3D_NoTex2IdxComparator
{
   bool operator()(const std::pair<const Vertex3D_NoTex2*,const unsigned int>& a, const std::pair<const Vertex3D_NoTex2*,const unsigned int>& b) const
   {
      return memcmp(a.first, b.first, sizeof(Vertex3D_NoTex2)) == 0;
   }
};

template <>
struct ankerl::unordered_dense::hash<std::pair<unsigned, unsigned>>
{
   using is_avalanching = void;

   [[nodiscard]] auto operator()(std::pair<unsigned, unsigned> const& x) const noexcept -> uint64_t {
      return detail::hash_impl::hash_int((uint64_t)x.first | (((uint64_t)x.second) << 32));
   }
};

template <>
struct ankerl::unordered_dense::hash<std::pair<int, int>>
{
   using is_avalanching = void;

   [[nodiscard]] auto operator()(std::pair<int, int> const& x) const noexcept -> uint64_t {
      return detail::hash_impl::hash_int((uint64_t)(uint32_t)x.first | (((uint64_t)(uint32_t)x.second) << 32));
   }
};
