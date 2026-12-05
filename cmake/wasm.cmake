################################
# WASM
################################

option(BUILD_WITH_WASM "Wasm Enabled" ${BUILD_WITH_ALL})
message("BUILD_WITH_WASM: ${BUILD_WITH_WASM}")

# In the browser the cart does not have to run inside an interpreter that is
# itself compiled to wasm: it can be a second WebAssembly instance running on
# the engine of the browser, over the same linear memory as the player. See
# src/api/wasm_shared.c. That is a second web build, not a second runtime in
# the same one: the default web build keeps wasm3, `export html <file>
# wasmshared=1` picks the other player. Native builds always keep wasm3.
if(EMSCRIPTEN)
    option(BUILD_WASM_SHARED_MEMORY "Web: run wasm carts as a second module sharing the player's memory, not in wasm3" OFF)
else()
    set(BUILD_WASM_SHARED_MEMORY OFF)
endif()

if(BUILD_WITH_WASM AND PREFER_SYSTEM_LIBRARIES)
    find_path(wasm_INCLUDE_DIR NAMES wasm3.h)
    find_library(wasm_LIBRARY NAMES m3)
    if(wasm_INCLUDE_DIR AND wasm_LIBRARY)
        add_library(wasm STATIC
            ${CMAKE_SOURCE_DIR}/src/api/wasm.c
        )
        target_compile_definitions(wasm INTERFACE TIC_BUILD_WITH_WASM)
        target_link_libraries(wasm PRIVATE runtime ${wasm_LIBRARY})
        target_include_directories(wasm
            PUBLIC ${wasm_INCLUDE_DIR}
            PRIVATE
                ${CMAKE_SOURCE_DIR}/include
                ${CMAKE_SOURCE_DIR}/src
        )
        message(STATUS "Use system library: wasm")
        return()
    else()
        message(WARNING "System library wasm not found")
    endif()
endif()

if(BUILD_WITH_WASM AND BUILD_WASM_SHARED_MEMORY)

    # The cart owns the bottom of the memory, the player starts above it:
    # keep WASM_SHARED_REGION in wasm_shared.c in step with this address.
    set(TIC_WASM_SHARED_LINK_FLAGS "-s GLOBAL_BASE=262144")

    # The console RAM is at address 0 there.
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -fno-delete-null-pointer-checks")

    add_library(wasm ${TIC_RUNTIME} ${CMAKE_SOURCE_DIR}/src/api/wasm_shared.c)

    if(NOT BUILD_STATIC)
        set_target_properties(wasm PROPERTIES PREFIX "")
    else()
        target_compile_definitions(wasm INTERFACE TIC_BUILD_WITH_WASM=1)
    endif()

    target_link_libraries(wasm PRIVATE runtime)

    target_include_directories(wasm
        PRIVATE
            ${CMAKE_SOURCE_DIR}/include
            ${CMAKE_SOURCE_DIR}/src
    )

elseif(BUILD_WITH_WASM)

    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Dd_m3LogOutput=0")
    set(WASM_DIR ${THIRDPARTY_DIR}/wasm3/source)
    set(WASM_SRC
        ${WASM_DIR}/m3_bind.c
        ${WASM_DIR}/m3_code.c
        ${WASM_DIR}/m3_compile.c
        ${WASM_DIR}/m3_core.c
        ${WASM_DIR}/m3_parse.c
        ${WASM_DIR}/m3_env.c
        ${WASM_DIR}/m3_exec.c
        ${WASM_DIR}/m3_function.c
        ${WASM_DIR}/m3_info.c
        ${WASM_DIR}/m3_module.c
    )

    list(APPEND WASM_SRC ${CMAKE_SOURCE_DIR}/src/api/wasm.c)

    add_library(wasm ${TIC_RUNTIME} ${WASM_SRC})

    if(NINTENDO_3DS)
        # TODO: seems to be broken with gcc 15.1
        set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -DM3_HAS_TAIL_CALL=0")
    endif()

    if(NOT BUILD_STATIC)
        set_target_properties(wasm PROPERTIES PREFIX "")
    else()
        target_compile_definitions(wasm INTERFACE TIC_BUILD_WITH_WASM=1)
    endif()

    target_link_libraries(wasm PRIVATE runtime)

    # wasm3's header carries its own warnings; as a system directory it stays
    # out of ours, and only our sources are compiled in this target anyway.
    target_include_directories(wasm SYSTEM PUBLIC ${WASM_DIR})

    target_include_directories(wasm
        PRIVATE
            ${CMAKE_SOURCE_DIR}/include
            ${CMAKE_SOURCE_DIR}/src
    )


endif()