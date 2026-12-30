cmake_minimum_required(VERSION 3.24)
project(RayDlssVulkan LANGUAGES CXX)

if (NOT UNIX OR APPLE)
    message(FATAL_ERROR "RayDlssVulkan is for Linux Vulkan.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(RAY_DLSS_VK_OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/plugins")

find_package(Vulkan REQUIRED)

include(FetchContent)
FetchContent_Declare(nvidia_dlss_sdk
    GIT_REPOSITORY "https://github.com/NVIDIA/DLSS"
    GIT_TAG "v310.9.16"
    GIT_SHALLOW TRUE
    SOURCE_DIR "${CMAKE_BINARY_DIR}/_deps/dlss-sdk"
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(nvidia_dlss_sdk)

set(DLSS_SDK_DIR "${CMAKE_BINARY_DIR}/_deps/dlss-sdk")
set(NGX_STATIC_LIB "${DLSS_SDK_DIR}/lib/Linux_x86_64/libnvsdk_ngx.a")

add_library(RayDlssVulkan SHARED DlssVulkanPlugin.cpp)
target_include_directories(RayDlssVulkan PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../../include"
    "${DLSS_SDK_DIR}/include")
target_link_libraries(RayDlssVulkan PRIVATE Vulkan::Vulkan "${NGX_STATIC_LIB}" dl pthread)
set_target_properties(RayDlssVulkan PROPERTIES
    OUTPUT_NAME RayDlssVulkan
    LIBRARY_OUTPUT_DIRECTORY "${RAY_DLSS_VK_OUTPUT}")

file(GLOB DLSSD_SO_FILES "${DLSS_SDK_DIR}/lib/Linux_x86_64/rel/libnvidia-ngx-dlssd.so.*")
file(GLOB DLSS_SO_FILES "${DLSS_SDK_DIR}/lib/Linux_x86_64/rel/libnvidia-ngx-dlss.so.*")
foreach(SO_FILE ${DLSSD_SO_FILES} ${DLSS_SO_FILES})
    get_filename_component(SO_NAME "${SO_FILE}" NAME)
    add_custom_command(TARGET RayDlssVulkan POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SO_FILE}" "${RAY_DLSS_VK_OUTPUT}/${SO_NAME}")
endforeach()

if (EXISTS "${DLSS_SDK_DIR}/LICENSE.txt")
    configure_file("${DLSS_SDK_DIR}/LICENSE.txt" "${RAY_DLSS_VK_OUTPUT}/DLSS-LICENSE.txt" COPYONLY)
endif()
