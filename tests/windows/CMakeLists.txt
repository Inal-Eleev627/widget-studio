cmake_host_system_information(RESULT kits_root QUERY WINDOWS_REGISTRY
    "HKLM/SOFTWARE/Microsoft/Windows Kits/Installed Roots" VALUE "KitsRoot10")
find_program(FXC_EXECUTABLE NAMES fxc.exe
    HINTS "${kits_root}/bin/${CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION}/x64"
          "$ENV{WindowsSdkVerBinPath}/x64"
    REQUIRED)

set(shader "${CMAKE_CURRENT_BINARY_DIR}/coverage_ps.h")
add_custom_command(
    OUTPUT "${shader}"
    COMMAND "${FXC_EXECUTABLE}" /nologo /WX /O3 /T ps_5_0 /E main
            /Fh "${shader}" /Vn kCoveragePS "${CMAKE_CURRENT_SOURCE_DIR}/coverage.hlsl"
    DEPENDS coverage.hlsl
    VERBATIM
)

add_executable(windows_graphics_smoke graphics_smoke.cpp "${shader}")
if(CMAKE_GENERATOR MATCHES "Visual Studio")
    set_source_files_properties(coverage.hlsl PROPERTIES HEADER_FILE_ONLY TRUE)
    target_sources(windows_graphics_smoke PRIVATE coverage.hlsl)
    source_group("Shaders" FILES coverage.hlsl)
    source_group("Shaders\\Generated" FILES "${shader}")
endif()
studio_target(windows_graphics_smoke)
target_compile_definitions(windows_graphics_smoke PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_include_directories(windows_graphics_smoke PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(windows_graphics_smoke PRIVATE d3d11 dxgi d2d1 dwrite dcomp)
add_test(NAME windows.graphics COMMAND windows_graphics_smoke)
set_tests_properties(windows.graphics PROPERTIES TIMEOUT 20)

add_executable(app_icon_tests app_icon_tests.cpp)
studio_target(app_icon_tests)
target_compile_definitions(app_icon_tests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(app_icon_tests PRIVATE user32 gdi32)
add_test(NAME windows.app_icon COMMAND app_icon_tests $<TARGET_FILE:WidgetStudio> $<TARGET_FILE:WidgetRuntime>)

add_executable(startup_runtime WIN32 startup_runtime.cpp)
studio_target(startup_runtime)
studio_app_resources(startup_runtime WidgetRuntime.exe)
target_link_libraries(startup_runtime PRIVATE studio_core)
# The last Drop-only release must be replaced even when its runtime is already active.
add_executable(startup_runtime_073 WIN32 startup_runtime.cpp "${PROJECT_SOURCE_DIR}/resources/app.rc")
studio_target(startup_runtime_073)
target_include_directories(startup_runtime_073 PRIVATE "${PROJECT_SOURCE_DIR}/resources")
target_compile_definitions(startup_runtime_073 PRIVATE STUDIO_MAJOR=0 STUDIO_MINOR=7 STUDIO_PATCH=3
    STUDIO_VERSION="0.7.3" STUDIO_FILENAME="WidgetRuntime.exe")
target_link_libraries(startup_runtime_073 PRIVATE studio_core)
add_executable(startup_tests startup_tests.cpp)
studio_target(startup_tests)
target_link_libraries(startup_tests PRIVATE studio_core)
add_dependencies(startup_tests WidgetStudio startup_runtime startup_runtime_073)
add_test(NAME windows.startup COMMAND startup_tests $<TARGET_FILE:WidgetStudio> $<TARGET_FILE:startup_runtime>)
add_test(NAME windows.nebula_upgrade COMMAND startup_tests $<TARGET_FILE:WidgetStudio>
    $<TARGET_FILE:startup_runtime> --upgrade-runtime $<TARGET_FILE:startup_runtime_073>)
set_tests_properties(windows.nebula_upgrade PROPERTIES TIMEOUT 20)
set_tests_properties(windows.startup PROPERTIES TIMEOUT 35)
add_executable(conversion_tests conversion_tests.cpp)
studio_target(conversion_tests)
target_link_libraries(conversion_tests PRIVATE studio_core)
add_test(NAME windows.convert_folder COMMAND conversion_tests)
add_executable(autostart_tests autostart_tests.cpp)
studio_target(autostart_tests)
target_include_directories(autostart_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(autostart_tests PRIVATE advapi32)
add_test(NAME windows.autostart COMMAND autostart_tests)
add_executable(explorer_menu_tests explorer_menu_tests.cpp)
studio_target(explorer_menu_tests)
target_link_libraries(explorer_menu_tests PRIVATE studio_core advapi32)
add_test(NAME windows.explorer_menu COMMAND explorer_menu_tests)
add_executable(file_tooltip_tests file_tooltip_tests.cpp ../../src/runtime/file_tooltip.cpp
               ../../src/runtime/runtime.manifest)
studio_target(file_tooltip_tests)
add_dependencies(file_tooltip_tests WidgetRuntime)
target_link_libraries(file_tooltip_tests PRIVATE studio_core comctl32)
add_test(NAME windows.file_tooltip COMMAND file_tooltip_tests $<TARGET_FILE:WidgetRuntime>)
set_tests_properties(windows.file_tooltip PROPERTIES TIMEOUT 15)
