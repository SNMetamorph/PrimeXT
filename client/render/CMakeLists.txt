cmake_minimum_required(VERSION 3.19)

project(renderer)
include(CheckIncludeFile)
include(CompilerRuntime)
check_include_file("tgmath.h" HAVE_TGMATH_H)

# renderer source files
file(GLOB RENDERER_SOURCES CONFIGURE_DEPENDS "*.cpp")

add_library(${PROJECT_NAME} STATIC ${RENDERER_SOURCES})
add_dependencies(${PROJECT_NAME} build_info)

target_include_directories(${PROJECT_NAME} PRIVATE
	"."
	".."
	"../../common"
	"../../engine"
	"../../game_shared"
	"../../public"
)

if(HAVE_TGMATH_H)
	target_compile_definitions(${PROJECT_NAME} PRIVATE HAVE_TGMATH_H=1)
endif()

target_compile_definitions(${PROJECT_NAME} PRIVATE 
	CLIENT_WEAPONS=1 
	CLIENT_DLL=1
)

if(NOT MSVC)
	target_compile_options(${PROJECT_NAME} PRIVATE -fno-exceptions) # GCC/Clang flag
	target_compile_options(${PROJECT_NAME} PRIVATE -Wno-write-strings) # GCC/Clang flag
	target_compile_options(${PROJECT_NAME} PRIVATE -fvisibility=hidden) # GCC/Clang flag
	target_compile_definitions(${PROJECT_NAME} PRIVATE _LINUX=1 LINUX=1) # It seems enough for all non-Win32 systems
	target_compile_definitions(${PROJECT_NAME} PRIVATE stricmp=strcasecmp strnicmp=strncasecmp)
	if(NOT MINGW)
		target_compile_definitions(${PROJECT_NAME} PRIVATE _snprintf=snprintf _vsnprintf=vsnprintf)
	endif()
else()
	# disable annoying CRT warnings
	target_compile_definitions(${PROJECT_NAME} PRIVATE _CRT_SECURE_NO_WARNINGS=1 _CRT_NONSTDC_NO_DEPRECATE=1)
endif()

if(MSVC)
	# debug mode compiler flags
	target_compile_options(${PROJECT_NAME} PRIVATE $<$<CONFIG:Debug>:/Od>) # disable optimizing at all
	target_compile_options(${PROJECT_NAME} PRIVATE $<$<CONFIG:Debug>:/ZI>) # enable "Edit and Continue" MSVC feature

	# release mode compiler flags
	target_compile_options(${PROJECT_NAME} PRIVATE $<$<CONFIG:Release,RelWithDebInfo>:/O2>) # enable optimizing to maximize speed
	target_compile_options(${PROJECT_NAME} PRIVATE $<$<CONFIG:Release>:/GL>) # enable whole program optimization

	# enable dynamic debugging feature for release mode
	target_compile_options(${PROJECT_NAME} PRIVATE $<$<CONFIG:RelWithDebInfo>:/dynamicdeopt>)
endif()

# set static compiler runtime
if(ENABLE_STATIC_CRT_LINKING)
	set_compiler_runtime(${PROJECT_NAME} STATIC)
endif()

if(ENABLE_TRACY_PROFILER)
	target_link_libraries(${PROJECT_NAME} PRIVATE tracy-client)
endif()

# link dependency libraries
find_package(imgui CONFIG REQUIRED)
target_link_libraries(${PROJECT_NAME} PRIVATE imgui::imgui)

set_target_properties(${PROJECT_NAME} PROPERTIES
	CXX_STANDARD 17
	CXX_STANDARD_REQUIRED YES
	CXX_EXTENSIONS NO
	POSITION_INDEPENDENT_CODE 1
)

# MSVC dynamic deoptimization (/dynamicdeopt, used in RelWithDebInfo) emits deoptimized
# object files, which need to be archived into a companion static library for the linker
if(MSVC AND CMAKE_AR)
	get_target_property(RENDERER_OUTPUT_NAME ${PROJECT_NAME} OUTPUT_NAME)
	if(NOT RENDERER_OUTPUT_NAME)
		set(RENDERER_OUTPUT_NAME ${PROJECT_NAME})
	endif()

	add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
		COMMAND ${CMAKE_COMMAND}
			"-DCONFIG=$<CONFIG>"
			"-DLIB_EXE=${CMAKE_AR}"
			"-DOBJ_ROOT=${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/${PROJECT_NAME}.dir"
			"-DOUT_LIB=$<TARGET_FILE_DIR:${PROJECT_NAME}>/${RENDERER_OUTPUT_NAME}.alt.lib"
			-P "${CMAKE_SOURCE_DIR}/cmake/CreateDeoptLibrary.cmake"
		COMMENT "Updating deoptimized renderer library"
		VERBATIM
	)
endif()
