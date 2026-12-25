add_executable(studio_bench EXCLUDE_FROM_ALL main.cpp metrics.hpp editor_bench.cpp runtime_bench.cpp
    ../src/studio/startup.cpp ../src/platform/explorer_menu.cpp ../src/platform/frame_pacer.cpp)
studio_target(studio_bench)
studio_app_resources(studio_bench studio_bench.exe)
target_link_libraries(studio_bench PRIVATE studio_graphics studio_drop comctl32 psapi gdiplus comdlg32
    advapi32 version)
set_property(TARGET studio_bench PROPERTY FOLDER "05 Benchmarks")
target_sources(studio_bench PRIVATE run.ps1 compare-ui.ps1 summarize.ps1 README.md)
source_group("Benchmarks" FILES run.ps1 compare-ui.ps1 summarize.ps1 README.md)
set(measurements results/0.7.0/baseline.csv results/0.7.0/current.csv results/0.7.0/stress.csv
    results/0.7.0/ui-runs.csv results/0.7.0/baseline-idle.json results/0.7.0/current-idle.json)
target_sources(studio_bench PRIVATE ${measurements})
source_group("Benchmarks\\Results" FILES ${measurements})
if(PROJECT_VERSION VERSION_GREATER_EQUAL 0.7.0)
    target_compile_definitions(studio_bench PRIVATE STUDIO_CACHE_STATS)
endif()
