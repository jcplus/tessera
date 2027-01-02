cmake_minimum_required(VERSION 3.20)
project(tessera VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

option(TESSERA_GPU "Build the GPU backend where the platform has one" ON)
option(TESSERA_VULKAN "Use an installed Vulkan SDK and glslc instead of the default backend" OFF)
if(EMSCRIPTEN)
  set(TESSERA_GPU OFF)
  add_compile_options(-fwasm-exceptions -msimd128)
endif()
include(cmake/Backends.cmake)

# Every builtin engine: one directory each under engines/.
set(TESSERA_ENGINES world planet terrain weather hydro sand stone flora settlement fire navigation fauna people physics flight grime fittings effects sound render)

# Kernel: protocol, JSON, host, C ABI, file formats, device layer, bodies.
file(GLOB KERNEL_SOURCES CONFIGURE_DEPENDS src/kernel/*.cpp src/kernel/io/*.cpp src/body/*.cpp src/body/motion/*.cpp src/plant/*.cpp src/rock/*.cpp src/craft/*.cpp)
list(FILTER KERNEL_SOURCES EXCLUDE REGEX "gpu_none\\.cpp$")
if(TESSERA_VULKAN)
  if(NOT TESSERA_GPU)
    message(FATAL_ERROR "TESSERA_VULKAN requires TESSERA_GPU")
  endif()
  find_package(Vulkan REQUIRED)
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  find_program(TESSERA_GLSLC glslc HINTS "$ENV{VULKAN_SDK}/bin" REQUIRED)
  set(spirv "${CMAKE_CURRENT_BINARY_DIR}/pipelines.inc")
  add_custom_command(OUTPUT "${spirv}"
    COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/embed_spirv.py" "${TESSERA_GLSLC}" "${spirv}"
    DEPENDS tools/embed_spirv.py src/kernel/vulkan/probe.comp engines/hydro/transport.comp engines/hydro/coastal.comp engines/hydro/coastal_compute.inl engines/render/raster.comp engines/render/coastal_appearance.inl engines/render/coastal_caustics.comp engines/render/coastal_caustics.inl engines/render/interior.inl engines/render/clouds.comp engines/fire/flow.comp engines/render/smoke.comp engines/hydro/spray.comp engines/hydro/deep.comp engines/sand/sand.comp
    VERBATIM)
  list(APPEND KERNEL_SOURCES src/kernel/vulkan/backend.cpp "${spirv}")
elseif(APPLE AND TESSERA_GPU)
  enable_language(OBJCXX)
  list(APPEND KERNEL_SOURCES src/kernel/gpu_metal.mm)
  set_source_files_properties(src/kernel/gpu_metal.mm PROPERTIES COMPILE_FLAGS "-fobjc-arc")
else()
  list(APPEND KERNEL_SOURCES src/kernel/gpu_none.cpp)
endif()

add_library(tessera_kernel OBJECT ${KERNEL_SOURCES})
target_include_directories(tessera_kernel PUBLIC include PRIVATE src/kernel)

# Joint tables: data files compiled in as byte arrays, rewritten only when they change.
set(joint_tables "${CMAKE_CURRENT_BINARY_DIR}/joint_tables.inc")
set(joint_text "")
foreach(table biped quadruped winged finned)
  set(table_file "${CMAKE_CURRENT_SOURCE_DIR}/src/body/joints/${table}.json")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${table_file}")
  file(READ "${table_file}" table_hex HEX)
  string(REGEX REPLACE "(..)" "0x\\1," table_bytes "${table_hex}")
  string(APPEND joint_text "static constexpr unsigned char ${table}_joints[] = {${table_bytes}0};\n")
endforeach()
file(WRITE "${joint_tables}.new" "${joint_text}")
configure_file("${joint_tables}.new" "${joint_tables}" COPYONLY)
target_include_directories(tessera_kernel PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")

# The standard human, how its face moves, and the standard horse: compiled in as byte arrays.
foreach(who human face horse female)
  set(base_out "${CMAKE_CURRENT_BINARY_DIR}/${who}_base.inc")
  set(base_file "${CMAKE_CURRENT_SOURCE_DIR}/src/body/${who}.bin")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${base_file}")
  file(READ "${base_file}" base_hex HEX)
  string(REGEX REPLACE "(..)" "0x\\1," base_bytes "${base_hex}")
  file(WRITE "${base_out}.new" "static constexpr unsigned char k_${who}_base[] = {${base_bytes}0};\n")
  configure_file("${base_out}.new" "${base_out}" COPYONLY)
endforeach()

# Fauna species table: data file compiled in as a byte array.
set(species_table "${CMAKE_CURRENT_BINARY_DIR}/species_table.inc")
set(species_file "${CMAKE_CURRENT_SOURCE_DIR}/engines/fauna/species.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${species_file}")
file(READ "${species_file}" species_hex HEX)
string(REGEX REPLACE "(..)" "0x\\1," species_bytes "${species_hex}")
file(WRITE "${species_table}.new" "static constexpr unsigned char kSpeciesJson[] = {${species_bytes}0};\n")
configure_file("${species_table}.new" "${species_table}" COPYONLY)

# People schedule table: data file compiled in as a byte array.
set(people_table "${CMAKE_CURRENT_BINARY_DIR}/people_schedules.inc")
set(people_file "${CMAKE_CURRENT_SOURCE_DIR}/engines/people/schedules.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${people_file}")
file(READ "${people_file}" people_hex HEX)
string(REGEX REPLACE "(..)" "0x\\1," people_bytes "${people_hex}")
file(WRITE "${people_table}.new" "static constexpr unsigned char kPeopleSchedulesJson[] = {${people_bytes}0};\n")
configure_file("${people_table}.new" "${people_table}" COPYONLY)

if(TESSERA_VULKAN)
  target_link_libraries(tessera_kernel PRIVATE Vulkan::Vulkan)
endif()

if(NOT EMSCRIPTEN)
  find_package(Threads REQUIRED)
  set(TESSERA_THREADS Threads::Threads)
endif()
function(tessera_link target)
  target_include_directories(${target} PUBLIC include)
  if(TESSERA_VULKAN)
    target_link_libraries(${target} PRIVATE Vulkan::Vulkan)
  elseif(APPLE AND TESSERA_GPU)
    target_link_libraries(${target} PRIVATE "-framework Metal" "-framework Foundation")
  endif()
  target_link_libraries(${target} PRIVATE ${CMAKE_DL_LIBS} ${TESSERA_THREADS})
  # Object libraries are linked directly, so forward the matching static dependencies.
  if(TESSERA_WITH_JOLT AND target MATCHES "^tessera(_physics|_cli|_web|_godot|_query_test)?$")
    target_link_libraries(${target} PRIVATE Jolt)
  endif()
  if(TESSERA_WITH_MANIFOLD AND target MATCHES "^tessera(_settlement|_cli|_web|_godot|_query_test)?$")
    target_link_libraries(${target} PRIVATE manifold)
  endif()
endfunction()

# One coastal stencil is shared by the Metal and SPIR-V front ends.
set(coastal_stencil "${CMAKE_CURRENT_SOURCE_DIR}/engines/hydro/coastal_compute.inl")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${coastal_stencil}")
file(READ "${coastal_stencil}" coastal_shader)
configure_file(engines/hydro/coastal_shader.inc.in "${CMAKE_CURRENT_BINARY_DIR}/coastal_shader.inc" @ONLY)

# A local build packages the water model found here; without one the feature stays off.
set(water_model "${CMAKE_CURRENT_SOURCE_DIR}/build/water-model.json")
if(EMSCRIPTEN)
  # Browser builds never contain local model data.
  set(water_model "${CMAKE_CURRENT_BINARY_DIR}/no-local-water-model.json")
else()
  file(GLOB water_model_input CONFIGURE_DEPENDS "${water_model}")
endif()
set(water_model_deps "${CMAKE_CURRENT_SOURCE_DIR}/tools/embed_water_model.py")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${water_model_input} "${water_model_deps}")
find_package(Python3 REQUIRED COMPONENTS Interpreter)
execute_process(
  COMMAND "${Python3_EXECUTABLE}" "${water_model_deps}" "${water_model}" "${CMAKE_CURRENT_BINARY_DIR}/water_model.inc"
  RESULT_VARIABLE water_model_result)
if(NOT water_model_result EQUAL 0)
  message(FATAL_ERROR "Could not package the local water model")
endif()

foreach(part caustics appearance)
  set(part_file "${CMAKE_CURRENT_SOURCE_DIR}/engines/render/coastal_${part}.inl")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${part_file}")
  file(READ "${part_file}" ${part}_source)
endforeach()
set(caustic_source "${caustics_source}")
set(interior_file "${CMAKE_CURRENT_SOURCE_DIR}/engines/render/interior.inl")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${interior_file}")
file(READ "${interior_file}" interior_source)
configure_file(engines/render/coastal_sources.inc.in "${CMAKE_CURRENT_BINARY_DIR}/coastal_sources.inc" @ONLY)

foreach(engine ${TESSERA_ENGINES})
  file(GLOB engine_sources CONFIGURE_DEPENDS engines/${engine}/*.cpp)
  add_library(tessera_engine_${engine} OBJECT ${engine_sources})
  target_include_directories(tessera_engine_${engine} PUBLIC include PRIVATE engines/${engine} "${CMAKE_CURRENT_BINARY_DIR}")
  list(APPEND ENGINE_OBJECTS $<TARGET_OBJECTS:tessera_engine_${engine}>)
endforeach()

if(TESSERA_WITH_JOLT)
  target_link_libraries(tessera_engine_physics PRIVATE Jolt)
  target_compile_definitions(tessera_engine_physics PRIVATE TESSERA_WITH_JOLT)
endif()
if(TESSERA_WITH_MANIFOLD)
  target_link_libraries(tessera_engine_settlement PRIVATE manifold)
  target_compile_definitions(tessera_engine_settlement PRIVATE TESSERA_WITH_MANIFOLD)
endif()

if(TESSERA_WITH_JOLT AND TESSERA_WITH_MANIFOLD)
  target_compile_definitions(tessera_engine_physics PRIVATE TESSERA_MESH_COLLISION)
  target_compile_definitions(tessera_engine_settlement PRIVATE TESSERA_MESH_COLLISION)
endif()

if(EMSCRIPTEN)
  add_executable(tessera_web $<TARGET_OBJECTS:tessera_kernel> ${ENGINE_OBJECTS})
  tessera_link(tessera_web)
  set_target_properties(tessera_web PROPERTIES OUTPUT_NAME tessera SUFFIX ".mjs")
  target_link_options(tessera_web PRIVATE --no-entry -fwasm-exceptions
    -sMODULARIZE=1 -sEXPORT_ES6=1 -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=2097152
    -sEXPORTED_FUNCTIONS=_ts_open,_ts_call,_ts_free,_ts_close,_ts_tick,_ts_version,_ts_channel,_ts_view,_malloc,_free
    -sEXPORTED_RUNTIME_METHODS=ccall,UTF8ToString,getValue,setValue,stringToNewUTF8,HEAPF32,HEAPU32)
  configure_file(bindings/wasm/host.mjs host.mjs COPYONLY)
  configure_file(bindings/wasm/three.mjs three.mjs COPYONLY)
  foreach(part live laws styles snow draw post math sheets pace grime water-model coastal-gpu coastal-fields coastal-optics coastal-world)
    configure_file(engines/render/live/${part}.mjs live/${part}.mjs COPYONLY)
  endforeach()
  # Keep both browser water modules in the flat live package.
  foreach(module engines/hydro/live/coastal-transport engines/render/live/default-water)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${module}.mjs")
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/${module}.mjs" water_js)
    string(REPLACE "../../hydro/live/" "./" water_js "${water_js}")
    string(REPLACE "../../render/live/" "./" water_js "${water_js}")
    get_filename_component(water_name "${module}" NAME)
    file(CONFIGURE OUTPUT "live/${water_name}.mjs" CONTENT "${water_js}" @ONLY)
  endforeach()
  find_program(TESSERA_NODE node NO_CMAKE_FIND_ROOT_PATH)
  if(TESSERA_NODE)
    enable_testing()
    add_test(NAME wasm_session COMMAND "${TESSERA_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/wasm.mjs" "${CMAKE_CURRENT_BINARY_DIR}/host.mjs")
  endif()
  return()
endif()

# Full middleware: world + every builtin branch.
add_library(tessera SHARED $<TARGET_OBJECTS:tessera_kernel> ${ENGINE_OBJECTS})
tessera_link(tessera)

# Each branch engine alone is a complete middleware library as well. The
# render engine is linked in so exports can include previews.
foreach(engine ${TESSERA_ENGINES})
  if(NOT engine STREQUAL "world" AND NOT engine STREQUAL "render")
    add_library(tessera_${engine} SHARED $<TARGET_OBJECTS:tessera_kernel>
                $<TARGET_OBJECTS:tessera_engine_${engine}> $<TARGET_OBJECTS:tessera_engine_render>)
    tessera_link(tessera_${engine})
  endif()
endforeach()
add_library(tessera_render SHARED $<TARGET_OBJECTS:tessera_kernel> $<TARGET_OBJECTS:tessera_engine_render>)
tessera_link(tessera_render)

# The CLI links the objects directly: it uses the C++ kernel API as well.
add_executable(tessera_cli tools/tessera.cpp $<TARGET_OBJECTS:tessera_kernel> ${ENGINE_OBJECTS})
set_target_properties(tessera_cli PROPERTIES OUTPUT_NAME tessera)
tessera_link(tessera_cli)

# Example external engine (plain C).
add_library(tessera_example_external SHARED examples/external/stones.c)
target_include_directories(tessera_example_external PRIVATE include)

enable_testing()
add_test(NAME suite COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/tests/run.py --bin $<TARGET_FILE_DIR:tessera_cli>)

install(TARGETS tessera tessera_cli LIBRARY DESTINATION lib RUNTIME DESTINATION bin)
install(FILES include/tessera/tessera.h include/tessera/kernel.hpp DESTINATION include/tessera)
install(DIRECTORY include/tessera/kernel include/tessera/body include/tessera/plant DESTINATION include/tessera)

# Editor adapters use the same session and C ABI as the native smoke test.
add_executable(tessera_session_test tests/session.cpp)
target_include_directories(tessera_session_test PRIVATE bindings)
target_link_libraries(tessera_session_test PRIVATE tessera)
add_test(NAME session COMMAND tessera_session_test)

# Rays of world.raycast against trying every triangle and shape.
add_executable(tessera_query_test tests/query.cpp $<TARGET_OBJECTS:tessera_kernel> ${ENGINE_OBJECTS})
target_include_directories(tessera_query_test PRIVATE engines/world)
tessera_link(tessera_query_test)
add_test(NAME query COMMAND tessera_query_test)

# Locks of drawn hair by themselves.
add_executable(tessera_locks_test tests/locks.cpp src/body/locks.cpp)
target_include_directories(tessera_locks_test PRIVATE include)
target_compile_features(tessera_locks_test PRIVATE cxx_std_20)
add_test(NAME locks COMMAND tessera_locks_test)

if(APPLE OR CMAKE_SYSTEM_NAME STREQUAL "Linux")
  if(APPLE)
    set(ue_platform Mac)
  else()
    set(ue_platform Linux)
  endif()
  set(ue_plugin "${CMAKE_CURRENT_BINARY_DIR}/unreal/Tessera")
  set(ue_module "${ue_plugin}/Source/TesseraRuntime")
  add_custom_target(tessera_unreal
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/bindings/unreal/Tessera" "${ue_plugin}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${ue_module}/tessera" "${ue_plugin}/Binaries/${ue_platform}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/bindings/session.hpp" "${ue_module}/"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/include/tessera/tessera.h" "${ue_module}/tessera/"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:tessera>" "${ue_plugin}/Binaries/${ue_platform}/"
    DEPENDS tessera VERBATIM)

  # The embedding project may supply its own godot-cpp target.
  if(TARGET godot-cpp)
    add_library(tessera_godot SHARED bindings/godot/extension.cpp $<TARGET_OBJECTS:tessera_kernel> ${ENGINE_OBJECTS})
    tessera_link(tessera_godot)
    target_include_directories(tessera_godot PRIVATE bindings)
    target_link_libraries(tessera_godot PRIVATE godot-cpp)
    set_target_properties(tessera_godot PROPERTIES LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/godot/addons/tessera")
    configure_file(bindings/godot/tessera.gdextension godot/addons/tessera/tessera.gdextension COPYONLY)
  endif()
endif()

if(APPLE OR CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(unity_package "${CMAKE_CURRENT_BINARY_DIR}/unity/com.tessera.world")
  if(APPLE)
    set(unity_platform macOS)
  else()
    set(unity_platform Linux)
  endif()
  set(unity_native "${unity_package}/Runtime/Plugins/${unity_platform}")
  add_custom_target(tessera_unity
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/bindings/unity" "${unity_package}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/bindings/csharp/Tessera.cs" "${unity_package}/Runtime/"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${unity_native}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:tessera>" "${unity_native}/"
    DEPENDS tessera VERBATIM)
endif()
