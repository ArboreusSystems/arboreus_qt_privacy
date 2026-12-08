cmake_minimum_required(VERSION 3.16)


## ----------------------------------------
## Global settings

set(A_NAME_TARGET APrivate)
set(A_PREFIX A_${A_NAME_TARGET})


## ----------------------------------------
## Project settings

project(${A_NAME_TARGET} LANGUAGES CXX)

set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(A_OPTION_USING_PCH "${A_NAME_TARGET} using PCH support" ON)


## ----------------------------------------
## Library variables

set(${A_PREFIX}_DIR_ROOT ${CMAKE_CURRENT_SOURCE_DIR})

set(${A_PREFIX}_SOURCES)
set(${A_PREFIX}_SOURCES_PRECOMPILED_HEADERS_PUBLIC)
set(${A_PREFIX}_SOURCES_PRECOMPILED_HEADERS_PRIVATE)
set(${A_PREFIX}_SOURCES_HEADERS)
set(${A_PREFIX}_SOURCES_CPP)

set(${A_PREFIX}_INCLUDE_DIR_PUBLIC)
set(${A_PREFIX}_INCLUDE_DIR_PRIVATE)


## ----------------------------------------
## Library sources

set(${A_PREFIX}_SOURCES_PRECOMPILED_HEADERS_PUBLIC
	${${A_PREFIX}_SOURCES_PRECOMPILED_HEADERS_PUBLIC}
	aprivate_pch.h
)

set(${A_PREFIX}_SOURCES_HEADERS
	${${A_PREFIX}_SOURCES_HEADERS}
	Buffer/aprivatebufferdatamodels.h
	Buffer/aprivatebuffer.h
	Buffer/aprivatebufferstorage.h
	QML/Text/aprivatetexteditmobile.h
	QML/Text/aprivatetextinputmobile.h
	QML/Text/aprivatetextitem.h
	QML/Text/aprivatetextsupport.h
	Screen/aprivatescreen.h
	Screen/aprivatescreennative.h
)

set(${A_PREFIX}_SOURCES_CPP
	${${A_PREFIX}_SOURCES_CPP}
	Buffer/aprivatebuffer.cpp
	Buffer/aprivatebufferstorage.cpp
	QML/Text/aprivatetexteditmobile.cpp
	QML/Text/aprivatetextinputmobile.cpp
	QML/Text/aprivatetextitem.cpp
	QML/Text/aprivatetextsupport.cpp
	Screen/aprivatescreen.cpp
	Screen/aprivatescreennative.cpp
)

set(${A_PREFIX}_SOURCES
	${${A_PREFIX}_SOURCES}
	${${A_PREFIX}_SOURCES_PRECOMPILED_HEADERS_PRIVATE}
	${${A_PREFIX}_SOURCES_PRECOMPILED_HEADERS_PUBLIC}
	${${A_PREFIX}_SOURCES_HEADERS}
	${${A_PREFIX}_SOURCES_CPP}
)

set(${A_PREFIX}_INCLUDE_DIR_PUBLIC
	${${A_PREFIX}_INCLUDE_DIR_PUBLIC}
	${${A_PREFIX}_DIR_ROOT}
	${${A_PREFIX}_DIR_ROOT}/Buffer
	${${A_PREFIX}_DIR_ROOT}/Screen
	${${A_PREFIX}_DIR_ROOT}/QML/Text
)


## ----------------------------------------
## Platforms settings

if(APPLE)

	enable_language(OBJC OBJCXX Swift)

endif()

if(IOS)

	enable_language(OBJC OBJCXX Swift)

	set(${A_PREFIX}_SOURCES_IOS_OBJC_HEADERS
		Screen/aprivatescreennativeios.h
		Screen/aprivatescreennativeios_private.h
	)

	set(${A_PREFIX}_SOURCES_IOS_OBJC
		Screen/aprivatescreennativeios.mm
	)

	set(${A_PREFIX}_SOURCES
		${${A_PREFIX}_SOURCES}
		${${A_PREFIX}_SOURCES_IOS_OBJC_HEADERS}
		${${A_PREFIX}_SOURCES_IOS_OBJC}
	)

endif()

if(ANDROID)

	set(QT_FORCE_CMP0156_TO_VALUE NEW)

	set(${A_PREFIX}_SOURCES_ANDROID_HEADERS
		Screen/aprivatescreennativeandroid.h
	)

	set(${A_PREFIX}_SOURCES_ANDROID_CPP
		Screen/aprivatescreennativeandroid.cpp
	)

	set(${A_PREFIX}_SOURCES
		${${A_PREFIX}_SOURCES}
		${${A_PREFIX}_SOURCES_ANDROID_HEADERS}
		${${A_PREFIX}_SOURCES_ANDROID_CPP}
	)

endif()


## ----------------------------------------
## Qt settings

find_package(Qt6 REQUIRED COMPONENTS Core CorePrivate)

qt_standard_project_setup(REQUIRES 6.8)
qt_add_library(${A_NAME_TARGET} STATIC ${${A_PREFIX}_SOURCES})

target_link_libraries(${A_NAME_TARGET}
	PUBLIC
		Qt6::Core
		Qt6::CorePrivate
		AOpenSSL
		ALogger
)

target_compile_definitions(${A_NAME_TARGET}
	PRIVATE
		APRIVATE_LIBRARY
		QT_NO_PRIVATE_MODULE_WARNING
)

target_include_directories(${A_NAME_TARGET}
	PUBLIC ${${A_PREFIX}_INCLUDE_DIR_PUBLIC}
	PRIVATE ${${A_PREFIX}_INCLUDE_DIR_PRIVATE}
)


## ----------------------------------------
## Precompiled headers settings

if(
	NOT ${${A_PREFIX}_SOURCES_PRECOMPILED_HEADERS_PRIVATE} EQUAL "" OR
	NOT ${${A_PREFIX}_SOURCES_PRECOMPILED_HEADERS_PUBLIC} EQUAL ""
)
	if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.16 AND A_OPTION_USING_PCH)
		message(STATUS "Using PCH for ${A_NAME_TARGET}")
		target_precompile_headers(${A_NAME_TARGET}
			PRIVATE ${${A_PREFIX}_SOURCES_PRECOMPILED_HEADERS_PRIVATE}
			PUBLIC ${${A_PREFIX}_SOURCES_PRECOMPILED_HEADERS_PUBLIC}
		)
		set(CMAKE_PCH_INSTANTIATE_TEMPLATES ON)
	else()
		message(STATUS "No PCH for ${A_NAME_TARGET}")
	endif()
endif()
