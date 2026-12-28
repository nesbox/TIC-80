################################
# Tests
################################

# Off by default: meant for a build directory of its own, configured with
# -DBUILD_TESTS=ON and run with ctest.
option(BUILD_TESTS "Build the tests" OFF)

if(BUILD_TESTS)

    enable_testing()

    # Every test here is assert-driven, and a Release configure defines NDEBUG,
    # which turns assert into a no-op: the test would pass without running at
    # all, whatever it says. NDEBUG comes off for the whole target, so a test
    # registered through this also gets its sources compiled with it off.
    function(tic80_add_test target)
        if(MSVC)
            target_compile_options(${target} PRIVATE /UNDEBUG)
        else()
            target_compile_options(${target} PRIVATE -UNDEBUG)
        endif()

        target_include_directories(${target} PRIVATE ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/include)

        # Every registration, so one target can build them all below.
        set_property(GLOBAL APPEND PROPERTY TIC80_TESTS ${target})
        add_test(NAME ${target} COMMAND ${target} ${ARGN})
    endfunction()

    if(BUILD_WITH_JS)
        add_executable(js-test ${CMAKE_SOURCE_DIR}/tests/js.c)
        target_link_libraries(js-test PRIVATE js tic80core)
        tic80_add_test(js-test)
    endif()

    if(BUILD_WITH_LUA)
        add_executable(lua-test ${CMAKE_SOURCE_DIR}/tests/lua.c)
        target_link_libraries(lua-test PRIVATE lua tic80core)
        tic80_add_test(lua-test)

        # The Lua binding's outline: the parser alone, no runtime.
        add_executable(lua-outline-test
            ${CMAKE_SOURCE_DIR}/tests/luaoutline.c
            ${CMAKE_SOURCE_DIR}/src/api/luaoutline.c
        )
        tic80_add_test(lua-outline-test)
    endif()

    if(BUILD_WITH_MOON)
        # The MoonScript binding's outline: the parser alone, no runtime.
        add_executable(moon-outline-test
            ${CMAKE_SOURCE_DIR}/tests/moonoutline.c
            ${CMAKE_SOURCE_DIR}/src/api/moonoutline.c
        )
        tic80_add_test(moon-outline-test)
    endif()

    if(BUILD_WITH_FORTH)
        add_executable(forth-test ${CMAKE_SOURCE_DIR}/tests/forth.c)
        target_link_libraries(forth-test PRIVATE forth tic80core)
        tic80_add_test(forth-test)
    endif()

    # The menu bar is tested against the core alone: linking tic80studio instead
    # would hide a call into studio.c, which is the one thing this test is for.
    # The bar draws its icons and cursor through the ui module, so that builds
    # here too.
    add_executable(menubar-test
        ${CMAKE_SOURCE_DIR}/tests/menubar.c
        ${CMAKE_SOURCE_DIR}/src/studio/menubar.c
        ${CMAKE_SOURCE_DIR}/src/studio/ui.c
    )

    target_link_libraries(menubar-test PRIVATE tic80core)
    tic80_add_test(menubar-test)

    # The gamepad header is compiled with its test backend here: the slot
    # policy, the deadzone and the stick are exercised with no pad plugged in,
    # and on every platform — the platform backends above it need none of this.
    add_executable(sgamepad-test ${CMAKE_SOURCE_DIR}/tests/sgamepad.c)
    tic80_add_test(sgamepad-test)

    # The Windows readers are pure functions over reports, so what a pad can
    # only be asked for is asked here instead: a report in, its bits out. No
    # platform is touched, which is why this runs everywhere the rest do.
    add_executable(sgamepad-hid-test ${CMAKE_SOURCE_DIR}/tests/sgamepad_hid.c)
    tic80_add_test(sgamepad-hid-test)

    # The mapping table is data and its parser and matcher are pure functions:
    # a reference string and a pad's ids are all a test needs to hold the
    # generated table and the grammar together.
    add_executable(sgamepad-map-test ${CMAKE_SOURCE_DIR}/tests/sgamepad_map.c)
    tic80_add_test(sgamepad-map-test)

    # The studio's sound is a module of its own, and links with the core alone:
    # nothing the test reaches goes near the studio, and its header names only
    # the core, so no build directory is needed here either.
    add_executable(sound-test
        ${CMAKE_SOURCE_DIR}/tests/sound.c
        ${CMAKE_SOURCE_DIR}/src/studio/sound.c
    )

    target_link_libraries(sound-test PRIVATE tic80core)
    tic80_add_test(sound-test)

    # The icon and the cursor are a module of their own, and link with the core
    # alone: the bar is one of their callers, not their owner.
    add_executable(ui-test
        ${CMAKE_SOURCE_DIR}/tests/ui.c
        ${CMAKE_SOURCE_DIR}/src/studio/ui.c
    )

    target_link_libraries(ui-test PRIVATE tic80core)
    tic80_add_test(ui-test)

    # The font's code point table and its UTF-8 conversion: pure functions and
    # the regular face the core builds, so the core alone is enough.
    add_executable(fontmap-test ${CMAKE_SOURCE_DIR}/tests/fontmap.c)
    target_link_libraries(fontmap-test PRIVATE tic80core)
    tic80_add_test(fontmap-test)

    # The keyboard links with the core alone as well, and the platform call it
    # makes is the test's own to answer. That call is declared in system.h,
    # which wants the generated version.h, so this one keeps the build dir.
    add_executable(keyboard-test
        ${CMAKE_SOURCE_DIR}/tests/keyboard.c
        ${CMAKE_SOURCE_DIR}/src/studio/keyboard.c
    )

    target_include_directories(keyboard-test PRIVATE ${CMAKE_BINARY_DIR})
    target_link_libraries(keyboard-test PRIVATE tic80core)
    tic80_add_test(keyboard-test)

    # The pointer and the buttons, with the core alone as well: the machine's
    # pointer for the one, the state struct for the others.
    add_executable(mouse-test
        ${CMAKE_SOURCE_DIR}/tests/mouse.c
        ${CMAKE_SOURCE_DIR}/src/studio/mouse.c
    )

    target_link_libraries(mouse-test PRIVATE tic80core)
    tic80_add_test(mouse-test)

    # The splash links without the studio too: start.c and the module it plays
    # through, with the core and nothing else.
    add_executable(start-test
        ${CMAKE_SOURCE_DIR}/tests/start.c
        ${CMAKE_SOURCE_DIR}/src/studio/screens/start.c
        ${CMAKE_SOURCE_DIR}/src/studio/sound.c
    )

    target_include_directories(start-test PRIVATE ${CMAKE_BINARY_DIR})
    target_link_libraries(start-test PRIVATE tic80core)
    tic80_add_test(start-test)

    # The embedded cart format has two ends and this test drives one into the
    # other with the core alone, and with no build directory either: that is
    # only there for studio.h's version.h, which this module no longer needs.
    add_executable(embed-test
        ${CMAKE_SOURCE_DIR}/tests/embed.c
        ${CMAKE_SOURCE_DIR}/src/studio/embed.c
    )

    target_link_libraries(embed-test PRIVATE tic80core)
    tic80_add_test(embed-test)

    # The launch links without the studio as well: the module, the embedded
    # cart format and the core, over an image the test writes itself and reads
    # through the platform readers it answers.
    add_executable(boot-test
        ${CMAKE_SOURCE_DIR}/tests/boot.c
        ${CMAKE_SOURCE_DIR}/src/studio/boot.c
        ${CMAKE_SOURCE_DIR}/src/studio/embed.c
    )

    target_link_libraries(boot-test PRIVATE tic80core)
    tic80_add_test(boot-test)

    # The project cart's text format links without the studio: the module and
    # the core, the comment coming from the static script registry — so only a
    # static build with a language has one. The cart goes into a buffer and
    # comes back, and the malformed texts are the test's own.
    if(BUILD_STATIC AND BUILD_WITH_LUA)
        add_executable(project-test
            ${CMAKE_SOURCE_DIR}/tests/project.c
            ${CMAKE_SOURCE_DIR}/src/studio/project.c
        )

        target_link_libraries(project-test PRIVATE tic80core)

        # A second comment, one character long, where the language is built.
        if(BUILD_WITH_PYTHON)
            target_compile_definitions(project-test PRIVATE PROJECT_TEST_PYTHON)
        endif()

        tic80_add_test(project-test)
    endif()

    # The editor history is a byte buffer and the deltas between its commits:
    # the standard library is all it needs.
    add_executable(history-test
        ${CMAKE_SOURCE_DIR}/tests/history.c
        ${CMAKE_SOURCE_DIR}/src/ext/history.c
    )

    # The module allocates through these names so the test can fail one
    # allocation and count what stays alive.
    target_compile_definitions(history-test PRIVATE HISTORY_TEST_ALLOC)

    tic80_add_test(history-test)

    # The same module with a budget small enough that a few commits evict.
    add_executable(history-limit-test
        ${CMAKE_SOURCE_DIR}/tests/history_limit.c
        ${CMAKE_SOURCE_DIR}/src/ext/history.c
    )

    target_compile_definitions(history-limit-test PRIVATE HISTORY_MAX_BYTES=25)
    tic80_add_test(history-limit-test)

    # The console is the module whose face is a request the host answers, and
    # this test is its host: it builds the module with the core and the modules
    # it names — no studio anywhere — and every command it is given ends in an
    # ask the test takes and answers. Net is the test's own (tests/console.c):
    # a request is held until the test answers it, and no socket is opened.
    add_executable(console-test
        ${CMAKE_SOURCE_DIR}/tests/console.c
        ${CMAKE_SOURCE_DIR}/src/studio/screens/console.c
        ${CMAKE_SOURCE_DIR}/src/studio/account.c
        ${CMAKE_SOURCE_DIR}/src/studio/keyboard.c
        ${CMAKE_SOURCE_DIR}/src/studio/mouse.c
        ${CMAKE_SOURCE_DIR}/src/studio/ui.c
        ${CMAKE_SOURCE_DIR}/src/studio/screens/start.c
        ${CMAKE_SOURCE_DIR}/src/studio/embed.c
        ${CMAKE_SOURCE_DIR}/src/studio/fs.c
        ${CMAKE_SOURCE_DIR}/src/ext/json.c
    )

    target_include_directories(console-test PRIVATE ${CMAKE_BINARY_DIR} ${THIRDPARTY_DIR}/jsmn)
    # The console is an editors screen, and the filesystem's remote mounts are
    # compiled under the same condition.
    target_compile_definitions(console-test PRIVATE BUILD_EDITORS)
    target_link_libraries(console-test PRIVATE tic80core zip)
    tic80_add_test(console-test)

    # The studio's three services link without the studio: the filesystem, the
    # config and the cart service, with the core, the zip and the json, over a
    # root the test makes and wipes itself.
    add_executable(studio-services-test
        ${CMAKE_SOURCE_DIR}/tests/studio_services.c
        ${CMAKE_SOURCE_DIR}/src/studio/fs.c
        ${CMAKE_SOURCE_DIR}/src/studio/config.c
        ${CMAKE_SOURCE_DIR}/src/studio/rom.c
        ${CMAKE_SOURCE_DIR}/src/ext/json.c
    )

    target_include_directories(studio-services-test PRIVATE ${CMAKE_BINARY_DIR} ${THIRDPARTY_DIR}/jsmn)
    # The config's editor options need BUILD_EDITORS; the net stub links the
    # fs paths that definition opens, and no test reaches the network.
    target_compile_definitions(studio-services-test PRIVATE BUILD_EDITORS)
    target_link_libraries(studio-services-test PRIVATE tic80core zip)
    tic80_add_test(studio-services-test)

    # The filesystem's provider contract: the core, the json it parses and the
    # zip the cart service links, with no studio.c anywhere. The link set is
    # the assertion — a call into the studio would fail to link here.
    add_executable(fs-test
        ${CMAKE_SOURCE_DIR}/tests/fs.c
        ${CMAKE_SOURCE_DIR}/src/studio/fs.c
        ${CMAKE_SOURCE_DIR}/src/ext/json.c
    )

    target_include_directories(fs-test PRIVATE ${CMAKE_BINARY_DIR} ${THIRDPARTY_DIR}/jsmn)
    # The site provider is behind the editors/browser guard in fs.c.
    target_compile_definitions(fs-test PRIVATE BUILD_EDITORS)
    target_link_libraries(fs-test PRIVATE tic80core zip)
    get_target_property(FS_TEST_LIBS fs-test LINK_LIBRARIES)
    if(FS_TEST_LIBS MATCHES "tic80studio")
        message(FATAL_ERROR "fs-test must not link the studio")
    endif()
    tic80_add_test(fs-test)

    # The get bridge over the request primitive: tests/net.c holds the fake
    # primitive, net.c built with NET_TEST supplies only tic_net_get, and the
    # translation of 200, a 4xx status, a transport error and progress is
    # asserted. No backend, no core, no socket.
    add_executable(net-test
        ${CMAKE_SOURCE_DIR}/tests/net.c
        ${CMAKE_SOURCE_DIR}/src/studio/net.c
    )

    target_compile_definitions(net-test PRIVATE NET_TEST)
    tic80_add_test(net-test)

    # The desktop transport over the wire: the naett backend against a local
    # HTTP server started by the test, which checks the method, the headers and
    # the body it receives, and that a 200 and a 409 both deliver their status
    # and body. A closed port is the transport error.
    if(USE_NAETT)
        add_executable(net-naett-test
            ${CMAKE_SOURCE_DIR}/tests/net_naett.c
            ${CMAKE_SOURCE_DIR}/src/studio/net.c
        )

        target_compile_definitions(net-naett-test PRIVATE USE_NAETT)
        target_link_libraries(net-naett-test PRIVATE naett)

        if(UNIX AND NOT APPLE)
            target_link_libraries(net-naett-test PRIVATE pthread)
        endif()

        tic80_add_test(net-naett-test)
    endif()

    # The account without the studio: the token file under the unversioned
    # path, the pairing state machine over a held fake network, logout's
    # revoke and the 401 path. The filesystem is a real one on a temporary
    # root; no studio.c, no socket.
    add_executable(account-test
        ${CMAKE_SOURCE_DIR}/tests/account.c
        ${CMAKE_SOURCE_DIR}/src/studio/account.c
        ${CMAKE_SOURCE_DIR}/src/studio/fs.c
        ${CMAKE_SOURCE_DIR}/src/ext/json.c
    )

    target_include_directories(account-test PRIVATE ${CMAKE_BINARY_DIR} ${THIRDPARTY_DIR}/jsmn)
    target_compile_definitions(account-test PRIVATE BUILD_EDITORS)
    tic80_add_test(account-test)

    # The code editor's text model links with the history module alone: the
    # buffer, the state array, the cap and the caret are driven without the
    # studio, a machine or a screen. The PRO target compiles the same model
    # with the other cap (sizeof(tic_code) - 1) and reruns every test on it.
    set(CODE_TEXT_TEST_SRC
        ${CMAKE_SOURCE_DIR}/tests/code_text.c
        ${CMAKE_SOURCE_DIR}/src/studio/editors/code/text.c
        ${CMAKE_SOURCE_DIR}/src/fontmap.c
        ${CMAKE_SOURCE_DIR}/src/ext/history.c
    )

    # The search model links with the text model alone: the outline, the
    # bookmarks, goto and the plain-text search are driven without the studio
    # or any screen.
    add_executable(code-find-test
        ${CMAKE_SOURCE_DIR}/tests/code_find.c
        ${CMAKE_SOURCE_DIR}/src/studio/editors/code/find.c
        ${CMAKE_SOURCE_DIR}/src/studio/editors/code/text.c
        ${CMAKE_SOURCE_DIR}/src/fontmap.c
        ${CMAKE_SOURCE_DIR}/src/ext/history.c
    )

    tic80_add_test(code-find-test)

    # The vi machine links without the studio too: the text model, the search
    # model, the keyboard module and the core, with a fake host that records
    # what the machine asks for. Keys are pressed into the machine's input
    # buffers, as tests/keyboard.c does.
    add_executable(code-vi-test
        ${CMAKE_SOURCE_DIR}/tests/code_vi.c
        ${CMAKE_SOURCE_DIR}/src/studio/editors/code/vi.c
        ${CMAKE_SOURCE_DIR}/src/studio/editors/code/find.c
        ${CMAKE_SOURCE_DIR}/src/studio/editors/code/text.c
        ${CMAKE_SOURCE_DIR}/src/studio/keyboard.c
        ${CMAKE_SOURCE_DIR}/src/ext/history.c
    )

    target_include_directories(code-vi-test PRIVATE ${CMAKE_BINARY_DIR})
    target_link_libraries(code-vi-test PRIVATE tic80core)
    tic80_add_test(code-vi-test)

    # The whole code editor links without the studio: the editor, its three
    # models, the keyboard, the mouse and the ui modules, with a fake host that
    # records what the editor asks for.
    add_executable(code-editor-test
        ${CMAKE_SOURCE_DIR}/tests/code_editor.c
        ${CMAKE_SOURCE_DIR}/src/studio/editors/code/code.c
        ${CMAKE_SOURCE_DIR}/src/studio/editors/code/minimap.c
        ${CMAKE_SOURCE_DIR}/src/studio/editors/code/picker.c
        ${CMAKE_SOURCE_DIR}/src/studio/editors/code/text.c
        ${CMAKE_SOURCE_DIR}/src/studio/editors/code/find.c
        ${CMAKE_SOURCE_DIR}/src/studio/editors/code/vi.c
        ${CMAKE_SOURCE_DIR}/src/studio/anim.c
        ${CMAKE_SOURCE_DIR}/src/studio/keyboard.c
        ${CMAKE_SOURCE_DIR}/src/studio/mouse.c
        ${CMAKE_SOURCE_DIR}/src/studio/ui.c
        ${CMAKE_SOURCE_DIR}/src/ext/history.c
    )

    target_include_directories(code-editor-test PRIVATE ${CMAKE_BINARY_DIR})
    target_link_libraries(code-editor-test PRIVATE tic80core)
    tic80_add_test(code-editor-test)

    # The character picker links with the text model alone: its grid, keys,
    # pointer and insertion text are driven with no editor and no studio.
    add_executable(picker-test
        ${CMAKE_SOURCE_DIR}/tests/picker.c
        ${CMAKE_SOURCE_DIR}/src/studio/editors/code/picker.c
        ${CMAKE_SOURCE_DIR}/src/studio/editors/code/text.c
        ${CMAKE_SOURCE_DIR}/src/ext/history.c
    )

    target_link_libraries(picker-test PRIVATE tic80core)
    tic80_add_test(picker-test)

    # The map editor and its world view link without the studio: the two
    # editors, the animation, the keyboard, the mouse, the ui, the clipboard
    # and the history modules, with a fake host that records the two asks.
    add_executable(map-editor-test
        ${CMAKE_SOURCE_DIR}/tests/map_editor.c
        ${CMAKE_SOURCE_DIR}/src/studio/editors/map/map.c
        ${CMAKE_SOURCE_DIR}/src/studio/editors/map/world.c
        ${CMAKE_SOURCE_DIR}/src/studio/anim.c
        ${CMAKE_SOURCE_DIR}/src/studio/keyboard.c
        ${CMAKE_SOURCE_DIR}/src/studio/mouse.c
        ${CMAKE_SOURCE_DIR}/src/studio/ui.c
        ${CMAKE_SOURCE_DIR}/src/studio/clipboard.c
        ${CMAKE_SOURCE_DIR}/src/ext/history.c
    )

    target_include_directories(map-editor-test PRIVATE ${CMAKE_BINARY_DIR})
    target_link_libraries(map-editor-test PRIVATE tic80core)
    tic80_add_test(map-editor-test)

    # The sfx editor links without the studio: the editor, the keyboard, the
    # mouse, the ui, the clipboard, the sound and the history modules, with a
    # fake host that records the tooltip.
    add_executable(sfx-editor-test
        ${CMAKE_SOURCE_DIR}/tests/sfx_editor.c
        ${CMAKE_SOURCE_DIR}/src/studio/editors/sfx/sfx.c
        ${CMAKE_SOURCE_DIR}/src/studio/keyboard.c
        ${CMAKE_SOURCE_DIR}/src/studio/mouse.c
        ${CMAKE_SOURCE_DIR}/src/studio/ui.c
        ${CMAKE_SOURCE_DIR}/src/studio/clipboard.c
        ${CMAKE_SOURCE_DIR}/src/studio/sound.c
        ${CMAKE_SOURCE_DIR}/src/ext/history.c
    )

    target_include_directories(sfx-editor-test PRIVATE ${CMAKE_BINARY_DIR})
    target_link_libraries(sfx-editor-test PRIVATE tic80core)
    tic80_add_test(sfx-editor-test)

    # The sprite editor links without the studio: the editor, the animation,
    # the keyboard, the mouse, the ui, the clipboard and the history modules,
    # with a fake host that records the tooltip.
    add_executable(sprite-editor-test
        ${CMAKE_SOURCE_DIR}/tests/sprite_editor.c
        ${CMAKE_SOURCE_DIR}/src/studio/editors/sprite/sprite.c
        ${CMAKE_SOURCE_DIR}/src/studio/anim.c
        ${CMAKE_SOURCE_DIR}/src/studio/keyboard.c
        ${CMAKE_SOURCE_DIR}/src/studio/mouse.c
        ${CMAKE_SOURCE_DIR}/src/studio/ui.c
        ${CMAKE_SOURCE_DIR}/src/studio/clipboard.c
        ${CMAKE_SOURCE_DIR}/src/ext/history.c
    )

    target_include_directories(sprite-editor-test PRIVATE ${CMAKE_BINARY_DIR})
    target_link_libraries(sprite-editor-test PRIVATE tic80core)
    tic80_add_test(sprite-editor-test)

    # The music editor links without the studio: the editor, the keyboard,
    # the mouse, the ui, the clipboard, the sound and the history modules,
    # with a fake host that records the tooltip.
    add_executable(music-editor-test
        ${CMAKE_SOURCE_DIR}/tests/music_editor.c
        ${CMAKE_SOURCE_DIR}/src/studio/editors/music/music.c
        ${CMAKE_SOURCE_DIR}/src/studio/keyboard.c
        ${CMAKE_SOURCE_DIR}/src/studio/mouse.c
        ${CMAKE_SOURCE_DIR}/src/studio/ui.c
        ${CMAKE_SOURCE_DIR}/src/studio/clipboard.c
        ${CMAKE_SOURCE_DIR}/src/studio/sound.c
        ${CMAKE_SOURCE_DIR}/src/ext/history.c
    )

    target_include_directories(music-editor-test PRIVATE ${CMAKE_BINARY_DIR})
    target_link_libraries(music-editor-test PRIVATE tic80core)
    tic80_add_test(music-editor-test)

    # The list menu links without the studio: the widget, the animation, the
    # keyboard, the mouse, the ui and the sound modules, with a fake host that
    # fills its view and records the handlers.
    add_executable(menu-test
        ${CMAKE_SOURCE_DIR}/tests/menu.c
        ${CMAKE_SOURCE_DIR}/src/studio/screens/menu.c
        ${CMAKE_SOURCE_DIR}/src/studio/anim.c
        ${CMAKE_SOURCE_DIR}/src/studio/keyboard.c
        ${CMAKE_SOURCE_DIR}/src/studio/mouse.c
        ${CMAKE_SOURCE_DIR}/src/studio/ui.c
        ${CMAKE_SOURCE_DIR}/src/studio/sound.c
    )

    target_include_directories(menu-test PRIVATE ${CMAKE_BINARY_DIR})
    target_link_libraries(menu-test PRIVATE tic80core)
    tic80_add_test(menu-test)

    # The pause/options screen links without the studio: the screen, the menu
    # widget and the modules they link, with a fake host that records the
    # callbacks and stubs for the system calls it reaches. Built as the editors
    # flavour, so CLOSE GAME and its exit are covered as they ship.
    add_executable(mainmenu-test
        ${CMAKE_SOURCE_DIR}/tests/mainmenu.c
        ${CMAKE_SOURCE_DIR}/src/studio/screens/mainmenu.c
        ${CMAKE_SOURCE_DIR}/src/studio/screens/menu.c
        ${CMAKE_SOURCE_DIR}/src/studio/anim.c
        ${CMAKE_SOURCE_DIR}/src/studio/keyboard.c
        ${CMAKE_SOURCE_DIR}/src/studio/mouse.c
        ${CMAKE_SOURCE_DIR}/src/studio/ui.c
        ${CMAKE_SOURCE_DIR}/src/studio/sound.c
    )

    target_compile_definitions(mainmenu-test PRIVATE BUILD_EDITORS)
    target_include_directories(mainmenu-test PRIVATE ${CMAKE_BINARY_DIR})
    target_link_libraries(mainmenu-test PRIVATE tic80core)
    tic80_add_test(mainmenu-test)

    # The browser links without the studio: the screen, the menu widget, the
    # animation, the filesystem and the sound modules, a fake net that holds
    # its requests, a filesystem on a temporary root and a fake host that
    # records the actions. Built with BUILD_SURF, as the screen ships.
    add_executable(surf-test
        ${CMAKE_SOURCE_DIR}/tests/surf.c
        ${CMAKE_SOURCE_DIR}/src/studio/screens/surf.c
        ${CMAKE_SOURCE_DIR}/src/studio/screens/menu.c
        ${CMAKE_SOURCE_DIR}/src/studio/anim.c
        ${CMAKE_SOURCE_DIR}/src/studio/fs.c
        ${CMAKE_SOURCE_DIR}/src/studio/keyboard.c
        ${CMAKE_SOURCE_DIR}/src/studio/mouse.c
        ${CMAKE_SOURCE_DIR}/src/studio/ui.c
        ${CMAKE_SOURCE_DIR}/src/studio/sound.c
        ${CMAKE_SOURCE_DIR}/src/ext/json.c
    )

    # The mode machine links without the studio: the door's decisions and the
    # ESC rule, over a state value — no machine, no window, no screen. Built
    # as the editors-and-browser flavour, the one the app ships.
    add_executable(modes-test
        ${CMAKE_SOURCE_DIR}/tests/modes.c
        ${CMAKE_SOURCE_DIR}/src/studio/modes.c
    )

    target_compile_definitions(modes-test PRIVATE BUILD_EDITORS BUILD_SURF)
    target_include_directories(modes-test PRIVATE ${CMAKE_BINARY_DIR})
    target_link_libraries(modes-test PRIVATE tic80core)
    tic80_add_test(modes-test)

    # The same unit without the browser: the close rule's other branch and the
    # modes a build without it never has.
    add_executable(modes-test-nosurf
        ${CMAKE_SOURCE_DIR}/tests/modes.c
        ${CMAKE_SOURCE_DIR}/src/studio/modes.c
    )

    target_compile_definitions(modes-test-nosurf PRIVATE BUILD_EDITORS)
    target_include_directories(modes-test-nosurf PRIVATE ${CMAKE_BINARY_DIR})
    target_link_libraries(modes-test-nosurf PRIVATE tic80core)
    tic80_add_test(modes-test-nosurf)

    # The game runner links without the studio: the runner and the core over a
    # filesystem on a temporary root, with a fake host that records the end,
    # the exit, the error and the trace.
    add_executable(run-test
        ${CMAKE_SOURCE_DIR}/tests/run.c
        ${CMAKE_SOURCE_DIR}/src/studio/screens/run.c
        ${CMAKE_SOURCE_DIR}/src/studio/fs.c
        ${CMAKE_SOURCE_DIR}/src/ext/json.c
        ${CMAKE_SOURCE_DIR}/src/ext/md5.c
    )

    target_include_directories(run-test PRIVATE ${CMAKE_BINARY_DIR} ${THIRDPARTY_DIR}/jsmn)
    target_link_libraries(run-test PRIVATE tic80core zip)
    tic80_add_test(run-test)

    target_compile_definitions(surf-test PRIVATE BUILD_SURF)
    target_include_directories(surf-test PRIVATE ${CMAKE_BINARY_DIR} ${THIRDPARTY_DIR}/jsmn)
    target_link_libraries(surf-test PRIVATE tic80core zip)
    tic80_add_test(surf-test)

    add_executable(code-text-test ${CODE_TEXT_TEST_SRC})
    tic80_add_test(code-text-test)

    add_executable(code-text-test-pro ${CODE_TEXT_TEST_SRC})
    target_compile_definitions(code-text-test-pro PRIVATE TIC80_PRO)
    tic80_add_test(code-text-test-pro)

    # The export command builder links with the core alone: no studio.c, no
    # editor and no screen. The PRO target compiles the same source with
    # TIC80_PRO, so both shapes of the command are pinned.
    set(EXPORT_TEST_SRC
        ${CMAKE_SOURCE_DIR}/tests/export.c
        ${CMAKE_SOURCE_DIR}/src/studio/export.c
    )

    add_executable(export-test ${EXPORT_TEST_SRC})
    target_link_libraries(export-test PRIVATE tic80core)
    tic80_add_test(export-test)

    add_executable(export-test-pro ${EXPORT_TEST_SRC})
    target_compile_definitions(export-test-pro PRIVATE TIC80_PRO)
    target_link_libraries(export-test-pro PRIVATE tic80core)
    tic80_add_test(export-test-pro)

    # The FFT module, driven offline by both tests. They build its sources
    # rather than linking the core, because the stubs variant below has to
    # recompile them with TIC80_FFT_UNSUPPORTED. FFT_Open reaches VQT_Open, so
    # the fft test needs the vqt sources as much as the vqt one does.
    set(TIC80_FFT_TEST_SRC
        ${CMAKE_SOURCE_DIR}/src/ext/fft.c
        ${CMAKE_SOURCE_DIR}/src/fftdata.c
        ${CMAKE_SOURCE_DIR}/src/vqtdata.c
        ${CMAKE_SOURCE_DIR}/src/ext/vqt.c
        ${CMAKE_SOURCE_DIR}/src/ext/vqt_kernel.c
        ${CMAKE_SOURCE_DIR}/src/ext/kiss_fft.c
        ${CMAKE_SOURCE_DIR}/src/ext/kiss_fftr.c
    )

    foreach(test fft vqt)
        add_executable(${test}-test ${CMAKE_SOURCE_DIR}/tests/${test}.c ${TIC80_FFT_TEST_SRC})
        tic80_add_test(${test}-test)

        # What include/tic80_config.h does on the targets without a capture
        # device; the API stubs it leaves behind are only reachable this way.
        add_executable(${test}-test-stubs ${CMAKE_SOURCE_DIR}/tests/${test}.c ${TIC80_FFT_TEST_SRC})
        target_compile_definitions(${test}-test-stubs PRIVATE TIC80_FFT_UNSUPPORTED)
        tic80_add_test(${test}-test-stubs)

        # miniaudio comes in through the module, so these want m and dl here
        # even though nothing in the test itself is doing the loading.
        if(LINUX)
            target_link_libraries(${test}-test PRIVATE m dl)
            target_link_libraries(${test}-test-stubs PRIVATE m dl)
        endif()
    endforeach()

    # The outline test dlopens a built script module, so it needs python as a
    # shared library; the path is baked into the test command below.
    if(UNIX AND BUILD_WITH_PYTHON AND NOT BUILD_STATIC)
        add_executable(python-outline-test ${CMAKE_SOURCE_DIR}/tests/python_outline.c)
        add_dependencies(python-outline-test python)

        if(LINUX)
            target_link_libraries(python-outline-test PRIVATE dl)
        endif()

        tic80_add_test(python-outline-test $<TARGET_FILE:python>)
    endif()

    # The drawing API's contract: every function's output, compared over the
    # whole screen against an independently written rasterizer. It links the
    # core alone.
    add_executable(draw-test ${CMAKE_SOURCE_DIR}/tests/draw.c)
    target_link_libraries(draw-test PRIVATE tic80core)
    tic80_add_test(draw-test)

    # The blit contract: the whole 256x144 product screen against a frozen
    # reference, in each output format.
    add_executable(blit-test ${CMAKE_SOURCE_DIR}/tests/blit.c)
    target_link_libraries(blit-test PRIVATE tic80core)
    tic80_add_test(blit-test)

    # The API conformance suite records every API call of every language
    # through traps over core->api, no window. It needs the static runtime:
    # only there does tic_scripts() list every binding instead of leaving
    # them to be loaded as modules at run time.
    if(BUILD_STATIC)
        add_executable(api-conformance
            ${CMAKE_SOURCE_DIR}/tests/conformance/runner.c
            ${CMAKE_SOURCE_DIR}/tests/conformance/traps.c)
        target_link_libraries(api-conformance PRIVATE tic80core)
        tic80_add_test(api-conformance ${CMAKE_SOURCE_DIR}/tests/conformance/probes)
    endif()

    # The drawing API benchmark: a report, not a test. It links the core alone
    # and is built by the suite target so a change that breaks it surfaces in
    # CI; ctest would swallow its table on success, so it is not registered.
    add_executable(api-bench ${CMAKE_SOURCE_DIR}/tests/bench/draw.c)
    target_link_libraries(api-bench PRIVATE tic80core)

    # The measured call must stay an opaque call through core->api: with LTO
    # the compiler can see the table and specialize the call, which makes the
    # numbers depend on the benchmark's own source rather than the drawing code.
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(api-bench PRIVATE -fno-lto)
    endif()

    # The comparison reads the tool's own earlier output. The browser runtime's
    # private MEMFS hides the host's, so node gets the real filesystem.
    if(EMSCRIPTEN)
        target_link_options(api-bench PRIVATE -sENVIRONMENT=node -sNODERAWFS=1 -sEXIT_RUNTIME=1)
    endif()

    # The exported zip's entries carry a Unix mode; a zero external attribute
    # made unzip create the exported page and cart as mode 0000 (#3044). A
    # system kuba-zip has its own attributes, so only the vendored one can be
    # pinned.
    if(TIC_ZIP_VENDORED)
        add_executable(zip-test ${CMAKE_SOURCE_DIR}/tests/zip.c)
        target_link_libraries(zip-test PRIVATE zip)
        tic80_add_test(zip-test)
    endif()

    # One target for the whole suite — what CI builds, so a test registered
    # above is built and run without a change to the workflow.
    get_property(tic80_tests GLOBAL PROPERTY TIC80_TESTS)
    add_custom_target(tic80-tests DEPENDS ${tic80_tests})
    add_dependencies(tic80-tests api-bench)

endif()
