# This script creates a companion deoptimized static library for the given library.
#
# MSVC dynamic deoptimization (/dynamicdeopt compile option, enabled for RelWithDebInfo
# configuration) emits an additional deoptimized object file next to every regular one
# (e.g. "foo.cpp.alt.obj"), and the linker looks for a companion deoptimized library
# next to the input static library (e.g. "renderer.alt.lib" for "renderer.lib").
# Since static libraries are built by the librarian tool, these deoptimized objects
# must be archived into that companion library manually.
#
# Usage:
#	cmake -DCONFIG=<config>
#	      -DLIB_EXE=<librarian tool path>
#	      -DOBJ_ROOT=<root directory with the target object files>
#	      -DOUT_LIB=<companion library output path>
#	      -P CreateDeoptLibrary.cmake

if(NOT CONFIG STREQUAL "RelWithDebInfo")
	return()
endif()

if(NOT EXISTS "${OBJ_ROOT}")
	return()
endif()

file(GLOB_RECURSE DEOPT_OBJECTS "${OBJ_ROOT}/*.alt.obj")

if(NOT DEOPT_OBJECTS)
	return()
endif()

list(LENGTH DEOPT_OBJECTS DEOPT_OBJECTS_COUNT)
message(STATUS "Creating deoptimized library ${OUT_LIB} from ${DEOPT_OBJECTS_COUNT} object files")

execute_process(
	COMMAND "${LIB_EXE}" /nologo /out:${OUT_LIB} ${DEOPT_OBJECTS}
	RESULT_VARIABLE RESULT
)

if(NOT RESULT EQUAL 0)
	message(FATAL_ERROR "Failed to create deoptimized library ${OUT_LIB}, librarian error ${RESULT}")
endif()
