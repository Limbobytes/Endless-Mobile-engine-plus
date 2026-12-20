/* Minimal stand-in for the NDK's sources/android/cpufeatures/cpu-features.h.
 *
 * The official Android NDK is not available in this build environment
 * (Termux clang + ndk-sysroot/ndk-multilib instead). SDL2's CMake adds
 * ${ANDROID_NDK}/sources/android/cpufeatures/cpu-features.c to the build;
 * pointing -DANDROID_NDK at this directory satisfies that reference.
 *
 * SDL2 only uses android_getCpuFamily()/android_getCpuFeatures() and the
 * ANDROID_CPU_ARM_FEATURE_* constants (src/cpuinfo/SDL_cpuinfo.c), and only
 * in the branch guarded by !HAVE_GETAUXVAL — which bionic never takes.
 * The declarations here match the NDK names/types so the code compiles.
 */
#ifndef _ANDROID_CPU_FEATURES_H
#define _ANDROID_CPU_FEATURES_H

#include <stdint.h>

typedef enum AndroidCpuFamily {
	ANDROID_CPU_FAMILY_UNKNOWN = 0,
	ANDROID_CPU_FAMILY_ARM     = 1,
	ANDROID_CPU_FAMILY_X86     = 2,
	ANDROID_CPU_FAMILY_MIPS    = 3,
	ANDROID_CPU_FAMILY_X86_64  = 4,
	ANDROID_CPU_FAMILY_ARM64_V8A = 5,
	ANDROID_CPU_FAMILY_RISCV64 = 6
} AndroidCpuFamily;

enum _ANDROID_CPU_ARM_FEATURE {
	ANDROID_CPU_ARM_FEATURE_ARMv7  = 1 << 0,
	ANDROID_CPU_ARM_FEATURE_NEON   = 1 << 1,
	ANDROID_CPU_ARM_FEATURE_VFPv3  = 1 << 2,
	ANDROID_CPU_ARM_FEATURE_VFPv4  = 1 << 3,
	ANDROID_CPU_ARM_FEATURE_IDIVA  = 1 << 4,
	ANDROID_CPU_ARM_FEATURE_IDIVT  = 1 << 5,
	ANDROID_CPU_ARM_FEATURE_LDREX  = 1 << 6,
	ANDROID_CPU_ARM_FEATURE_LED    = 1 << 7
};

#ifdef __cplusplus
extern "C" {
#endif

AndroidCpuFamily android_getCpuFamily(void);
uint64_t android_getCpuFeatures(void);

#ifdef __cplusplus
}
#endif

#endif /* _ANDROID_CPU_FEATURES_H */