# See README.md for usage instructions
add_definitions(-DCATCH_AMALGAMATED_CUSTOM_MAIN)
# defines spring_test_compile_fail macro
include(${CMAKE_CURRENT_SOURCE_DIR}/tools/CompileFailTest/CompileFailTest.cmake)

if    (UNIX AND NOT APPLE AND NOT MINGW AND
       NOT (CMAKE_SYSTEM_NAME MATCHES "OpenBSD"))
	find_library(REALTIME_LIBRARY rt)

	if    (PREFER_STATIC_LIBS AND NOT EXISTS "${REALTIME_LIBRARY}")
		message(FATAL_ERROR "librt.[so|a] not found! Needed by std::chrono when statically linked!")
	endif (PREFER_STATIC_LIBS AND NOT EXISTS "${REALTIME_LIBRARY}")
else  (UNIX AND NOT APPLE AND NOT MINGW AND
       NOT (CMAKE_SYSTEM_NAME MATCHES "OpenBSD"))
	set(REALTIME_LIBRARY "")
endif (UNIX AND NOT APPLE AND NOT MINGW AND
       NOT (CMAKE_SYSTEM_NAME MATCHES "OpenBSD"))

ADD_SUBDIRECTORY(lib/catch2)
# Engine-wide -fsingle-precision-constant (gcc) makes `0.` a float, which
# triggers an ISO ambiguity error against Catch2's float/double overloads.
# Build the vendored Catch2 without that flag.
if (CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
	target_compile_options(Catch2 PRIVATE -fno-single-precision-constant)
endif()

include_directories(${CMAKE_BINARY_DIR}/src-generated/engine)

set(ENGINE_SOURCE_DIR "${CMAKE_SOURCE_DIR}/rts")
include_directories(${ENGINE_SOURCE_DIR})
include_directories(${ENGINE_SOURCE_DIR}/lib/asio/include)
include_directories(${ENGINE_SOURCE_DIR}/lib/nowide/include)

add_definitions(-DSYNCCHECK -DUNIT_TEST)
remove_definitions(-DTHREADPOOL)

if (WIN32)
	execute_process(COMMAND ping -6 ::1 -n 1
		RESULT_VARIABLE IPV6_RET
		ERROR_QUIET)
else(WIN32)
	execute_process(COMMAND ping6 -c 1 ::1
		RESULT_VARIABLE IPV6_RET
		ERROR_QUIET)
endif (WIN32)

if (NOT ${IPV6_RET} EQUAL 0)
	add_definitions(-DNO_IPV6)
	message(STATUS "No ipv6 support, disabling test")
endif (NOT ${IPV6_RET} EQUAL 0)

set(test_List_sources
	"${ENGINE_SOURCE_DIR}/System/SafeCStrings.c"
	"${ENGINE_SOURCE_DIR}/System/Log/Backend.cpp"
	"${ENGINE_SOURCE_DIR}/System/Log/LogUtil.c"
	"${ENGINE_SOURCE_DIR}/System/Log/DefaultFilter.cpp"
	"${ENGINE_SOURCE_DIR}/System/Log/DefaultFormatter.cpp"
	"${ENGINE_SOURCE_DIR}/System/Log/FramePrefixer.cpp"
	"${ENGINE_SOURCE_DIR}/System/Log/ConsoleSink.cpp"
	"${ENGINE_SOURCE_DIR}/System/Log/StreamSink.cpp"
)

set(test_Catch_main
	"lib/catch2/catch_main.cpp"
)

set(test_Common_sources "")
list(APPEND test_Common_sources
	${test_List_sources}
	${test_Catch_main}
)

set(test_common_libraries
	Tracy::TracyClient
	Catch2
	fmt::fmt
)

if(NOT TARGET tests)
	add_custom_target(tests)
endif()
add_custom_target(check ${CMAKE_CTEST_COMMAND} --output-on-failure -V
	DEPENDS engine-headless)
add_custom_target(install-tests)

macro (add_spring_test target sources libraries flags)
	add_test(NAME test${target} COMMAND test_${target})
	add_dependencies(tests test_${target})
	add_dependencies(check test_${target})
	add_dependencies(install-tests test_${target})
	add_executable(test_${target} ${sources})
	target_link_libraries(test_${target} ${libraries} ${test_common_libraries})
	set_target_properties(test_${target} PROPERTIES COMPILE_FLAGS "${flags}")
	#install(TARGETS test_${target} DESTINATION ${BINDIR})
endmacro()

################################################################################
### UDPListener
# disabled for travis: https://springrts.com/mantis/view.php?id=5014
if(NOT DEFINED ENV{CI})
	set(test_name UDPListener)
	set(test_src
		"${CMAKE_CURRENT_SOURCE_DIR}/engine/System/Net/TestUDPListener.cpp"
		"${ENGINE_SOURCE_DIR}/Game/GameVersion.cpp"
		"${ENGINE_SOURCE_DIR}/Net/Protocol/BaseNetProtocol.cpp"
		"${ENGINE_SOURCE_DIR}/System/CRC.cpp"
		"${ENGINE_SOURCE_DIR}/System/Misc/SpringTime.cpp"
		## HACK:
		##   the engineSystemNet lib is compiled *without* -DUNIT_TEST
		##   it includes UDPConnection which depends on ConfigHandler
		##   in normal builds, but fails to link when used as part of
		##   UT so we compile it again
		"${ENGINE_SOURCE_DIR}/System/Net/UDPConnection.cpp"
		"${CMAKE_CURRENT_SOURCE_DIR}/engine/System/NullGlobalConfig.cpp"
		"${CMAKE_CURRENT_SOURCE_DIR}/engine/System/Nullerrorhandler.cpp"
		${sources_engine_System_Threading}
		${test_Common_sources}
	)

	set(test_libs
		engineSystemNet
		${REALTIME_LIBRARY}
		${WINMM_LIBRARY}
		${WS2_32_LIBRARY}
		7zip
	)

	add_spring_test(${test_name} "${test_src}" "${test_libs}" "")
	add_dependencies(test_UDPListener generateVersionFiles)
endif()

################################################################################
### ILog
	set(test_name ILog)
	set(test_src
			"${CMAKE_CURRENT_SOURCE_DIR}/engine/System/Log/TestILog.cpp"
			"${ENGINE_SOURCE_DIR}/System/Log/FileSink.cpp"
			"${ENGINE_SOURCE_DIR}/System/Log/OutputDebugStringSink.cpp"
			${test_Common_sources}
		)

	set(test_libs
			nowide::nowide
		)

	add_spring_test(${test_name} "${test_src}" "${test_libs}" "")

################################################################################
### SyncedPrimitive
	set(test_name SyncedPrimitive)
	set(test_src
			"${CMAKE_CURRENT_SOURCE_DIR}/engine/System/Sync/TestSyncedPrimitive.cpp"
			"${ENGINE_SOURCE_DIR}/System/Sync/SyncChecker.cpp"
			${test_Catch_main}
		)

	set(test_libs
			""
		)

	add_spring_test(${test_name} "${test_src}" "${test_libs}" "")

################################################################################
### RectangleOverlapHandler
	set(test_name RectangleOverlapHandler)
	set(test_src
			"${CMAKE_CURRENT_SOURCE_DIR}/engine/System/Misc/RectangleOverlapHandler.cpp"
			"${ENGINE_SOURCE_DIR}/System/Misc/RectangleOverlapHandler.cpp"
			${test_Common_sources}
		)

	set(test_libs
			""
		)

	add_spring_test(${test_name} "${test_src}" "${test_libs}" "-DNOT_USING_CREG")

################################################################################
### DDSFloat
	set(test_name DDSFloat)
	set(test_src
			"${CMAKE_CURRENT_SOURCE_DIR}/engine/Rendering/testDDSFloat.cpp"
			"${ENGINE_SOURCE_DIR}/Rendering/Textures/nv_dds.cpp"
			${test_Common_sources}
		)

	# headlessStubs: no-op OpenGL entry points for the glad symbols myGL.h refers to
	set(test_libs
			headlessStubs
			nowide::nowide
		)

	# Compile the upload code too; tests replace the GL entry points with capture stubs.
	# -UUNIT_TEST: nv_dds.cpp includes myGL.h, which refuses to compile under UNIT_TEST (it guards its glOrtho wrappers);
	# nothing here calls them.
	add_spring_test(${test_name} "${test_src}" "${test_libs}" "-UUNIT_TEST")

################################################################################
### Float3
	set(test_name Float3)
	set(test_src
			"${CMAKE_CURRENT_SOURCE_DIR}/engine/System/testFloat3.cpp"
			"${ENGINE_SOURCE_DIR}/System/float3.cpp"
			"${ENGINE_SOURCE_DIR}/System/float4.cpp"
			"${ENGINE_SOURCE_DIR}/System/Misc/SpringTime.cpp"
			"${ENGINE_SOURCE_DIR}/System/TimeProfiler.cpp"
			${sources_engine_System_Threading}
			${test_Common_sources}
		)

	set(test_libs
			streflop
			${WINMM_LIBRARY}
		)

	add_spring_test(${test_name} "${test_src}" "${test_libs}" "-DNOT_USING_CREG -DBUILDING_AI")

################################################################################
### CameraProjection
	set(test_name CameraProjection)
	set(test_src
			"${CMAKE_CURRENT_SOURCE_DIR}/engine/Game/testCameraProjection.cpp"
			"${ENGINE_SOURCE_DIR}/System/float3.cpp"
			"${ENGINE_SOURCE_DIR}/System/float4.cpp"
			"${ENGINE_SOURCE_DIR}/System/Misc/SpringTime.cpp"
			"${ENGINE_SOURCE_DIR}/System/TimeProfiler.cpp"
			${sources_engine_System_Threading}
			${test_Common_sources}
		)

	set(test_libs
			streflop
			${WINMM_LIBRARY}
		)

	add_spring_test(${test_name} "${test_src}" "${test_libs}" "-DNOT_USING_CREG -DBUILDING_AI")

################################################################################
### Matrix44f
	set(test_name Matrix44f)
	set(test_src
			"${CMAKE_CURRENT_SOURCE_DIR}/engine/System/testMatrix44f.cpp"
			"${ENGINE_SOURCE_DIR}/System/Matrix44f.cpp"
			"${ENGINE_SOURCE_DIR}/System/Quaternion.cpp"
			"${ENGINE_SOURCE_DIR}/System/float3.cpp"
			"${ENGINE_SOURCE_DIR}/System/float4.cpp"
			"${ENGINE_SOURCE_DIR}/System/TimeProfiler.cpp"
			"${ENGINE_SOURCE_DIR}/System/Misc/SpringTime.cpp"
			${sources_engine_System_Threading}
			${test_Common_sources}
		)

	set(test_libs
			streflop
			${WINMM_LIBRARY}
		)

	add_spring_test(${test_name} "${test_src}" "${test_libs}" "-DNOT_USING_CREG -DBUILDING_AI")

################################################################################
### Matrix44fRotation
	set(test_name Matrix44fRotation)
	set(test_src
			"${CMAKE_CURRENT_SOURCE_DIR}/engine/System/testRotationMatrix44f.cpp"
			"${ENGINE_SOURCE_DIR}/System/Matrix44f.cpp"
			"${ENGINE_SOURCE_DIR}/System/Quaternion.cpp"
			"${ENGINE_SOURCE_DIR}/System/float3.cpp"
			"${ENGINE_SOURCE_DIR}/System/float4.cpp"
			${test_Common_sources}
		)

	set(test_libs
			streflop
			${WINMM_LIBRARY}
		)

	add_spring_test(${test_name} "${test_src}" "${test_libs}" "-DNOT_USING_CREG -DBUILDING_AI")

################################################################################
### Transform
	set(test_name Transform)
	set(test_src
			"${CMAKE_CURRENT_SOURCE_DIR}/engine/System/testTransform.cpp"
			"${ENGINE_SOURCE_DIR}/System/Matrix44f.cpp"
			"${ENGINE_SOURCE_DIR}/System/Quaternion.cpp"
			"${ENGINE_SOURCE_DIR}/System/Transform.cpp"
			"${ENGINE_SOURCE_DIR}/System/float3.cpp"
			"${ENGINE_SOURCE_DIR}/System/float4.cpp"
			${test_Common_sources}
		)

	set(test_libs
			streflop
			${WINMM_LIBRARY}
		)

	add_spring_test(${test_name} "${test_src}" "${test_libs}" "-DNOT_USING_CREG -DBUILDING_AI")

################################################################################
### SpringTime
	set(test_name SpringTime)
	set(test_src
			"${CMAKE_CURRENT_SOURCE_DIR}/engine/System/Misc/testSpringTime.cpp"
			"${ENGINE_SOURCE_DIR}/System/Misc/SpringTime.cpp"
			"${ENGINE_SOURCE_DIR}/System/TimeProfiler.cpp"
			${sources_engine_System_Threading}
			${test_Common_sources}
		)

	set(test_libs
			${REALTIME_LIBRARY}
			${WINMM_LIBRARY}
		)

	set(test_flags "-DNOT_USING_CREG -DBUILDING_AI")

	add_spring_test(${test_name} "${test_src}" "${test_libs}" "${test_flags}")


################################################################################
### BitwiseEnum
	set(test_name BitwiseEnum)
	set(test_src
			"${CMAKE_CURRENT_SOURCE_DIR}/engine/System/Misc/TestBitwiseEnum.cpp"
			${test_Catch_main}
		)

	set(test_libs
			""
		)

	# positive tests (should compile fine)
	add_spring_test(${test_name} "${test_src}" "${test_libs}" "")
	add_dependencies(tests test_BitwiseEnum)

	# negative tests (must not compile)
	spring_test_compile_fail(testBitwiseEnum_fail1 ${test_src} "-DTEST1")
	spring_test_compile_fail(testBitwiseEnum_fail2 ${test_src} "-DTEST2")
	spring_test_compile_fail(testBitwiseEnum_fail3 ${test_src} "-DTEST3")


################################################################################
### FileSystem
	set(test_name FileSystem)
	set(test_src
			"${ENGINE_SOURCE_DIR}/System/FileSystem/FileSystem.cpp"
			"${ENGINE_SOURCE_DIR}/System/Platform/Misc.cpp"
			"${ENGINE_SOURCE_DIR}/System/CRC.cpp"
			"${ENGINE_SOURCE_DIR}/System/TimeUtil.cpp"
			"${ENGINE_SOURCE_DIR}/System/Sync/SHA512.cpp"
			"${ENGINE_SOURCE_DIR}/System/StringUtil.cpp"
			"${ENGINE_SOURCE_DIR}/Game/GameVersion.cpp"
			"${CMAKE_CURRENT_SOURCE_DIR}/engine/System/FileSystem/TestFileSystem.cpp"
			${test_Common_sources}
		)
	set(test_libs
			7zip
			nowide::nowide
		)
	if (WIN32)
		list(APPEND test_src "${ENGINE_SOURCE_DIR}/System/Platform/Win/WinVersion.cpp")
		list(APPEND test_src "${ENGINE_SOURCE_DIR}/System/Platform/Win/Hardware.cpp")

		list(APPEND test_libs ${IPHLPAPI_LIBRARY})
	else (WIN32)
		list(APPEND test_src "${ENGINE_SOURCE_DIR}/System/Platform/Linux/Hardware.cpp")
	endif (WIN32)
	add_spring_test(${test_name} "${test_src}" "${test_libs}" "")
	add_dependencies(test_${test_name} generateVersionFiles)
	include_directories("${ENGINE_SOURCE_DIR}/lib")
################################################################################
### LuaSocketRestrictions
	set(test_name LuaSocketRestrictions)
	set(test_src
			"${CMAKE_CURRENT_SOURCE_DIR}/lib/luasocket/TestRestriction.cpp"
			"${ENGINE_SOURCE_DIR}/lib/luasocket/src/restrictions.cpp"
			${test_Common_sources}
		)

	set(test_libs
			""
		)

	add_spring_test(${test_name} "${test_src}" "${test_libs}" "-DTEST")

################################################################################
### DemoFileExtension
	set(test_name DemoFileExtension)
	set(test_src
			"${CMAKE_CURRENT_SOURCE_DIR}/engine/System/LoadSave/testDemoFileExtension.cpp"
			"${ENGINE_SOURCE_DIR}/System/LoadSave/DemoFileExtension.cpp"
			"${ENGINE_SOURCE_DIR}/System/Config/ConfigVariable.cpp"
			"${ENGINE_SOURCE_DIR}/System/StringUtil.cpp"
			${test_Common_sources}
		)

	find_package_static(ZLIB 1.2.7 REQUIRED)

	set(test_libs
			ZLIB::ZLIB
		)

	add_spring_test(${test_name} "${test_src}" "${test_libs}" "")

	if    (NOT NO_CREG)
################################################################################
### CREG
		add_test(NAME testCreg COMMAND ${CMAKE_BINARY_DIR}/spring-headless${CMAKE_EXECUTABLE_SUFFIX} --test-creg)

### CREG LoadSave
		set(test_name LoadSave)
		set(test_src
				"${CMAKE_CURRENT_SOURCE_DIR}/engine/System/LoadSave/testCregLoadSave.cpp"
				"${ENGINE_SOURCE_DIR}/System/creg/Serializer.cpp"
				"${ENGINE_SOURCE_DIR}/System/creg/VarTypes.cpp"
				"${ENGINE_SOURCE_DIR}/System/creg/creg.cpp"
				${test_Common_sources}
			)

		set(test_libs
				""
			)

		add_spring_test(${test_name} "${test_src}" "${test_libs}" -"DTEST")
###
################################################################################
	endif (NOT NO_CREG)

################################################################################
### UnitSync
	set(test_name UnitSync)
	set(test_src
			"${CMAKE_CURRENT_SOURCE_DIR}/unitsync/testUnitSync.cpp"
			"${ENGINE_SOURCE_DIR}/Lua/LuaMemPool.cpp"
			## -DUNITSYNC is not passed onto VFS code, which references globalConfig
			"${ENGINE_SOURCE_DIR}/System/GlobalConfig.cpp"
			"${ENGINE_SOURCE_DIR}/System/Misc/SpringTime.cpp"
			${sources_engine_System_Threading}
			${test_Common_sources}
		)

	set(test_libs
			${CMAKE_DL_LIBS}
			unitsync
			${LZMA_LIBRARY}
		)

	set(test_flags "-DUNITSYNC")
	add_spring_test(${test_name} "${test_src}" "${test_libs}" "${test_flags}")
	target_include_directories(test_${test_name} PRIVATE ${ENGINE_SOURCE_DIR}/lib/)
	if (WIN32)
		# unitsync.dll is built outside test_UnitSync.exe's folder; ctest would otherwise hang on the DLL-not-found box
		set_tests_properties(test${test_name} PROPERTIES
			ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:unitsync>")
	endif ()
	add_dependencies(test_${test_name} springcontent.sdz)

################################################################################
### ThreadPool
	set(test_name ThreadPool)
	set(test_src
			"${CMAKE_CURRENT_SOURCE_DIR}/engine/System/testThreadPool.cpp"
			"${ENGINE_SOURCE_DIR}/System/Threading/ThreadPool.cpp"
			"${ENGINE_SOURCE_DIR}/System/Misc/SpringTime.cpp"
			"${ENGINE_SOURCE_DIR}/System/Platform/CpuID.cpp"
			"${ENGINE_SOURCE_DIR}/System/Platform/CpuTopologyCommon.cpp"
			"${ENGINE_SOURCE_DIR}/System/Platform/Threading.cpp"
			${sources_engine_System_Threading}
			${test_Common_sources}
		)
	if (WIN32)
		list(APPEND test_src "${ENGINE_SOURCE_DIR}/System/Platform/Win/CpuTopology.cpp")
	else (WIN32)
		list(APPEND test_src "${ENGINE_SOURCE_DIR}/System/Platform/Linux/CpuTopology.cpp")
	endif (WIN32)
	set(test_libs
			${WINMM_LIBRARY}
		)
	if ("${CMAKE_CXX_COMPILER_ID}" STREQUAL "Clang" AND
            NOT (CMAKE_SYSTEM_NAME STREQUAL "FreeBSD") AND
            NOT (CMAKE_SYSTEM_NAME STREQUAL "OpenBSD"))
		list(APPEND test_libs atomic)
	endif()
	add_spring_test(${test_name} "${test_src}" "${test_libs}" "-DTHREADPOOL -DUNITSYNC")



################################################################################
### Mutex
	set(test_name Mutex)
	set(test_src
			"${CMAKE_CURRENT_SOURCE_DIR}/other/testMutex.cpp"
			"${ENGINE_SOURCE_DIR}/System/Misc/SpringTime.cpp"
			"${ENGINE_SOURCE_DIR}/System/TimeProfiler.cpp"
			${sources_engine_System_Threading}
			${test_Common_sources}
		)

	set(test_libs
			${WINMM_LIBRARY}
			${WS2_32_LIBRARY}
		)

	set(test_flags "-DNOT_USING_CREG -DBUILDING_AI")
	add_spring_test(${test_name} "${test_src}" "${test_libs}" "${test_flags}")

################################################################################
### PointerWarp
	set(test_name PointerWarp)
	set(test_src
			"${CMAKE_CURRENT_SOURCE_DIR}/engine/System/Input/testPointerWarp.cpp"
			${test_Common_sources}
		)
	set(test_libs "")
	add_spring_test(${test_name} "${test_src}" "${test_libs}" "-DNOT_USING_CREG -DNOT_USING_STREFLOP -DBUILDING_AI")

################################################################################
### QueuedBuildOverlap
	set(test_name QueuedBuildOverlap)
	set(test_src
			"${CMAKE_CURRENT_SOURCE_DIR}/engine/Sim/Misc/testQueuedBuildOverlap.cpp"
			"${ENGINE_SOURCE_DIR}/Sim/Units/QueuedBuildOverlap.cpp"
			${test_Common_sources}
		)

	set(test_libs "")
	add_spring_test(${test_name} "${test_src}" "${test_libs}" "-DNOT_USING_CREG -DNOT_USING_STREFLOP -DBUILDING_AI")

################################################################################
### Ellipsoid
	set(test_name Ellipsoid)
	set(test_src
			"${CMAKE_CURRENT_SOURCE_DIR}/engine/Sim/Misc/testEllipsoid.cpp"
			${test_Common_sources}
		)
	set(test_libs
			streflop
		)
	set(test_flags "-DNOT_USING_CREG -DBUILDING_AI")
	add_spring_test(${test_name} "${test_src}" "${test_libs}" "${test_flags}")

################################################################################
### MapPosition
	set(test_name MapPosition)
	set(test_src "${CMAKE_CURRENT_SOURCE_DIR}/engine/System/testMapPosition.cpp" ${test_Common_sources})
	set(test_libs "")
	set(test_flags "-DNOT_USING_CREG -DNOT_USING_STREFLOP -DBUILDING_AI")
	add_spring_test(${test_name} "${test_src}" "${test_libs}" "${test_flags}")

################################################################################
### QuadField
	set(test_name QuadField)
	set(test_src
			"${CMAKE_CURRENT_SOURCE_DIR}/engine/Sim/Misc/testQuadField.cpp"
			"${ENGINE_SOURCE_DIR}/Sim/Misc/QuadField.cpp"
			${test_Common_sources}
		)
	set(test_libs
			""
		)
	set(test_flags "-DNOT_USING_CREG -DBUILDING_AI")
	add_spring_test(${test_name} "${test_src}" "${test_libs}" "${test_flags}")

################################################################################
### UnorderedMap
	set(test_name UnorderedMap)
	set(test_src
			"${CMAKE_CURRENT_SOURCE_DIR}/engine/System/testUnorderedMap.cpp"
			${test_Common_sources}
		)
	set(test_libs "")
	set(test_flags "-DNOT_USING_CREG -DNOT_USING_STREFLOP -DBUILDING_AI")
	add_spring_test(${test_name} "${test_src}" "${test_libs}" "${test_flags}")

################################################################################
### SaturatingArithmetic
	set(test_name SaturatingArithmetic)
	set(test_src "${CMAKE_CURRENT_SOURCE_DIR}/engine/System/testSaturatingArithmetic.cpp" ${test_Common_sources})
	set(test_libs "")
	set(test_flags "-DNOT_USING_CREG -DNOT_USING_STREFLOP -DBUILDING_AI")
	add_spring_test(${test_name} "${test_src}" "${test_libs}" "${test_flags}")

################################################################################
### SQRT
	set(test_name SQRT)
	set(test_src
			"${CMAKE_CURRENT_SOURCE_DIR}/engine/System/testSQRT.cpp"
			"${ENGINE_SOURCE_DIR}/System/Misc/SpringTime.cpp"
			"${ENGINE_SOURCE_DIR}/System/TimeProfiler.cpp"
			${sources_engine_System_Threading}
			${test_Common_sources}
		)
	set(test_libs
			streflop
			${WINMM_LIBRARY}
		)
	set(test_flags "-DNOT_USING_CREG -DBUILDING_AI")
	add_spring_test(${test_name} "${test_src}" "${test_libs}" "${test_flags}")

################################################################################
### SafeUtil
	set(test_name SafeUtil)
	set(test_src
			"${CMAKE_CURRENT_SOURCE_DIR}/engine/System/testSafeUtil.cpp"
			"${CMAKE_CURRENT_SOURCE_DIR}/other/benchmarkSafeUtil.cpp"
			${test_Common_sources}
		)
	set(test_libs "")
	set(test_flags "-DNOT_USING_CREG -DNOT_USING_STREFLOP -DBUILDING_AI")
	add_spring_test(${test_name} "${test_src}" "${test_libs}" "${test_flags}")

################################################################################
### ClampRad
	set(test_name ClampRad)
	set(test_src
			"${CMAKE_CURRENT_SOURCE_DIR}/engine/System/testClampRad.cpp"
			"${ENGINE_SOURCE_DIR}/System/Misc/SpringTime.cpp"
			"${ENGINE_SOURCE_DIR}/System/TimeProfiler.cpp"
			${sources_engine_System_Threading}
			${test_Common_sources}
		)
	set(test_libs
			streflop
			${WINMM_LIBRARY}
		)
	set(test_flags "-DNOT_USING_CREG -DBUILDING_AI")
	add_spring_test(${test_name} "${test_src}" "${test_libs}" "${test_flags}")

################################################################################
### EventClient
	set(test_name EventClient)
	set(test_src
			"${CMAKE_CURRENT_SOURCE_DIR}/engine/System/EventClient.cpp"
			${test_Common_sources}
		)
	set(test_libs
			""
		)
	add_spring_test(${test_name} "${test_src}" "${test_libs}" "")

################################################################################
### LuaIntFormat
	set(test_name LuaIntFormat)
	set(test_src
			"${CMAKE_CURRENT_SOURCE_DIR}/engine/System/testLuaIntFormat.cpp"
			"${ENGINE_SOURCE_DIR}/Lua/LuaMemPool.cpp"
			"${ENGINE_SOURCE_DIR}/System/Misc/SpringTime.cpp"
			${sources_engine_System_Threading}
			${test_Common_sources}
		)
	add_spring_test(${test_name} "${test_src}" "lua;headlessStubs;smmalloc" "")
	target_include_directories(test_${test_name} PRIVATE ${ENGINE_SOURCE_DIR}/lib/ ${ENGINE_SOURCE_DIR}/lib/lua/include)

################################################################################
### SerializeLuaState
	set(test_name SerializeLuaState)
	set(test_src
			"${CMAKE_CURRENT_SOURCE_DIR}/engine/System/testSerializeLuaState.cpp"
			"${ENGINE_SOURCE_DIR}/Lua/LuaMemPool.cpp"
			"${ENGINE_SOURCE_DIR}/System/Misc/SpringTime.cpp"
			"${ENGINE_SOURCE_DIR}/System/creg/Serializer.cpp"
			"${ENGINE_SOURCE_DIR}/System/creg/VarTypes.cpp"
			"${ENGINE_SOURCE_DIR}/System/creg/SerializeLuaState.cpp"
			"${ENGINE_SOURCE_DIR}/System/creg/creg.cpp"
			${sources_engine_System_Threading}
			${test_Common_sources}
		)
	set(test_libs
			lua
			headlessStubs
			smmalloc
		)
	add_spring_test(${test_name} "${test_src}" "${test_libs}" "")
	target_include_directories(test_${test_name} PRIVATE ${ENGINE_SOURCE_DIR}/lib/)
	target_include_directories(test_${test_name} PRIVATE ${ENGINE_SOURCE_DIR}/lib/lua/include)

################################################################################
### LuaAbsIndex
	set(test_name LuaAbsIndex)
	set(test_src
			"${CMAKE_CURRENT_SOURCE_DIR}/engine/System/testLuaAbsIndex.cpp"
			"${ENGINE_SOURCE_DIR}/Lua/LuaMemPool.cpp"
			"${ENGINE_SOURCE_DIR}/System/Misc/SpringTime.cpp"
			${sources_engine_System_Threading}
			${test_Common_sources}
		)
	set(test_libs
			lua
			headlessStubs
			smmalloc
		)
	add_spring_test(${test_name} "${test_src}" "${test_libs}" "")
	target_include_directories(test_${test_name} PRIVATE ${ENGINE_SOURCE_DIR}/lib/)
	target_include_directories(test_${test_name} PRIVATE ${ENGINE_SOURCE_DIR}/lib/lua/include)

################################################################################
### LuaTableAssignment
	set(test_name LuaTableAssignment)
	set(test_src
			"${CMAKE_CURRENT_SOURCE_DIR}/engine/System/testLuaTableAssignment.cpp"
			"${ENGINE_SOURCE_DIR}/Lua/LuaMemPool.cpp"
			"${ENGINE_SOURCE_DIR}/System/Misc/SpringTime.cpp"
			${sources_engine_System_Threading}
			${test_Common_sources}
		)
	set(test_libs
			lua
			headlessStubs
			smmalloc
		)
	add_spring_test(${test_name} "${test_src}" "${test_libs}" "")
	target_include_directories(test_${test_name} PRIVATE ${ENGINE_SOURCE_DIR}/lib/)
	target_include_directories(test_${test_name} PRIVATE ${ENGINE_SOURCE_DIR}/lib/lua/include)

################################################################################
### MemPoolTypes
	set(test_name MemPoolTypes)
	set(test_src
			"${CMAKE_CURRENT_SOURCE_DIR}/other/testMemPoolTypes.cpp"
			${test_Common_sources}
		)
	set(test_libs
		smmalloc
	)
	add_spring_test(${test_name} "${test_src}" "${test_libs}" "")
	target_include_directories(test_${test_name} PRIVATE ${ENGINE_SOURCE_DIR}/lib/)

################################################################################
### BenchmarkMemPoolTypes
	set(test_name benchmarkMemPoolTypes)
	set(test_src
			"${CMAKE_CURRENT_SOURCE_DIR}/other/benchmarkMemPoolTypes.cpp"
			${test_Common_sources}
		)
	set(test_libs
			benchmark
		)

	# add_spring_test(${test_name} "${test_src}" "${test_libs}" "${test_flags}")
	# target_include_directories(test_${test_name} PRIVATE ${ENGINE_SOURCE_DIR}/lib/)

################################################################################
### BenchmarkMimalloc
	set(test_name Mimalloc)
	set(test_src
			"${CMAKE_CURRENT_SOURCE_DIR}/other/benchmarkMimalloc.cpp"
			${test_Common_sources}
		)
	set(test_libs
			""
		)
	if (USE_MIMALLOC)
		list(APPEND test_libs mimalloc-static)
	endif()

	add_spring_test(${test_name} "${test_src}" "${test_libs}" "")
	if (USE_MIMALLOC)
		target_compile_definitions(test_${test_name} PRIVATE USE_MIMALLOC)
	endif()

################################################################################
### RmlTwoStateRows
	set(test_name RmlTwoStateRows)
	set(test_src
			"${CMAKE_CURRENT_SOURCE_DIR}/engine/Rml/TestRmlTwoStateRows.cpp"
			"${ENGINE_SOURCE_DIR}/Rml/SolLua/RmlSolLua.cpp"
			"${ENGINE_SOURCE_DIR}/Rml/SolLua/bind/bind.cpp"
			"${ENGINE_SOURCE_DIR}/Rml/SolLua/bind/Colour.cpp"
			"${ENGINE_SOURCE_DIR}/Rml/SolLua/bind/Convert.cpp"
			"${ENGINE_SOURCE_DIR}/Rml/SolLua/bind/Context.cpp"
			"${ENGINE_SOURCE_DIR}/Rml/SolLua/bind/DataModel.cpp"
			"${ENGINE_SOURCE_DIR}/Rml/SolLua/bind/Document.cpp"
			"${ENGINE_SOURCE_DIR}/Rml/SolLua/bind/Element.cpp"
			"${ENGINE_SOURCE_DIR}/Rml/SolLua/bind/ElementDerived.cpp"
			"${ENGINE_SOURCE_DIR}/Rml/SolLua/bind/ElementForm.cpp"
			"${ENGINE_SOURCE_DIR}/Rml/SolLua/bind/Event.cpp"
			"${ENGINE_SOURCE_DIR}/Rml/SolLua/bind/Global.cpp"
			"${ENGINE_SOURCE_DIR}/Rml/SolLua/bind/StyleSheet.cpp"
			"${ENGINE_SOURCE_DIR}/Rml/SolLua/bind/Vector.cpp"
			"${ENGINE_SOURCE_DIR}/Rml/SolLua/plugin/SolLuaDataModel.cpp"
			"${ENGINE_SOURCE_DIR}/Rml/SolLua/plugin/SolLuaDocument.cpp"
			"${ENGINE_SOURCE_DIR}/Rml/SolLua/plugin/SolLuaEventListener.cpp"
			"${ENGINE_SOURCE_DIR}/Rml/SolLua/plugin/SolLuaInstancer.cpp"
			"${ENGINE_SOURCE_DIR}/Rml/SolLua/plugin/SolLuaPlugin.cpp"
			"${ENGINE_SOURCE_DIR}/Lua/LuaMemPool.cpp"
			"${ENGINE_SOURCE_DIR}/System/Misc/SpringTime.cpp"
			${sources_engine_System_Threading}
			${test_Common_sources}
		)
	set(test_libs RmlUi::Core lua headlessStubs smmalloc ${FREETYPE_LIBRARY_RELEASE} ZLIB::ZLIB SDL2::SDL2)
	find_package(PNG QUIET)
	if (TARGET PNG::PNG)
		list(APPEND test_libs PNG::PNG)
	endif()
	add_spring_test(${test_name} "${test_src}" "${test_libs}" "-DNOT_USING_CREG -DBUILDING_AI")
	target_include_directories(test_${test_name} PRIVATE ${ENGINE_SOURCE_DIR}/lib/)
	target_include_directories(test_${test_name} PRIVATE ${ENGINE_SOURCE_DIR}/lib/lua/include)
	target_include_directories(test_${test_name} PRIVATE ${SDL2_INCLUDE_DIRS})

################################################################################

### DisplayTransforms
# CPU curves of the display pass against float64 reference values (generate_display_transform_golden.py).
	set(test_name DisplayTransforms)
	set(test_src
			"${CMAKE_CURRENT_SOURCE_DIR}/engine/Rendering/Display/testDisplayTransforms.cpp"
			${test_Common_sources}
		)
	set(test_libs
			""
		)
	add_spring_test(${test_name} "${test_src}" "${test_libs}" "")

################################################################################


add_subdirectory(headercheck)
