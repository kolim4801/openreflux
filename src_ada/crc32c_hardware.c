#include <stdint.h>
#include <string.h>

#if defined(__aarch64__) && defined(__linux__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
#include <arm_acle.h>
#include <asm/hwcap.h>
#include <sys/auxv.h>

#define CRC_TARGET __attribute__((target("+crc")))
#define CRC_UPDATE_WORD __crc32cd
#define CRC_UPDATE_BYTE __crc32cb

static int has_crc32c(void)
{
    return (getauxval(AT_HWCAP) & HWCAP_CRC32) != 0;
}

#elif defined(__x86_64__)
#include <nmmintrin.h>

#define CRC_TARGET __attribute__((target("sse4.2")))
#define CRC_UPDATE_WORD _mm_crc32_u64
#define CRC_UPDATE_BYTE _mm_crc32_u8

static int has_crc32c(void)
{
    return __builtin_cpu_supports("sse4.2") != 0;
}
#endif

#if defined(CRC_TARGET)
CRC_TARGET
static uint32_t native_crc32c(const uint8_t *input, uint64_t length, uint32_t initial)
{
    uint32_t crc = ~initial;
    while (length >= sizeof(uint64_t)) {
        uint64_t word;
        memcpy(&word, input, sizeof word);
        crc = (uint32_t)CRC_UPDATE_WORD(crc, word);
        input += sizeof word;
        length -= sizeof word;
    }
    while (length > 0) {
        crc = CRC_UPDATE_BYTE(crc, *input++);
        --length;
    }
    return ~crc;
}
#endif

int rfx_crc32c_hardware(const void *input, uint64_t length, uint32_t initial, uint32_t *result)
{
#if defined(CRC_TARGET)
    if (!has_crc32c()) return 0;
    *result = native_crc32c(input, length, initial);
    return 1;
#else
    (void)input;
    (void)length;
    (void)initial;
    (void)result;
    return 0;
#endif
}
