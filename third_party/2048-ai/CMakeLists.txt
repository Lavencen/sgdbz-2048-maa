add_library(sgdbz_2048_ai STATIC 2048.cpp 2048.h platdefs.h config.h)

target_compile_features(sgdbz_2048_ai PRIVATE cxx_std_20)
target_include_directories(sgdbz_2048_ai PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(sgdbz_2048_ai PUBLIC SGDBZ_2048_AI_EMBEDDED=1)

if(MSVC)
    target_compile_options(sgdbz_2048_ai PRIVATE /W3)
else()
    target_compile_options(sgdbz_2048_ai PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

set_target_properties(sgdbz_2048_ai PROPERTIES POSITION_INDEPENDENT_CODE ON)
