# ------------------------------
# APrivateHardening
#
# @description Source-less INTERFACE library that applies compiler and linker
#   hardening and security settings to every target of a Qt 6.12+ CMake
#   project. Supported platforms: iOS, macOS (Apple Clang, Xcode or Ninja
#   generators) and Android (NDK Clang, every ABI). Supported languages:
#   C, C++, Objective-C, Objective-C++ and Swift.
#
#   Any other platform, compiler or Qt version stops the configure step with
#   FATAL_ERROR, so a build can never ship without hardening.
#
#   What is applied:
#     - Stack protection: -fstack-protector-strong, -fstack-clash-protection
#       (not on Android armeabi-v7a).
#     - Zero initialisation of uninitialised stack variables:
#       -ftrivial-auto-var-init=zero.
#     - Position independent code: POSITION_INDEPENDENT_CODE ON, -pie for
#       executables.
#     - Android ELF hardening: -z relro, -z now, -z noexecstack, and
#       --no-undefined for shared and module libraries.
#     - Android 64-bit ABIs (arm64-v8a, x86_64): 16 KB page alignment
#       (-z max-page-size=16384), required by Google Play for Android 15+.
#     - Android arm64-v8a: -mbranch-protection=standard (PAC + BTI).
#     - _FORTIFY_SOURCE=3 (2 on Android armeabi-v7a) in Release, MinSizeRel
#       and RelWithDebInfo.
#     - Security warnings as errors: format-security, array-bounds, vla,
#       return-type, plus Objective-C safety warnings.
#     - Qt safety definitions (compile definitions): QT_NO_CAST_FROM_ASCII,
#       QT_NO_CAST_TO_ASCII, QT_NO_CAST_FROM_BYTEARRAY,
#       QT_NO_URL_CAST_FROM_STRING, QT_DISABLE_DEPRECATED_BEFORE,
#       QT_STRICT_ITERATORS.
#     - Hidden symbol visibility and hidden inline functions.
#     - Objective-C ARC.
#     - Swift: -enforce-exclusivity=checked, -strict-memory-safety and a
#       configure error for flags that disable runtime safety checks
#       (-Ounchecked, -enforce-exclusivity=unchecked, -remove-runtime-asserts,
#       SWIFT_DISABLE_SAFETY_CHECKS).
#     - Optional AddressSanitizer + UndefinedBehaviorSanitizer for
#       non-Release builds. On Android and iOS the sanitizer runtime must be
#       packaged into the APK/IPA.
#
# Usage:
#
#   Add the directory AFTER project(), so the compilers are known:
#
#     cmake_minimum_required(VERSION 3.21)
#     project(MyApp VERSION 1.0 LANGUAGES CXX)
#
#     find_package(Qt6 6.12 REQUIRED COMPONENTS Quick)
#     qt_standard_project_setup(REQUIRES 6.12)
#
#     # Inside the source tree:
#     add_subdirectory(3rdparty/APrivateHardening)
#     # Outside the source tree a binary directory is required:
#     # add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../APrivateHardening APrivateHardening)
#
#     qt_add_executable(myapp main.cpp)
#     qt_add_qml_module(myapp URI MyApp QML_FILES Main.qml)
#     target_link_libraries(myapp PRIVATE Qt6::Quick)
#
#   OBJC, OBJCXX and Swift may be enabled before or after add_subdirectory():
#   their settings are prepared when the hardening is applied.
#
#   The project must use the same Qt version that APrivateHardening found,
#   otherwise the configure step fails.
#
# How the hardening reaches the targets:
#
#   1. Automatically (default). At the end of the configure step of the
#      directory that called add_subdirectory(), every target defined in that
#      directory and in all of its subdirectories is hardened, including the
#      targets created by Qt's deferred finalizers (qt_finalize_target()).
#
#   2. Manually, after all enable_language() calls (useful with
#      A_APrivateHardening_HARDENING_AUTO_APPLY OFF):
#
#        fPrivateHardeningApply(myapp mylib)
#        fPrivateHardeningApplyDirectory(${CMAKE_CURRENT_SOURCE_DIR})
#
#   3. Classic linking. Only the usage requirements are applied: no PIC,
#      visibility or native Xcode settings, and no Objective-C/Swift settings
#      for languages enabled later:
#
#        target_link_libraries(myapp PRIVATE ARB::APrivateHardening)
#
# Opting out (e.g. third-party code):
#
#   set_target_properties(thirdparty PROPERTIES A_PRIVATE_HARDENING_SKIP ON)
#   set_directory_properties(PROPERTIES A_PRIVATE_HARDENING_SKIP ON)  # this directory + subdirectories
#
#   Imported, INTERFACE and UTILITY (custom) targets are always skipped.
#
# Options (cache variables, set with -D on the command line or before
# add_subdirectory()):
#
#   A_APrivateHardening_HARDENING_AUTO_APPLY                   ON        Harden all targets automatically.
#   A_APrivateHardening_HARDENING_HIDDEN_VISIBILITY            ON        Hidden symbol visibility.
#   A_APrivateHardening_HARDENING_WERROR                       ON        Security warnings are errors.
#   A_APrivateHardening_HARDENING_QT_DEFINES                   ON        Qt safety definitions.
#   A_APrivateHardening_HARDENING_QT_DISABLE_DEPRECATED_BEFORE 0x060000  QT_DISABLE_DEPRECATED_BEFORE value.
#   A_APrivateHardening_HARDENING_OBJC_ARC                     ON        Objective-C ARC.
#   A_APrivateHardening_HARDENING_SWIFT_STRICT_MEMORY_SAFETY   ON        Swift 6.2+ memory safety warnings.
#   A_APrivateHardening_HARDENING_SWIFT_STRICT_CONCURRENCY     OFF       Complete Swift data-race checks.
#   A_APrivateHardening_ENTERPRISE_SANITIZERS                  OFF       ASan + UBSan (non-Release only).
#
#   Example:
#
#     cmake -S . -B build -G Xcode -DCMAKE_SYSTEM_NAME=iOS \
#           -DA_APrivateHardening_HARDENING_WERROR=OFF
#
# @stdout Platform, compiler and Qt version; skipped unsupported flags;
#   the directory scheduled for automatic hardening.
# @exitcode 0 Configure succeeds.
# @exitcode 1 FATAL_ERROR on an unsupported platform, compiler or Qt version,
#   sanitizers in a Release build, or Swift flags that disable safety checks.

cmake_minimum_required(VERSION 3.30)

set(A_NAME_TARGET APrivateHardening)
set(A_PREFIX A_${A_NAME_TARGET})
set(${A_PREFIX}_DIR_ROOT ${CMAKE_CURRENT_SOURCE_DIR})

if(TARGET ${A_NAME_TARGET})
	message(STATUS "${A_NAME_TARGET}: already added, skipping")
	return()
endif()

project(${A_NAME_TARGET} VERSION 3.0.0 LANGUAGES C CXX)

set_property(GLOBAL PROPERTY A_PRIVATE_HARDENING_NAME ${A_NAME_TARGET})


# ------------------------------
# @description Restores A_NAME_TARGET and A_PREFIX in the current scope from
#   the global property A_PRIVATE_HARDENING_NAME. Called first in every
#   function, because the functions may run in another directory (deferred
#   calls, manual calls from the project) where these variables are not set
#   or have a different value. Being a macro, it sets the variables in the
#   calling function's scope only.
# @noargs
# @set A_NAME_TARGET Name of the hardening target (APrivateHardening).
# @set A_PREFIX Variable prefix (APrivateHardening).
# @stdout Nothing.
# @exitcode 0 Always.

macro(fPrivateHardeningScope)
	get_property(A_NAME_TARGET GLOBAL PROPERTY A_PRIVATE_HARDENING_NAME)
	set(A_PREFIX A_${A_NAME_TARGET})
endmacro()
# ------------------------------


option(${A_PREFIX}_HARDENING_AUTO_APPLY "Apply hardening to all targets of the including project" ON)
option(${A_PREFIX}_HARDENING_HIDDEN_VISIBILITY "Use hidden symbol visibility for hardened targets" ON)
option(${A_PREFIX}_HARDENING_WERROR "Treat security related warnings as errors" ON)
option(${A_PREFIX}_HARDENING_QT_DEFINES "Add Qt safety compile definitions" ON)
set(${A_PREFIX}_HARDENING_QT_DISABLE_DEPRECATED_BEFORE "0x060000" CACHE STRING "Value of QT_DISABLE_DEPRECATED_BEFORE for hardened targets")
option(${A_PREFIX}_HARDENING_OBJC_ARC "Compile Objective-C/C++ with ARC" ON)
option(${A_PREFIX}_HARDENING_SWIFT_STRICT_MEMORY_SAFETY "Swift strict memory safety diagnostics (Swift 6.2+)" ON)
option(${A_PREFIX}_HARDENING_SWIFT_STRICT_CONCURRENCY "Swift complete strict concurrency checking" OFF)
option(${A_PREFIX}_ENTERPRISE_SANITIZERS "Inject heavy memory/undefined behavior monitoring" OFF)

set(${A_PREFIX}_HARDENING_QT_MIN_VERSION 6.12)

if(IOS)
	set(${A_PREFIX}_PLATFORM "iOS")
elseif(APPLE AND CMAKE_SYSTEM_NAME STREQUAL "Darwin")
	set(${A_PREFIX}_PLATFORM "macOS")
elseif(ANDROID)
	set(${A_PREFIX}_PLATFORM "Android")
else()
	message(FATAL_ERROR
		"${A_NAME_TARGET}: unsupported platform '${CMAKE_SYSTEM_NAME}'. "
		"Supported platforms: iOS, macOS, Android.")
endif()

foreach(${A_PREFIX}_I_LANGUAGES C CXX)
	if(NOT CMAKE_${${A_PREFIX}_I_LANGUAGES}_COMPILER_ID MATCHES "^(Apple)?Clang$")
		message(FATAL_ERROR
			"${A_NAME_TARGET}: unsupported ${${A_PREFIX}_I_LANGUAGES} compiler "
			"'${CMAKE_${${A_PREFIX}_I_LANGUAGES}_COMPILER_ID}'. Apple Clang (iOS/macOS) or "
			"NDK Clang (Android) is required.")
	endif()
endforeach()

find_package(Qt6 ${${A_PREFIX}_HARDENING_QT_MIN_VERSION} REQUIRED COMPONENTS Core)
set_property(GLOBAL PROPERTY A_PRIVATE_HARDENING_QT_VERSION "${Qt6_VERSION}")

set(${A_PREFIX}_IS_ANDROID_ARM32 FALSE)
if(ANDROID)
	if(CMAKE_ANDROID_ARCH_ABI STREQUAL "armeabi-v7a" OR ANDROID_ABI STREQUAL "armeabi-v7a")
		set(${A_PREFIX}_IS_ANDROID_ARM32 TRUE)
	endif()
	set(${A_PREFIX}_ANDROID_ABI "${ANDROID_ABI}")
	if(${A_PREFIX}_ANDROID_ABI STREQUAL "")
		set(${A_PREFIX}_ANDROID_ABI "${CMAKE_ANDROID_ARCH_ABI}")
	endif()
	set(${A_PREFIX}_PLATFORM "${${A_PREFIX}_PLATFORM} ${${A_PREFIX}_ANDROID_ABI}")
endif()

message(STATUS "${A_NAME_TARGET}: ${${A_PREFIX}_PLATFORM}, ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}, Qt ${Qt6_VERSION}")

add_library(${A_NAME_TARGET} INTERFACE)
add_library(ARB::${A_NAME_TARGET} ALIAS ${A_NAME_TARGET})


# ------------------------------
# @description Defines the generator expressions shared by every hardening
#   setting in the calling scope. With the Xcode generator the Objective-C
#   warnings condition covers every Clang language, because Xcode cannot
#   always separate C from Objective-C flags.
# @noargs
# @set ${A_PREFIX}_CLANG True for C, C++, Objective-C and Objective-C++.
# @set ${A_PREFIX}_SWIFT True for Swift.
# @set ${A_PREFIX}_OBJC True for Objective-C/C++ (every Clang language with Xcode).
# @set ${A_PREFIX}_OPTIMISED True for Release, MinSizeRel and RelWithDebInfo.
# @set ${A_PREFIX}_IS_EXECUTABLE True when the target is an executable.
# @set ${A_PREFIX}_IS_LINKED True for executables, shared and module libraries.
# @set ${A_PREFIX}_IS_SHARED True for shared and module libraries.
# @set ${A_PREFIX}_SWIFT_LINK True when swiftc links the target.
# @set ${A_PREFIX}_SANITISE_CONDITIONS True when sanitizers are injected.
# @stdout Nothing.
# @exitcode 0 Always.

macro(fPrivateHardeningGenexConstants)
	set(${A_PREFIX}_CLANG "$<COMPILE_LANGUAGE:C,CXX,OBJC,OBJCXX>")
	set(${A_PREFIX}_SWIFT "$<COMPILE_LANGUAGE:Swift>")
	if(CMAKE_GENERATOR STREQUAL "Xcode")
		set(${A_PREFIX}_OBJC "${${A_PREFIX}_CLANG}")
	else()
		set(${A_PREFIX}_OBJC "$<COMPILE_LANGUAGE:OBJC,OBJCXX>")
	endif()
	set(${A_PREFIX}_OPTIMISED "$<CONFIG:Release,MinSizeRel,RelWithDebInfo>")
	set(${A_PREFIX}_IS_EXECUTABLE "$<STREQUAL:$<TARGET_PROPERTY:TYPE>,EXECUTABLE>")
	set(${A_PREFIX}_IS_LINKED "$<IN_LIST:$<TARGET_PROPERTY:TYPE>,EXECUTABLE;SHARED_LIBRARY;MODULE_LIBRARY>")
	set(${A_PREFIX}_IS_SHARED "$<IN_LIST:$<TARGET_PROPERTY:TYPE>,SHARED_LIBRARY;MODULE_LIBRARY>")
	set(${A_PREFIX}_SWIFT_LINK "$<LINK_LANGUAGE:Swift>")
	get_property(${A_PREFIX}_SANITISE_CONDITIONS GLOBAL PROPERTY A_PRIVATE_HARDENING_SANITISE_COND)
endmacro()
# ------------------------------


set_property(GLOBAL PROPERTY A_PRIVATE_HARDENING_SANITISE_COND "0")
if(${A_PREFIX}_ENTERPRISE_SANITIZERS)
	get_property(${A_PREFIX}_IS_MULTI_CONFIG GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
	if(NOT ${${A_PREFIX}_IS_MULTI_CONFIG})
		if(CMAKE_BUILD_TYPE STREQUAL "Release" OR CMAKE_BUILD_TYPE STREQUAL "MinSizeRel")
			message(FATAL_ERROR "Enterprise Sanitizers cannot be added to Production/Release packages")
		endif()
		set_property(GLOBAL PROPERTY A_PRIVATE_HARDENING_SANITISE_COND "1")
	else()
		set_property(GLOBAL PROPERTY A_PRIVATE_HARDENING_SANITISE_COND "$<NOT:$<CONFIG:Release,MinSizeRel>>")
	endif()
	message(STATUS "${A_NAME_TARGET}: injecting Address and Undefined Behavior Sanitizers")
	if(ANDROID)
		message(STATUS
			"${A_NAME_TARGET}: the sanitizer runtime (libclang_rt.asan-*-android.so and a wrap.sh) "
			"must be packaged into the APK, otherwise the app crashes on launch.")
	elseif(IOS)
		message(STATUS
			"${A_NAME_TARGET}: the sanitizer runtime (libclang_rt.asan_ios_dynamic.dylib, "
			"libclang_rt.ubsan_ios_dynamic.dylib) must be embedded in the app bundle, "
			"otherwise the app crashes on launch.")
	endif()
endif()

fPrivateHardeningGenexConstants()

include(CheckCompilerFlag)


# ------------------------------
# @description Adds a compile option to the APrivateHardening INTERFACE
#   options only when the compiler accepts it for the current SDK,
#   architecture and ABI. The check result is cached as
#   A_PRIVATE_HARDENING_<check_language>_HAS<flag> (C identifier) and is
#   also returned in the caller's scope.
# @arg $1 string Language used for the check (C, CXX, OBJC, OBJCXX, Swift).
# @arg $2 string Condition for the option, e.g. $<COMPILE_LANGUAGE:Swift>.
# @arg $3 string Compiler flag, e.g. -fstack-protector-strong.
# @set A_PRIVATE_HARDENING_<check_language>_HAS<flag> TRUE when supported.
# @stdout "<flag> not supported, skipped" when the compiler rejects it.
# @exitcode 0 Always.

function(fPrivateHardeningAddCheckedCompileFlag _IN_CHECK_LANGUAGE _IN_GENEX_LANGUAGE _IN_FLAG)

	fPrivateHardeningScope()
	string(MAKE_C_IDENTIFIER "A_PRIVATE_HARDENING_${_IN_CHECK_LANGUAGE}_HAS${_IN_FLAG}" _L_VAR)
	set(CMAKE_REQUIRED_QUIET ON)
	check_compiler_flag(${_IN_CHECK_LANGUAGE} "${_IN_FLAG}" ${_L_VAR})
	if(${_L_VAR})
		target_compile_options(${A_NAME_TARGET} INTERFACE $<${_IN_GENEX_LANGUAGE}:${_IN_FLAG}>)
	else()
		message(STATUS "${A_NAME_TARGET}: ${_IN_CHECK_LANGUAGE} ${_IN_FLAG} not supported, skipped")
	endif()
	set(${_L_VAR} ${${_L_VAR}} PARENT_SCOPE)

endfunction()
# ------------------------------


fPrivateHardeningAddCheckedCompileFlag(CXX "${${A_PREFIX}_CLANG}" -fstack-protector-strong)

if(NOT ${A_PREFIX}_IS_ANDROID_ARM32)
	fPrivateHardeningAddCheckedCompileFlag(CXX "${${A_PREFIX}_CLANG}" -fstack-clash-protection)
endif()

fPrivateHardeningAddCheckedCompileFlag(CXX "${${A_PREFIX}_CLANG}" -ftrivial-auto-var-init=zero)

# PAC + BTI. Only on Android: Apple CPUs have no BTI, and Apple's pointer
# authentication is the arm64e ABI (Xcode "Enhanced Security" capability),
# not -mbranch-protection on arm64.
if(ANDROID AND ${A_PREFIX}_ANDROID_ABI STREQUAL "arm64-v8a")
	fPrivateHardeningAddCheckedCompileFlag(CXX "${${A_PREFIX}_CLANG}" -mbranch-protection=standard)
endif()

if(APPLE)
	target_link_options(${A_NAME_TARGET} INTERFACE $<${${A_PREFIX}_IS_EXECUTABLE}:LINKER:-pie>)
elseif(ANDROID)
	target_link_options(${A_NAME_TARGET} INTERFACE
		$<${${A_PREFIX}_IS_EXECUTABLE}:$<IF:${${A_PREFIX}_SWIFT_LINK},LINKER:-pie,-pie>>
	)
endif()

if(ANDROID)
	target_link_options(${A_NAME_TARGET} INTERFACE
		$<${${A_PREFIX}_IS_LINKED}:LINKER:-z,relro>
		$<${${A_PREFIX}_IS_LINKED}:LINKER:-z,now>
		$<${${A_PREFIX}_IS_LINKED}:LINKER:-z,noexecstack>
		$<${${A_PREFIX}_IS_SHARED}:LINKER:--no-undefined>
	)
	if(${A_PREFIX}_ANDROID_ABI STREQUAL "arm64-v8a" OR ${A_PREFIX}_ANDROID_ABI STREQUAL "x86_64")
		target_link_options(${A_NAME_TARGET} INTERFACE
			$<${${A_PREFIX}_IS_LINKED}:LINKER:-z,max-page-size=16384>
		)
	endif()
endif()

if(${A_PREFIX}_IS_ANDROID_ARM32)
	set(${A_PREFIX}_FORTIFY_LEVEL 2)
else()
	set(${A_PREFIX}_FORTIFY_LEVEL 3)
endif()

# Kept as compile options, not compile definitions: the generators place
# definitions BEFORE the flags (CMAKE_<LANG>_FLAGS and COMPILE_OPTIONS), so a
# -D_FORTIFY_SOURCE=2 from the toolchain flags (Android NDK) would override a
# compile definition, and -U_FORTIFY_SOURCE would remove it entirely.
target_compile_options(${A_NAME_TARGET} INTERFACE
	$<$<AND:${${A_PREFIX}_OPTIMISED},${${A_PREFIX}_CLANG}>:-U_FORTIFY_SOURCE>
	$<$<AND:${${A_PREFIX}_OPTIMISED},${${A_PREFIX}_CLANG}>:-D_FORTIFY_SOURCE=${${A_PREFIX}_FORTIFY_LEVEL}>
)

if(${A_PREFIX}_HARDENING_WERROR)
	set(${A_PREFIX}_WERROR "-Werror=")
else()
	set(${A_PREFIX}_WERROR "-W")
endif()

target_compile_options(${A_NAME_TARGET} INTERFACE
	$<${${A_PREFIX}_CLANG}:-Wformat>
	$<${${A_PREFIX}_CLANG}:-Wformat-nonliteral>
	$<${${A_PREFIX}_CLANG}:${${A_PREFIX}_WERROR}format-security>
	$<${${A_PREFIX}_CLANG}:${${A_PREFIX}_WERROR}array-bounds>
	$<${${A_PREFIX}_CLANG}:${${A_PREFIX}_WERROR}vla>
	$<${${A_PREFIX}_CLANG}:${${A_PREFIX}_WERROR}return-type>
)

target_compile_options(${A_NAME_TARGET} INTERFACE
	$<${${A_PREFIX}_OBJC}:${${A_PREFIX}_WERROR}objc-root-class>
	$<${${A_PREFIX}_OBJC}:${${A_PREFIX}_WERROR}deprecated-objc-isa-usage>
	$<${${A_PREFIX}_OBJC}:${${A_PREFIX}_WERROR}objc-missing-super-calls>
	$<${${A_PREFIX}_OBJC}:${${A_PREFIX}_WERROR}arc-unsafe-retained-assign>
	$<${${A_PREFIX}_OBJC}:${${A_PREFIX}_WERROR}objc-method-access>
)

target_compile_options(${A_NAME_TARGET} INTERFACE
	$<$<COMPILE_LANGUAGE:OBJC>:${${A_PREFIX}_WERROR}implicit-function-declaration>
	$<$<COMPILE_LANGUAGE:OBJC>:${${A_PREFIX}_WERROR}incompatible-pointer-types>
	$<$<COMPILE_LANGUAGE:OBJC>:${${A_PREFIX}_WERROR}int-conversion>
)

if(${A_PREFIX}_HARDENING_QT_DEFINES)
	target_compile_definitions(${A_NAME_TARGET} INTERFACE
		$<${${A_PREFIX}_CLANG}:QT_NO_CAST_FROM_ASCII>
		$<${${A_PREFIX}_CLANG}:QT_NO_CAST_TO_ASCII>
		$<${${A_PREFIX}_CLANG}:QT_NO_CAST_FROM_BYTEARRAY>
		$<${${A_PREFIX}_CLANG}:QT_NO_URL_CAST_FROM_STRING>
		$<${${A_PREFIX}_CLANG}:QT_DISABLE_DEPRECATED_BEFORE=${${A_PREFIX}_HARDENING_QT_DISABLE_DEPRECATED_BEFORE}>
		$<${${A_PREFIX}_CLANG}:QT_STRICT_ITERATORS>
	)
endif()

if(${A_PREFIX}_ENTERPRISE_SANITIZERS)
	target_compile_options(${A_NAME_TARGET} INTERFACE
		$<$<AND:${${A_PREFIX}_SANITISE_CONDITIONS},${${A_PREFIX}_CLANG}>:-fsanitize=address,undefined>
		$<$<AND:${${A_PREFIX}_SANITISE_CONDITIONS},${${A_PREFIX}_CLANG}>:-fno-omit-frame-pointer>
	)
	target_link_options(${A_NAME_TARGET} INTERFACE
		$<$<AND:${${A_PREFIX}_SANITISE_CONDITIONS},${${A_PREFIX}_IS_LINKED},$<NOT:${${A_PREFIX}_SWIFT_LINK}>>:-fsanitize=address,undefined>
	)
endif()

target_compile_options(${A_NAME_TARGET} INTERFACE
	$<${${A_PREFIX}_SWIFT}:-enforce-exclusivity=checked>
)

set(${A_PREFIX}_HARDENING_SWIFT_FORBIDDEN_FLAGS
	-Ounchecked
	-enforce-exclusivity=unchecked
	-remove-runtime-asserts
)

set_property(GLOBAL PROPERTY A_PRIVATE_HARDENING_HIDDEN ${${A_PREFIX}_HARDENING_HIDDEN_VISIBILITY})
set_property(GLOBAL PROPERTY A_PRIVATE_HARDENING_LANGS_DONE "")
set_property(GLOBAL PROPERTY A_PRIVATE_HARDENING_XCODE_ARC FALSE)
set_property(GLOBAL PROPERTY A_PRIVATE_HARDENING_SWIFT_FORBIDDEN "${${A_PREFIX}_HARDENING_SWIFT_FORBIDDEN_FLAGS}")


# ------------------------------
# @description Stops the configure step when any of the given values contains
#   a Swift flag that disables runtime safety checks (-Ounchecked,
#   -enforce-exclusivity=unchecked, -remove-runtime-asserts). The list of
#   forbidden flags is read from the global property
#   A_PRIVATE_HARDENING_SWIFT_FORBIDDEN.
# @arg $1 string What is checked, used in the error text.
# @arg $@ string Values to scan (flags, option lists, Xcode attributes).
# @stdout Nothing.
# @exitcode 0 No forbidden flag found.
# @exitcode 1 FATAL_ERROR naming the forbidden flag.

function(fPrivateHardeningCheckSwiftForbidden _IN_WHAT)

	fPrivateHardeningScope()

	get_property(_L_FORBIDDEN GLOBAL PROPERTY A_PRIVATE_HARDENING_SWIFT_FORBIDDEN)
	foreach(_L_I_VALUE IN LISTS ARGN)
		foreach(_L_I_FLAG IN LISTS _L_FORBIDDEN)
			string(FIND "${_L_I_VALUE}" "${_L_I_FLAG}" _L_POSITION)
			if(NOT _L_POSITION EQUAL -1)
				message(FATAL_ERROR
					"${A_NAME_TARGET}: ${_IN_WHAT} contains '${_L_I_FLAG}', which disables "
					"Swift runtime safety checks. Remove it or mark the target with A_PRIVATE_HARDENING_SKIP.")
			endif()
		endforeach()
	endforeach()

endfunction()
# ------------------------------


# ------------------------------
# @description Prepares the settings of languages that need their own
#   compiler for flag checks and may be enabled after add_subdirectory():
#     - OBJC/OBJCXX: ARC (native CLANG_ENABLE_OBJC_ARC with Xcode,
#       -fobjc-arc otherwise).
#     - Swift: rejects unsafe CMAKE_Swift_FLAGS*/Xcode settings, adds
#       -strict-memory-safety, -strict-concurrency=complete and the Swift
#       sanitizers when enabled and supported.
#   Each language is prepared only once; done languages are kept in the
#   global property A_PRIVATE_HARDENING_LANGS_DONE.
# @noargs
# @stdout Skipped unsupported flags.
# @stderr WARNING when ARC is not available (e.g. Android without an ARC
#   capable Objective-C runtime).
# @exitcode 0 Settings prepared.
# @exitcode 1 FATAL_ERROR when the Swift flags disable safety checks.

function(fPrivateHardeningSetupLateLanguages)

	fPrivateHardeningScope()
	fPrivateHardeningGenexConstants()

	get_property(_L_LANGUAGES GLOBAL PROPERTY ENABLED_LANGUAGES)
	get_property(_L_LANGUAGES_DONE GLOBAL PROPERTY A_PRIVATE_HARDENING_LANGS_DONE)

	if(("OBJC" IN_LIST _L_LANGUAGES OR "OBJCXX" IN_LIST _L_LANGUAGES) AND NOT "OBJC" IN_LIST _L_LANGUAGES_DONE)
		list(APPEND _L_LANGUAGES_DONE OBJC)

		if(${A_PREFIX}_HARDENING_OBJC_ARC)
			if(CMAKE_GENERATOR STREQUAL "Xcode")
				set_property(GLOBAL PROPERTY A_PRIVATE_HARDENING_XCODE_ARC TRUE)
			else()
				if("OBJC" IN_LIST _L_LANGUAGES)
					set(_L_CHECK_LANGUAGE OBJC)
				else()
					set(_L_CHECK_LANGUAGE OBJCXX)
				endif()
				fPrivateHardeningAddCheckedCompileFlag(${_L_CHECK_LANGUAGE} "$<COMPILE_LANGUAGE:OBJC,OBJCXX>" -fobjc-arc)
				string(MAKE_C_IDENTIFIER "A_PRIVATE_HARDENING_${_L_CHECK_LANGUAGE}_HAS-fobjc-arc" _L_VAR)
				if(NOT ${_L_VAR})
					message(WARNING
						"${A_NAME_TARGET}: ARC is not available for Objective-C. "
						"On Android an ARC capable runtime is required, e.g. "
						"-fobjc-runtime=gnustep-2.0 in CMAKE_OBJC_FLAGS/CMAKE_OBJCXX_FLAGS.")
				endif()
			endif()
		endif()

	endif()

	if("Swift" IN_LIST _L_LANGUAGES AND NOT "Swift" IN_LIST _L_LANGUAGES_DONE)

		list(APPEND _L_LANGUAGES_DONE Swift)

		fPrivateHardeningCheckSwiftForbidden("CMAKE_Swift_FLAGS*"
			"${CMAKE_Swift_FLAGS}"
			"${CMAKE_Swift_FLAGS_DEBUG}"
			"${CMAKE_Swift_FLAGS_RELEASE}"
			"${CMAKE_Swift_FLAGS_MINSIZEREL}"
			"${CMAKE_Swift_FLAGS_RELWITHDEBINFO}"
			"${CMAKE_XCODE_ATTRIBUTE_SWIFT_OPTIMIZATION_LEVEL}"
		)

		if(CMAKE_XCODE_ATTRIBUTE_SWIFT_DISABLE_SAFETY_CHECKS)
			message(FATAL_ERROR
				"${A_NAME_TARGET}: CMAKE_XCODE_ATTRIBUTE_SWIFT_DISABLE_SAFETY_CHECKS "
				"disables Swift runtime safety checks.")
		endif()

		if(${A_PREFIX}_HARDENING_SWIFT_STRICT_MEMORY_SAFETY)
			fPrivateHardeningAddCheckedCompileFlag(Swift "${${A_PREFIX}_SWIFT}" -strict-memory-safety)
		endif()

		if(${A_PREFIX}_HARDENING_SWIFT_STRICT_CONCURRENCY)
			fPrivateHardeningAddCheckedCompileFlag(Swift "${${A_PREFIX}_SWIFT}" -strict-concurrency=complete)
		endif()

		if(${A_PREFIX}_ENTERPRISE_SANITIZERS)
			foreach(_L_I_SANITIZER address undefined)
				string(MAKE_C_IDENTIFIER "A_PRIVATE_HARDENING_Swift_HAS_sanitize_${_L_I_SANITIZER}" _L_VAR)
				set(CMAKE_REQUIRED_QUIET ON)
				check_compiler_flag(Swift "-sanitize=${_L_I_SANITIZER}" ${_L_VAR})
				if(${_L_VAR})
					target_compile_options(${A_NAME_TARGET} INTERFACE
						$<$<AND:${${A_PREFIX}_SANITISE_CONDITIONS},${${A_PREFIX}_SWIFT}>:-sanitize=${_L_I_SANITIZER}>
					)
					target_link_options(${A_NAME_TARGET} INTERFACE
						$<$<AND:${${A_PREFIX}_SANITISE_CONDITIONS},${${A_PREFIX}_IS_LINKED},${${A_PREFIX}_SWIFT_LINK}>:-sanitize=${_L_I_SANITIZER}>
					)
				else()
					message(STATUS "${A_NAME_TARGET}: Swift -sanitize=${_L_I_SANITIZER} not supported, skipped")
				endif()
			endforeach()
		endif()

	endif()

	set_property(GLOBAL PROPERTY A_PRIVATE_HARDENING_LANGS_DONE "${_L_LANGUAGES_DONE}")

endfunction()
# ------------------------------


# ------------------------------
# @description Applies every hardening setting to the given targets. The
#   APrivateHardening INTERFACE options and definitions are copied as
#   PRIVATE properties, so nothing leaks into the targets' public interface
#   or into install(EXPORT) sets. Additionally sets POSITION_INDEPENDENT_CODE,
#   hidden visibility (unless the target already chose one) and the native
#   Xcode ARC/warning settings. Link options are not added to static and
#   object libraries.
#   Imported, INTERFACE and UTILITY targets, targets with
#   A_PRIVATE_HARDENING_SKIP and already hardened targets are skipped;
#   aliases are resolved. Hardened targets get A_PRIVATE_HARDENING_APPLIED.
#   Call it after all enable_language() calls.
# @arg $@ string Target names (aliases allowed).
# @example
#   fPrivateHardeningApply(myapp mylib)
# @stdout Skipped unsupported flags of late languages.
# @exitcode 0 Targets hardened.
# @exitcode 1 FATAL_ERROR when an argument is not a target, or a Swift
#   target disables runtime safety checks.

function(fPrivateHardeningApply)

	fPrivateHardeningScope()
	fPrivateHardeningSetupLateLanguages()

	get_property(_L_LANGUAGES GLOBAL PROPERTY ENABLED_LANGUAGES)
	get_property(_L_HIDDEN GLOBAL PROPERTY A_PRIVATE_HARDENING_HIDDEN)
	get_property(_L_XCODE_ARC GLOBAL PROPERTY A_PRIVATE_HARDENING_XCODE_ARC)
	get_target_property(_L_OPTIONS ${A_NAME_TARGET} INTERFACE_COMPILE_OPTIONS)
	get_target_property(_L_DEFINITIONS ${A_NAME_TARGET} INTERFACE_COMPILE_DEFINITIONS)
	get_target_property(_L_LINK ${A_NAME_TARGET} INTERFACE_LINK_OPTIONS)

	foreach(_L_I_TARGET IN LISTS ARGN)

		if(NOT TARGET ${_L_I_TARGET})
			message(FATAL_ERROR "fPrivateHardeningApply: '${_L_I_TARGET}' is not a target")
		endif()

		get_target_property(_L_I_ALIASSED ${_L_I_TARGET} ALIASED_TARGET)
		if(_L_I_ALIASSED)
			set(_L_I_TARGET ${_L_I_ALIASSED})
		endif()

		get_target_property(_L_I_TYPE ${_L_I_TARGET} TYPE)
		get_target_property(_L_I_IMPORTED ${_L_I_TARGET} IMPORTED)
		get_target_property(_L_I_SKIP ${_L_I_TARGET} A_PRIVATE_HARDENING_SKIP)
		get_target_property(_L_I_DONE ${_L_I_TARGET} A_PRIVATE_HARDENING_APPLIED)

		if(_L_I_IMPORTED OR _L_I_SKIP OR _L_I_DONE
				OR _L_I_TYPE STREQUAL "INTERFACE_LIBRARY"
				OR _L_I_TYPE STREQUAL "UTILITY")
			continue()
		endif()

		if("Swift" IN_LIST _L_LANGUAGES)
			get_target_property(_L_I_COMPILE_OPTIONS ${_L_I_TARGET} COMPILE_OPTIONS)
			get_target_property(_L_I_XCODE_OPTIONS ${_L_I_TARGET} XCODE_ATTRIBUTE_SWIFT_OPTIMIZATION_LEVEL)
			fPrivateHardeningCheckSwiftForbidden(
				"Target '${_L_I_TARGET}'"
				"${_L_I_COMPILE_OPTIONS}"
				"${_L_I_XCODE_OPTIONS}"
			)
			get_target_property(_L_I_XCODE_SAFETY ${_L_I_TARGET} XCODE_ATTRIBUTE_SWIFT_DISABLE_SAFETY_CHECKS)
			if(_L_I_XCODE_SAFETY)
				message(FATAL_ERROR "${A_NAME_TARGET}: target '${_L_I_TARGET}' sets XCODE_ATTRIBUTE_SWIFT_DISABLE_SAFETY_CHECKS.")
			endif()
		endif()

		if(_L_OPTIONS)
			target_compile_options(${_L_I_TARGET} PRIVATE ${_L_OPTIONS})
		endif()

		if(_L_DEFINITIONS)
			target_compile_definitions(${_L_I_TARGET} PRIVATE ${_L_DEFINITIONS})
		endif()

		if(_L_LINK AND NOT _L_I_TYPE STREQUAL "STATIC_LIBRARY" AND NOT _L_I_TYPE STREQUAL "OBJECT_LIBRARY")
			target_link_options(${_L_I_TARGET} PRIVATE ${_L_LINK})
		endif()

		set_target_properties(${_L_I_TARGET} PROPERTIES POSITION_INDEPENDENT_CODE ON)
		if(_L_HIDDEN)
			foreach(_L_I_LANGUAGE C CXX OBJC OBJCXX)
				get_target_property(_L_I_VISIBILITY ${_L_I_TARGET} ${_L_I_LANGUAGE}_VISIBILITY_PRESET)
				if(NOT _L_I_VISIBILITY)
					set_target_properties(${_L_I_TARGET} PROPERTIES ${_L_I_LANGUAGE}_VISIBILITY_PRESET hidden)
				endif()
			endforeach()
			get_target_property(_L_I_INLINE ${_L_I_TARGET} VISIBILITY_INLINES_HIDDEN)
			if(NOT _L_I_INLINE)
				set_target_properties(${_L_I_TARGET} PROPERTIES VISIBILITY_INLINES_HIDDEN ON)
			endif()
		endif()

		if(CMAKE_GENERATOR STREQUAL "Xcode")
			set(_L_I_XCODE_SETTINGS)
			if(_L_XCODE_ARC)
				list(APPEND _L_I_XCODE_SETTINGS CLANG_ENABLE_OBJC_ARC YES)
			endif()
			if(${A_PREFIX}_HARDENING_WERROR)
				list(APPEND _L_I_XCODE_SETTINGS
					CLANG_WARN_OBJC_ROOT_CLASS YES_ERROR
					CLANG_WARN_DIRECT_OBJC_ISA_USAGE YES_ERROR
				)
			endif()
			while(_L_I_XCODE_SETTINGS)
				list(POP_FRONT _L_I_XCODE_SETTINGS _L_IL_KEY _L_IL_VALUE)
				get_target_property(_L_IL_CUR ${_L_I_TARGET} XCODE_ATTRIBUTE_${_L_IL_KEY})
				if(NOT _L_IL_CUR)
					set_target_properties(${_L_I_TARGET} PROPERTIES XCODE_ATTRIBUTE_${_L_IL_KEY} ${_L_IL_VALUE})
				endif()
			endwhile()
		endif()

		set_target_properties(${_L_I_TARGET} PROPERTIES A_PRIVATE_HARDENING_APPLIED TRUE)

	endforeach()

endfunction()
# ------------------------------


# ------------------------------
# @description Recursively applies the hardening to every target defined in
#   <source_dir> and in all of its subdirectories. Directories marked with
#   the A_PRIVATE_HARDENING_SKIP directory property are ignored together with
#   their subdirectories.
# @arg $1 path Source directory, e.g. ${CMAKE_CURRENT_SOURCE_DIR}.
# @example
#   fPrivateHardeningApplyDirectory(${CMAKE_CURRENT_SOURCE_DIR})
# @stdout Same as fPrivateHardeningApply.
# @exitcode 0 Targets hardened.
# @exitcode 1 FATAL_ERROR from fPrivateHardeningApply.

function(fPrivateHardeningApplyDirectory _IN_DIR)

	fPrivateHardeningScope()
	get_property(_L_SKIP DIRECTORY "${_IN_DIR}" PROPERTY A_PRIVATE_HARDENING_SKIP)
	if(_L_SKIP)
		return()
	endif()
	get_property(_L_TARGETS DIRECTORY "${_IN_DIR}" PROPERTY BUILDSYSTEM_TARGETS)
	if(_L_TARGETS)
		fPrivateHardeningApply(${_L_TARGETS})
	endif()
	get_property(_L_SUBDIRS DIRECTORY "${_IN_DIR}" PROPERTY SUBDIRECTORIES)
	foreach(_L_SUBDIR IN LISTS _L_SUBDIRS)
		fPrivateHardeningApplyDirectory("${_L_SUBDIR}")
	endforeach()

endfunction()
# ------------------------------


# ------------------------------
# @description Internal. First stage of the automatic hardening, deferred to
#   the end of the including directory. Defers the second stage once more,
#   so the scan runs after the deferred calls scheduled later than the
#   hardening (e.g. Qt's qt_finalize_target(), which creates more targets).
# @noargs
# @stdout Nothing.
# @exitcode 0 Always.

function(fPrivateHardeningAutoStage1)

	get_property(_L_DIR GLOBAL PROPERTY A_PRIVATE_HARDENING_AUTO_DIR)
	cmake_language(DEFER DIRECTORY "${_L_DIR}" CALL fPrivateHardeningAutoStage2)

endfunction()
# ------------------------------


# ------------------------------
# @description Internal. Second stage of the automatic hardening: checks that
#   the including project uses the same Qt version that was validated, then
#   hardens every target under the directory stored in the global property
#   A_PRIVATE_HARDENING_AUTO_DIR.
# @noargs
# @stdout "hardening all targets under <dir>".
# @exitcode 0 Targets hardened.
# @exitcode 1 FATAL_ERROR on a Qt version mismatch or from
#   fPrivateHardeningApply.

function(fPrivateHardeningAutoStage2)

	fPrivateHardeningScope()

	get_property(_L_QT GLOBAL PROPERTY A_PRIVATE_HARDENING_QT_VERSION)
	if(DEFINED Qt6_VERSION AND NOT Qt6_VERSION VERSION_EQUAL "${_L_QT}")
		message(FATAL_ERROR "${A_NAME_TARGET}: project uses Qt ${Qt6_VERSION}, but hardening was configured against Qt ${_L_QT}.")
	endif()

	get_property(_L_DIR GLOBAL PROPERTY A_PRIVATE_HARDENING_AUTO_DIR)
	message(STATUS "${A_NAME_TARGET}: hardening all targets under ${_L_DIR}")

	fPrivateHardeningApplyDirectory("${_L_DIR}")

endfunction()
# ------------------------------


get_directory_property(${A_PREFIX}_PARENT_DIR PARENT_DIRECTORY)
if(${A_PREFIX}_HARDENING_AUTO_APPLY AND ${A_PREFIX}_PARENT_DIR)
	set_property(GLOBAL PROPERTY A_PRIVATE_HARDENING_AUTO_DIR "${${A_PREFIX}_PARENT_DIR}")
	cmake_language(DEFER DIRECTORY "${${A_PREFIX}_PARENT_DIR}" CALL fPrivateHardeningAutoStage1)
	message(STATUS "${A_NAME_TARGET}: automatic hardening scheduled for ${${A_PREFIX}_PARENT_DIR}")
endif()


add_custom_target(${A_NAME_TARGET}Scripts
	SOURCES
		"${${A_PREFIX}_DIR_ROOT}/APrivateHardeningCheck.sh"
)
