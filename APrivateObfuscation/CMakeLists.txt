cmake_minimum_required(VERSION 3.30)


## ----------------------------------------
## Global settings

set(A_NAME_TARGET APrivateObfuscation)
set(A_PREFIX A_${A_NAME_TARGET})

if(TARGET ${A_NAME_TARGET})
	message(STATUS "${A_NAME_TARGET}: already added, skipping")
	return()
endif()


## ----------------------------------------
## Project settings

project(${A_NAME_TARGET} LANGUAGES CXX)

set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set_property(GLOBAL PROPERTY A_PRIVATE_OBFUSCATION_NAME ${A_NAME_TARGET})


## ----------------------------------------
## Obfuscation options

option(${A_PREFIX}_OBFUSCATION_AUTO_APPLY "Switch obfuscation on for all targets of the including project" ON)
option(${A_PREFIX}_OBFUSCATION_FORCE_INCLUDE "Force-include aprivateobfuscation.h into every C++/Objective-C++ unit" ON)
option(${A_PREFIX}_OBFUSCATION_USE_XORSTR "Use jm::xorstr where the SIMD is supported (OFF forces ay::obfuscate everywhere)" ON)


## ----------------------------------------
## Platform validation

if(IOS)
	set(${A_PREFIX}_PLATFORM "iOS")
elseif(APPLE AND CMAKE_SYSTEM_NAME STREQUAL "Darwin")
	set(${A_PREFIX}_PLATFORM "macOS")
elseif(ANDROID)
	set(${A_PREFIX}_PLATFORM "Android")
else()
	message(FATAL_ERROR	"${A_NAME_TARGET}: unsupported platform '${CMAKE_SYSTEM_NAME}'")
endif()

if(NOT CMAKE_CXX_COMPILER_ID MATCHES "^(Apple)?Clang$")
	message(FATAL_ERROR
		"${A_NAME_TARGET}: unsupported CXX compiler '${CMAKE_CXX_COMPILER_ID}'. "
		"Apple Clang (iOS/macOS) or NDK Clang (Android) is required."
	)
endif()

if(ANDROID)
	set(${A_PREFIX}_ANDROID_ABI "${ANDROID_ABI}")
	if(${A_PREFIX}_ANDROID_ABI STREQUAL "")
		set(${A_PREFIX}_ANDROID_ABI "${CMAKE_ANDROID_ARCH_ABI}")
	endif()
	set(${A_PREFIX}_PLATFORM "${${A_PREFIX}_PLATFORM} ${${A_PREFIX}_ANDROID_ABI}")
endif()

message(STATUS "${A_NAME_TARGET}: ${${A_PREFIX}_PLATFORM}, ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")


## ----------------------------------------
## Library variables

set(${A_PREFIX}_DIR_ROOT ${CMAKE_CURRENT_SOURCE_DIR})

set(${A_PREFIX}_SOURCES)
set(${A_PREFIX}_SOURCES_PRECOMPILED_HEADERS_PUBLIC)
set(${A_PREFIX}_SOURCES_PRECOMPILED_HEADERS_PRIVATE)
set(${A_PREFIX}_SOURCES_HEADERS)
set(${A_PREFIX}_SOURCES_CPP)

set(${A_PREFIX}_INCLUDE_DIR_PUBLIC)


## ----------------------------------------
## Library sources

set(${A_PREFIX}_WRAPPER_HEADER "${${A_PREFIX}_DIR_ROOT}/aprivateobfuscation.h")

set(${A_PREFIX}_SOURCES_HEADERS
    ${${A_PREFIX}_SOURCES_HEADERS}
    Xorstr/xorstr.hpp
    Obfuscation/obfuscate.h
	${${A_PREFIX}_WRAPPER_HEADER}
)

set(${A_PREFIX}_SOURCES_SCRIPTS
	${${A_PREFIX}_SOURCES_SCRIPTS}
	${${A_PREFIX}_DIR_ROOT}/APrivateObfuscationCheck.sh
)

set(${A_PREFIX}_SOURCES
    ${${A_PREFIX}_SOURCES}
    ${${A_PREFIX}_SOURCES_PRECOMPILED_HEADERS_PRIVATE}
    ${${A_PREFIX}_SOURCES_PRECOMPILED_HEADERS_PUBLIC}
    ${${A_PREFIX}_SOURCES_HEADERS}
	${${A_PREFIX}_SOURCES_SCRIPTS}
)

set(${A_PREFIX}_INCLUDE_DIR_PUBLIC
    ${${A_PREFIX}_INCLUDE_DIR_PUBLIC}
    ${${A_PREFIX}_DIR_ROOT}
    ${${A_PREFIX}_DIR_ROOT}/Xorstr
    ${${A_PREFIX}_DIR_ROOT}/Obfuscation
)


## ----------------------------------------
## Qt settings

# INTERFACE: the library is header-only, so no archive is generated. The
# sources are listed for the IDE only.
add_library(${A_NAME_TARGET} INTERFACE ${${A_PREFIX}_SOURCES})

# SYSTEM: warnings inside xorstr.hpp and obfuscate.h are suppressed, so the
# -Werror flags of APrivateHardening cannot break the build because of them.
target_include_directories(${A_NAME_TARGET}
	SYSTEM INTERFACE
		${${A_PREFIX}_INCLUDE_DIR_PUBLIC}
)


## ----------------------------------------
## Obfuscation usage requirements
##
## The settings below are carried as usage requirements of this library and are
## also copied, PRIVATE, onto every target of the including project by the
## automatic apply below, so the whole application is covered whether or not it
## links APrivateObfuscation.
##   A_OBFUSCATE(str)    Default. ay::obfuscate, every architecture; the result
##                       is valid until the calling thread exits.
##   A_OBFUSCATE_X(str)  jm::xorstr where the SIMD is available (ay on 32-bit
##                       ARM). Inline use only - never store the result.
## Obfuscation is active only in the Release, MinSizeRel and RelWithDebInfo
## configurations (A_OBFUSCATION_ENABLED); in Debug the macros expand to the
## plain literal, so the same call sites compile in every configuration.
## Never pass a macro as a format string: printf("%s", A_OBFUSCATE("text")).

target_compile_definitions(${A_NAME_TARGET}
	INTERFACE
		$<$<AND:$<CONFIG:Release,MinSizeRel,RelWithDebInfo>,$<COMPILE_LANGUAGE:CXX,OBJCXX>>:A_OBFUSCATION_ENABLED>
)

if(NOT ${A_PREFIX}_OBFUSCATION_USE_XORSTR)
	target_compile_definitions(${A_NAME_TARGET}
		INTERFACE
			A_OBFUSCATION_HAS_XORSTR=0
	)
endif()

# Xcode, and any generator building several Apple architectures at once, use a
# precompiled header only when it is the first -include, so there the wrapper is
# added to the precompiled header of every target by fPrivateObfuscationApply.
# Otherwise (Ninja, Android) it is force-included, which works with any
# precompiled header.
list(LENGTH CMAKE_OSX_ARCHITECTURES ${A_PREFIX}_ARCH_COUNT)
if(${A_PREFIX}_OBFUSCATION_FORCE_INCLUDE)
	if(CMAKE_GENERATOR STREQUAL "Xcode" OR ${A_PREFIX}_ARCH_COUNT GREATER 1)
		set_property(GLOBAL PROPERTY A_PRIVATE_OBFUSCATION_PCH_HEADER "${${A_PREFIX}_WRAPPER_HEADER}")
	else()
		target_compile_options(${A_NAME_TARGET}
			INTERFACE
				"$<$<COMPILE_LANGUAGE:CXX,OBJCXX>:SHELL:-include \"${${A_PREFIX}_WRAPPER_HEADER}\">"
		)
	endif()
endif()


## ----------------------------------------
## Automatic apply

include(AObfuscation.cmake)

get_directory_property(${A_PREFIX}_PARENT_DIR PARENT_DIRECTORY)
if(${A_PREFIX}_OBFUSCATION_AUTO_APPLY AND ${A_PREFIX}_PARENT_DIR)
	set_property(GLOBAL PROPERTY A_PRIVATE_OBFUSCATION_AUTO_DIR "${${A_PREFIX}_PARENT_DIR}")
	cmake_language(DEFER DIRECTORY "${${A_PREFIX}_PARENT_DIR}" CALL fPrivateObfuscationAutoStage1)
	message(STATUS "${A_NAME_TARGET}: automatic obfuscation scheduled for ${${A_PREFIX}_PARENT_DIR}")
endif()
