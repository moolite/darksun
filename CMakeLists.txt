cmake_minimum_required(VERSION 3.16)
project(darksun C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_library(darksun
    engine/src/sys/arena.c
    engine/src/sys/palette.c
    engine/src/sys/fade.c
    engine/src/gff/gff.c
    engine/src/res/res.c
    engine/src/map/region.c
    engine/src/gpl/gpl.c
    engine/src/gpl/gplvm.c
    engine/src/gpl/gplast.c
    engine/src/gpl/gplast_sexp.c
    engine/src/gpl/gplast_basic.c
    engine/src/gpl/gplhost.c
    engine/src/gpl/gplhost_ds1.c
    engine/src/gpl/gplworld.c
    engine/src/gpl/fieldres.c
    engine/src/gpl/fieldmap.c
    engine/src/ui/ui.c
    engine/src/ui/font.c
    engine/src/ui/fonts/anvil.c
    engine/src/ui/fonts/bitty.c
    engine/src/ui/uiart.c
    engine/src/ui/uiwidget.c
    engine/src/ui/gpl_ui.c
    engine/src/ui/uicmd.c
    engine/src/ui/uicmd_clay.c
    engine/src/save/party.c
    engine/src/save/items.c
    engine/src/save/shop.c
    engine/src/save/creator.c
    engine/src/combat/combat.c
    engine/src/combat/combat_anim.c
    engine/src/combat/action_text.c
    engine/src/map/camera.c
    engine/src/engine/rules.c
    engine/src/engine/spell.c
    engine/src/rules/ruleset_ds1.c
    engine/src/rules/spells_ds1.c
    engine/src/rules/levelup.c
)
target_include_directories(darksun PUBLIC engine/include
                                   ${CMAKE_CURRENT_SOURCE_DIR}/third_party/clay)

add_library(platform_null OBJECT platform/null/null_platform.c)
target_link_libraries(platform_null PUBLIC darksun)

add_executable(test_arena tests/test_arena.c)
target_link_libraries(test_arena PRIVATE darksun)
enable_testing()
add_test(NAME arena COMMAND test_arena)

add_executable(test_gff tests/test_gff.c)
target_link_libraries(test_gff PRIVATE darksun)
add_test(NAME gff COMMAND test_gff)

add_executable(gffi tools/gffi.c)
target_link_libraries(gffi PRIVATE darksun)

add_executable(gplinject tools/gplinject.c)
target_link_libraries(gplinject PRIVATE darksun)

add_executable(test_uicmd tests/test_uicmd.c)
target_link_libraries(test_uicmd PRIVATE darksun)
add_test(NAME uicmd COMMAND test_uicmd)

add_executable(test_inventory tests/test_inventory.c apps/dsun/inventory.c
                             apps/dsun/ui_skin.c)
target_include_directories(test_inventory PRIVATE apps/dsun)
target_link_libraries(test_inventory PRIVATE darksun)
add_test(NAME inventory COMMAND test_inventory)

add_executable(test_hud tests/test_hud.c apps/dsun/hud.c)
target_include_directories(test_hud PRIVATE apps/dsun)
target_link_libraries(test_hud PRIVATE darksun)
add_test(NAME hud COMMAND test_hud)

add_executable(test_ui_zoom tests/test_ui_zoom.c apps/dsun/hud.c
                            apps/dsun/ui_shell.c)
target_include_directories(test_ui_zoom PRIVATE apps/dsun)
target_link_libraries(test_ui_zoom PRIVATE darksun)
add_test(NAME ui_zoom COMMAND test_ui_zoom)

add_executable(test_vmui tests/test_vmui.c apps/dsun/vmui.c)
target_include_directories(test_vmui PRIVATE apps/dsun)
target_link_libraries(test_vmui PRIVATE darksun)
add_test(NAME vmui COMMAND test_vmui)

add_executable(test_party_ui tests/test_party_ui.c apps/dsun/party.c
                             apps/dsun/ui_skin.c)
target_include_directories(test_party_ui PRIVATE apps/dsun)
target_link_libraries(test_party_ui PRIVATE darksun)
add_test(NAME party_ui COMMAND test_party_ui)

add_executable(dsui tools/dsui.c)
target_link_libraries(dsui PRIVATE darksun)

add_executable(dsfont tools/dsfont.c)
target_link_libraries(dsfont PRIVATE darksun)

add_executable(dsrender tools/dsrender.c)
target_link_libraries(dsrender PRIVATE darksun platform_null)

add_executable(dsworld tools/dsworld.c)
target_link_libraries(dsworld PRIVATE darksun)

add_executable(dstrig tools/dstrig.c)
target_link_libraries(dstrig PRIVATE darksun)

add_executable(dsfield tools/dsfield.c)
target_link_libraries(dsfield PRIVATE darksun)

add_executable(dsitems tools/dsitems.c)
target_link_libraries(dsitems PRIVATE darksun)

add_executable(dsscene tools/dsscene.c)
target_link_libraries(dsscene PRIVATE darksun)

add_executable(test_render tests/test_render.c)
target_link_libraries(test_render PRIVATE darksun)
add_test(NAME render COMMAND test_render)

add_executable(test_gpl tests/test_gpl.c)
target_link_libraries(test_gpl PRIVATE darksun)
add_test(NAME gpl COMMAND test_gpl)

add_executable(test_toc tests/test_toc.c)
target_link_libraries(test_toc PRIVATE darksun)
add_test(NAME toc COMMAND test_toc)

add_executable(test_gplast tests/test_gplast.c)
target_link_libraries(test_gplast PRIVATE darksun)
add_test(NAME gplast COMMAND test_gplast)

add_executable(test_shop tests/test_shop.c)
target_link_libraries(test_shop PRIVATE darksun)
add_test(NAME shop COMMAND test_shop)

add_executable(test_gplworld tests/test_gplworld.c)
target_link_libraries(test_gplworld PRIVATE darksun)
add_test(NAME gplworld COMMAND test_gplworld)

# adversarial contract for the engine SERVICE opcodes, read off DSUN.EXE
add_executable(test_gplservice tests/test_gplservice.c)
target_link_libraries(test_gplservice PRIVATE darksun)
add_test(NAME gplservice COMMAND test_gplservice)

# adversarial contract for 0x58/0x59 skillroll/statroll and 0x0B/0x2D damage
add_executable(test_gplroll tests/test_gplroll.c)
target_link_libraries(test_gplroll PRIVATE darksun)
add_test(NAME gplroll COMMAND test_gplroll)

# adversarial contract for the RECORD-WRITE opcodes (0x40 setrecord,
# 0x49 setthing), read off DSUN.EXE handlers 0xaf1e / 0xabda
add_executable(test_gplrecord tests/test_gplrecord.c)
target_link_libraries(test_gplrecord PRIVATE darksun)
add_test(NAME gplrecord COMMAND test_gplrecord)
add_executable(test_combat tests/test_combat.c)
target_link_libraries(test_combat PRIVATE darksun)
add_test(NAME combat COMMAND test_combat)

# adversarial contract for the MELEE DAMAGE composition (the swing result
# ladder fn_79bf9 0x79bf9, the IT1R +0xe/enchant terms, and the absence of
# any PHB ability column), read off DSUN.EXE
add_executable(test_damage tests/test_damage.c)
target_link_libraries(test_damage PRIVATE darksun)
add_test(NAME damage COMMAND test_damage)

# adversarial contract for COMBAT MORALE: DS1 has NO morale roll / no
# HP-fraction flee (verified negative); the only flee is a failed save vs
# the FEAR effect (spell effect 17). Pins the positive AND the negative so
# an invented AD&D morale rule cannot sneak in. See tests/test_morale.c.
add_executable(test_morale tests/test_morale.c)
target_link_libraries(test_morale PRIVATE darksun)
add_test(NAME morale COMMAND test_morale)

add_executable(test_fade tests/test_fade.c)
target_link_libraries(test_fade PRIVATE darksun)
add_test(NAME fade COMMAND test_fade)

add_executable(test_region_anim tests/test_region_anim.c)
target_link_libraries(test_region_anim PRIVATE darksun)
add_test(NAME region_anim COMMAND test_region_anim)

add_executable(test_ui tests/test_ui.c)
target_link_libraries(test_ui PRIVATE darksun)
add_test(NAME ui COMMAND test_ui)

add_executable(test_uiart tests/test_uiart.c)
target_link_libraries(test_uiart PRIVATE darksun)
add_test(NAME uiart COMMAND test_uiart)

add_executable(test_font tests/test_font.c)
target_link_libraries(test_font PRIVATE darksun)
add_test(NAME font COMMAND test_font)

add_executable(test_gplui tests/test_gplui.c)
target_link_libraries(test_gplui PRIVATE darksun)
add_test(NAME gplui COMMAND test_gplui)

add_executable(test_world tests/test_world.c)
target_link_libraries(test_world PRIVATE darksun)
add_test(NAME world COMMAND test_world)

add_executable(test_sprite tests/test_sprite.c)
target_link_libraries(test_sprite PRIVATE darksun)
add_test(NAME sprite COMMAND test_sprite)

add_executable(test_actors tests/test_actors.c)
target_link_libraries(test_actors PRIVATE darksun)
add_test(NAME actors COMMAND test_actors)

add_executable(test_field tests/test_field.c)
target_link_libraries(test_field PRIVATE darksun)
add_test(NAME field COMMAND test_field)

add_executable(test_spell tests/test_spell.c)
target_link_libraries(test_spell PRIVATE darksun)
add_test(NAME test_spell COMMAND test_spell)

add_executable(test_rules tests/test_rules.c)
target_link_libraries(test_rules PRIVATE darksun)
add_test(NAME rules COMMAND test_rules)

# adversarial contract for the overlay-11 level-up walker fn_5f572
add_executable(test_levelup tests/test_levelup.c)
target_link_libraries(test_levelup PRIVATE darksun)
add_test(NAME levelup COMMAND test_levelup)

add_executable(test_fieldmap tests/test_fieldmap.c)
target_link_libraries(test_fieldmap PRIVATE darksun)
add_test(NAME fieldmap COMMAND test_fieldmap)

add_executable(test_party tests/test_party.c)
target_link_libraries(test_party PRIVATE darksun)
add_test(NAME party COMMAND test_party)

add_executable(test_creator tests/test_creator.c)
target_link_libraries(test_creator PRIVATE darksun)
add_test(NAME creator COMMAND test_creator)

add_executable(test_items tests/test_items.c)
target_link_libraries(test_items PRIVATE darksun)
add_test(NAME items COMMAND test_items)

# adversarial contract for the material modifier fn_5eba9 (overlay 10)
add_executable(test_itemmod tests/test_itemmod.c)
target_link_libraries(test_itemmod PRIVATE darksun)
add_test(NAME itemmod COMMAND test_itemmod)

add_executable(test_region_palette tests/test_region_palette.c)
target_link_libraries(test_region_palette PRIVATE darksun)
add_test(NAME region_palette COMMAND test_region_palette)

# end-to-end: the static scene renderer (floors/walls, whole map)
add_test(NAME scene_tool
         COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_scene_tool.sh
                 $<TARGET_FILE:dsscene>)

# end-to-end: the field resolver CLI reads RDFF records
add_test(NAME field_tool
         COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_field_tool.sh
                 $<TARGET_FILE:dsfield>)

# end-to-end: the trigger lister/dispatcher reports MAS triggers
add_test(NAME trig_tool
         COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_trig_tool.sh
                 $<TARGET_FILE:dstrig>)

# end-to-end: the world renderer draws the region and its actors
add_test(NAME world_tool
         COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_world_tool.sh
                 $<TARGET_FILE:dsworld>)

# end-to-end: the app runs a GPL chunk headlessly (skips without game data)
add_test(NAME app_script
         COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_app_script.sh
                 $<TARGET_FILE:dsun>)

# end-to-end: the arena scene loads, seeds placements, places the party and
# runs the opening idle trigger
add_test(NAME arena_scene
         COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_arena_scene.sh
                 $<TARGET_FILE:dsun>)

# deterministic replay: console text + signal log against a golden transcript
add_test(NAME replay_arena
         COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_replay_arena.sh
                 $<TARGET_FILE:dsun>
                 ${CMAKE_CURRENT_SOURCE_DIR}/tests/scenes/arena.txt
                 ${CMAKE_CURRENT_SOURCE_DIR}/tests/scenes/arena.golden)

# the arena-master dialogue takes the selected menu branch
add_test(NAME replay_branch
         COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_replay_branch.sh
                 $<TARGET_FILE:dsun>
                 ${CMAKE_CURRENT_SOURCE_DIR}/tests/scenes/branch_first.txt
                 ${CMAKE_CURRENT_SOURCE_DIR}/tests/scenes/branch_second.txt
                 ${CMAKE_CURRENT_SOURCE_DIR}/tests/scenes/branch_pointer.txt)

add_test(NAME new_game
         COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_new_game.sh
                 $<TARGET_FILE:dsun>
                 ${CMAKE_CURRENT_SOURCE_DIR}/tests/scenes/arena_auto.txt)
add_test(NAME new_game_travel
         COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_new_game_travel.sh
                 $<TARGET_FILE:dsun>
                 ${CMAKE_CURRENT_SOURCE_DIR}/tests/scenes/newgame_travel.txt)

# the arena encounter starts and resolves headlessly
add_test(NAME fight_scene
         COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_fight_scene.sh
                 $<TARGET_FILE:dsun>)

# the party follows the leader on the tick and never shares a tile
add_test(NAME follow_scene
         COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_follow_scene.sh
                 $<TARGET_FILE:dsun>
                 ${CMAKE_CURRENT_SOURCE_DIR}/tests/scenes/follow_backtrack.txt)

# the modern party strip switches the leader from a portrait click
add_test(NAME party_strip
         COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_party_strip.sh
                 $<TARGET_FILE:dsun>
                 ${CMAKE_CURRENT_SOURCE_DIR}/tests/scenes/party_click.txt)

# combat mouse UI: contextual sword cursor and enemy click
add_test(NAME mouse_combat
         COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_mouse_combat.sh
                 $<TARGET_FILE:dsun>
                 ${CMAKE_CURRENT_SOURCE_DIR}/tests/scenes/mouse_combat.txt)

# icon-only action bar: hovering a slot names the action in a tooltip
add_test(NAME bar_hover
         COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_bar_hover.sh
                 $<TARGET_FILE:dsun>
                 ${CMAKE_CURRENT_SOURCE_DIR}/tests/scenes/bar_hover.txt)

# one-shot MOVE command from the icon bar consumed by the next world click
add_test(NAME explore_cmd
         COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_explore_cmd.sh
                 $<TARGET_FILE:dsun>
                 ${CMAKE_CURRENT_SOURCE_DIR}/tests/scenes/explore_cmd.txt)

# click-to-walk queues a short path in exploration
add_test(NAME explore_queue
         COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_explore_queue.sh
                 $<TARGET_FILE:dsun>
                 ${CMAKE_CURRENT_SOURCE_DIR}/tests/scenes/explore_queue.txt)

# the scripted fight: the gladiator sequence runs through the GPL scripts
# (mobilization fields, inlos-armed wrapper, award names)
add_test(NAME scriptfight_scene
         COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_script_fight_scene.sh
                 $<TARGET_FILE:dsun>)

# dsexplore: the standalone resource explorer's catalog/export paths
add_test(NAME explore_tool
         COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_explore_tool.sh
                 $<TARGET_FILE:dsexplore>)

# the debug console snapshot reports scene/context/script/UI state
add_test(NAME debug_snapshot
         COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_debug_snapshot.sh
                 $<TARGET_FILE:dsun>
                 ${CMAKE_CURRENT_SOURCE_DIR}/tests/scenes/suspended.txt)

add_test(NAME inventory_scene
         COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_inventory_scene.sh
                 $<TARGET_FILE:dsun>
                 ${CMAKE_CURRENT_SOURCE_DIR}/tests/scenes/inventory.txt)

add_executable(test_context tests/test_context.c apps/dsun/context.c)
target_link_libraries(test_context PRIVATE darksun)
target_include_directories(test_context PRIVATE apps/dsun)
add_test(NAME context COMMAND test_context)

add_executable(test_coverage tests/test_coverage.c)
target_link_libraries(test_coverage PRIVATE darksun)
add_test(NAME coverage COMMAND test_coverage)

add_executable(test_gplvm tests/test_gplvm.c)
target_link_libraries(test_gplvm PRIVATE darksun)
add_test(NAME gplvm COMMAND test_gplvm)

add_executable(test_mas tests/test_mas.c)
target_link_libraries(test_mas PRIVATE darksun)
add_test(NAME mas COMMAND test_mas)

# Declare the SDL3 option BEFORE anything that conditionally uses it (spritex
# and dsexplore below). A fresh configure that hits the use before this
# option() sees WITH_SDL3 undefined -> OFF, silently dropping the SDL3 backend
# for those tools (explore_tool then fails "built without WITH_SDL3").
option(WITH_SDL3 "Build the SDL3 platform backend" ON)

add_executable(spritex tools/spritex.c)
target_link_libraries(spritex PRIVATE darksun platform_null)
if(WITH_SDL3)
    target_compile_definitions(spritex PRIVATE WITH_SDL3)
    target_link_libraries(spritex PRIVATE platform_sdl3)
endif()

# dsexplore: standalone resource explorer (textures + palettes). The
# interactive browser needs SDL3; the headless catalog/export always builds.
add_executable(dsexplore tools/dsexplore.c)
target_link_libraries(dsexplore PRIVATE darksun)
if(WITH_SDL3)
    target_compile_definitions(dsexplore PRIVATE WITH_SDL3)
    target_link_libraries(dsexplore PRIVATE platform_sdl3)
endif()

add_executable(gpldis tools/gpldis.c)
target_link_libraries(gpldis PRIVATE darksun)

add_executable(gplast tools/gplast.c)
target_link_libraries(gplast PRIVATE darksun)

add_executable(gplrun tools/gplrun.c)
target_link_libraries(gplrun PRIVATE darksun)

add_executable(dsun apps/dsun/main.c apps/dsun/context.c
                    apps/dsun/ui_shell.c apps/dsun/debug_console.c
                    apps/dsun/inventory.c apps/dsun/hud.c
                    apps/dsun/vmui.c apps/dsun/party.c
                    apps/dsun/ui_skin.c)
target_include_directories(dsun PRIVATE apps/dsun)
target_link_libraries(dsun PRIVATE darksun platform_null)

option(WITH_SDL3 "Build the SDL3 platform backend" ON)
if(WITH_SDL3)
    find_package(SDL3 REQUIRED CONFIG COMPONENTS SDL3)
    find_package(SDL3_ttf REQUIRED CONFIG)
    find_package(Python3 COMPONENTS Interpreter REQUIRED)

    # SDL_GPU shaders: HLSL sources are compiled to SPIR-V/DXIL/MSL when
    # shadercross is on PATH and embedded as C arrays. Without shadercross the
    # committed blobs under platform/sdl3/shaders/prebuilt are used instead
    # (tools/build_shaders.py verifies their MANIFEST against the sources).
    find_program(SHADERCROSS_EXECUTABLE NAMES shadercross)
    set(SDL3_SHADER_SRC_DIR ${CMAKE_CURRENT_SOURCE_DIR}/platform/sdl3/shaders)
    set(SDL3_SHADER_PREBUILT_DIR ${SDL3_SHADER_SRC_DIR}/prebuilt)
    set(SDL3_SHADER_GEN_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated/shaders)
    file(GLOB SDL3_SHADER_SOURCES CONFIGURE_DEPENDS
         ${SDL3_SHADER_SRC_DIR}/*.hlsl)
    file(GLOB SDL3_SHADER_PREBUILT CONFIGURE_DEPENDS
         ${SDL3_SHADER_PREBUILT_DIR}/*)
    if(SHADERCROSS_EXECUTABLE)
        set(SDL3_SHADERCROSS_ARG --shadercross ${SHADERCROSS_EXECUTABLE})
        message(STATUS "SDL_GPU shaders: building with ${SHADERCROSS_EXECUTABLE}")
    else()
        set(SDL3_SHADERCROSS_ARG)
        message(STATUS "SDL_GPU shaders: shadercross not found, using prebuilt blobs")
    endif()
    add_custom_command(
        OUTPUT ${SDL3_SHADER_GEN_DIR}/shader_blobs.c
               ${SDL3_SHADER_GEN_DIR}/shader_blobs.h
        COMMAND ${CMAKE_COMMAND} -E make_directory ${SDL3_SHADER_GEN_DIR}
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/build_shaders.py
                --src ${SDL3_SHADER_SRC_DIR}
                --prebuilt ${SDL3_SHADER_PREBUILT_DIR}
                --out ${SDL3_SHADER_GEN_DIR}
                ${SDL3_SHADERCROSS_ARG}
        DEPENDS ${SDL3_SHADER_SOURCES} ${SDL3_SHADER_PREBUILT}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/build_shaders.py
        COMMENT "Building SDL_GPU shader blobs"
        VERBATIM)
    add_library(platform_sdl3_shaders STATIC
                ${SDL3_SHADER_GEN_DIR}/shader_blobs.c)
    target_include_directories(platform_sdl3_shaders PUBLIC
                               ${SDL3_SHADER_GEN_DIR})

    add_library(platform_sdl3 OBJECT
        platform/sdl3/sdl3_common.c
        platform/sdl3/sdl3_renderer.c
        platform/sdl3/sdl3_gpu.c
        platform/sdl3/sdl3_platform.c
        platform/sdl3/sdl3_ui.c)
    target_link_libraries(platform_sdl3 PUBLIC darksun SDL3::SDL3
                          SDL3_ttf::SDL3_ttf m platform_sdl3_shaders)
    target_compile_definitions(platform_sdl3 PRIVATE
        DSUN_UI_FONT_BODY_PATH="${CMAKE_CURRENT_SOURCE_DIR}/platform/sdl3/fonts/SekaijuBeta.ttf"
        DSUN_UI_FONT_TITLE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/platform/sdl3/fonts/SekaijuAlpha.ttf"
        DSUN_UI_FONT_BODY_PX=8
        DSUN_UI_FONT_TITLE_PX=12)
    target_compile_definitions(dsun PRIVATE WITH_SDL3)
    target_link_libraries(dsun PRIVATE platform_sdl3)

    # offscreen palette-shader check; skips (77) without a usable GPU device
    add_executable(test_gpu_shader tests/test_gpu_shader.c)
    target_link_libraries(test_gpu_shader PRIVATE platform_sdl3_shaders
                          SDL3::SDL3)
    add_test(NAME gpu_shader COMMAND test_gpu_shader)
    set_tests_properties(gpu_shader PROPERTIES SKIP_RETURN_CODE 77)

    # display-list renderer: images, borders, text and clipping at 1:1
    add_executable(test_gpu_ui tests/test_gpu_ui.c)
    target_include_directories(test_gpu_ui PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/platform/sdl3)
    target_link_libraries(test_gpu_ui PRIVATE platform_sdl3)
    add_test(NAME gpu_ui COMMAND test_gpu_ui)
    set_tests_properties(gpu_ui PROPERTIES SKIP_RETURN_CODE 77)

    # desktop present path: forced GPU smoke + GPU/renderer pixel parity.
    # Both skip (77) when the machine has no usable GPU or renderer.
    add_test(NAME gpu_smoke
             COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_gpu_smoke.sh
                     $<TARGET_FILE:dsun>)
    set_tests_properties(gpu_smoke PROPERTIES SKIP_RETURN_CODE 77)
    add_test(NAME gpu_parity
             COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_gpu_parity.sh
                     $<TARGET_FILE:dsun>)
    set_tests_properties(gpu_parity PROPERTIES SKIP_RETURN_CODE 77)
    add_test(NAME gpu_ui_parity
             COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_gpu_parity.sh
                     $<TARGET_FILE:dsun> ui)
    set_tests_properties(gpu_ui_parity PROPERTIES SKIP_RETURN_CODE 77)
    add_test(NAME gpu_inventory_parity
             COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_gpu_parity.sh
                     $<TARGET_FILE:dsun> inventory)
    set_tests_properties(gpu_inventory_parity PROPERTIES SKIP_RETURN_CODE 77)
    add_test(NAME gpu_text
             COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_gpu_text.sh
                     $<TARGET_FILE:dsun>)
    set_tests_properties(gpu_text PROPERTIES SKIP_RETURN_CODE 77)
    add_test(NAME gpu_hud_parity
             COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_gpu_parity.sh
                     $<TARGET_FILE:dsun> fight)
    set_tests_properties(gpu_hud_parity PROPERTIES SKIP_RETURN_CODE 77)
    add_test(NAME gpu_party_parity
             COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_gpu_parity.sh
                     $<TARGET_FILE:dsun> party)
    set_tests_properties(gpu_party_parity PROPERTIES SKIP_RETURN_CODE 77)
    add_test(NAME gpu_party_spells_parity
             COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_gpu_parity.sh
                     $<TARGET_FILE:dsun> party_spells)
    set_tests_properties(gpu_party_spells_parity PROPERTIES SKIP_RETURN_CODE 77)
    add_test(NAME gpu_party_skills_parity
             COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_gpu_parity.sh
                     $<TARGET_FILE:dsun> party_skills)
    set_tests_properties(gpu_party_skills_parity PROPERTIES SKIP_RETURN_CODE 77)
    add_test(NAME gpu_resize_parity
             COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_gpu_parity.sh
                     $<TARGET_FILE:dsun> resize)
    set_tests_properties(gpu_resize_parity PROPERTIES SKIP_RETURN_CODE 77)
endif()

# Tests use assert() as their checking mechanism, and several also rely on
# side effects of calls made inside assert() (e.g. Clay_Initialize(),
# gpl_font_bind()). A Release build defines NDEBUG, which strips assert()
# entirely: the checks vanish and the side-effectful calls are optimised
# away, so the tests crash or pass vacuously. Keep asserts live for every
# test_* target regardless of build type; the library and apps stay
# optimised. This gives them the same semantics as a Debug build.
get_property(_all_tgts DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(tgt ${_all_tgts})
    if(tgt MATCHES "^test_")
        target_compile_options(${tgt} PRIVATE -UNDEBUG)
    endif()
endforeach()
