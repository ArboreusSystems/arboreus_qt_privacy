// ----------------------------------------------------------
/*!
	\headerfile APrivateObfuscation
	\title
	\brief Template file wizard/classes/cpp/file.h

	\list
	\li @notice Template file classes/file.h
	\li @copyright Arboreus (http://arboreus.systems)
	\li @author Alexandr Kirilov (http://alexandr.kirilov.me)
	\li @created 23/12/2026 at 16:17:08
	\endlist
*/
// ----------------------------------------------------------

#ifndef APRIVATEOBFUSCATION_H
#define APRIVATEOBFUSCATION_H

#ifdef __cplusplus

// Never pass a macro as a format string (printf, syslog, NSLog): in Release it
// is not a literal, so -Werror=format-security stops the build. Debug does not
// report it.
//     printf("%s", A_OBFUSCATE("text"));     // ok
//     NSLog(@"%s", A_OBFUSCATE("text"));     // ok
//     printf(A_OBFUSCATE("text"));           // error in Release

#if defined(A_OBFUSCATION_ENABLED)

#include <obfuscate.h>

// Default engine: valid until the calling thread exits, every architecture.
#define A_OBFUSCATE(str) (static_cast<const char *>(AY_OBFUSCATE(str)))

// jm::xorstr availability: x86 (SSE2) and AArch64 (NEON). 32-bit ARM uses the
// ay fallback below, which is inline-safe too.
#ifndef A_OBFUSCATION_HAS_XORSTR
	#if defined(__x86_64__) || defined(_M_X64) \
			|| defined(__i386__) || defined(_M_IX86) \
			|| defined(__aarch64__) || defined(_M_ARM64)
		#define A_OBFUSCATION_HAS_XORSTR 1
	#else
		#define A_OBFUSCATION_HAS_XORSTR 0
	#endif
#endif

#if A_OBFUSCATION_HAS_XORSTR
	// Force xorstr's 128-bit SSE2 path on x86: AVX/AVX2 are not in the x86-64
	// or Android x86 baseline, so the default AVX path fails to compile without
	// -mavx2 and would fault at runtime on CPUs without it. ARM uses NEON and
	// is unaffected.
	#ifndef JM_XORSTR_DISABLE_AVX_INTRINSICS
		#define JM_XORSTR_DISABLE_AVX_INTRINSICS
	#endif
	#include <xorstr.hpp>
	#define A_OBFUSCATE_X(str) (static_cast<const char *>(xorstr_(str)))
#else
	#define A_OBFUSCATE_X(str) (static_cast<const char *>(AY_OBFUSCATE(str)))
#endif

#else // A_OBFUSCATION_ENABLED not defined (e.g. Debug): no obfuscation.

#define A_OBFUSCATE(str)   (str)
#define A_OBFUSCATE_X(str) (str)

#endif // A_OBFUSCATION_ENABLED

#endif // __cplusplus

#endif // APRIVATEOBFUSCATION_H
