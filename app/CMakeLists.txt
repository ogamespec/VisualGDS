cmake_minimum_required(VERSION 3.24)
project(VisualGDS LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(THIRD_PARTY "${CMAKE_CURRENT_SOURCE_DIR}/../third_party")

# SDL3 is built from the source copy in third_party and linked statically.
# SDL3 3.4 already provides PNG loading/saving, so no SDL3_image dependency
# is needed.
set(SDL_SHARED OFF CACHE BOOL "Build SDL3 shared library" FORCE)
set(SDL_STATIC ON CACHE BOOL "Build SDL3 static library" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "Build SDL3 test library" FORCE)
set(SDL_TESTS OFF CACHE BOOL "Build SDL3 tests" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "Build SDL3 examples" FORCE)
set(SDL_INSTALL OFF CACHE BOOL "Install SDL3" FORCE)
set(SDL_UNINSTALL OFF CACHE BOOL "Enable SDL3 uninstall target" FORCE)
add_subdirectory(
  "${THIRD_PARTY}/SDL3/SDL3-3.4.22"
  "${CMAKE_BINARY_DIR}/third_party/SDL3"
  EXCLUDE_FROM_ALL
)

set(IMGUI_DIR "${THIRD_PARTY}/imgui")
add_library(imgui STATIC
  "${IMGUI_DIR}/imgui.cpp"
  "${IMGUI_DIR}/imgui_draw.cpp"
  "${IMGUI_DIR}/imgui_tables.cpp"
  "${IMGUI_DIR}/imgui_widgets.cpp"
  "${IMGUI_DIR}/backends/imgui_impl_sdl3.cpp"
  "${IMGUI_DIR}/backends/imgui_impl_sdlrenderer3.cpp"
)
target_include_directories(imgui PUBLIC "${IMGUI_DIR}" "${IMGUI_DIR}/backends")
target_link_libraries(imgui PUBLIC SDL3::SDL3)

set(CLIPPER2_DIR "${THIRD_PARTY}/clipper2")
add_library(clipper2 STATIC
  "${CLIPPER2_DIR}/src/clipper.engine.cpp"
  "${CLIPPER2_DIR}/src/clipper.offset.cpp"
  "${CLIPPER2_DIR}/src/clipper.rectclip.cpp"
)
target_include_directories(clipper2 PUBLIC "${CLIPPER2_DIR}/include")
target_compile_features(clipper2 PUBLIC cxx_std_17)

add_executable(VisualGDS
  src/main.cpp
  src/app.cpp
  src/i18n.cpp
  src/i18n_tables.cpp
  src/i18n_tables_ui1.cpp
  src/i18n_tables_ui2.cpp
  src/i18n_tables_engine.cpp
  src/ui_core.cpp
  src/ui_components.cpp
  src/ui_layouts.cpp
  src/ui_modals.cpp
  src/gds.cpp
  src/gds_keyhole.cpp
  src/gds_reader.cpp
  src/gds_view.cpp
  src/netlist_extract.cpp
  src/netlist_sim.cpp
  src/pixel_raster.cpp
  src/polygon_raster.cpp
  src/spice_netlist.cpp
  src/ui_project.cpp
)
target_include_directories(VisualGDS PRIVATE src)
target_link_libraries(VisualGDS PRIVATE imgui clipper2 SDL3::SDL3 comdlg32 ws2_32 shell32)
target_compile_definitions(VisualGDS PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
if(MSVC)
  target_compile_options(VisualGDS PRIVATE /utf-8 /MP /W3 /Zi)
  target_link_options(VisualGDS PRIVATE /DEBUG)
endif()

add_custom_command(TARGET VisualGDS POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory
    "${CMAKE_CURRENT_SOURCE_DIR}/../assets/app"
    "$<TARGET_FILE_DIR:VisualGDS>/assets/app"
)

# Small developer test for the headless parts of the engine.
add_executable(VisualGDSCoreTest
  src/test_core.cpp
  src/app.cpp
  src/i18n.cpp
  src/i18n_tables.cpp
  src/i18n_tables_ui1.cpp
  src/i18n_tables_ui2.cpp
  src/i18n_tables_engine.cpp
  src/gds.cpp
  src/gds_keyhole.cpp
  src/gds_reader.cpp
  src/gds_view.cpp
  src/netlist_extract.cpp
  src/netlist_sim.cpp
  src/pixel_raster.cpp
  src/polygon_raster.cpp
  src/spice_netlist.cpp
)
target_include_directories(VisualGDSCoreTest PRIVATE src)
target_link_libraries(VisualGDSCoreTest PRIVATE clipper2 SDL3::SDL3 comdlg32)
target_compile_definitions(VisualGDSCoreTest PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
if(MSVC)
  target_compile_options(VisualGDSCoreTest PRIVATE /utf-8 /MP /W3)
endif()

add_executable(VisualGDSConvert
  src/convert_main.cpp
  src/gds.cpp
  src/i18n.cpp
  src/i18n_tables.cpp
  src/i18n_tables_ui1.cpp
  src/i18n_tables_ui2.cpp
  src/i18n_tables_engine.cpp
  src/gds_keyhole.cpp
  src/gds_reader.cpp
  src/pixel_raster.cpp
)
target_include_directories(VisualGDSConvert PRIVATE src)
target_link_libraries(VisualGDSConvert PRIVATE clipper2 SDL3::SDL3 comdlg32)
target_compile_definitions(VisualGDSConvert PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
if(MSVC)
  target_compile_options(VisualGDSConvert PRIVATE /utf-8 /MP /W3)
endif()

add_executable(VisualGDSExtract
  src/extract_main.cpp
  src/gds_reader.cpp
  src/i18n.cpp
  src/i18n_tables.cpp
  src/i18n_tables_ui1.cpp
  src/i18n_tables_ui2.cpp
  src/i18n_tables_engine.cpp
  src/netlist_extract.cpp
  src/polygon_raster.cpp
)
target_include_directories(VisualGDSExtract PRIVATE src)
target_link_libraries(VisualGDSExtract PRIVATE clipper2 comdlg32)
target_compile_definitions(VisualGDSExtract PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
if(MSVC)
  target_compile_options(VisualGDSExtract PRIVATE /utf-8 /MP /W3)
endif()
