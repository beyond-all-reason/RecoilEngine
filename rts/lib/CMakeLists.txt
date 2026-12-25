INCLUDE_DIRECTORIES(${CMAKE_SOURCE_DIR}/rts)
INCLUDE_DIRECTORIES(${CMAKE_SOURCE_DIR}/rts/lib)

ADD_SUBDIRECTORY(fmt)
set_target_properties(fmt PROPERTIES POSITION_INDEPENDENT_CODE ON)
ADD_SUBDIRECTORY(glad)
ADD_SUBDIRECTORY(smmalloc)

# Mimalloc - only build if USE_MIMALLOC is enabled
if (USE_MIMALLOC)
	# Disable mimalloc's built-in override - we provide our own custom override
	set(MI_OVERRIDE OFF CACHE BOOL "Disable mimalloc built-in override" FORCE)
	# Disable mimalloc tests and shared library to speed up build
	set(MI_BUILD_TESTS OFF CACHE BOOL "Disable mimalloc tests" FORCE)
	set(MI_BUILD_SHARED OFF CACHE BOOL "Disable mimalloc shared library" FORCE)
	set(MI_BUILD_STATIC ON CACHE BOOL "Enable mimalloc static library" FORCE)

	# Integrate ASAN/Valgrind tracking with mimalloc
	# When the engine is built with USE_ASAN, enable MI_TRACK_ASAN for mimalloc
	# When the engine is built with USE_VALGRIND, enable MI_TRACK_VALGRIND for mimalloc
	if (USE_ASAN)
		set(MI_TRACK_ASAN ON CACHE BOOL "Enable mimalloc ASAN support" FORCE)
	endif()
	if (VALGRIND_FOUND)
		set(MI_TRACK_VALGRIND ON CACHE BOOL "Enable mimalloc Valgrind support" FORCE)
	endif()

	if(MINGW)
		# Temporarily remove _WIN32_WINNT to avoid redefinition warning with mimalloc
		# mimalloc defines _WIN32_WINNT=0x600 for MinGW in its CMakeLists.txt
		remove_definitions(-D_WIN32_WINNT=0x0601)

		# Suppress visibility attribute warnings for ALL mimalloc targets.
		add_compile_options(-Wno-attributes)
	endif()

	ADD_SUBDIRECTORY(mimalloc)

	if(MINGW)
		# Restore _WIN32_WINNT definition after mimalloc
		add_definitions(-D_WIN32_WINNT=0x0601)
	endif()
endif()

ADD_SUBDIRECTORY(lua)
ADD_SUBDIRECTORY(luasocket)
ADD_SUBDIRECTORY(minizip)

# Monocypher is a submodule that ships no CMakeLists.txt of its own, so build it here.
add_library(monocypher STATIC
	monocypher/src/monocypher.c
	monocypher/src/optional/monocypher-ed25519.c
)
target_include_directories(monocypher PUBLIC
	"${CMAKE_CURRENT_SOURCE_DIR}/monocypher/src"
	"${CMAKE_CURRENT_SOURCE_DIR}/monocypher/src/optional"
)
set_target_properties(monocypher PROPERTIES POSITION_INDEPENDENT_CODE ON)

ADD_SUBDIRECTORY(nowide)
ADD_SUBDIRECTORY(headlessStubs)
if (ENABLE_STREFLOP)
ADD_SUBDIRECTORY(streflop)
endif ()

SET(GFLAGS_BUILD_SHARED_LIBS          FALSE)
SET(GFLAGS_BUILD_STATIC_LIBS          TRUE)
SET(GFLAGS_BUILD_gflags_LIB           FALSE)
SET(GFLAGS_BUILD_gflags_nothreads_LIB TRUE)
SET(GFLAGS_BUILD_PACKAGING            FALSE)
SET(GFLAGS_BUILD_TESTING              FALSE)
SET(GFLAGS_INSTALL_HEADERS            FALSE)
SET(GFLAGS_INSTALL_SHARED_LIBS        FALSE)
SET(GFLAGS_INSTALL_STATIC_LIBS        FALSE)

#Meh-meh
if (WIN32)
	remove_definitions(-DUNICODE -D_UNICODE)
endif()
ADD_SUBDIRECTORY(gflags)
if (WIN32)
	add_definitions(-DUNICODE -D_UNICODE)
endif()


# to change assimp for springs need, see fix_assimp.sh
# sadly still manual changes are needed!

set(DISABLED_ASSIMP_FORMATS "")
foreach(var AMF AC ASE ASSBIN ASSXML B3D BVH DXF CSM HMP IRRMESH IRR LWS MD2 MD3 MD5 MDC MDL MMD NFF NDO OFF OGRE OPENGEX PLY MS3D COB IFC XGL FBX Q3D Q3BSP RAW SIB SMD STL TERRAGEN 3D X X3D GLTF 3MF)
	list(APPEND DISABLED_ASSIMP_FORMATS "ASSIMP_BUILD_${var}_IMPORTER")
endforeach()
set(ENABLED_ASSIMP_FORMATS "")
foreach(var 3DS COLLADA LWO OBJ BLEND)
	list(APPEND ENABLED_ASSIMP_FORMATS "ASSIMP_BUILD_${var}_IMPORTER")
endforeach()

foreach(var
		${DISABLED_ASSIMP_FORMATS}
		BUILD_SHARED_LIBS
		ASSIMP_BUILD_ASSIMP_TOOLS
		ASSIMP_BUILD_TESTS
		ASSIMP_NO_EXPORT
		ASSIMP_OPT_BUILD_PACKAGES
		ASSIMP_BUILD_ASSIMP_TOOLS
		ASSIMP_BUILD_NONFREE_C4D_IMPORTER
		ASSIMP_DOUBLE_PRECISION
	)
	set("${var}" OFF CACHE STRING "forced by Recoil build env" FORCE)
endforeach()

foreach(var
		${ENABLED_ASSIMP_FORMATS}
	)
	set("${var}" ON CACHE STRING "forced by Recoil build env" FORCE)
endforeach()

foreach(var ASSIMP_BUILD_STATIC_LIB ASSIMP_NO_EXPORT)
	message(STATUS "Forcing assimp option ${var} to on")
	set("${var}" ON CACHE STRING "forced by Recoil build env" FORCE)
endforeach()

ADD_SUBDIRECTORY(assimp)
target_compile_definitions(assimp PRIVATE -DASSIMP_BUILD_NO_OWN_ZLIB)

# Suppress warnings in vendored assimp (we're not going to modify the library code)
# Vendored assimp 4.0.1 trips these warnings in its own code.
# Recheck this list if assimp is upgraded; later releases fixed some of these.
if (CMAKE_CXX_COMPILER_ID MATCHES "Clang")
	set(_assimp_warns
		-Wno-pragma-pack
		-Wno-ordered-compare-function-pointers
		-Wno-deprecated-declarations
		-Wno-tautological-bitwise-compare
		-Wno-unused-but-set-variable
	)
	target_compile_options(assimp PRIVATE ${_assimp_warns})
	if (TARGET IrrXML)
		target_compile_options(IrrXML PRIVATE -Wno-pragma-pack)
	endif()
elseif (CMAKE_CXX_COMPILER_ID MATCHES "GNU")
	set(_assimp_warns
		-Wno-class-memaccess
		-Wno-deprecated-declarations
		-Wno-tautological-compare
		-Wno-maybe-uninitialized
	)
	target_compile_options(assimp PRIVATE ${_assimp_warns})
endif()

# simdjson, a fastgltf dependency (manually added to submodules to work around the build system limitations)
set(SIMDJSON_AVX512_ALLOWED OFF CACHE BOOL "forced by Recoil build env" FORCE)
set(SIMDJSON_BASH OFF CACHE BOOL "forced by Recoil build env" FORCE)

if(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64|armv8")
	# ARM64: enable native NEON implementation (well-tested in simdjson)
	set(SIMDJSON_IMPLEMENTATION "arm64" CACHE STRING "forced by Recoil build env" FORCE)
else()
	# x86: use fallback only (original behavior)
	set(SIMDJSON_IMPLEMENTATION "fallback" CACHE STRING "forced by Recoil build env" FORCE)
endif()

set(SIMDJSON_ENABLE_THREADS     OFF CACHE BOOL "forced by Recoil build env" FORCE)
set(SIMDJSON_EXCEPTIONS     ON CACHE BOOL "forced by Recoil build env" FORCE)
ADD_SUBDIRECTORY(simdjson)
# its headers are not ours: no warnings from them in code that includes them
# (fastgltf compiles itself with -Wundef, which they do not pass)
set_target_properties(simdjson PROPERTIES SYSTEM TRUE)

# simdutf, a fastgltf dependency since fastgltf 1.0 (base64 in data URIs).
# Built here from the submodule's sources, with everything but base64 switched off,
# the same way fastgltf builds its own copy. Its CMakeLists.txt is not used: it adds
# tests, tools and install rules.
add_library(simdutf STATIC simdutf/src/simdutf.cpp)
add_library(simdutf::simdutf ALIAS simdutf)
target_include_directories(simdutf SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/simdutf/include")
target_include_directories(simdutf PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/simdutf/src")
target_compile_definitions(simdutf PUBLIC
	SIMDUTF_FEATURE_BASE64=1
	SIMDUTF_FEATURE_DETECT_ENCODING=0
	SIMDUTF_FEATURE_ASCII=0
	SIMDUTF_FEATURE_LATIN1=0
	SIMDUTF_FEATURE_UTF8=0
	SIMDUTF_FEATURE_UTF16=0
	SIMDUTF_FEATURE_UTF32=0
)
if(NOT CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64|armv8")
	# x86: fallback only, as for simdjson above (no code per CPU type, no CPU detection)
	target_compile_definitions(simdutf PRIVATE
		SIMDUTF_IMPLEMENTATION_ICELAKE=0
		SIMDUTF_IMPLEMENTATION_HASWELL=0
		SIMDUTF_IMPLEMENTATION_WESTMERE=0
	)
endif()
set_target_properties(simdutf PROPERTIES POSITION_INDEPENDENT_CODE ON)

# fastgltf
set(FASTGLTF_USE_64BIT_FLOAT OFF CACHE BOOL "forced by Recoil build env" FORCE)
# simdjson and simdutf come from the submodules above, never from the network
set(FASTGLTF_DOWNLOAD_SIMDJSON OFF CACHE BOOL "forced by Recoil build env" FORCE)
set(FASTGLTF_DOWNLOAD_SIMDUTF OFF CACHE BOOL "forced by Recoil build env" FORCE)
set(FASTGLTF_ENABLE_INSTALL OFF CACHE BOOL "forced by Recoil build env" FORCE)
# MSVC only: memory-mapped files, which need Windows 10 1803 and onecore.lib; the engine reads through its VFS
set(FASTGLTF_WINDOWS_MEMORY_MAP OFF CACHE BOOL "forced by Recoil build env" FORCE)
ADD_SUBDIRECTORY(fastgltf)

ADD_SUBDIRECTORY(squish)
ADD_SUBDIRECTORY(rg-etc1)
if (CMAKE_CXX_COMPILER_ID MATCHES "Clang")
	# Benign clang-only warnings in vendored rg_etc1.cpp (no-op labs() on unsigned +
	# bare mark-as-used statements).
	# We're not going to touch the decades old impl, so suppress the warnings.
	target_compile_options(rgetc1 PRIVATE -Wno-absolute-value -Wno-unused-value)
endif()

option(TRACY_ENABLE "Enable tracy profiling" OFF)

# On demand profiling is *slightly* more expensive, but it allows to run the
# build with tracing like regular build and attach late in game, where regular
# trace would just run out of memory because of size.
option(TRACY_ON_DEMAND "Enable tracy profiling" ON)

# Off by default because it's pretty expensive and because some places use
# raw malloc have to be used with care.
option(TRACY_PROFILE_MEMORY "Profile memory allocations" OFF)

add_subdirectory(tracy)

if (TRACY_ENABLE)
	option(RMLUI_TRACY_PROFILING "Enable RmlUi profiling with Tracy." ON)
	# We have our own memory profiling, never enable RmlUi one.
	set(RMLUI_TRACY_MEMORY_PROFILING OFF CACHE BOOL "Enable RmlUi tracy profiling")

	# Disable the additional RmlUI multiconfig configuration as it only applies to RmlUI
	set(RMLUI_TRACY_CONFIGURATION OFF CACHE BOOL "" FORCE)
endif()

# We resolve freetype here to make sure RmlUi find_package picks the same
# correct version as picked by the engine.
# !!! If you change freetype resolution here, change it also in rts/builds/legacy
find_freetype_hack() # hack to find different named freetype.dll
find_package_static(Freetype 2.8.1 REQUIRED)

# lunasvg does not expect number constants to be floats, so we undo this cmake flag for its compilation
string(REPLACE "-fsingle-precision-constant" "" NEW_CMAKE_FLAGS ${CMAKE_CXX_FLAGS})
set(SAVED_CMAKE_FLAGS ${CMAKE_CXX_FLAGS})
set(CMAKE_CXX_FLAGS ${NEW_CMAKE_FLAGS})
add_subdirectory(lunasvg)
set(CMAKE_CXX_FLAGS ${SAVED_CMAKE_FLAGS})

add_subdirectory(RmlUi)
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU" AND TARGET rmlui_core)
	# Known GCC-only -Warray-bounds false positive in vendored RmlUi at -O2+.
	# Fixed in GCC 14 -- retest dropping this once CI is off GCC 13.
	target_compile_options(rmlui_core PRIVATE -Wno-array-bounds)
endif()
