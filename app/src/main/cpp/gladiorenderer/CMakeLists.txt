cmake_minimum_required(VERSION 3.22.1)

project(GladioRenderer)

set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -O2 -Wno-unused-function -Wimplicit-function-declaration -Werror=incompatible-pointer-types")

include_directories(include)
include_directories(../winlator/include)

add_library(gladiorenderer SHARED
            src/main.c
            src/gl_context.c
            src/gl_renderer.c
            src/request_handler.c
            src/shader_material.c
            src/shader_converter.c
            src/gl_formats.c
            src/gl_texture.c
            src/attrib_stack.c
            src/gl_query.c
            src/compressed_texture.c
            src/arb_program.c
            src/gl_buffer.c
            src/gl_vao.c
            src/gl_framebuffer.c)

target_link_libraries(gladiorenderer
                      winlator
                      log
                      android
                      EGL
                      GLESv2
                      GLESv3)
option(GLADIO_BUILD_TESTS "Build standalone GladioRenderer native tests" OFF)
if(GLADIO_BUILD_TESTS)
    enable_testing()
    add_executable(test_bc_texture_layout tests/test_bc_texture_layout.c)
    target_include_directories(test_bc_texture_layout PRIVATE include)
    add_test(NAME bc_texture_layout COMMAND test_bc_texture_layout)
    add_executable(test_readback_size tests/test_readback_size.c)
    target_include_directories(test_readback_size PRIVATE include)
    add_test(NAME readback_size COMMAND test_readback_size)
    add_executable(test_pixel_readback tests/test_pixel_readback.c)
    target_include_directories(test_pixel_readback PRIVATE include)
    add_test(NAME pixel_readback COMMAND test_pixel_readback)
    add_executable(test_pbo_range tests/test_pbo_range.c)
    target_include_directories(test_pbo_range PRIVATE include)
    add_test(NAME pbo_range COMMAND test_pbo_range)
    add_executable(test_pbo_unpack_layout tests/test_pbo_unpack_layout.c)
    target_include_directories(test_pbo_unpack_layout PRIVATE include)
    add_test(NAME pbo_unpack_layout COMMAND test_pbo_unpack_layout)
    add_executable(test_texture_data_size tests/test_texture_data_size.c)
    target_include_directories(test_texture_data_size PRIVATE include ../winlator/include)
    add_test(NAME texture_data_size COMMAND test_texture_data_size)
    find_package(Threads REQUIRED)
    add_executable(test_ring_buffer_writev
                   tests/test_ring_buffer_writev.c
                   ../winlator/ring_buffer.c)
    target_include_directories(test_ring_buffer_writev PRIVATE include ../winlator/include)
    target_link_libraries(test_ring_buffer_writev PRIVATE Threads::Threads)
    add_test(NAME ring_buffer_writev COMMAND test_ring_buffer_writev)
endif()
