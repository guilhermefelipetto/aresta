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
    src/graph.cpp
    src/graph_algorithms.cpp
    src/graph_window.cpp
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

# A glip é a biblioteca do grupo de pesquisa. Não é pública, então não vem no
# repositório: cada máquina aponta para o tar.gz ou para a pasta dela, e sem
# isso o aresta usa a implementação própria. O tar.gz é extraído dentro do
# build e só de novo quando o arquivo muda, senão todo configure recompilaria
# a biblioteca inteira.
set(ARESTA_GLIP "" CACHE FILEPATH "glip.tar.gz ou pasta da glip")
if(NOT ARESTA_GLIP AND DEFINED ENV{GLIP_DIR})
    set(ARESTA_GLIP "$ENV{GLIP_DIR}")
endif()
if(ARESTA_GLIP)
    if(IS_DIRECTORY "${ARESTA_GLIP}")
        set(glip_raiz "${ARESTA_GLIP}")
    elseif(EXISTS "${ARESTA_GLIP}")
        set(glip_destino "${CMAKE_BINARY_DIR}/glip")
        file(SHA256 "${ARESTA_GLIP}" glip_hash)
        set(glip_hash_antigo "")
        if(EXISTS "${glip_destino}/.hash")
            file(READ "${glip_destino}/.hash" glip_hash_antigo)
        endif()
        if(NOT glip_hash STREQUAL glip_hash_antigo)
            file(REMOVE_RECURSE "${glip_destino}")
            file(ARCHIVE_EXTRACT INPUT "${ARESTA_GLIP}" DESTINATION "${glip_destino}")
            file(WRITE "${glip_destino}/.hash" "${glip_hash}")
        endif()
        file(GLOB_RECURSE glip_makefile "${glip_destino}/Makefile")
        list(GET glip_makefile 0 glip_makefile)
        get_filename_component(glip_raiz "${glip_makefile}" DIRECTORY)
    else()
        message(FATAL_ERROR "ARESTA_GLIP não existe: ${ARESTA_GLIP}")
    endif()

    # A lista de fontes é a do Makefile dela: a pasta src tem arquivo que não
    # compila e que o Makefile deixa de fora.
    file(STRINGS "${glip_raiz}/Makefile" glip_linhas REGEX "\\(OBJ\\)/[A-Za-z0-9_]+\\.o")
    set(glip_fontes "")
    foreach(linha ${glip_linhas})
        string(REGEX REPLACE ".*\\(OBJ\\)/([A-Za-z0-9_]+)\\.o.*" "\\1" nome "${linha}")
        foreach(ext cpp c)
            if(EXISTS "${glip_raiz}/src/${nome}.${ext}")
                list(APPEND glip_fontes "${glip_raiz}/src/${nome}.${ext}")
            endif()
        endforeach()
    endforeach()
    list(REMOVE_DUPLICATES glip_fontes)

    find_package(ZLIB REQUIRED)
    find_package(Threads REQUIRED)
    enable_language(C)
    add_library(glip STATIC ${glip_fontes})
    target_include_directories(glip SYSTEM PUBLIC "${glip_raiz}/include")
    target_compile_options(glip PRIVATE -w -O3)
    target_link_libraries(glip PUBLIC ZLIB::ZLIB Threads::Threads m)

    target_sources(aresta PRIVATE src/glip_bridge.cpp)
    target_compile_definitions(aresta PRIVATE ARESTA_WITH_GLIP
                               GLIP_DATA_DIR="${glip_raiz}/dat")
    target_link_libraries(aresta PRIVATE glip)
    message(STATUS "glip: ${glip_raiz}")
endif()

target_compile_options(aresta PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(aresta PRIVATE imgui stb)
# SYSTEM pra os avisos do Eigen não afogarem os nossos.
target_include_directories(aresta SYSTEM PRIVATE ${eigen_SOURCE_DIR})

include(GNUInstallDirs)
install(TARGETS aresta RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES packaging/aresta.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES packaging/aresta.svg
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
