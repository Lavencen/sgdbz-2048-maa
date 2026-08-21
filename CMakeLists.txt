cmake_minimum_required(VERSION 3.20)

project(sgdbz_2048_maa VERSION 0.1.0 LANGUAGES CXX)

# Some Windows CI environments provide Zig as the only C++ tool. CMake does
# not infer its archiver/ranlib commands from the Zig driver, so allow the
# caller to provide those tools without changing the normal MSVC path.
if(CMAKE_CXX_COMPILER MATCHES "zig([.]exe)?$")
    set(SGDBZ_ZIG_EXECUTABLE "${CMAKE_CXX_COMPILER}")
    set(SGDBZ_ZIG_AR_SCRIPT "${CMAKE_BINARY_DIR}/zig-ar.cmd")
    set(SGDBZ_ZIG_RANLIB_SCRIPT "${CMAKE_BINARY_DIR}/zig-ranlib.cmd")
    file(WRITE "${SGDBZ_ZIG_AR_SCRIPT}" "@echo off\r\nset mode=%1\r\nif \"%mode%\"==\"qc\" set mode=rc\r\nif \"%mode%\"==\"q\" set mode=r\r\nif \"%mode%\"==\"c\" set mode=r\r\n\"${SGDBZ_ZIG_EXECUTABLE}\" ar %mode% %2 %3 %4 %5 %6 %7 %8 %9\r\nexit /b %errorlevel%\r\n")
    file(WRITE "${SGDBZ_ZIG_RANLIB_SCRIPT}" "@echo off\r\n\"${SGDBZ_ZIG_EXECUTABLE}\" ranlib %1\r\nexit /b %errorlevel%\r\n")
    set(CMAKE_AR "${SGDBZ_ZIG_AR_SCRIPT}" CACHE FILEPATH "Zig archiver wrapper" FORCE)
    set(CMAKE_RANLIB "${SGDBZ_ZIG_RANLIB_SCRIPT}" CACHE FILEPATH "Zig ranlib wrapper" FORCE)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(SGDBZ_BUILD_TESTS "Build offline solver and recognition tests" ON)
option(SGDBZ_BUILD_VISION "Build the OpenCV recognition library" ON)
option(SGDBZ_BUILD_MAA_AGENT "Build the C++20 Maa Agent" ON)
option(SGDBZ_MAA_ENABLE_ADB_CONTROLLER
    "Enable MaaFramework's ADB Controller when building MaaFramework from source" OFF)
set(MAA_FRAMEWORK_SOURCE_DIR "" CACHE PATH "Optional local MaaFramework source tree")
set(MaaAgentServer_DIR "" CACHE PATH "MaaAgentServer package directory")

if(SGDBZ_BUILD_MAA_AGENT AND NOT SGDBZ_BUILD_VISION)
    message(FATAL_ERROR "SGDBZ_BUILD_MAA_AGENT requires SGDBZ_BUILD_VISION=ON")
endif()

add_subdirectory(third_party/2048-ai)

add_library(sgdbz_2048_solver STATIC
    src/board_state.cpp
    src/solver_adapter.cpp)
target_compile_features(sgdbz_2048_solver PUBLIC cxx_std_20)
target_include_directories(sgdbz_2048_solver PUBLIC src)
target_link_libraries(sgdbz_2048_solver PRIVATE sgdbz_2048_ai)

if(MSVC)
    target_compile_options(sgdbz_2048_solver PRIVATE /W4 /permissive-)
else()
    target_compile_options(sgdbz_2048_solver PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(SGDBZ_BUILD_VISION OR SGDBZ_BUILD_MAA_AGENT)
    find_package(OpenCV REQUIRED COMPONENTS core imgproc imgcodecs)

    add_library(sgdbz_2048_vision STATIC
        src/runtime_configuration.cpp
        src/template_catalog.cpp
        src/board_recognizer.cpp
        src/screen_gate.cpp)
    target_compile_features(sgdbz_2048_vision PUBLIC cxx_std_20)
    target_include_directories(sgdbz_2048_vision PUBLIC src ${OpenCV_INCLUDE_DIRS})
    target_link_libraries(sgdbz_2048_vision PUBLIC sgdbz_2048_solver ${OpenCV_LIBS})

    if(MSVC)
        target_compile_options(sgdbz_2048_vision PRIVATE /W4 /permissive-)
    else()
        target_compile_options(sgdbz_2048_vision PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endif()

if(SGDBZ_BUILD_VISION)
    add_library(sgdbz_2048_runtime STATIC
        agent/agent_runtime.cpp
        agent/controller_port.cpp
        agent/event_logger.cpp)
    target_compile_features(sgdbz_2048_runtime PUBLIC cxx_std_20)
    target_include_directories(sgdbz_2048_runtime PUBLIC agent src ${OpenCV_INCLUDE_DIRS})
    target_link_libraries(sgdbz_2048_runtime PUBLIC sgdbz_2048_vision ${OpenCV_LIBS})

    if(MSVC)
        target_compile_options(sgdbz_2048_runtime PRIVATE /W4 /permissive-)
    else()
        target_compile_options(sgdbz_2048_runtime PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endif()

if(SGDBZ_BUILD_MAA_AGENT)
    if(MAA_FRAMEWORK_SOURCE_DIR)
        if(NOT EXISTS "${MAA_FRAMEWORK_SOURCE_DIR}/CMakeLists.txt")
            message(FATAL_ERROR "MAA_FRAMEWORK_SOURCE_DIR does not contain CMakeLists.txt")
        endif()

        set(WITH_ADB_CONTROLLER ${SGDBZ_MAA_ENABLE_ADB_CONTROLLER} CACHE BOOL "" FORCE)
        set(WITH_WIN32_CONTROLLER OFF CACHE BOOL "" FORCE)
        set(WITH_MACOS_CONTROLLER OFF CACHE BOOL "" FORCE)
        set(WITH_ANDROID_NATIVE_CONTROLLER OFF CACHE BOOL "" FORCE)
        set(WITH_CUSTOM_CONTROLLER ON CACHE BOOL "" FORCE)
        set(WITH_PLAYCOVER_CONTROLLER OFF CACHE BOOL "" FORCE)
        set(WITH_GAMEPAD_CONTROLLER OFF CACHE BOOL "" FORCE)
        set(WITH_LINUX_CONTROLLER OFF CACHE BOOL "" FORCE)
        set(WITH_RECORD_CONTROLLER OFF CACHE BOOL "" FORCE)
        set(WITH_REPLAY_CONTROLLER ON CACHE BOOL "" FORCE)
        set(WITH_DBG_CONTROLLER ON CACHE BOOL "" FORCE)
        set(WITH_MAA_AGENT ON CACHE BOOL "" FORCE)
        set(BUILD_PICLI OFF CACHE BOOL "" FORCE)
        set(BUILD_SAMPLE OFF CACHE BOOL "" FORCE)
        add_subdirectory("${MAA_FRAMEWORK_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/maa-framework" EXCLUDE_FROM_ALL)
    endif()

    if(NOT MAA_FRAMEWORK_SOURCE_DIR)
        # MaaFramework's installed MaaUtils target exposes Boost::regex.
        # Load the vcpkg dependency before importing the Maa package.
        find_package(Boost CONFIG REQUIRED COMPONENTS system regex)
        find_package(MaaAgentServer CONFIG REQUIRED)
    endif()

    if(TARGET MaaAgentServer::MaaAgentServer)
        set(SGDBZ_MAA_AGENT_SERVER_TARGET MaaAgentServer::MaaAgentServer)
    elseif(TARGET MaaAgentServer)
        set(SGDBZ_MAA_AGENT_SERVER_TARGET MaaAgentServer)
    else()
        message(FATAL_ERROR "MaaAgentServer package did not export an AgentServer target")
    endif()

    if(TARGET MaaFramework::MaaFramework)
        set(SGDBZ_MAA_FRAMEWORK_TARGET MaaFramework::MaaFramework)
    elseif(TARGET MaaFramework)
        set(SGDBZ_MAA_FRAMEWORK_TARGET MaaFramework)
    else()
        message(FATAL_ERROR "MaaAgentServer package did not export a MaaFramework target")
    endif()

    add_executable(sgdbz_2048_agent agent/main.cpp)
    target_sources(sgdbz_2048_agent PRIVATE agent/maa_controller_port.cpp)
    target_compile_features(sgdbz_2048_agent PRIVATE cxx_std_20)
    target_include_directories(sgdbz_2048_agent PRIVATE src ${OpenCV_INCLUDE_DIRS})
    target_link_libraries(sgdbz_2048_agent PRIVATE
        sgdbz_2048_runtime
        ${SGDBZ_MAA_FRAMEWORK_TARGET}
        ${SGDBZ_MAA_AGENT_SERVER_TARGET}
        ${OpenCV_LIBS})
    target_compile_definitions(sgdbz_2048_agent PRIVATE
        SGDBZ_DEFAULT_RESOURCE_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/resource")

    if(MSVC)
        target_compile_options(sgdbz_2048_agent PRIVATE /W4 /permissive-)
    else()
        target_compile_options(sgdbz_2048_agent PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endif()

include(CTest)
if(SGDBZ_BUILD_TESTS)
    enable_testing()

    # CMake's Release configuration defines NDEBUG by default. The test
    # executables deliberately use assert for their checks, so keep those
    # checks enabled independently of the production optimization mode.
    function(sgdbz_enable_test_assertions target_name)
        if(MSVC)
            target_compile_options(${target_name} PRIVATE /UNDEBUG)
        else()
            target_compile_options(${target_name} PRIVATE -UNDEBUG)
        endif()
    endfunction()

    add_executable(sgdbz_solver_tests tests/solver_adapter_tests.cpp)
    target_compile_features(sgdbz_solver_tests PRIVATE cxx_std_20)
    target_link_libraries(sgdbz_solver_tests PRIVATE sgdbz_2048_solver)
    sgdbz_enable_test_assertions(sgdbz_solver_tests)
    add_test(NAME solver_adapter_tests COMMAND sgdbz_solver_tests)

    if(TARGET sgdbz_2048_vision)
        add_executable(sgdbz_vision_tests tests/vision_tests.cpp)
        target_compile_features(sgdbz_vision_tests PRIVATE cxx_std_20)
        target_include_directories(sgdbz_vision_tests PRIVATE src ${OpenCV_INCLUDE_DIRS})
        target_link_libraries(sgdbz_vision_tests PRIVATE sgdbz_2048_vision ${OpenCV_LIBS})
        target_compile_definitions(sgdbz_vision_tests PRIVATE SGDBZ_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
        sgdbz_enable_test_assertions(sgdbz_vision_tests)
        add_test(NAME vision_tests COMMAND sgdbz_vision_tests)
    endif()

    if(TARGET sgdbz_2048_agent)
        add_test(
            NAME maa_debug_replay_gate
            COMMAND sgdbz_2048_agent --self-test-debug
                "${CMAKE_CURRENT_SOURCE_DIR}/resource"
                "${CMAKE_CURRENT_BINARY_DIR}/debug-replay")
        set_tests_properties(maa_debug_replay_gate PROPERTIES LABELS "maa-debug-replay" TIMEOUT 60)

        add_test(
            NAME maa_debug_fault_replays
            COMMAND sgdbz_2048_agent --self-test-debug-faults
                "${CMAKE_CURRENT_SOURCE_DIR}/resource"
                "${CMAKE_CURRENT_BINARY_DIR}/debug-faults")
        set_tests_properties(maa_debug_fault_replays PROPERTIES LABELS "maa-debug-replay" TIMEOUT 90)
    endif()

    if(TARGET sgdbz_2048_runtime)
        add_executable(sgdbz_runtime_tests tests/runtime_tests.cpp)
        target_compile_features(sgdbz_runtime_tests PRIVATE cxx_std_20)
        target_include_directories(sgdbz_runtime_tests PRIVATE agent src ${OpenCV_INCLUDE_DIRS})
        target_link_libraries(sgdbz_runtime_tests PRIVATE sgdbz_2048_runtime ${OpenCV_LIBS})
        target_compile_definitions(sgdbz_runtime_tests PRIVATE SGDBZ_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
        sgdbz_enable_test_assertions(sgdbz_runtime_tests)
        add_test(NAME runtime_tests COMMAND sgdbz_runtime_tests)
    endif()
endif()
