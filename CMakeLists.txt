cmake_minimum_required(VERSION 3.21)
project(aresta LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

# Deixa o compile_commands.json na raiz do build pro clangd achar.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(SDL2 REQUIRED)
find_package(OpenGL REQUIRED)

include(FetchContent)

FetchContent_Declare(imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.92.9b-docking
    GIT_SHALLOW TRUE
)

FetchContent_Declare(stb
    GIT_REPOSITORY https://github.com/nothings/stb.git
    GIT_TAG 2c980bb59875b0d32144a71867fbdebb2f77cd20
)

# Só os cabeçalhos: o SOURCE_SUBDIR que não existe impede o CMake do Eigen de
# entrar no build com os testes dele.
FetchContent_Declare(eigen
    GIT_REPOSITORY https://gitlab.com/libeigen/eigen.git
    GIT_TAG 3.4.0
    GIT_SHALLOW TRUE
    SOURCE_SUBDIR sem-cmake
)

FetchContent_MakeAvailable(imgui stb eigen)

# Nenhum dos dois traz CMakeLists, então os alvos são montados aqui.
add_library(imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl2.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
)
target_include_directories(imgui PUBLIC
    ${imgui_SOURCE_DIR}
    ${imgui_SOURCE_DIR}/backends
)
target_link_libraries(imgui PUBLIC SDL2::SDL2 OpenGL::GL)

add_library(stb INTERFACE)
target_include_directories(stb INTERFACE ${stb_SOURCE_DIR})

add_executable(aresta
    src/main.cpp
    src/app.cpp
    src/bench.cpp
    src/bench_window.cpp
    src/canvas.cpp
    src/chain.cpp
    src/chain_panel.cpp
    src/components_window.cpp
    src/convolve.cpp
    src/curve_window.cpp
    src/descriptors.cpp
    src/dialog.cpp
    src/expr.cpp
    src/export.cpp
    src/export_window.cpp
    src/fft.cpp
    src/geometry.cpp
    src/graph_segment.cpp
    src/histogram.cpp
    src/histogram_window.cpp
    src/ift.cpp
    src/image.cpp
    src/kernel.cpp
    src/kernel_window.cpp
    src/metrics.cpp
    src/cooccurrence.cpp
    src/morphology.cpp
    src/ops.cpp
    src/project.cpp
    src/random_walker.cpp
    src/region_growing.cpp
    src/regions.cpp
    src/restore.cpp
    src/seeds.cpp
    src/seeds_window.cpp
    src/segment.cpp
    src/sheet.cpp
    src/sheet_window.cpp
    src/slic.cpp
    src/smoothing.cpp
    src/spaces.cpp
    src/template_match.cpp
    src/texture.cpp
    src/ui.cpp
    src/value.cpp
    src/wavelet.cpp
)

target_compile_options(aresta PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(aresta PRIVATE imgui stb)
# SYSTEM pra os avisos do Eigen não afogarem os nossos.
target_include_directories(aresta SYSTEM PRIVATE ${eigen_SOURCE_DIR})

include(GNUInstallDirs)
install(TARGETS aresta RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES packaging/aresta.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES packaging/aresta.svg
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
