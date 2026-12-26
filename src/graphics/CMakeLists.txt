cmake_host_system_information(RESULT kits_root QUERY WINDOWS_REGISTRY
    "HKLM/SOFTWARE/Microsoft/Windows Kits/Installed Roots" VALUE "KitsRoot10")
find_program(FXC_EXECUTABLE NAMES fxc.exe
    HINTS "${kits_root}/bin/${CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION}/x64"
          "$ENV{WindowsSdkVerBinPath}/x64" REQUIRED)
foreach(stage vs ps nebula solar solarBake)
    set(profile ps_5_0)
    if(stage STREQUAL "vs")
        set(profile vs_5_0)
    endif()
    set(output "${CMAKE_CURRENT_BINARY_DIR}/drop_${stage}.h")
    add_custom_command(OUTPUT "${output}"
        COMMAND "${FXC_EXECUTABLE}" /nologo /WX /O3 /T "${profile}" /E "${stage}Main"
        /Fh "${output}" /Vn "drop_${stage}" "${PROJECT_SOURCE_DIR}/shaders/drop.hlsl"
        DEPENDS "${PROJECT_SOURCE_DIR}/shaders/drop.hlsl" "${PROJECT_SOURCE_DIR}/shaders/nebula.hlsli"
                "${PROJECT_SOURCE_DIR}/shaders/solar.hlsli" VERBATIM)
    list(APPEND stages "${output}")
endforeach()
add_library(studio_graphics STATIC layout.cpp layout.hpp icon_plan.cpp icon_plan.hpp drop_renderer.cpp drop_renderer.hpp lru_cache.hpp item_flags.hpp
    contour.hpp lights.hpp nebula_field.hpp nebula_contour.hpp solar_contour.hpp ${stages})
target_include_directories(studio_graphics PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(studio_graphics PUBLIC studio_core d3d11 dxgi d2d1 dwrite dcomp windowscodecs gdi32)
add_custom_target(studio_assets ALL
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${PROJECT_SOURCE_DIR}/assets"
            "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/$<CONFIG>/assets" VERBATIM)
add_dependencies(studio_graphics studio_assets)
if(CMAKE_GENERATOR MATCHES "Visual Studio")
    set(shader_source "${PROJECT_SOURCE_DIR}/shaders/drop.hlsl" "${PROJECT_SOURCE_DIR}/shaders/nebula.hlsli"
                      "${PROJECT_SOURCE_DIR}/shaders/solar.hlsli")
    # FXC is invoked by the custom commands above, never by the VS HLSL task.
    set_source_files_properties(${shader_source} PROPERTIES HEADER_FILE_ONLY TRUE)
    target_sources(studio_graphics PRIVATE ${shader_source})
    source_group("Renderer" FILES drop_renderer.cpp drop_renderer.hpp lru_cache.hpp)
    source_group("Geometry" FILES layout.cpp layout.hpp icon_plan.cpp icon_plan.hpp contour.hpp item_flags.hpp)
    source_group("Lighting" FILES lights.hpp)
    source_group("Shaders" FILES ${shader_source})
    source_group("Shaders\\Generated" FILES ${stages})
    set(images ../../assets/lake.png ../../assets/samples.png ../../assets/nebula.png ../../assets/nebula-rest.png
               ../../assets/nebula-sky.png ../../assets/nebula-emission.png ../../assets/nova.png ../../assets/eclipse.png
               ../../assets/nebula-butterfly.png ../../assets/nebula-helix.png ../../assets/nebula-catseye.png
               ../../assets/nebula-hourglass.png ../../assets/nebula-crab.png)
    target_sources(studio_assets PRIVATE ${images} ../../assets/water.lut)
    source_group("Images" FILES ${images})
    source_group("Materials" FILES ../../assets/water.lut)
endif()
target_include_directories(studio_graphics PUBLIC ..)
target_compile_definitions(studio_graphics PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
studio_target(studio_graphics)
if(BUILD_TESTING)
    add_executable(drop_layout_tests ../../tests/drop_layout_tests.cpp)
    target_link_libraries(drop_layout_tests PRIVATE studio_graphics)
    studio_target(drop_layout_tests)
    add_test(NAME drop.layout COMMAND drop_layout_tests)
    add_executable(drop_render_tests ../../tests/drop_render_tests.cpp)
    if(CMAKE_GENERATOR MATCHES "Visual Studio")
        target_sources(drop_render_tests PRIVATE ../../tests/drop-contours.json ../../tools/compare-drop.cjs)
        source_group("Visual Regression" FILES ../../tests/drop-contours.json ../../tools/compare-drop.cjs)
    endif()
    target_link_libraries(drop_render_tests PRIVATE studio_graphics)
    studio_target(drop_render_tests)
    add_test(NAME drop.render COMMAND drop_render_tests)
endif()
