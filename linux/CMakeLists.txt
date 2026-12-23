cmake_minimum_required(VERSION 3.16)
project(j813-miraeq C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

include(GNUInstallDirs)
include(CTest)

find_package(PkgConfig REQUIRED)
pkg_check_modules(LV2 REQUIRED IMPORTED_TARGET lv2)

option(MQ_BUILD_TESTS "Build MiraEQ unit and DSP tests" ON)
option(MQ_SANITIZERS "Enable Address/UndefinedBehavior sanitizers" OFF)

set(MQ_WARN_FLAGS -Wall -Wextra -Wshadow -Wstrict-prototypes -Wmissing-prototypes -Wformat=2)
set(MQ_OPT_FLAGS $<$<CONFIG:Release>:-O2>)

add_library(miraeq_core STATIC
    ports.c
    controls.c
    dsp_biquad.c
    dsp_miraeq.c
    dsp_eq.c
    dsp_limiter.c
    dsp.c
)
set_target_properties(miraeq_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_options(miraeq_core PRIVATE ${MQ_OPT_FLAGS} ${MQ_WARN_FLAGS})
# Swift-parity stage: disable FMA contraction and fast-math strictly on dsp_miraeq.c
set_source_files_properties(dsp_miraeq.c PROPERTIES COMPILE_OPTIONS "-ffp-contract=off;-fno-fast-math")
target_link_libraries(miraeq_core PUBLIC m)

add_library(miraeq MODULE lv2.c)
target_compile_options(miraeq PRIVATE ${MQ_OPT_FLAGS} ${MQ_WARN_FLAGS})
target_link_libraries(miraeq PRIVATE miraeq_core PkgConfig::LV2)
set_target_properties(miraeq PROPERTIES PREFIX "" SUFFIX ".so" C_VISIBILITY_PRESET hidden)

add_executable(miraeq-render render.c)
target_compile_options(miraeq-render PRIVATE ${MQ_OPT_FLAGS} ${MQ_WARN_FLAGS})
target_link_libraries(miraeq-render PRIVATE miraeq_core)

if(MQ_SANITIZERS)
    foreach(t miraeq_core miraeq miraeq-render)
        target_compile_options(${t} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(${t} PRIVATE -fsanitize=address,undefined)
    endforeach()
endif()

install(TARGETS miraeq DESTINATION "${CMAKE_INSTALL_LIBDIR}/lv2/j813-miraeq.lv2")
install(FILES manifest.ttl miraeq.ttl DESTINATION "${CMAKE_INSTALL_LIBDIR}/lv2/j813-miraeq.lv2")
install(FILES ports.json DESTINATION "${CMAKE_INSTALL_DATADIR}/j813/miraeq")
install(FILES
    presets/miraeq-rich.json
    presets/j813-rich.json
    presets/j813-rich-legacy.json
    presets/j813-balanced.json
    DESTINATION "${CMAKE_INSTALL_DATADIR}/j813/miraeq/presets"
)

if(MQ_BUILD_TESTS AND BUILD_TESTING)
    find_package(Python3 COMPONENTS Interpreter)
    if(Python3_FOUND)
        add_test(NAME gen_lv2_check
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/gen-lv2.py" --check)
        set_tests_properties(gen_lv2_check PROPERTIES LABELS "unit")
    endif()

    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/test/unit/test_dsp_core.c")
        add_executable(miraeq-unit-tests
            test/unit/test_dsp_core.c
            test/unit/test_controls_lv2.c
            lv2.c
        )
        target_compile_options(miraeq-unit-tests PRIVATE ${MQ_OPT_FLAGS} ${MQ_WARN_FLAGS})
        target_link_libraries(miraeq-unit-tests PRIVATE miraeq_core PkgConfig::LV2)
        if(MQ_SANITIZERS)
            target_compile_options(miraeq-unit-tests PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(miraeq-unit-tests PRIVATE -fsanitize=address,undefined)
        endif()
        add_test(NAME miraeq_unit_tests COMMAND miraeq-unit-tests)
        set_tests_properties(miraeq_unit_tests PROPERTIES LABELS "unit")
    endif()

    if(Python3_FOUND AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/test/dsp/test_preset_equiv.py")
        add_test(NAME miraeq_dsp_tests
            COMMAND "${Python3_EXECUTABLE}" -m unittest discover -s "${CMAKE_CURRENT_SOURCE_DIR}/test/dsp" -v
            WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
        set_tests_properties(miraeq_dsp_tests PROPERTIES
            LABELS "dsp"
            ENVIRONMENT "MIRAEQ_RENDER=$<TARGET_FILE:miraeq-render>;MIRAEQ_PRESETS_DIR=${CMAKE_CURRENT_SOURCE_DIR}/presets")
    endif()
endif()
