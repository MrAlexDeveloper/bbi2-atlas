cmake_minimum_required(VERSION 4.3)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR arm)
set(CMAKE_COLOR_DIAGNOSTICS OFF)

find_program(ARM_GCC_COMPILER NAMES arm-none-linux-gnueabihf-gcc.exe arm-none-linux-gnueabihf-gcc REQUIRED)
set(CMAKE_C_COMPILER ${ARM_GCC_COMPILER})

project(BBI2-ATLAS)
set(EXE bbi2-atlas)

set(CMAKE_C_STANDARD 11)
add_compile_options(-Wall -Wextra -std=gnu11 -Wstringop-truncation)

# Optimization for a specific ARM core (uncomment the one need)
add_compile_options(-mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard)
# For Cortex-A7 / A8 / A9 with hardware FPU and NEON:
# add_compile_options(-mcpu=cortex-a7 -mfpu=neon-vfpv4 -mfloat-abi=hard)
# If compatibility with all ARMv7 devices is required, regardless of the specific kernel:
# add_compile_options(-march=armv7-a -mfpu=neon -mfloat-abi=hard)

set(CMAKE_EXE_LINKER_FLAGS ${CMAKE_EXE_LINKER_FLAGS} "-static") #  -pthread")

message("CMAKE_HOST_SYSTEM:      ${CMAKE_HOST_SYSTEM}")
message("CMAKE_SYSTEM_NAME:      ${CMAKE_SYSTEM_NAME}")
message("CMAKE_SYSTEM:           ${CMAKE_SYSTEM}")
message("CMAKE_SYSTEM_PROCESSOR: ${CMAKE_SYSTEM_PROCESSOR}")
message("CMAKE_C_COMPILER:       ${CMAKE_C_COMPILER}")
message("CMAKE_SOURCE_DIR:       ${CMAKE_SOURCE_DIR}")

set(CMAKE_VERBOSE_MAKEFILE OFF)

#set(CMAKE_BUILD_TYPE debug)
#set(CMAKE_BUILD_TYPE release)

string(TOLOWER "${CMAKE_BUILD_TYPE}" BUILD_TYPE_LOWER)
if (BUILD_TYPE_LOWER STREQUAL "debug")
    message(NOTICE "DEBUG")
    add_compile_options(-O0)
    add_compile_options(-g)
else ()
    message(NOTICE "RELEASE")
    add_compile_options(-O2)
    add_compile_options(-pedantic)

    # auto-vectorization can be enabled
    # (this will speed up Lanczos resampling)
    add_compile_options(-O3 -ffast-math)
endif ()

include(src.cmake)

add_executable(${EXE} ${SOURCES}
        src/core/cmd_t.h
        src/core/cmd.h)

if (WIN32)
    message(STATUS "add win lib")
    target_link_libraries(${EXE} wsock32 ws2_32)
endif ()

if (${CMAKE_SYSTEM_PROCESSOR} MATCHES arm)
    message(STATUS "add math lib")
    target_link_libraries(${EXE} m)
endif ()

if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
    message(STATUS "add pthread")
    target_link_libraries(${EXE} -Wl,--whole-archive pthread -Wl,--no-whole-archive)
endif ()

function(make_dist TARGET)
    SET(VERFILE "${CMAKE_CURRENT_SOURCE_DIR}/src/ver.h")
    if (EXISTS "${VERFILE}")
        file(READ "${VERFILE}" FILE_CONTENT)

        # 2. Извлекаем номер версии (строка #define VER_NUM "3.2.1")
        if (FILE_CONTENT MATCHES [[#define[ \t]+VER_NUM[ \t]+"([^"]+)"]])
            set(VERSION_NUM "${CMAKE_MATCH_1}")
        endif ()

        # 3. Извлекаем дату версии (строка #define VER_DATE "Jul 30 2026")
        if (FILE_CONTENT MATCHES [[#define[ \t]+VER_DATE[ \t]+"([^"]+)"]])
            set(VERSION_DATE "${CMAKE_MATCH_1}")
        endif ()
    else ()
        message(WARNING "Файл ver.h не найден! Используются версии по умолчанию.")
        set(VERSION_NUM "0.0.0")
    endif ()
    message(STATUS "Версия: ${VERSION_NUM} от ${VERSION_DATE}")
    string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" ARCH_NAME)

    set(DIST_NAME "${TARGET}-${VERSION_NUM}-bin-${ARCH_NAME}")
    set(DIST_DIR "${CMAKE_SOURCE_DIR}/dist-${CMAKE_BUILD_TYPE}")
    message(STATUS "Папка установки: ${DIST_DIR}")
    set(CMAKE_INSTALL_PREFIX "${DIST_DIR}/tmp" CACHE PATH "Install path" FORCE)
    message("CMAKE_INSTALL_PREFIX:   ${CMAKE_INSTALL_PREFIX}")
    install(TARGETS ${TARGET} RUNTIME DESTINATION ".")

    install(CODE "
    string(TIMESTAMP CURRENT_DT \"%Y%m%d-%H%M\")
    set(TARGET_NAME \"${DIST_NAME}-\${CURRENT_DT}\")
    set(TARGET_DIR \"${DIST_DIR}/\${TARGET_NAME}\")
    set(ZIP_NAME \"${DIST_DIR}/\${TARGET_NAME}.zip\")
    file(COPY \"\${CMAKE_INSTALL_PREFIX}/${TARGET}\" DESTINATION \"\${TARGET_DIR}\")
    message(STATUS \"Created: \${TARGET_DIR}\")
    execute_process(
        COMMAND \${CMAKE_COMMAND} -E tar cf \"\${ZIP_NAME}\" --format=zip \"\${TARGET_NAME}\"
        WORKING_DIRECTORY \"${DIST_DIR}\"
        RESULT_VARIABLE ARCHIVE_RESULT
    )

    if(NOT ARCHIVE_RESULT EQUAL 0)
        message(FATAL_ERROR \"Failed to create ZIP package \${ZIP_NAME}\")
    else()
        message(STATUS \"Created: \${ZIP_NAME} ...\")
    endif()

    file(REMOVE_RECURSE \"\${CMAKE_INSTALL_PREFIX}\")
")

endfunction()

make_dist(${EXE})
