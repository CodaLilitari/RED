# Derive the importer's small stock pickup catalog from RED's edition-specific data.
# No game install or working-directory-dependent lookup at runtime.
foreach(game IN ITEMS master mots)
  set(catalog "${CMAKE_CURRENT_SOURCE_DIR}/../../data/${game}.tpl")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${catalog}")
  file(STRINGS "${catalog}" rows REGEX "^(_powerup|_cpowerup|strifle|crossbow|detonator|bactatank|shieldrecharge|energycell|healthpack) +")
  list(JOIN rows "\n" pickup_rows)
  configure_file(src/assets/jo_ja_stock_rows.in "${CMAKE_CURRENT_BINARY_DIR}/${game}_pickup_rows.inc" @ONLY)
endforeach()

add_library(sed_core
  src/level/campaign_contracts.cpp
  src/assets/raven_bsp.cpp
  src/assets/raven_lightmap.cpp
  src/assets/raven_visibility.cpp
  src/assets/jo_ja_stock_pickups.cpp
  src/assets/jo_ja_import.cpp
  src/assets/jo_ja_projectile_audit.cpp
  src/assets/jo_ja_player_clip.cpp
  src/assets/jo_ja_hybrid_geometry.cpp
  src/assets/jo_ja_hybrid_validation.cpp
  src/assets/jo_ja_structural_planes.cpp
  src/assets/jo_ja_residual_mesh.cpp
  src/assets/jo_ja_lightmap_refine.cpp
  src/assets/model_mesh_optimize.cpp
  src/assets/runtime_archive.cpp
  src/math_utils.cpp
  src/float_chars.cpp
  src/geometry.cpp
  src/level/build.cpp
  src/level/cleave.cpp
  src/level/clipboard.cpp
  src/level/cog_bindings.cpp
  src/level/cog_logical_bindings.cpp
  src/level/cog_lowering.cpp
  src/level/cog_retail_lints.cpp
  src/level/spatial_selection.cpp
  src/level/arch_validation.cpp
  src/level/arch_authoring.cpp
  src/level/dynamic_vertex_colors.cpp
  src/level/workbench.cpp
  src/level/vertex_position.cpp
  src/level/package.cpp
  src/level/dependencies.cpp
  src/level/dependency_references.cpp
  src/level/game_launch.cpp
  src/level/overview.cpp
  src/level/portal_routes.cpp
  src/level/progression_routes.cpp
  src/render/software_snapshot.cpp
  src/render/snapshot_things.cpp
  src/update/updater.cpp
  src/level/connected_surface_uv.cpp
  src/level/edit.cpp
  src/level/extrude_contained_ring.cpp
  src/level/geometry.cpp
  src/level/surface_flag_repair.cpp
  src/level/surface_validation.cpp
  src/level/grid_alignment.cpp
  src/level/uv_edge_align.cpp
  src/level/sector_carve_tools.cpp
  src/level/sealed_seams.cpp
  src/level/seam_conform.cpp
  src/level/shared_openings.cpp
  src/level/ride_audit.cpp
  src/level/outdoor_windows.cpp
  src/level/road_builder.cpp
  src/level/race_assistants.cpp
  src/level/recipes.cpp
  src/level/sector_import_export.cpp
  src/level/model_sector_clip.cpp
  src/level/architectural_relief.cpp
  src/level/prefab.cpp
  src/level/assembly_preset.cpp
  src/level/linked_prefabs.cpp
  src/level/csg_sectors.cpp
  src/level/workspace_sets.cpp
  src/level/terrain_water_tools.cpp
  src/level/spline_corridor.cpp
  src/level/sector_bevel.cpp
  src/level/enclosed_structure_cuts.cpp
  src/level/water_fill_solver.cpp
  src/level/wall_patch_simplify.cpp
  src/level/fall_damage.cpp
  src/level/geometry_accelerators.cpp
  src/level/level_health_metrics.cpp
  src/level/craft_audit.cpp
  src/level/statistics.cpp
  src/level/semantic_preview.cpp
  src/level/fan_degeneracies.cpp
  src/level/dxf_import.cpp
  src/plugins/jed_plugin_bridge.cpp
  src/plugins/jed_plugin_host.cpp
  src/plugins/plugin_binary.cpp
  src/level/component_rebuild.cpp
  src/level/door.cpp
  src/level/gameplay_assistants.cpp
  src/level/geosith_gameplay_assistants.cpp
  src/level/panel_switch.cpp
  src/level/arch_lighting.cpp
  src/level/mots_jk_lighting.cpp
  src/level/arch_lighting_clipboard.cpp
  src/level/lighting.cpp
  src/level/lighting_layers.cpp
  src/level/ray_lighting.cpp
  src/level/ray_lighting_resources.cpp
  src/level/light_limits.cpp
  src/level/project_defaults.cpp
  src/level/merge.cpp
  src/level/mirror.cpp
  src/level/shadow_cuts.cpp
  src/level/thing.cpp
  src/level/render_budget.cpp
  src/level/thing_light_budget.cpp
  src/level/thing_census.cpp
  src/level/thing_frames.cpp
  src/level/recipe_requests.cpp
  src/level/transform.cpp
  src/level/uv.cpp
  src/level/surface_texture_bake.cpp
  src/level/lightmap_mat_bake.cpp
  src/editor/uv_promotion.cpp
  src/editor/level_backup.cpp
  src/editor/native_model_session.cpp
  src/assets/3do.cpp
  src/assets/native_model_document.cpp
  src/assets/model_collision_compare.cpp
  src/assets/model_lighting.cpp
  src/assets/model_parsec_lint.cpp
  src/assets/model_topology_tools.cpp
  src/assets/model_builder_ops.cpp
  src/assets/cmp.cpp
  src/assets/asc.cpp
  src/assets/df2jk.cpp
  src/assets/episode.cpp
  src/assets/cog_script.cpp
  src/assets/cog_schema.cpp
  src/assets/cog_preflight.cpp
  src/assets/cog_compiler.cpp
  src/assets/cog_runtime.cpp
  src/assets/runtime_cog_trace.cpp
  src/assets/holocron_interop.cpp
  src/assets/model_hierarchy.cpp
  src/assets/cog_template_library.cpp
  src/assets/gob.cpp
  src/assets/source_lights.cpp
  src/assets/sed_extensions.cpp
  src/assets/indy_wv.cpp
  src/assets/jed.cpp
  src/assets/jkl.cpp
  src/assets/jkl_structure.cpp
  src/assets/key.cpp
  src/assets/dxf.cpp
  src/assets/items_dat.cpp
  src/assets/jlh.cpp
  src/assets/lev.cpp
    src/assets/mat.cpp
    src/assets/mat_write.cpp
    src/assets/mat_recipe.cpp
    src/assets/obj_import.cpp
    src/assets/gltf_import.cpp
    src/assets/jpeg_decode.cpp
    src/assets/png_decode.cpp
    src/assets/material_dimensions.cpp
  src/assets/models_dat.cpp
  src/assets/par.cpp
  src/assets/pup.cpp
  src/assets/resource_locator.cpp
  src/assets/sed.cpp
  src/assets/static_resources.cpp
  src/assets/snd.cpp
  src/assets/spr.cpp
  src/assets/string_table.cpp
  src/assets/tpl.cpp
  src/assets/template_provenance.cpp
  src/assets/mat_palette_check.cpp
  src/assets/jkgm_pbr.cpp
  src/assets/wav.cpp
  src/assets/model_articulation_tools.cpp
  src/assets/par_authoring.cpp
  src/assets/gltf_level_export.cpp
  src/level/lighting_loss_cuts.cpp
  src/level/cog_wiring_overlay.cpp
  src/level/surface_shell_tools.cpp
  src/level/uv_chain_stitch.cpp
  src/assets/model_uv_projection.cpp
  src/level/scatter_and_arrays.cpp
  src/level/parity_gap_builders.cpp
  src/level/static_thing_and_headroom.cpp
  src/level/finite_lighting_states.cpp
  src/level/mission_script_recipes.cpp
  src/level/retail_and_portal_hygiene.cpp
  src/level/sky_panorama_tools.cpp
  src/level/engine_profile.cpp
  src/level/engine_budget_audit.cpp
  src/level/jkweb_bundle.cpp
  src/level/gameplay_sight_and_water_rays.cpp
  src/level/player_view_audit.cpp
  src/level/player_view_scene.cpp
  src/level/level_fog.cpp
  src/level/level_fog_scaffold.cpp
  src/level/coop_audit.cpp
  src/level/mp_flow_audit.cpp
  src/level/openjkdf2_verify.cpp
  src/level/spatial_audio_tools.cpp
  src/level/structural_diff.cpp
  src/render/floorplan_export.cpp
  src/assets/thing_resize_variant.cpp
  src/level.cpp
  src/values.cpp
)

target_include_directories(sed_core
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

target_compile_features(sed_core PUBLIC cxx_std_20)

target_include_directories(sed_core PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")

foreach(import_contract IN ITEMS raven_bsp jo_ja_projectile_audit jo_ja_import jo_ja_residual_mesh jo_ja_lightmap_refine model_mesh_optimize jo_ja_hybrid_geometry jo_ja_hybrid_validation jo_ja_structural_planes)
  add_executable(sed_${import_contract}_tests tests/assets/${import_contract}_tests.cpp)
  target_link_libraries(sed_${import_contract}_tests PRIVATE sed_core)
  add_test(NAME sed_${import_contract} COMMAND sed_${import_contract}_tests)
  set_tests_properties(sed_${import_contract} PROPERTIES LABELS "unit;assets;import" TIMEOUT 60)
endforeach()

add_executable(sed_semantic_preview_core_tests
  tests/level/semantic_preview_tests.cpp
)
target_link_libraries(sed_semantic_preview_core_tests PRIVATE sed_core)
add_test(NAME sed_semantic_preview_core COMMAND sed_semantic_preview_core_tests)
set_tests_properties(sed_semantic_preview_core PROPERTIES
  LABELS "unit;domain;contracts" TIMEOUT 30)

if(MSVC)
  # Fix parallel compilation PDB contention (C1041) in this environment.
  target_compile_options(sed_core PRIVATE /FS)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang|AppleClang)$")
  # Geometric error bounds and symmetric predicates depend on separately
  # rounded source expressions. Explicit std::fma calls remain fused. Keep
  # this public because vector math and predicates also live in headers.
  target_compile_options(sed_core PUBLIC -ffp-contract=off)
endif()

add_executable(sed_core_tests
  tests/test_main.cpp
  tests/geometry/geometry_math_tests.cpp
  tests/level/level_tests.cpp
  tests/level/level_geometry_tests.cpp
  tests/level/level_lighting_tests.cpp
  tests/level/lighting_layers_tests.cpp
  tests/level/prefab_csg_workspace_tests.cpp
  tests/level/terrain_geometry_accelerators_tests.cpp
  tests/assets/lints_mat_topology_tests.cpp
  tests/level/interop_metrics_cutscene_tests.cpp
  tests/level/light_limits_tests.cpp
  tests/level/level_picking_tests.cpp
  tests/level/level_adjoin_tests.cpp
  tests/level/level_build_tests.cpp
  tests/level/level_extrude_tests.cpp
  tests/level/extrude_collinear_support_tests.cpp
  tests/level/extrude_contained_ring_tests.cpp
  tests/level/extrude_arrangement_registry_tests.cpp
  tests/level/level_closure_contract_tests.cpp
  tests/level/level_cleave_tests.cpp
  tests/level/cleave_subdivided_portal_tests.cpp
  tests/level/level_connect_contract_tests.cpp
  tests/level/level_cog_reference_tests.cpp
  tests/level/cog_binding_tests.cpp
  tests/level/cog_logical_bindings_tests.cpp
  tests/level/cog_mutation_tests.cpp
  tests/level/spatial_selection_tests.cpp
  tests/level/dynamic_vertex_color_tests.cpp
  tests/level/workbench_tests.cpp
  tests/level/vertex_position_tests.cpp
  tests/level/package_tests.cpp
  tests/level/overview_tests.cpp
  tests/render/software_snapshot_tests.cpp
  tests/render/snapshot_things_tests.cpp
  tests/render/snapshot_geometry_tests.cpp
  tests/update/updater_tests.cpp
  tests/level/arch_validation_tests.cpp
  tests/level/arch_authoring_tests.cpp
  tests/level/level_clipboard_tests.cpp
  tests/level/level_edit_tests.cpp
  tests/level/level_merge_tests.cpp
  tests/level/level_surface_merge_uv_tests.cpp
  tests/level/level_thing_tests.cpp
  tests/level/thing_frames_tests.cpp
  tests/level/recipe_requests_tests.cpp
  tests/level/level_transform_tests.cpp
  tests/level/connected_surface_uv_tests.cpp
  tests/level/surface_extrude_uv_regression_tests.cpp
  tests/level/level_uv_tests.cpp
  tests/level/level_layers_tests.cpp
  tests/editor/editor_tests.cpp
  tests/editor/level_backup_tests.cpp
  tests/level/surface_angle_tests.cpp
  tests/level/shape_tpl_remove_tests.cpp
  tests/level/surface_flag_repair_tests.cpp
  tests/level/sealed_seam_tests.cpp
  tests/level/seam_conform_tests.cpp
  tests/level/mirror_tests.cpp
  tests/level/shadow_cuts_tests.cpp
  tests/level/light_baker_features_tests.cpp
  tests/level/recipes_tests.cpp
  tests/level/render_budget_tests.cpp
  tests/level/prefab_tests.cpp
  tests/level/statistics_tests.cpp
  tests/level/fan_degeneracy_tests.cpp
  tests/assets/dxf_tests.cpp
  tests/plugins/jed_plugin_bridge_tests.cpp
  tests/plugins/jed_plugin_host_tests.cpp
  tests/level/component_rebuild_tests.cpp
  tests/level/make_door_tests.cpp
  tests/level/gameplay_assistants_tests.cpp
  tests/editor/pending_cog_import_tests.cpp
  tests/text/text_tests.cpp
  tests/text/float_chars_tests.cpp
  tests/binary_reader_tests.cpp
  tests/assets/jkl_level_tests.cpp
  tests/assets/jkl_structure_tests.cpp
  tests/assets/jkl_template_closure_tests.cpp
  tests/assets/arch_lighting_tests.cpp
  tests/level/arch_lighting_clipboard_tests.cpp
  tests/level/arch_preview_tests.cpp
  tests/assets/jkl_save_tests.cpp
  tests/assets/jkl_preservation_parity_tests.cpp
  tests/assets/jkl_sound_preload_tests.cpp
  tests/assets/jkl_resource_list_tests.cpp
  tests/assets/jkl_export_transaction_tests.cpp
  tests/assets/jkl_geo_preservation_tests.cpp
  tests/assets/jkl_legacy_frame_tests.cpp
  tests/assets/source_light_metadata_tests.cpp
    tests/assets/sed_extension_tests.cpp
  tests/assets/ndy_save_tests.cpp
  tests/assets/jed_level_tests.cpp
  tests/assets/sed_level_tests.cpp
  tests/assets/model3do_tests.cpp
  tests/assets/model3do_writer_tests.cpp
  tests/assets/mat_transparency_tests.cpp
  tests/assets/key_tests.cpp
  tests/assets/tpl_tests.cpp
  tests/assets/items_dat_tests.cpp
  tests/assets/mat_cmp_tests.cpp
  tests/assets/models_dat_tests.cpp
  tests/assets/par_tests.cpp
  tests/assets/pup_tests.cpp
  tests/assets/resource_locator_disk_tests.cpp
  tests/assets/resource_locator_bounded_read_tests.cpp
  tests/assets/resource_stream_failure_tests.cpp
  tests/assets/resource_locator_sharing_tests.cpp
  tests/assets/resource_locator_overlay_tests.cpp
  tests/assets/cog_script_tests.cpp
  tests/assets/cog_schema_tests.cpp
  tests/assets/cog_preflight_tests.cpp
  tests/assets/cog_compiler_tests.cpp
  tests/assets/cog_runtime_tests.cpp
  tests/assets/swoop_race_script_tests.cpp
  tests/assets/model_hierarchy_tests.cpp
  tests/assets/cog_template_library_tests.cpp
  tests/assets/cog_template_multiplayer_tests.cpp
  tests/assets/snd_tests.cpp
  tests/assets/string_table_tests.cpp
  tests/assets/spr_tests.cpp
  tests/assets/gob_tests.cpp
  tests/assets/asset_writer_tests.cpp
  tests/assets/obj_import_tests.cpp
  tests/assets/gltf_import_tests.cpp
  tests/assets/jpeg_tests.cpp
  tests/assets/indy_wv_tests.cpp
  tests/assets/jlh_tests.cpp
  tests/assets/df2jk_tests.cpp
  tests/assets/episode_tests.cpp
  tests/assets/asc_tests.cpp
  tests/assets/lev_tests.cpp
  tests/assets/wav_tests.cpp
)
target_link_libraries(sed_core_tests PRIVATE sed_core)
target_include_directories(sed_core_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)

if(MSVC)
  target_compile_options(sed_core_tests PRIVATE /FS)
endif()

add_test(NAME sed_core_tests COMMAND sed_core_tests)
add_test(NAME sed_cog_compiler_tests COMMAND sed_core_tests --cog-compiler)
add_test(NAME sed_cog_runtime_tests COMMAND sed_core_tests --cog-runtime)
add_test(NAME sed_swoop_race_script_tests COMMAND sed_core_tests --swoop-race-script)
add_test(NAME sed_gameplay_assistants_tests COMMAND sed_core_tests --gameplay-assistants)
add_executable(sed_panel_switch_tests tests/level/panel_switch_tests.cpp)
target_include_directories(sed_panel_switch_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_link_libraries(sed_panel_switch_tests PRIVATE sed_core)
add_test(NAME sed_panel_switch COMMAND sed_panel_switch_tests)
add_test(NAME sed_model_hierarchy_tests COMMAND sed_core_tests --model-hierarchy)
add_test(NAME sed_cog_template_library_tests COMMAND sed_core_tests --cog-template-library)
add_test(NAME sed_cog_template_multiplayer_tests COMMAND sed_core_tests --cog-template-multiplayer)
add_test(NAME sed_jkl_structure_tests COMMAND sed_core_tests --jkl-structure)
add_test(NAME sed_jkl_sound_preload_tests COMMAND sed_core_tests --jkl-sound-preloads)
add_test(NAME sed_jkl_resource_list_tests COMMAND sed_core_tests --jkl-resource-lists)
add_test(NAME sed_jkl_template_closure_tests COMMAND sed_core_tests --jkl-template-closure)
add_test(NAME sed_light_limits_tests COMMAND sed_core_tests --light-limits)
add_test(NAME sed_sealed_seam_tests COMMAND sed_core_tests --sealed-seams)
add_test(NAME sed_seam_conform_tests COMMAND sed_core_tests --seam-conform)
add_test(NAME sed_pending_cog_import_tests
  COMMAND sed_core_tests --pending-cog-import)
add_test(NAME sed_core_legacy_tools
  COMMAND sed_core_tests --legacy-tools)
add_test(NAME sed_thing_frames_tests
  COMMAND sed_core_tests --thing-frames)
add_test(NAME sed_core_recipe_operations
  COMMAND sed_core_tests --recipe-operations)
add_test(NAME sed_arch_preview_tests
  COMMAND sed_core_tests --arch-preview)
set(SED_REPO_ROOT "${CMAKE_SOURCE_DIR}")
set(SED_CORE_TEST_TEMP_ROOT "${CMAKE_BINARY_DIR}/test-temp/core")
file(MAKE_DIRECTORY "${SED_CORE_TEST_TEMP_ROOT}")
set_tests_properties(sed_core_tests PROPERTIES
  ENVIRONMENT "TMPDIR=${SED_CORE_TEST_TEMP_ROOT};TEMP=${SED_CORE_TEST_TEMP_ROOT};TMP=${SED_CORE_TEST_TEMP_ROOT}"
  LABELS "unit;module;domain;integration"
  TIMEOUT 300
  WORKING_DIRECTORY "${SED_REPO_ROOT}"
)
set_tests_properties(sed_jkl_structure_tests sed_jkl_sound_preload_tests sed_jkl_resource_list_tests sed_jkl_template_closure_tests sed_sealed_seam_tests sed_seam_conform_tests sed_light_limits_tests PROPERTIES
  LABELS "unit;domain;contracts"
  TIMEOUT 30
  WORKING_DIRECTORY "${SED_REPO_ROOT}"
)
set_tests_properties(sed_pending_cog_import_tests PROPERTIES
  ENVIRONMENT "TMPDIR=${SED_CORE_TEST_TEMP_ROOT};TEMP=${SED_CORE_TEST_TEMP_ROOT};TMP=${SED_CORE_TEST_TEMP_ROOT}"
  LABELS "unit;domain;integration"
  TIMEOUT 30
  WORKING_DIRECTORY "${SED_REPO_ROOT}"
)
set_tests_properties(sed_core_legacy_tools PROPERTIES
  ENVIRONMENT "TMPDIR=${SED_CORE_TEST_TEMP_ROOT};TEMP=${SED_CORE_TEST_TEMP_ROOT};TMP=${SED_CORE_TEST_TEMP_ROOT}"
  LABELS "unit;domain"
  TIMEOUT 30
  WORKING_DIRECTORY "${SED_REPO_ROOT}"
)
set_tests_properties(sed_thing_frames_tests PROPERTIES
  ENVIRONMENT "TMPDIR=${SED_CORE_TEST_TEMP_ROOT};TEMP=${SED_CORE_TEST_TEMP_ROOT};TMP=${SED_CORE_TEST_TEMP_ROOT}"
  LABELS "unit;domain"
  TIMEOUT 30
  WORKING_DIRECTORY "${SED_REPO_ROOT}"
)
set_tests_properties(sed_core_recipe_operations PROPERTIES
  ENVIRONMENT "TMPDIR=${SED_CORE_TEST_TEMP_ROOT};TEMP=${SED_CORE_TEST_TEMP_ROOT};TMP=${SED_CORE_TEST_TEMP_ROOT}"
  LABELS "unit;domain"
  TIMEOUT 30
  WORKING_DIRECTORY "${SED_REPO_ROOT}"
)
set_tests_properties(sed_arch_preview_tests PROPERTIES
  ENVIRONMENT "TMPDIR=${SED_CORE_TEST_TEMP_ROOT};TEMP=${SED_CORE_TEST_TEMP_ROOT};TMP=${SED_CORE_TEST_TEMP_ROOT}"
  LABELS "unit;domain"
  TIMEOUT 30
  WORKING_DIRECTORY "${SED_REPO_ROOT}"
)

add_executable(sed_document_allocation_tests tests/editor/document_allocation_tests.cpp)
target_link_libraries(sed_document_allocation_tests PRIVATE sed_core)
target_include_directories(sed_document_allocation_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
if(MSVC)
  target_compile_options(sed_document_allocation_tests PRIVATE /FS)
endif()
add_test(NAME sed_document_allocation_tests COMMAND sed_document_allocation_tests)
set_tests_properties(sed_document_allocation_tests PROPERTIES
  LABELS "unit;domain;allocation"
  TIMEOUT 300
  WORKING_DIRECTORY "${SED_REPO_ROOT}"
)

# Isolated processes retain coverage of allocation failures that previously
# invoked std::terminate through false noexcept contracts.
foreach(contract_mode IN ITEMS template-find template-field frame-parse frame-get frame-default-get surface-ref pup-parse)
  string(REPLACE "-" "_" contract_name "${contract_mode}")
  add_test(NAME "sed_allocation_contract_${contract_name}"
    COMMAND sed_document_allocation_tests "--${contract_mode}-fault")
  set_tests_properties("sed_allocation_contract_${contract_name}" PROPERTIES
    LABELS "unit;module;allocation"
    TIMEOUT 30
    WORKING_DIRECTORY "${SED_REPO_ROOT}"
  )
endforeach()

add_executable(sed_frame_transform_allocation_tests tests/level/frame_transform_allocation_tests.cpp)
target_link_libraries(sed_frame_transform_allocation_tests PRIVATE sed_core)
target_include_directories(sed_frame_transform_allocation_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
if(MSVC)
  target_compile_options(sed_frame_transform_allocation_tests PRIVATE /FS)
endif()
foreach(frame_mode IN ITEMS translate-things translate-frames rotate-frames scale-frames flip-frames)
  string(REPLACE "-" "_" frame_test_name "${frame_mode}")
  add_test(NAME "sed_frame_allocation_${frame_test_name}"
    COMMAND sed_frame_transform_allocation_tests "${frame_mode}")
  set_tests_properties("sed_frame_allocation_${frame_test_name}" PROPERTIES
    LABELS "unit;module;allocation"
    TIMEOUT 30
    WORKING_DIRECTORY "${SED_REPO_ROOT}"
  )
endforeach()

add_executable(sed_geometry_transform_allocation_tests tests/level/geometry_transform_allocation_tests.cpp)
target_link_libraries(sed_geometry_transform_allocation_tests PRIVATE sed_core)
target_include_directories(sed_geometry_transform_allocation_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
if(MSVC)
  target_compile_options(sed_geometry_transform_allocation_tests PRIVATE /FS)
endif()
foreach(geometry_transform_mode IN ITEMS recalc translate-sectors translate-surfaces translate-edges translate-vertices
    rotate-sectors rotate-surfaces rotate-edges scale-sectors-textures scale-surfaces-textures flip-sectors-axis
    flip-sectors-plane duplicate-sector)
  add_test(NAME "sed_geometry_transform_allocation_${geometry_transform_mode}"
    COMMAND sed_geometry_transform_allocation_tests "${geometry_transform_mode}")
  set_tests_properties("sed_geometry_transform_allocation_${geometry_transform_mode}" PROPERTIES
    LABELS "unit;module;allocation"
    TIMEOUT 60
    WORKING_DIRECTORY "${SED_REPO_ROOT}"
  )
endforeach()

add_executable(sed_cleave_allocation_tests tests/level/cleave_allocation_tests.cpp)
target_link_libraries(sed_cleave_allocation_tests PRIVATE sed_core)
target_include_directories(sed_cleave_allocation_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
if(MSVC)
  target_compile_options(sed_cleave_allocation_tests PRIVATE /FS)
endif()
foreach(cleave_mode IN ITEMS surface edge sector batch bounded-batch join knife-keep knife-cut copy-adjoin-params merge-mirrored auto-adjoin join-batch diagnostic-boundary receiver-payload)
  add_test(NAME "sed_cleave_allocation_${cleave_mode}"
    COMMAND sed_cleave_allocation_tests "${cleave_mode}")
  set_tests_properties("sed_cleave_allocation_${cleave_mode}" PROPERTIES
    LABELS "unit;module;allocation"
    TIMEOUT 60
    WORKING_DIRECTORY "${SED_REPO_ROOT}"
  )
endforeach()

add_executable(sed_mat_allocation_tests tests/assets/mat_allocation_tests.cpp)
target_link_libraries(sed_mat_allocation_tests PRIVATE sed_core)
target_include_directories(sed_mat_allocation_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
if(MSVC)
  target_compile_options(sed_mat_allocation_tests PRIVATE /FS)
endif()
foreach(mat_mode IN ITEMS cel-count mipmap-count)
  string(REPLACE "-" "_" mat_test_name "${mat_mode}")
  add_test(NAME "sed_mat_allocation_${mat_test_name}"
    COMMAND sed_mat_allocation_tests "${mat_mode}")
  set_tests_properties("sed_mat_allocation_${mat_test_name}" PROPERTIES
    LABELS "unit;module;allocation"
    TIMEOUT 30
    WORKING_DIRECTORY "${SED_REPO_ROOT}"
  )
endforeach()

add_executable(sed_extrude_allocation_tests tests/level/extrude_allocation_tests.cpp)
target_link_libraries(sed_extrude_allocation_tests PRIVATE sed_core)
target_include_directories(sed_extrude_allocation_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
if(MSVC)
  target_compile_options(sed_extrude_allocation_tests PRIVATE /FS)
endif()
foreach(extrude_mode IN ITEMS wire solid bounds source-cut commit expand inset rounded-expand)
  add_test(NAME "sed_extrude_allocation_${extrude_mode}"
    COMMAND sed_extrude_allocation_tests "${extrude_mode}")
  set_tests_properties("sed_extrude_allocation_${extrude_mode}" PROPERTIES
    LABELS "unit;module;allocation"
    TIMEOUT 60
    WORKING_DIRECTORY "${SED_REPO_ROOT}"
  )
endforeach()

add_executable(sed_native_model_document_tests tests/assets/native_model_document_tests.cpp)
target_link_libraries(sed_native_model_document_tests PRIVATE sed_core)
add_test(NAME sed_native_model_document_tests COMMAND sed_native_model_document_tests)
set_tests_properties(sed_native_model_document_tests PROPERTIES LABELS "unit;module;assets" TIMEOUT 60)

add_executable(sed_model_collision_compare_tests tests/assets/model_collision_compare_tests.cpp)
target_link_libraries(sed_model_collision_compare_tests PRIVATE sed_core)
add_test(NAME sed_model_collision_compare_tests COMMAND sed_model_collision_compare_tests)
set_tests_properties(sed_model_collision_compare_tests PROPERTIES LABELS "unit;module;assets" TIMEOUT 60)

add_executable(sed_native_model_session_tests tests/editor/native_model_session_tests.cpp)
target_link_libraries(sed_native_model_session_tests PRIVATE sed_core)
add_test(NAME sed_native_model_session_tests COMMAND sed_native_model_session_tests)
set_tests_properties(sed_native_model_session_tests PROPERTIES LABELS "unit;module;editor;assets" TIMEOUT 60)

add_executable(sed_model_lighting_tests tests/assets/model_lighting_tests.cpp)
target_link_libraries(sed_model_lighting_tests PRIVATE sed_core)
target_include_directories(sed_model_lighting_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
if(MSVC)
  target_compile_options(sed_model_lighting_tests PRIVATE /FS)
endif()
add_test(NAME sed_model_lighting_tests COMMAND sed_model_lighting_tests)
set_tests_properties(sed_model_lighting_tests PROPERTIES
  LABELS "unit;module;assets;lighting"
  TIMEOUT 60
  WORKING_DIRECTORY "${SED_REPO_ROOT}"
)

add_executable(sed_mots_jk_lighting_tests tests/level/mots_jk_lighting_tests.cpp)
target_link_libraries(sed_mots_jk_lighting_tests PRIVATE sed_core)
target_include_directories(sed_mots_jk_lighting_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
if(MSVC)
  target_compile_options(sed_mots_jk_lighting_tests PRIVATE /FS)
endif()
add_test(NAME sed_mots_jk_lighting_tests COMMAND sed_mots_jk_lighting_tests)
set_tests_properties(sed_mots_jk_lighting_tests PROPERTIES
  LABELS "unit;module;level;lighting"
  TIMEOUT 60
  WORKING_DIRECTORY "${SED_REPO_ROOT}"
)

add_executable(sed_portal_routes_tests tests/level/portal_routes_tests.cpp)
target_link_libraries(sed_portal_routes_tests PRIVATE sed_core)
add_test(NAME sed_portal_routes COMMAND sed_portal_routes_tests)
set_tests_properties(sed_portal_routes PROPERTIES LABELS "unit;level" TIMEOUT 60)

add_executable(sed_dependency_tests tests/level/dependency_tests.cpp)
target_link_libraries(sed_dependency_tests PRIVATE sed_core)
target_compile_features(sed_dependency_tests PRIVATE cxx_std_20)
add_test(NAME sed_dependencies COMMAND sed_dependency_tests)
set_tests_properties(sed_dependencies PROPERTIES LABELS "unit;module;resources" TIMEOUT 60)

add_executable(sed_core_archive_admission_tests tests/assets/archive_admission_tests.cpp)
target_include_directories(sed_core_archive_admission_tests PRIVATE include)
target_compile_features(sed_core_archive_admission_tests PRIVATE cxx_std_20)
add_test(NAME sed_core_archive_admission COMMAND sed_core_archive_admission_tests)
set_tests_properties(sed_core_archive_admission PROPERTIES LABELS "unit;module;resources" TIMEOUT 30)

if(SED_BUILD_FUZZERS)
  if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang" OR MSVC)
    message(FATAL_ERROR
      "SED_BUILD_FUZZERS currently requires the Clang GNU-style driver "
      "so libFuzzer, AddressSanitizer, and UndefinedBehaviorSanitizer use "
      "one verified flag set.")
  endif()

  # Build a focused, fully instrumented codec rather than linking the ordinary
  # sed_core archive: otherwise most of the parser would remain unsanitized
  # and unrelated editor geometry would make each fuzz iteration/build larger.
  add_executable(sed_file_fuzzer
    fuzz/sed_file_fuzzer.cpp
    src/assets/sed.cpp
    src/level.cpp
    src/math_utils.cpp
  )
  target_include_directories(sed_file_fuzzer PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
  )
  target_compile_features(sed_file_fuzzer PRIVATE cxx_std_20)
  target_compile_options(sed_file_fuzzer PRIVATE
    -O1
    -fsanitize=fuzzer,address,undefined
    -fno-sanitize-recover=undefined
    -fno-omit-frame-pointer
  )
  target_link_options(sed_file_fuzzer PRIVATE
    -fsanitize=fuzzer,address,undefined
    -fno-sanitize-recover=undefined
    -fno-omit-frame-pointer
  )
endif()

add_executable(sed_core_runtime_archive_tests tests/assets/runtime_archive_tests.cpp)
add_executable(sed_model_cross_reader_tests tests/assets/model_cross_reader_tests.cpp)
target_link_libraries(sed_model_cross_reader_tests PRIVATE sed_core)
add_test(NAME sed_model_cross_reader COMMAND sed_model_cross_reader_tests)
set_tests_properties(sed_model_cross_reader PROPERTIES LABELS "unit;module;resources" TIMEOUT 30)
target_link_libraries(sed_core_runtime_archive_tests PRIVATE sed_core)
add_test(NAME sed_core_runtime_archive COMMAND sed_core_runtime_archive_tests)
set_tests_properties(sed_core_runtime_archive PROPERTIES LABELS "unit;module;resources" TIMEOUT 30)

add_executable(sed_core_ray_lighting_tests tests/level/ray_lighting_tests.cpp)
target_link_libraries(sed_core_ray_lighting_tests PRIVATE sed_core)
add_test(NAME sed_core_ray_lighting COMMAND sed_core_ray_lighting_tests)
set_tests_properties(sed_core_ray_lighting PROPERTIES LABELS "unit;module;lighting" TIMEOUT 60)

add_executable(sed_ray_lighting_resources_tests tests/level/ray_lighting_resources_tests.cpp)
target_link_libraries(sed_ray_lighting_resources_tests PRIVATE sed_core)
add_test(NAME sed_ray_lighting_resources COMMAND sed_ray_lighting_resources_tests)
set_tests_properties(sed_ray_lighting_resources PROPERTIES LABELS "unit;module;lighting" TIMEOUT 60)

add_executable(sed_campaign_contract_tests tests/level/campaign_contracts_tests.cpp)
target_link_libraries(sed_campaign_contract_tests PRIVATE sed_core)
add_test(NAME sed_campaign_contracts COMMAND sed_campaign_contract_tests)
set_tests_properties(sed_campaign_contracts PROPERTIES LABELS "unit;level;contracts" TIMEOUT 60)

add_executable(sed_progression_routes_tests tests/level/progression_routes_tests.cpp)
target_link_libraries(sed_progression_routes_tests PRIVATE sed_core)
add_test(NAME sed_progression_routes COMMAND sed_progression_routes_tests)
set_tests_properties(sed_progression_routes PROPERTIES LABELS "unit;level" TIMEOUT 60)

add_executable(sed_lumen_primitives_tests tests/level/lumen_primitives_tests.cpp)
target_link_libraries(sed_lumen_primitives_tests PRIVATE sed_core)
add_test(NAME sed_lumen_primitives COMMAND sed_lumen_primitives_tests)
set_tests_properties(sed_lumen_primitives PROPERTIES LABELS "unit;level" TIMEOUT 60)

add_executable(sed_shared_openings_tests tests/level/shared_openings_tests.cpp)
target_link_libraries(sed_shared_openings_tests PRIVATE sed_core)
add_test(NAME sed_shared_openings COMMAND sed_shared_openings_tests)
set_tests_properties(sed_shared_openings PROPERTIES LABELS "unit;level;jkl" TIMEOUT 60)

add_executable(sed_outdoor_windows_tests tests/level/outdoor_windows_tests.cpp)
target_link_libraries(sed_outdoor_windows_tests PRIVATE sed_core)
add_test(NAME sed_outdoor_windows COMMAND sed_outdoor_windows_tests)
set_tests_properties(sed_outdoor_windows PROPERTIES LABELS "unit;level" TIMEOUT 60)

add_executable(sed_outdoor_light_tests tests/level/outdoor_light_tests.cpp)
target_link_libraries(sed_outdoor_light_tests PRIVATE sed_core)
add_test(NAME sed_outdoor_light COMMAND sed_outdoor_light_tests)
set_tests_properties(sed_outdoor_light PROPERTIES LABELS "unit;level;lighting" TIMEOUT 60)

add_executable(sed_ride_audit_tests tests/level/ride_audit_tests.cpp)
target_link_libraries(sed_ride_audit_tests PRIVATE sed_core)
add_test(NAME sed_ride_audit COMMAND sed_ride_audit_tests)
set_tests_properties(sed_ride_audit PROPERTIES LABELS "unit;level" TIMEOUT 60)

add_executable(sed_road_builder_tests tests/level/road_builder_tests.cpp)
target_link_libraries(sed_road_builder_tests PRIVATE sed_core)
add_test(NAME sed_road_builder COMMAND sed_road_builder_tests)
set_tests_properties(sed_road_builder PROPERTIES LABELS "unit;level" TIMEOUT 60)

add_executable(sed_race_assistants_tests tests/level/race_assistants_tests.cpp)
target_link_libraries(sed_race_assistants_tests PRIVATE sed_core)
target_compile_definitions(sed_race_assistants_tests PRIVATE RED_COG_TEMPLATES="${SED_REPO_ROOT}/data/cog_templates")
add_test(NAME sed_race_assistants COMMAND sed_race_assistants_tests)
set_tests_properties(sed_race_assistants PROPERTIES LABELS "unit;level;cog" TIMEOUT 60)

add_executable(sed_craft_audit_tests tests/level/craft_audit_tests.cpp)
target_link_libraries(sed_craft_audit_tests PRIVATE sed_core)
add_test(NAME sed_craft_audit COMMAND sed_craft_audit_tests)
set_tests_properties(sed_craft_audit PROPERTIES LABELS "unit;level" TIMEOUT 60)

add_executable(sed_goblin_holocron_pack1_2_tests tests/level/goblin_holocron_pack1_2_tests.cpp)
target_link_libraries(sed_goblin_holocron_pack1_2_tests PRIVATE sed_core)
add_test(NAME sed_goblin_holocron_pack1_2 COMMAND sed_goblin_holocron_pack1_2_tests)
set_tests_properties(sed_goblin_holocron_pack1_2 PROPERTIES LABELS "unit;level;assets" TIMEOUT 60)

add_executable(sed_lighting_loss_cuts_tests tests/level/lighting_loss_cuts_tests.cpp)
target_link_libraries(sed_lighting_loss_cuts_tests PRIVATE sed_core)
add_test(NAME sed_lighting_loss_cuts COMMAND sed_lighting_loss_cuts_tests)
set_tests_properties(sed_lighting_loss_cuts PROPERTIES LABELS "unit;level;lighting" TIMEOUT 60)

add_executable(sed_cog_wiring_overlay_tests tests/level/cog_wiring_overlay_tests.cpp)
target_link_libraries(sed_cog_wiring_overlay_tests PRIVATE sed_core)
add_test(NAME sed_cog_wiring_overlay COMMAND sed_cog_wiring_overlay_tests)
set_tests_properties(sed_cog_wiring_overlay PROPERTIES LABELS "unit;level;cog" TIMEOUT 60)

add_executable(sed_template_provenance_tests tests/assets/template_provenance_tests.cpp)
target_link_libraries(sed_template_provenance_tests PRIVATE sed_core)
add_test(NAME sed_template_provenance COMMAND sed_template_provenance_tests)
set_tests_properties(sed_template_provenance PROPERTIES LABELS "unit;assets" TIMEOUT 60)

add_executable(sed_mat_palette_check_tests tests/assets/mat_palette_check_tests.cpp)
target_link_libraries(sed_mat_palette_check_tests PRIVATE sed_core)
add_test(NAME sed_mat_palette_check COMMAND sed_mat_palette_check_tests)
set_tests_properties(sed_mat_palette_check PROPERTIES LABELS "unit;assets" TIMEOUT 60)

add_executable(sed_floorplan_export_tests tests/render/floorplan_export_tests.cpp)
target_link_libraries(sed_floorplan_export_tests PRIVATE sed_core)
add_test(NAME sed_floorplan_export COMMAND sed_floorplan_export_tests)
set_tests_properties(sed_floorplan_export PROPERTIES LABELS "unit;render" TIMEOUT 60)

add_executable(sed_thing_resize_variant_tests tests/assets/thing_resize_variant_tests.cpp)
target_link_libraries(sed_thing_resize_variant_tests PRIVATE sed_core)
add_test(NAME sed_thing_resize_variant COMMAND sed_thing_resize_variant_tests)
set_tests_properties(sed_thing_resize_variant PROPERTIES LABELS "unit;assets" TIMEOUT 60)

add_executable(sed_surface_texture_bake_tests tests/level/surface_texture_bake_tests.cpp)
target_link_libraries(sed_surface_texture_bake_tests PRIVATE sed_core)
add_test(NAME sed_surface_texture_bake COMMAND sed_surface_texture_bake_tests)
set_tests_properties(sed_surface_texture_bake PROPERTIES LABELS "unit;level" TIMEOUT 60)

add_executable(sed_geosith_gameplay_assistants_tests tests/level/geosith_gameplay_assistants_tests.cpp)
target_link_libraries(sed_geosith_gameplay_assistants_tests PRIVATE sed_core)
add_test(NAME sed_geosith_gameplay_assistants COMMAND sed_geosith_gameplay_assistants_tests)
set_tests_properties(sed_geosith_gameplay_assistants PROPERTIES LABELS "unit;level" TIMEOUT 60)

add_executable(sed_assembly_preset_tests tests/level/assembly_preset_tests.cpp)
target_link_libraries(sed_assembly_preset_tests PRIVATE sed_core)
add_test(NAME sed_assembly_preset COMMAND sed_assembly_preset_tests)
set_tests_properties(sed_assembly_preset PROPERTIES LABELS "unit;level" TIMEOUT 60)

add_executable(sed_spline_corridor_tests tests/level/spline_corridor_tests.cpp)
target_link_libraries(sed_spline_corridor_tests PRIVATE sed_core)
add_test(NAME sed_spline_corridor COMMAND sed_spline_corridor_tests)
set_tests_properties(sed_spline_corridor PROPERTIES LABELS "unit;level" TIMEOUT 60)

add_executable(sed_sector_bevel_tests tests/level/sector_bevel_tests.cpp)
target_link_libraries(sed_sector_bevel_tests PRIVATE sed_core)
add_test(NAME sed_sector_bevel COMMAND sed_sector_bevel_tests)
set_tests_properties(sed_sector_bevel PROPERTIES LABELS "unit;level" TIMEOUT 60)

add_executable(sed_enclosed_structure_cuts_tests tests/level/enclosed_structure_cuts_tests.cpp)
target_link_libraries(sed_enclosed_structure_cuts_tests PRIVATE sed_core)
add_test(NAME sed_enclosed_structure_cuts COMMAND sed_enclosed_structure_cuts_tests)
set_tests_properties(sed_enclosed_structure_cuts PROPERTIES LABELS "unit;level" TIMEOUT 60)

add_executable(sed_water_fill_solver_tests tests/level/water_fill_solver_tests.cpp)
target_link_libraries(sed_water_fill_solver_tests PRIVATE sed_core)
add_test(NAME sed_water_fill_solver COMMAND sed_water_fill_solver_tests)
set_tests_properties(sed_water_fill_solver PROPERTIES LABELS "unit;level" TIMEOUT 60)

add_executable(sed_geosith_topology_tests tests/level/geosith_topology_tests.cpp)
target_link_libraries(sed_geosith_topology_tests PRIVATE sed_core)
add_test(NAME sed_geosith_topology COMMAND sed_geosith_topology_tests)
set_tests_properties(sed_geosith_topology PROPERTIES LABELS "unit;level;assets" TIMEOUT 60)

add_executable(sed_surface_shell_tools_tests tests/level/surface_shell_tools_tests.cpp)
target_link_libraries(sed_surface_shell_tools_tests PRIVATE sed_core)
add_test(NAME sed_surface_shell_tools COMMAND sed_surface_shell_tools_tests)
set_tests_properties(sed_surface_shell_tools PROPERTIES LABELS "unit;level" TIMEOUT 60)

add_executable(sed_uv_chain_and_model_uv_tests tests/level/uv_chain_and_model_uv_tests.cpp)
target_link_libraries(sed_uv_chain_and_model_uv_tests PRIVATE sed_core)
add_test(NAME sed_uv_chain_and_model_uv COMMAND sed_uv_chain_and_model_uv_tests)
set_tests_properties(sed_uv_chain_and_model_uv PROPERTIES LABELS "unit;level;assets" TIMEOUT 60)

add_executable(sed_scatter_and_arrays_tests tests/level/scatter_and_arrays_tests.cpp)
target_link_libraries(sed_scatter_and_arrays_tests PRIVATE sed_core)
add_test(NAME sed_scatter_and_arrays COMMAND sed_scatter_and_arrays_tests)
set_tests_properties(sed_scatter_and_arrays PROPERTIES LABELS "unit;level" TIMEOUT 60)

add_executable(sed_parity_gap_builders_tests tests/level/parity_gap_builders_tests.cpp)
target_link_libraries(sed_parity_gap_builders_tests PRIVATE sed_core)
add_test(NAME sed_parity_gap_builders COMMAND sed_parity_gap_builders_tests)
set_tests_properties(sed_parity_gap_builders PROPERTIES LABELS "unit;level" TIMEOUT 60)

add_executable(sed_static_thing_and_headroom_tests tests/level/static_thing_and_headroom_tests.cpp)
target_link_libraries(sed_static_thing_and_headroom_tests PRIVATE sed_core)
add_test(NAME sed_static_thing_and_headroom COMMAND sed_static_thing_and_headroom_tests)
set_tests_properties(sed_static_thing_and_headroom PROPERTIES LABELS "unit;level;assets" TIMEOUT 60)

add_executable(sed_finite_lighting_states_tests tests/level/finite_lighting_states_tests.cpp)
target_link_libraries(sed_finite_lighting_states_tests PRIVATE sed_core)
add_test(NAME sed_finite_lighting_states COMMAND sed_finite_lighting_states_tests)
set_tests_properties(sed_finite_lighting_states PROPERTIES LABELS "unit;level;lighting;cog" TIMEOUT 60)

add_executable(sed_mission_script_recipes_tests tests/level/mission_script_recipes_tests.cpp)
target_link_libraries(sed_mission_script_recipes_tests PRIVATE sed_core)
add_test(NAME sed_mission_script_recipes COMMAND sed_mission_script_recipes_tests)
set_tests_properties(sed_mission_script_recipes PROPERTIES LABELS "unit;level;cog;assets" TIMEOUT 60)

add_executable(sed_retail_and_portal_hygiene_tests tests/level/retail_and_portal_hygiene_tests.cpp)
target_link_libraries(sed_retail_and_portal_hygiene_tests PRIVATE sed_core)
add_test(NAME sed_retail_and_portal_hygiene COMMAND sed_retail_and_portal_hygiene_tests)
set_tests_properties(sed_retail_and_portal_hygiene PROPERTIES LABELS "unit;level;cog;assets" TIMEOUT 60)

add_executable(sed_model_articulation_tools_tests tests/assets/model_articulation_tools_tests.cpp)
target_link_libraries(sed_model_articulation_tools_tests PRIVATE sed_core)
add_test(NAME sed_model_articulation_tools COMMAND sed_model_articulation_tools_tests)
set_tests_properties(sed_model_articulation_tools PROPERTIES LABELS "unit;assets" TIMEOUT 60)

add_executable(sed_sky_panorama_tools_tests tests/level/sky_panorama_tools_tests.cpp)
target_link_libraries(sed_sky_panorama_tools_tests PRIVATE sed_core)
add_test(NAME sed_sky_panorama_tools COMMAND sed_sky_panorama_tools_tests)
set_tests_properties(sed_sky_panorama_tools PROPERTIES LABELS "unit;level;render" TIMEOUT 60)

add_executable(sed_gameplay_sight_and_water_rays_tests tests/level/gameplay_sight_and_water_rays_tests.cpp)
target_link_libraries(sed_gameplay_sight_and_water_rays_tests PRIVATE sed_core)
add_test(NAME sed_gameplay_sight_and_water_rays COMMAND sed_gameplay_sight_and_water_rays_tests)
set_tests_properties(sed_gameplay_sight_and_water_rays PROPERTIES LABELS "unit;level;lighting" TIMEOUT 60)

add_executable(sed_ai_pack_par_audio_diff_glb_tests tests/level/ai_pack_par_audio_diff_glb_tests.cpp)
target_link_libraries(sed_ai_pack_par_audio_diff_glb_tests PRIVATE sed_core)
add_test(NAME sed_ai_pack_par_audio_diff_glb COMMAND sed_ai_pack_par_audio_diff_glb_tests)
set_tests_properties(sed_ai_pack_par_audio_diff_glb PROPERTIES
  ENVIRONMENT "TMPDIR=${SED_CORE_TEST_TEMP_ROOT};TEMP=${SED_CORE_TEST_TEMP_ROOT};TMP=${SED_CORE_TEST_TEMP_ROOT}"
  LABELS "unit;level;assets"
  TIMEOUT 60
  WORKING_DIRECTORY "${SED_REPO_ROOT}"
)

add_executable(sed_player_view_audit_tests tests/level/player_view_audit_tests.cpp)
target_link_libraries(sed_player_view_audit_tests PRIVATE sed_core)
add_test(NAME sed_player_view_audit COMMAND sed_player_view_audit_tests)
set_tests_properties(sed_player_view_audit PROPERTIES
  ENVIRONMENT "TMPDIR=${SED_CORE_TEST_TEMP_ROOT};TEMP=${SED_CORE_TEST_TEMP_ROOT};TMP=${SED_CORE_TEST_TEMP_ROOT}"
  LABELS "unit;level;assets"
  TIMEOUT 60
)

add_executable(sed_thing_light_budget_tests tests/level/thing_light_budget_tests.cpp)
target_link_libraries(sed_thing_light_budget_tests PRIVATE sed_core)
target_include_directories(sed_thing_light_budget_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
add_test(NAME sed_thing_light_budget COMMAND sed_thing_light_budget_tests)
set_tests_properties(sed_thing_light_budget PROPERTIES
  ENVIRONMENT "TMPDIR=${SED_CORE_TEST_TEMP_ROOT};TEMP=${SED_CORE_TEST_TEMP_ROOT};TMP=${SED_CORE_TEST_TEMP_ROOT}"
  LABELS "unit;level"
  TIMEOUT 60
)

add_executable(sed_level_fog_tests tests/level/level_fog_tests.cpp)
target_link_libraries(sed_level_fog_tests PRIVATE sed_core)
target_include_directories(sed_level_fog_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
add_test(NAME sed_level_fog COMMAND sed_level_fog_tests)
set_tests_properties(sed_level_fog PROPERTIES
  ENVIRONMENT "TMPDIR=${SED_CORE_TEST_TEMP_ROOT};TEMP=${SED_CORE_TEST_TEMP_ROOT};TMP=${SED_CORE_TEST_TEMP_ROOT}"
  LABELS "unit;level"
  TIMEOUT 60
)

add_executable(sed_engine_profile_budget_tests tests/level/engine_profile_budget_tests.cpp)
target_link_libraries(sed_engine_profile_budget_tests PRIVATE sed_core)
add_test(NAME sed_engine_profile_budget COMMAND sed_engine_profile_budget_tests)
set_tests_properties(sed_engine_profile_budget PROPERTIES
  ENVIRONMENT "TMPDIR=${SED_CORE_TEST_TEMP_ROOT};TEMP=${SED_CORE_TEST_TEMP_ROOT};TMP=${SED_CORE_TEST_TEMP_ROOT}"
  LABELS "unit;level;render"
  TIMEOUT 60
)

add_executable(sed_jkweb_bundle_tests tests/level/jkweb_bundle_tests.cpp)
target_link_libraries(sed_jkweb_bundle_tests PRIVATE sed_core)
add_test(NAME sed_jkweb_bundle COMMAND sed_jkweb_bundle_tests)
set_tests_properties(sed_jkweb_bundle PROPERTIES
  ENVIRONMENT "TMPDIR=${SED_CORE_TEST_TEMP_ROOT};TEMP=${SED_CORE_TEST_TEMP_ROOT};TMP=${SED_CORE_TEST_TEMP_ROOT}"
  LABELS "unit;level;assets"
  TIMEOUT 60
)

add_executable(sed_coop_audit_tests tests/level/coop_audit_tests.cpp)
target_link_libraries(sed_coop_audit_tests PRIVATE sed_core)
add_test(NAME sed_coop_audit COMMAND sed_coop_audit_tests)
set_tests_properties(sed_coop_audit PROPERTIES
  ENVIRONMENT "TMPDIR=${SED_CORE_TEST_TEMP_ROOT};TEMP=${SED_CORE_TEST_TEMP_ROOT};TMP=${SED_CORE_TEST_TEMP_ROOT}"
  LABELS "unit;level;coop"
  TIMEOUT 60
)

add_executable(sed_mp_flow_audit_tests tests/level/mp_flow_audit_tests.cpp)
target_link_libraries(sed_mp_flow_audit_tests PRIVATE sed_core)
add_test(NAME sed_mp_flow_audit COMMAND sed_mp_flow_audit_tests)
set_tests_properties(sed_mp_flow_audit PROPERTIES
  ENVIRONMENT "TMPDIR=${SED_CORE_TEST_TEMP_ROOT};TEMP=${SED_CORE_TEST_TEMP_ROOT};TMP=${SED_CORE_TEST_TEMP_ROOT}"
  LABELS "unit;level;mp"
  TIMEOUT 60
)

add_executable(sed_openjkdf2_verify_tests tests/level/openjkdf2_verify_tests.cpp)
target_link_libraries(sed_openjkdf2_verify_tests PRIVATE sed_core)
add_test(NAME sed_openjkdf2_verify COMMAND sed_openjkdf2_verify_tests)
set_tests_properties(sed_openjkdf2_verify PROPERTIES
  ENVIRONMENT "TMPDIR=${SED_CORE_TEST_TEMP_ROOT};TEMP=${SED_CORE_TEST_TEMP_ROOT};TMP=${SED_CORE_TEST_TEMP_ROOT}"
  LABELS "unit;level;verify"
  TIMEOUT 60
)

add_executable(sed_jk_extended_rgb_arch_tests tests/level/jk_extended_rgb_arch_tests.cpp)
target_link_libraries(sed_jk_extended_rgb_arch_tests PRIVATE sed_core)
add_test(NAME sed_jk_extended_rgb_arch COMMAND sed_jk_extended_rgb_arch_tests)
set_tests_properties(sed_jk_extended_rgb_arch PROPERTIES LABELS "unit;level;lighting" TIMEOUT 60)

add_executable(sed_lightmap_mat_bake_tests tests/level/lightmap_mat_bake_tests.cpp)
target_link_libraries(sed_lightmap_mat_bake_tests PRIVATE sed_core)
add_test(NAME sed_lightmap_mat_bake COMMAND sed_lightmap_mat_bake_tests)
set_tests_properties(sed_lightmap_mat_bake PROPERTIES LABELS "unit;level;lighting" TIMEOUT 60)

add_executable(sed_level_fog_scaffold_tests tests/level/level_fog_scaffold_tests.cpp)
target_link_libraries(sed_level_fog_scaffold_tests PRIVATE sed_core)
add_test(NAME sed_level_fog_scaffold COMMAND sed_level_fog_scaffold_tests)
set_tests_properties(sed_level_fog_scaffold PROPERTIES LABELS "unit;level;render" TIMEOUT 60)

add_executable(sed_jkgm_pbr_tests tests/assets/jkgm_pbr_tests.cpp)
target_link_libraries(sed_jkgm_pbr_tests PRIVATE sed_core)
add_test(NAME sed_jkgm_pbr COMMAND sed_jkgm_pbr_tests)
set_tests_properties(sed_jkgm_pbr PROPERTIES LABELS "unit;assets;level" TIMEOUT 60)

add_executable(sed_mat_argb1555_hires_tests tests/assets/mat_argb1555_hires_tests.cpp)
target_link_libraries(sed_mat_argb1555_hires_tests PRIVATE sed_core)
add_test(NAME sed_mat_argb1555_hires COMMAND sed_mat_argb1555_hires_tests)
set_tests_properties(sed_mat_argb1555_hires PROPERTIES LABELS "unit;assets" TIMEOUT 60)

add_executable(sed_mat_unit_rule_tests tests/render/mat_unit_rule_tests.cpp)
target_link_libraries(sed_mat_unit_rule_tests PRIVATE sed_core)
add_test(NAME sed_mat_unit_rule COMMAND sed_mat_unit_rule_tests)
set_tests_properties(sed_mat_unit_rule PROPERTIES LABELS "unit;assets;render" TIMEOUT 60)

if(CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang|AppleClang)$")
  set_source_files_properties(
    src/assets/model_articulation_tools.cpp
    src/assets/par_authoring.cpp
    src/assets/gltf_level_export.cpp
    src/level/level_fog_scaffold.cpp
    src/assets/jkgm_pbr.cpp
    src/level/sky_panorama_tools.cpp
    src/level/engine_profile.cpp
    src/level/engine_budget_audit.cpp
    src/level/jkweb_bundle.cpp
    src/level/gameplay_sight_and_water_rays.cpp
    src/level/player_view_audit.cpp
    src/level/player_view_scene.cpp
    src/level/level_fog.cpp
    src/level/thing_light_budget.cpp
    src/level/coop_audit.cpp
    src/level/mp_flow_audit.cpp
    src/level/openjkdf2_verify.cpp
    src/level/spatial_audio_tools.cpp
    src/level/structural_diff.cpp
    src/level/lightmap_mat_bake.cpp
    PROPERTIES COMPILE_OPTIONS "-Wall;-Wextra;-Werror"
  )
  foreach(ai_pack_test_target IN ITEMS
      sed_model_articulation_tools_tests
      sed_sky_panorama_tools_tests
      sed_gameplay_sight_and_water_rays_tests
      sed_player_view_audit_tests
      sed_level_fog_tests
      sed_thing_light_budget_tests
      sed_engine_profile_budget_tests
      sed_jkweb_bundle_tests
      sed_coop_audit_tests
      sed_mp_flow_audit_tests
      sed_openjkdf2_verify_tests
      sed_ai_pack_par_audio_diff_glb_tests
      sed_jk_extended_rgb_arch_tests
      sed_lightmap_mat_bake_tests
      sed_level_fog_scaffold_tests
      sed_jkgm_pbr_tests
      sed_mat_argb1555_hires_tests
      sed_mat_unit_rule_tests)
    target_compile_options(${ai_pack_test_target} PRIVATE -Wall -Wextra -Werror)
  endforeach()
endif()
