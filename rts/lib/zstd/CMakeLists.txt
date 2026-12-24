# Spring supplied CMake build file
# Vendored from https://github.com/facebook/zstd v1.5.7 (BSD-3-Clause / GPL-2.0)

set(ZSTD_FIND_QUIETLY TRUE)
find_package_static(ZSTD)

if    (ZSTD_FOUND)
	# Use the system supplied zstd library
	message(STATUS "Using system zstd library: ${ZSTD_LIBRARIES}")

	set_global(SPRING_ZSTD_INCLUDE_DIR "${ZSTD_INCLUDE_DIRS}")
	set_global(SPRING_ZSTD_LIBRARY "${ZSTD_LIBRARIES}")
else   (ZSTD_FOUND)
	# Build our own zstd library

	set(zstdSources
			"common/debug.c"
			"common/entropy_common.c"
			"common/error_private.c"
			"common/fse_decompress.c"
			"common/pool.c"
			"common/threading.c"
			"common/xxhash.c"
			"common/zstd_common.c"
			"compress/fse_compress.c"
			"compress/hist.c"
			"compress/huf_compress.c"
			"compress/zstd_compress.c"
			"compress/zstd_compress_literals.c"
			"compress/zstd_compress_sequences.c"
			"compress/zstd_compress_superblock.c"
			"compress/zstd_double_fast.c"
			"compress/zstd_fast.c"
			"compress/zstd_lazy.c"
			"compress/zstd_ldm.c"
			"compress/zstdmt_compress.c"
			"compress/zstd_opt.c"
			"compress/zstd_preSplit.c"
			"decompress/huf_decompress.c"
			"decompress/zstd_ddict.c"
			"decompress/zstd_decompress_block.c"
			"decompress/zstd_decompress.c"
	)

	add_library(zstd STATIC EXCLUDE_FROM_ALL ${zstdSources})
	target_include_directories(zstd PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
	# the vendored copy ships without the x86-64 .S fast-paths, so force the
	# pure-C implementation of the assembly-optional routines
	set_target_properties(zstd PROPERTIES COMPILE_FLAGS "${PIC_FLAG} -DZSTD_DISABLE_ASM")

	set_global(SPRING_ZSTD_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
	set_global(SPRING_ZSTD_LIBRARY zstd)
endif  (ZSTD_FOUND)
