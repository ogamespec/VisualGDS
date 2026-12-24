cmake_minimum_required(VERSION 3.24)
project(VisualGDS LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(THIRD_PARTY "${CMAKE_CURRENT_SOURCE_DIR}/../third_party")
list(APPEND CMAKE_PREFIX_PATH
  "${THIRD_PARTY}/SDL3/SDL3-3.4.22/cmake"
  "${THIRD_PARTY}/SDL3_image/SDL3_image-3.4.10/cmake"
)
find_package(SDL3 CONFIG REQUIRED)
find_package(SDL3_image CONFIG REQUIRED)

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
  src/polygon_raster.cpp
  src/ui_project.cpp
)
target_include_directories(VisualGDS PRIVATE src)
target_link_libraries(VisualGDS PRIVATE imgui clipper2 SDL3::SDL3 SDL3_image::SDL3_image comdlg32 ws2_32 shell32)
target_compile_definitions(VisualGDS PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
if(MSVC)
  target_compile_options(VisualGDS PRIVATE /utf-8 /MP /W3 /Zi)
  target_link_options(VisualGDS PRIVATE /DEBUG)
endif()

add_custom_command(TARGET VisualGDS POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory
    "${CMAKE_CURRENT_SOURCE_DIR}/../assets/app"
    "$<TARGET_FILE_DIR:VisualGDS>/assets/app"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
    "${THIRD_PARTY}/SDL3/SDL3-3.4.22/lib/x64/SDL3.dll"
    "$<TARGET_FILE_DIR:VisualGDS>/SDL3.dll"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
    "${THIRD_PARTY}/SDL3_image/SDL3_image-3.4.10/lib/x64/SDL3_image.dll"
    "$<TARGET_FILE_DIR:VisualGDS>/SDL3_image.dll"
)

# Small developer test for the headless parts of the engine.
add_executable(VisualGDSCoreTest
  src/test_core.cpp
  src/app.cpp
  src/gds.cpp
  src/gds_keyhole.cpp
  src/gds_reader.cpp
  src/gds_view.cpp
  src/netlist_extract.cpp
  src/netlist_sim.cpp
  src/polygon_raster.cpp
)
target_include_directories(VisualGDSCoreTest PRIVATE src)
target_link_libraries(VisualGDSCoreTest PRIVATE clipper2 SDL3::SDL3 SDL3_image::SDL3_image comdlg32)
target_compile_definitions(VisualGDSCoreTest PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
if(MSVC)
  target_compile_options(VisualGDSCoreTest PRIVATE /utf-8 /MP /W3)
endif()

add_executable(VisualGDSConvert
  src/convert_main.cpp
  src/gds.cpp
  src/gds_keyhole.cpp
)
target_include_directories(VisualGDSConvert PRIVATE src)
target_link_libraries(VisualGDSConvert PRIVATE clipper2 SDL3::SDL3 SDL3_image::SDL3_image comdlg32)
target_compile_definitions(VisualGDSConvert PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
if(MSVC)
  target_compile_options(VisualGDSConvert PRIVATE /utf-8 /MP /W3)
endif()

add_executable(VisualGDSExtract
  src/extract_main.cpp
  src/gds_reader.cpp
  src/netlist_extract.cpp
  src/polygon_raster.cpp
)
target_include_directories(VisualGDSExtract PRIVATE src)
target_link_libraries(VisualGDSExtract PRIVATE clipper2 comdlg32)
target_compile_definitions(VisualGDSExtract PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
if(MSVC)
  target_compile_options(VisualGDSExtract PRIVATE /utf-8 /MP /W3)
endif()
