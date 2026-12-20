/* Minimal stand-in for the NDK's cpufeatures implementation.
 * See cpu-features.h in this directory for why this exists.
 * HWCAP_NEON is bit 1 on both arm and arm64 bionic auxv.
 */
#include "cpu-features.h"

#include <sys/auxv.h>

#define HWCAP_NEON_BIT (1UL << 1)

AndroidCpuFamily android_getCpuFamily(void)
{
	/* SDL2 compares against ANDROID_CPU_FAMILY_ARM; keep that consistent. */
	return ANDROID_CPU_FAMILY_ARM;
}

uint64_t android_getCpuFeatures(void)
{
	uint64_t features = 0;
	if (getauxval(AT_HWCAP) & HWCAP_NEON_BIT)
		features |= ANDROID_CPU_ARM_FEATURE_NEON;
	return features;
}