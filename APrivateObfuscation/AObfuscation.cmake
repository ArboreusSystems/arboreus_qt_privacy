cmake_minimum_required(VERSION 3.30)


# ------------------------------
# @description Restores A_NAME_TARGET and A_PREFIX in the current scope from the
#   global property A_PRIVATE_OBFUSCATION_NAME. Called first in every function,
#   because the functions may run in another directory (deferred calls, manual
#   calls from the project) where these variables are not set or have a
#   different value. Being a macro, it sets the variables in the calling
#   function's scope only.
# @noargs
# @set A_NAME_TARGET Name of the obfuscation target (APrivateObfuscation).
# @set A_PREFIX Variable prefix (A_APrivateObfuscation).
# @stdout Nothing.
# @exitcode 0 Always.

macro(fPrivateObfuscationScope)
    get_property(A_NAME_TARGET GLOBAL PROPERTY A_PRIVATE_OBFUSCATION_NAME)
    set(A_PREFIX A_${A_NAME_TARGET})
endmacro()



# ------------------------------
# @description Switches obfuscation on for the given targets. The
#   APrivateObfuscation usage requirements (include directories, the release
#   compile definition and the force-include option, or the precompiled header
#   entry with the Xcode generator) are copied as PRIVATE
#   properties, so nothing leaks into the targets' public interface or into
#   install(EXPORT) sets. Imported, INTERFACE and UTILITY targets, targets with
#   A_PRIVATE_OBFUSCATION_SKIP and already-done targets are skipped; aliases are
#   resolved. Done targets get A_PRIVATE_OBFUSCATION_APPLIED. Call it after all
#   enable_language() calls.
# @arg $@ string Target names (aliases allowed).
# @example
#   fPrivateObfuscationApply(myapp mylib)
# @stdout Nothing.
# @exitcode 0 Targets set up.
# @exitcode 1 FATAL_ERROR when an argument is not a target.

function(fPrivateObfuscationApply)

    fPrivateObfuscationScope()

    get_target_property(_L_OPTIONS ${A_NAME_TARGET} INTERFACE_COMPILE_OPTIONS)
    get_target_property(_L_DEFINITIONS ${A_NAME_TARGET} INTERFACE_COMPILE_DEFINITIONS)
    get_target_property(_L_INCLUDES ${A_NAME_TARGET} INTERFACE_INCLUDE_DIRECTORIES)
    get_property(_L_PCH_HEADER GLOBAL PROPERTY A_PRIVATE_OBFUSCATION_PCH_HEADER)

    foreach(_L_I_TARGET IN LISTS ARGN)

        if(NOT TARGET ${_L_I_TARGET})
            message(FATAL_ERROR "fPrivateObfuscationApply: '${_L_I_TARGET}' is not a target")
        endif()

        get_target_property(_L_I_ALIASSED ${_L_I_TARGET} ALIASED_TARGET)
        if(_L_I_ALIASSED)
            set(_L_I_TARGET ${_L_I_ALIASSED})
        endif()

        get_target_property(_L_I_TYPE ${_L_I_TARGET} TYPE)
        get_target_property(_L_I_IMPORTED ${_L_I_TARGET} IMPORTED)
        get_target_property(_L_I_SKIP ${_L_I_TARGET} A_PRIVATE_OBFUSCATION_SKIP)
        get_target_property(_L_I_DONE ${_L_I_TARGET} A_PRIVATE_OBFUSCATION_APPLIED)

        if(_L_I_IMPORTED OR _L_I_SKIP OR _L_I_DONE
                OR _L_I_TYPE STREQUAL "INTERFACE_LIBRARY"
                OR _L_I_TYPE STREQUAL "UTILITY")
            continue()
        endif()

        if(_L_INCLUDES)
            # SYSTEM is not part of the copied property, so it is repeated here.
            target_include_directories(${_L_I_TARGET} SYSTEM PRIVATE ${_L_INCLUDES})
        endif()

        if(_L_DEFINITIONS)
            target_compile_definitions(${_L_I_TARGET} PRIVATE ${_L_DEFINITIONS})
        endif()

        if(_L_OPTIONS)
            target_compile_options(${_L_I_TARGET} PRIVATE ${_L_OPTIONS})
        endif()

        # A target with PRECOMPILE_HEADERS_REUSE_FROM gets the wrapper from the
        # target it reuses.
        get_target_property(_L_I_PCH_REUSE ${_L_I_TARGET} PRECOMPILE_HEADERS_REUSE_FROM)
        if(_L_PCH_HEADER AND NOT _L_I_PCH_REUSE)
            target_precompile_headers(${_L_I_TARGET} PRIVATE "${_L_PCH_HEADER}")
        endif()

        set_target_properties(${_L_I_TARGET} PROPERTIES A_PRIVATE_OBFUSCATION_APPLIED TRUE)

    endforeach()

endfunction()


# ------------------------------
# @description Recursively switches obfuscation on for every target defined in
#   <source_dir> and in all of its subdirectories. Directories marked with the
#   A_PRIVATE_OBFUSCATION_SKIP directory property are ignored together with
#   their subdirectories.
# @arg $1 path Source directory, e.g. ${CMAKE_CURRENT_SOURCE_DIR}.
# @example
#   fPrivateObfuscationApplyDirectory(${CMAKE_CURRENT_SOURCE_DIR})
# @stdout Same as fPrivateObfuscationApply.
# @exitcode 0 Targets set up.
# @exitcode 1 FATAL_ERROR from fPrivateObfuscationApply.

function(fPrivateObfuscationApplyDirectory _IN_DIR)

    fPrivateObfuscationScope()
    get_property(_L_SKIP DIRECTORY "${_IN_DIR}" PROPERTY A_PRIVATE_OBFUSCATION_SKIP)
    if(_L_SKIP)
        return()
    endif()
    get_property(_L_TARGETS DIRECTORY "${_IN_DIR}" PROPERTY BUILDSYSTEM_TARGETS)
    if(_L_TARGETS)
        fPrivateObfuscationApply(${_L_TARGETS})
    endif()
    get_property(_L_SUBDIRS DIRECTORY "${_IN_DIR}" PROPERTY SUBDIRECTORIES)
    foreach(_L_SUBDIR IN LISTS _L_SUBDIRS)
        fPrivateObfuscationApplyDirectory("${_L_SUBDIR}")
    endforeach()

endfunction()


# ------------------------------
# @description Internal. First stage of the automatic setup, deferred to the end
#   of the including directory. Defers the second stage once more, so the scan
#   runs after the deferred calls scheduled later than this one (e.g. Qt's
#   qt_finalize_target(), which creates more targets).
# @noargs
# @stdout Nothing.
# @exitcode 0 Always.

function(fPrivateObfuscationAutoStage1)

    get_property(_L_DIR GLOBAL PROPERTY A_PRIVATE_OBFUSCATION_AUTO_DIR)
    cmake_language(DEFER DIRECTORY "${_L_DIR}" CALL fPrivateObfuscationAutoStage2)

endfunction()


# ------------------------------
# @description Internal. Second stage of the automatic setup: switches
#   obfuscation on for every target under the directory stored in the global
#   property A_PRIVATE_OBFUSCATION_AUTO_DIR.
# @noargs
# @stdout "switching obfuscation on for all targets under <dir>".
# @exitcode 0 Targets set up.
# @exitcode 1 FATAL_ERROR from fPrivateObfuscationApply.

function(fPrivateObfuscationAutoStage2)

    fPrivateObfuscationScope()
    get_property(_L_DIR GLOBAL PROPERTY A_PRIVATE_OBFUSCATION_AUTO_DIR)
    message(STATUS "${A_NAME_TARGET}: switching obfuscation on for all targets under ${_L_DIR}")
    fPrivateObfuscationApplyDirectory("${_L_DIR}")

endfunction()
