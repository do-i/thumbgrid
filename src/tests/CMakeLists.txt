find_package(Qt6 REQUIRED COMPONENTS Test Widgets)

if(POLICY CMP0110)
    cmake_policy(SET CMP0110 NEW)
endif()

# Aggregate target that builds every behavior-test executable. Build this (or the
# default "all" target) to get the whole suite before running ctest; building a
# single test executable leaves the others "Not Run".
add_custom_target(thumbgrid_behavior_tests_all)

# Registers a single-behavior test executable. Each behavior is its own binary
# so the app singletons stay isolated between behaviors.
function(thumbgrid_add_behavior_test name source)
    add_executable(${name} ${source})
    target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(${name} PRIVATE thumbgrid_app_objects Qt6::Test)
    add_dependencies(thumbgrid_behavior_tests_all ${name})
endfunction()

thumbgrid_add_behavior_test(thumbgrid_behavior_tests
    behavior/test_starts_in_folder_and_shows_gallery.cpp
)
add_test(
    NAME "Starts in a folder and shows the gallery"
    COMMAND thumbgrid_behavior_tests
)

thumbgrid_add_behavior_test(thumbgrid_open_folder_test
    behavior/test_opening_a_folder_shows_its_contents.cpp
)
add_test(
    NAME "Opening a folder shows what is inside it"
    COMMAND thumbgrid_open_folder_test
)

thumbgrid_add_behavior_test(thumbgrid_folder_thumbnails_test
    behavior/test_opening_a_folder_loads_its_thumbnails.cpp
)
add_test(
    NAME "Opening a folder loads its thumbnails"
    COMMAND thumbgrid_folder_thumbnails_test
)

thumbgrid_add_behavior_test(thumbgrid_grid_repaint_after_populate_test
    behavior/test_grid_repaints_after_populate.cpp
)
add_test(
    NAME "The grid re-enables painting after every populate so it never stays blank"
    COMMAND thumbgrid_grid_repaint_after_populate_test
)

thumbgrid_add_behavior_test(thumbgrid_open_picture_test
    behavior/test_opening_a_picture_shows_the_picture_view.cpp
)
add_test(
    NAME "Opening a picture shows the picture view"
    COMMAND thumbgrid_open_picture_test
)

thumbgrid_add_behavior_test(thumbgrid_document_transparency_grid_test
    behavior/test_document_view_transparency_grid.cpp
)
add_test(
    NAME "Document view shows checker grid behind transparent images"
    COMMAND thumbgrid_document_transparency_grid_test
)

thumbgrid_add_behavior_test(thumbgrid_return_from_picture_test
    behavior/test_returning_from_picture_view_shows_the_same_folder_selection.cpp
)
add_test(
    NAME "Returning from picture view shows the same folder selection"
    COMMAND thumbgrid_return_from_picture_test
)

thumbgrid_add_behavior_test(thumbgrid_shortcut_context_dispatch_test
    behavior/test_the_same_key_runs_different_actions_per_context.cpp
)
add_test(
    NAME "The same key runs different actions per view"
    COMMAND thumbgrid_shortcut_context_dispatch_test
)

thumbgrid_add_behavior_test(thumbgrid_stored_data_cleanup_test
    behavior/test_stored_data_cleanup.cpp
)
add_test(
    NAME "Stored data can be cleared per store, in bulk, and on exit"
    COMMAND thumbgrid_stored_data_cleanup_test
)

thumbgrid_add_behavior_test(thumbgrid_script_shortcut_binding_test
    behavior/test_a_script_can_be_bound_to_a_shortcut.cpp
)
add_test(
    NAME "A script can be bound to a shortcut"
    COMMAND thumbgrid_script_shortcut_binding_test
)

thumbgrid_add_behavior_test(thumbgrid_shortcut_context_transfer_test
    behavior/test_a_shortcut_can_be_moved_between_contexts.cpp
)
add_test(
    NAME "A shortcut can be moved or copied between contexts"
    COMMAND thumbgrid_shortcut_context_transfer_test
)

thumbgrid_add_behavior_test(thumbgrid_shortcut_context_column_test
    behavior/test_the_shortcuts_list_shows_every_context_at_once.cpp
)
add_test(
    NAME "The shortcuts list shows every context at once"
    COMMAND thumbgrid_shortcut_context_column_test
)

thumbgrid_add_behavior_test(thumbgrid_shortcut_context_persistence_test
    behavior/test_shortcut_contexts_persist_and_legacy_configs_migrate.cpp
)
add_test(
    NAME "Shortcut contexts persist and legacy configs migrate"
    COMMAND thumbgrid_shortcut_context_persistence_test
)

thumbgrid_add_behavior_test(thumbgrid_missing_preset_bindings_test
    behavior/test_missing_preset_bindings_are_restored_unless_unbound.cpp
)
add_test(
    NAME "Missing preset bindings are restored unless unbound, and unbound ones are announced"
    COMMAND thumbgrid_missing_preset_bindings_test
)

thumbgrid_add_behavior_test(thumbgrid_shortcut_presets_keymaps_poc
    behavior/test_shortcut_presets_and_keymaps_poc.cpp
)
add_test(
    NAME "Shortcut presets and keymaps load from resources"
    COMMAND thumbgrid_shortcut_presets_keymaps_poc
)

thumbgrid_add_behavior_test(thumbgrid_dir_thumb_disk_cache_test
    behavior/test_dir_thumbnails_are_cached_on_disk.cpp
)
add_test(
    NAME "Directory and file thumbnails are cached on disk"
    COMMAND thumbgrid_dir_thumb_disk_cache_test
)

thumbgrid_add_behavior_test(thumbgrid_parent_nav_thumb_cache_test
    behavior/test_returning_to_parent_reuses_cached_thumbnails.cpp
)
add_test(
    NAME "Returning to the parent folder reuses cached thumbnails"
    COMMAND thumbgrid_parent_nav_thumb_cache_test
)

thumbgrid_add_behavior_test(thumbgrid_go_up_removed_ancestors_test
    behavior/test_going_up_skips_removed_ancestors.cpp
)
add_test(
    NAME "Going up skips folders removed outside the app"
    COMMAND thumbgrid_go_up_removed_ancestors_test
)

thumbgrid_add_behavior_test(thumbgrid_thumbnail_mem_cache_test
    behavior/test_thumbnail_mem_cache.cpp
)
add_test(
    NAME "Thumbnails are kept in a size-limited memory cache"
    COMMAND thumbgrid_thumbnail_mem_cache_test
)

thumbgrid_add_behavior_test(thumbgrid_rewritten_video_thumbnail_test
    behavior/test_rewritten_video_gets_its_thumbnail.cpp
)
add_test(
    NAME "A video rewritten while its thumbnail is grabbed still gets one"
    COMMAND thumbgrid_rewritten_video_thumbnail_test
)

thumbgrid_add_behavior_test(thumbgrid_other_file_types_test
    behavior/test_other_file_types_toggle.cpp
)
add_test(
    NAME "Other file types can be shown and text files open in the viewer"
    COMMAND thumbgrid_other_file_types_test
)

thumbgrid_add_behavior_test(thumbgrid_scroll_fallback_settings_test
    behavior/test_scroll_fallback_is_editable_in_settings.cpp
)
add_test(
    NAME "A scroll action's fallback is editable in Settings"
    COMMAND thumbgrid_scroll_fallback_settings_test
)

thumbgrid_add_behavior_test(thumbgrid_picture_drags_test
    behavior/test_picture_drags_are_bindings.cpp
)
add_test(
    NAME "Picture drags are bindings"
    COMMAND thumbgrid_picture_drags_test
)

thumbgrid_add_behavior_test(thumbgrid_clickable_edges_test
    behavior/test_clickable_edges_are_bindings.cpp
)
add_test(
    NAME "Clickable edges are bindings"
    COMMAND thumbgrid_clickable_edges_test
)

thumbgrid_add_behavior_test(thumbgrid_copy_overlay_keys_test
    behavior/test_copy_overlay_keys_are_bindings.cpp
)
add_test(
    NAME "Copy / Move overlay folder keys are bindings"
    COMMAND thumbgrid_copy_overlay_keys_test
)

thumbgrid_add_behavior_test(thumbgrid_grid_navigation_keys_test
    behavior/test_grid_navigation_keys_are_actions.cpp
)
add_test(
    NAME "Grid navigation keys are actions that move the selection as before"
    COMMAND thumbgrid_grid_navigation_keys_test
)

thumbgrid_add_behavior_test(thumbgrid_shortcut_capture_test
    behavior/test_shortcut_capture_records_any_input.cpp
)
add_test(
    NAME "The shortcut capture button records keys, clicks and wheel without the dialog taking them"
    COMMAND thumbgrid_shortcut_capture_test
)

thumbgrid_add_behavior_test(thumbgrid_shortcuts_table_space_toggles_test
    behavior/test_shortcuts_table_space_toggles_enabled.cpp
)
add_test(
    NAME "Space toggles the current shortcut row and keeps it current"
    COMMAND thumbgrid_shortcuts_table_space_toggles_test
)

thumbgrid_add_behavior_test(thumbgrid_crop_panel_fields_test
    behavior/test_crop_panel_fields_show_and_take_values.cpp
)
add_test(
    NAME "Crop panel fields show the selection and take typed values"
    COMMAND thumbgrid_crop_panel_fields_test
)

thumbgrid_add_behavior_test(thumbgrid_tab_reaches_picture_view_bindings_test
    behavior/test_tab_reaches_picture_view_bindings.cpp
)
add_test(
    NAME "Tab and Shift+Tab reach their bindings in the picture view"
    COMMAND thumbgrid_tab_reaches_picture_view_bindings_test
)

thumbgrid_add_behavior_test(thumbgrid_viewer_arrow_wheel_scroll_test
    behavior/test_viewer_arrow_keys_and_wheel_scroll.cpp
)
add_test(
    NAME "Arrow keys and wheel scroll within the current file in document view"
    COMMAND thumbgrid_viewer_arrow_wheel_scroll_test
)

thumbgrid_add_behavior_test(thumbgrid_picture_context_menu_esc_test
    behavior/test_picture_context_menu_esc_only_closes_the_menu.cpp
)
add_test(
    NAME "Esc in the picture context menu only closes the menu"
    COMMAND thumbgrid_picture_context_menu_esc_test
)

thumbgrid_add_behavior_test(thumbgrid_rename_overlay_rebound_keys_test
    behavior/test_rename_overlay_follows_rebound_keys.cpp
)
add_test(
    NAME "The rename overlay lets a rebound rename key through"
    COMMAND thumbgrid_rename_overlay_rebound_keys_test
)

thumbgrid_add_behavior_test(thumbgrid_grid_keys_actions_test
    behavior/test_grid_keys_are_rebindable_actions.cpp
)
add_test(
    NAME "Grid Enter, Backspace, Ctrl+A and search are rebindable actions"
    COMMAND thumbgrid_grid_keys_actions_test
)

thumbgrid_add_behavior_test(thumbgrid_context_menu_keyboard_test
    behavior/test_picture_context_menu_keyboard_navigation.cpp
)
add_test(
    NAME "The picture context menu can be used with the keyboard"
    COMMAND thumbgrid_context_menu_keyboard_test
)

thumbgrid_add_behavior_test(thumbgrid_space_pauses_video_test
    behavior/test_space_pauses_video.cpp
)
add_test(
    NAME "Space pauses a video through its fit-mode binding"
    COMMAND thumbgrid_space_pauses_video_test
)

thumbgrid_add_behavior_test(thumbgrid_video_arrows_wheel_seek_test
    behavior/test_video_arrows_and_wheel_seek.cpp
)
add_test(
    NAME "Arrows and the wheel seek in a video"
    COMMAND thumbgrid_video_arrows_wheel_seek_test
)

thumbgrid_add_behavior_test(thumbgrid_cursor_autohide_mode_test
    behavior/test_cursor_autohide_mode.cpp
)
add_test(
    NAME "The idle mouse pointer hides only in full screen by default"
    COMMAND thumbgrid_cursor_autohide_mode_test
)

thumbgrid_add_behavior_test(thumbgrid_cursor_hide_delay_test
    behavior/test_cursor_hide_delay.cpp
)
add_test(
    NAME "The idle mouse pointer hides after the delay set in Settings"
    COMMAND thumbgrid_cursor_hide_delay_test
)

thumbgrid_add_behavior_test(thumbgrid_message_duration_scale_test
    behavior/test_message_duration_scale.cpp
)
add_test(
    NAME "On-screen messages last as long as the duration scale in Settings allows"
    COMMAND thumbgrid_message_duration_scale_test
)

thumbgrid_add_behavior_test(thumbgrid_text_preview_size_limit_test
    behavior/test_text_preview_size_limit.cpp
)
add_test(
    NAME "The text viewer cuts a file at the size limit set in Settings"
    COMMAND thumbgrid_text_preview_size_limit_test
)

thumbgrid_add_behavior_test(thumbgrid_theme_syntax_colors_test
    behavior/test_theme_syntax_colors.cpp
)
add_test(
    NAME "A theme can set the text viewer syntax colors and falls back to the built-in ones"
    COMMAND thumbgrid_theme_syntax_colors_test
)

thumbgrid_add_behavior_test(thumbgrid_nav_skips_unviewable_test
    behavior/test_view_mode_navigation_skips_unviewable_files.cpp
)
add_test(
    NAME "Picture view navigation skips unviewable files"
    COMMAND thumbgrid_nav_skips_unviewable_test
)

thumbgrid_add_behavior_test(thumbgrid_preset_themes_test
    behavior/test_preset_themes_load_from_files.cpp
)
add_test(
    NAME "Preset themes load their colors from the extracted theme files"
    COMMAND thumbgrid_preset_themes_test
)

thumbgrid_add_behavior_test(thumbgrid_xdg_search_path_test
    behavior/test_xdg_search_path_overrides.cpp
)
add_test(
    NAME "User themes and presets in the XDG config dirs override the packaged copies"
    COMMAND thumbgrid_xdg_search_path_test
)

thumbgrid_add_behavior_test(thumbgrid_custom_theme_persistence_test
    behavior/test_custom_theme_persistence.cpp
)
add_test(
    NAME "The custom theme round-trips through theme.ini and the selection pointer tracks the preset"
    COMMAND thumbgrid_custom_theme_persistence_test
)

thumbgrid_add_behavior_test(thumbgrid_grid_context_menu_gating_test
    behavior/test_grid_context_menu_gating.cpp
)
add_test(
    NAME "Grid context menu gates file-op items on selection"
    COMMAND thumbgrid_grid_context_menu_gating_test
)

thumbgrid_add_behavior_test(thumbgrid_context_menu_shortcut_hints_test
    behavior/test_context_menu_shortcut_hints_follow_rebinding.cpp
)
add_test(
    NAME "Context menu shortcut hints follow a rebound key on the next open"
    COMMAND thumbgrid_context_menu_shortcut_hints_test
)

thumbgrid_add_behavior_test(thumbgrid_resize_copy_rules_test
    behavior/test_resize_copy_rules.cpp
)
add_test(
    NAME "Resize-to-copy sizes, names and writes copies without touching originals"
    COMMAND thumbgrid_resize_copy_rules_test
)

thumbgrid_add_behavior_test(thumbgrid_grid_resize_copies_test
    behavior/test_grid_resize_writes_copies.cpp
)
add_test(
    NAME "Resize from the grid menu writes resized copies of the selection"
    COMMAND thumbgrid_grid_resize_copies_test
)

thumbgrid_add_behavior_test(thumbgrid_resize_dialog_modes_test
    behavior/test_resize_dialog_modes.cpp
)
add_test(
    NAME "The resize dialog offers per-flow controls and reports the right per-image rule"
    COMMAND thumbgrid_resize_dialog_modes_test
)

thumbgrid_add_behavior_test(thumbgrid_flip_rotate_picture_view_only_test
    behavior/test_flip_and_rotate_only_work_in_picture_view.cpp
)
add_test(
    NAME "Flip and rotate only work in the picture view"
    COMMAND thumbgrid_flip_rotate_picture_view_only_test
)

thumbgrid_add_behavior_test(thumbgrid_viewer_menu_tooltips_test
    behavior/test_viewer_menu_icons_have_tooltips.cpp
)
add_test(
    NAME "Picture view menu icons name their action on hover"
    COMMAND thumbgrid_viewer_menu_tooltips_test
)

thumbgrid_add_behavior_test(thumbgrid_exif_editing_test
    behavior/test_exif_editing_round_trips.cpp
)
add_test(
    NAME "Editable Exif tags round-trip on jpeg and webp"
    COMMAND thumbgrid_exif_editing_test
)

thumbgrid_add_behavior_test(thumbgrid_grid_window_size_test
    behavior/test_grid_window_size_survives_a_document_visit.cpp
)
add_test(
    NAME "Returning to the grid restores the window size the grid had"
    COMMAND thumbgrid_grid_window_size_test
)

thumbgrid_add_behavior_test(thumbgrid_slideshow_from_grid_test
    behavior/test_slideshow_starts_from_the_grid.cpp
)
add_test(
    NAME "The grid context menu starts a slideshow at the selected file"
    COMMAND thumbgrid_slideshow_from_grid_test
)

thumbgrid_add_behavior_test(thumbgrid_copy_path_clipboard_test
    behavior/test_copy_path_to_clipboard.cpp
)
add_test(
    NAME "Copy path puts the selected folder's absolute path on the clipboard"
    COMMAND thumbgrid_copy_path_clipboard_test
)

thumbgrid_add_behavior_test(thumbgrid_grid_delete_selection_test
    behavior/test_grid_delete_selection.cpp
)
add_test(
    NAME "Grid permanent delete removes the selected file"
    COMMAND thumbgrid_grid_delete_selection_test
)

thumbgrid_add_behavior_test(thumbgrid_grid_rename_selection_test
    behavior/test_grid_rename_selection.cpp
)
add_test(
    NAME "Grid rename renames the selected file and folder"
    COMMAND thumbgrid_grid_rename_selection_test
)

thumbgrid_add_behavior_test(thumbgrid_grid_inline_rename_test
    behavior/test_grid_inline_rename.cpp
)
add_test(
    NAME "Grid rename edits the name in place over the cell"
    COMMAND thumbgrid_grid_inline_rename_test
)

thumbgrid_add_behavior_test(thumbgrid_grid_type_ahead_search_test
    behavior/test_grid_type_ahead_search.cpp
)
add_test(
    NAME "Slash starts a type-ahead search that moves the grid cursor"
    COMMAND thumbgrid_grid_type_ahead_search_test
)

thumbgrid_add_behavior_test(thumbgrid_convert_folder_selection_test
    behavior/test_convert_folder_selection.cpp
)
add_test(
    NAME "Converting a selected folder converts its convertible images"
    COMMAND thumbgrid_convert_folder_selection_test
)

thumbgrid_add_behavior_test(thumbgrid_duplicate_image_hashing_test
    behavior/test_duplicate_image_hashing.cpp
)
add_test(
    NAME "Perceptual hashing matches visual copies and separates distinct images"
    COMMAND thumbgrid_duplicate_image_hashing_test
)

thumbgrid_add_behavior_test(thumbgrid_duplicate_finder_engine_test
    behavior/test_duplicate_finder_engine.cpp
)
add_test(
    NAME "Duplicate finder engine finds copies across and within folders"
    COMMAND thumbgrid_duplicate_finder_engine_test
)

thumbgrid_add_behavior_test(thumbgrid_duplicate_finder_dialog_test
    behavior/test_duplicate_finder_dialog.cpp
)
add_test(
    NAME "Duplicate finder dialog searches and lists grouped results"
    COMMAND thumbgrid_duplicate_finder_dialog_test
)

thumbgrid_add_behavior_test(thumbgrid_file_info_popup_both_views_test
    behavior/test_file_info_popup_opens_in_both_views.cpp
)
add_test(
    NAME "File info popup opens from the action in grid view and document view"
    COMMAND thumbgrid_file_info_popup_both_views_test
)

thumbgrid_add_behavior_test(thumbgrid_file_info_folder_and_exif_states_test
    behavior/test_file_info_folder_and_exif_states.cpp
)
add_test(
    NAME "File info popup shows folder counts, tracks EXIF availability, and live-follows selection"
    COMMAND thumbgrid_file_info_folder_and_exif_states_test
)

thumbgrid_add_behavior_test(thumbgrid_file_info_click_away_test
    behavior/test_file_info_click_away_saves.cpp
)
add_test(
    NAME "Clicking away from an EXIF field saves it"
    COMMAND thumbgrid_file_info_click_away_test
)

thumbgrid_add_behavior_test(thumbgrid_file_info_date_picker_test
    behavior/test_file_info_date_picker.cpp
)
add_test(
    NAME "The EXIF Date/Time field offers a calendar and still takes typed values"
    COMMAND thumbgrid_file_info_date_picker_test
)

thumbgrid_add_behavior_test(thumbgrid_file_info_clear_metadata_test
    behavior/test_file_info_clear_metadata_refreshes.cpp
)
add_test(
    NAME "Clearing metadata refreshes the open File info window"
    COMMAND thumbgrid_file_info_clear_metadata_test
)

thumbgrid_add_behavior_test(thumbgrid_file_info_inline_metadata_test
    behavior/test_file_info_inline_metadata_editing.cpp
)
add_test(
    NAME "File info EXIF tab edits tags in place and refuses a malformed date"
    COMMAND thumbgrid_file_info_inline_metadata_test
)

thumbgrid_add_behavior_test(thumbgrid_file_info_long_path_elides_test
    behavior/test_file_info_long_path_elides.cpp
)
add_test(
    NAME "File info popup elides long paths with a full-path tooltip and copy action"
    COMMAND thumbgrid_file_info_long_path_elides_test
)

thumbgrid_add_behavior_test(thumbgrid_file_info_symlink_target_test
    behavior/test_file_info_shows_symlink_target.cpp
)
add_test(
    NAME "File info popup names a symlink's target and flags a broken link"
    COMMAND thumbgrid_file_info_symlink_target_test
)

thumbgrid_add_behavior_test(thumbgrid_file_info_xmp_and_icc_tabs_test
    behavior/test_file_info_xmp_and_icc_tabs.cpp
)

thumbgrid_add_behavior_test(thumbgrid_xmp_editing_round_trips_test
    behavior/test_xmp_editing_round_trips.cpp
)
add_test(
    NAME "XMP editing round trips through exiv2's typed values"
    COMMAND thumbgrid_xmp_editing_round_trips_test
)

thumbgrid_add_behavior_test(thumbgrid_file_info_xmp_grid_test
    behavior/test_file_info_xmp_grid.cpp
)
add_test(
    NAME "The XMP tab's custom property grid, remove toggle and scoped buttons"
    COMMAND thumbgrid_file_info_xmp_grid_test
)
add_test(
    NAME "File info popup's XMP and ICC tabs follow what the format can carry"
    COMMAND thumbgrid_file_info_xmp_and_icc_tabs_test
)

thumbgrid_add_behavior_test(thumbgrid_delete_does_not_follow_symlinks_test
    behavior/test_delete_does_not_follow_symlinks.cpp
)
add_test(
    NAME "Deleting a symlink unlinks the link and never touches its target"
    COMMAND thumbgrid_delete_does_not_follow_symlinks_test
)

thumbgrid_add_behavior_test(thumbgrid_rename_rejects_path_traversal_test
    behavior/test_rename_rejects_path_traversal.cpp
)
add_test(
    NAME "Renaming rejects path traversal and never leaves the browsed folder"
    COMMAND thumbgrid_rename_rejects_path_traversal_test
)

thumbgrid_add_behavior_test(thumbgrid_copy_move_contained_destination_test
    behavior/test_copy_move_rejects_contained_destination.cpp
)
add_test(
    NAME "Copy and move refuse a destination inside their own source"
    COMMAND thumbgrid_copy_move_contained_destination_test
)

thumbgrid_add_behavior_test(thumbgrid_copy_folder_keeps_dotted_name_test
    behavior/test_copy_folder_keeps_dotted_name.cpp
)
add_test(
    NAME "Copying a folder keeps a dotted name whole"
    COMMAND thumbgrid_copy_folder_keeps_dotted_name_test
)

thumbgrid_add_behavior_test(thumbgrid_moving_a_folder_renames_it_test
    behavior/test_moving_a_folder_renames_it.cpp
)
add_test(
    NAME "Moving a folder within one filesystem renames it instead of copying"
    COMMAND thumbgrid_moving_a_folder_renames_it_test
)

thumbgrid_add_behavior_test(thumbgrid_file_move_safety_test
    behavior/test_file_moves_preserve_data.cpp
)
add_test(
    NAME "File moves preserve data and never clobber destinations"
    COMMAND thumbgrid_file_move_safety_test
)

thumbgrid_add_behavior_test(thumbgrid_document_view_fit_modes_test
    behavior/test_document_view_fit_modes.cpp
)
add_test(
    NAME "Document view centers a 1:1 image and stretch fills the window"
    COMMAND thumbgrid_document_view_fit_modes_test
)

thumbgrid_add_behavior_test(thumbgrid_edited_image_export_unique_temp_files_test
    behavior/test_edited_image_export_uses_unique_temp_files.cpp
)
add_test(
    NAME "Exporting an edited image for drag/clipboard uses unique, owner-only temp files"
    COMMAND thumbgrid_edited_image_export_unique_temp_files_test
)

thumbgrid_add_behavior_test(thumbgrid_startup_auto_resize_chrome_test
    behavior/test_startup_auto_resize_accounts_for_chrome.cpp
)
add_test(
    NAME "Auto-resize at startup leaves room for the status footer"
    COMMAND thumbgrid_startup_auto_resize_chrome_test
)

thumbgrid_add_behavior_test(thumbgrid_stale_cache_dirs_swept_test
    behavior/test_stale_cache_dirs_are_swept_but_live_ones_survive.cpp
)
add_test(
    NAME "Stale cache dirs are swept but live ones survive"
    COMMAND thumbgrid_stale_cache_dirs_swept_test
)

thumbgrid_add_behavior_test(thumbgrid_external_content_change_test
    behavior/test_external_content_change_refreshes_other_instances.cpp
)
add_test(
    NAME "An external content change refreshes other instances even if the timestamp is unchanged"
    COMMAND thumbgrid_external_content_change_test
)

thumbgrid_add_behavior_test(thumbgrid_directory_watcher_lifecycle_test
    behavior/test_directory_watcher_stops_and_restarts.cpp
)
add_test(
    NAME "The directory watcher stops cleanly and can be restarted"
    COMMAND thumbgrid_directory_watcher_lifecycle_test
)

thumbgrid_add_behavior_test(thumbgrid_grid_symlink_badge_test
    behavior/test_grid_symlink_badge.cpp
)
add_test(
    NAME "Symlinked entries are badged in the grid"
    COMMAND thumbgrid_grid_symlink_badge_test
)

thumbgrid_add_behavior_test(thumbgrid_document_status_bar_test
    behavior/test_document_status_bar_shows_only_the_current_image.cpp
)
add_test(
    NAME "The document status bar shows only the current image"
    COMMAND thumbgrid_document_status_bar_test
)

add_executable(thumbgrid_settings_migration_gates_test
    behavior/test_settings_migration_gates.cpp
)
target_include_directories(thumbgrid_settings_migration_gates_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(thumbgrid_settings_migration_gates_test PRIVATE thumbgrid_app_objects Qt6::Test)
add_dependencies(thumbgrid_behavior_tests_all thumbgrid_settings_migration_gates_test)

foreach(scenario fresh upgrade current downgrade retired-key-prune theme-recovery state-recovery duplicate-finder-state-recovery shortcut-recovery shortcut-preset-recovery shortcut-new-action-backfill file-info-preset-backfill file-info-backfill-skips-existing resize-grid-backfill resize-grid-backfill-follows-user-key resize-grid-backfill-skips-taken-key arrow-keys-become-scroll-actions arrow-keys-follow-the-selected-preset space-gets-the-preset-binding space-migration-keeps-custom-binding space-moves-off-the-old-next-image-default arrow-key-migration-keeps-custom-bindings grid-keys-become-actions grid-key-migration-keeps-custom-bindings grid-navigation-keys-become-actions double-click-fullscreen-dropped double-click-fullscreen-kept-by-preset clip-edit-context-retired)
    add_test(
        NAME "Settings migration gates: ${scenario}"
        COMMAND thumbgrid_settings_migration_gates_test ${scenario}
    )
endforeach()

thumbgrid_add_behavior_test(thumbgrid_theme_stylesheet_substitution_test
    behavior/test_theme_stylesheet_is_fully_substituted.cpp
)
add_test(
    NAME "The themed stylesheet substitutes every token so dialogs are not left unstyled"
    COMMAND thumbgrid_theme_stylesheet_substitution_test
)

thumbgrid_add_behavior_test(thumbgrid_video_mute_volume_controls_test
    behavior/test_video_mute_and_volume_are_separate_controls.cpp
)
add_test(
    NAME "The video speaker button only toggles mute and the volume slider sits next to it"
    COMMAND thumbgrid_video_mute_volume_controls_test
)

thumbgrid_add_behavior_test(thumbgrid_heif_images_test
    behavior/test_heif_images_are_viewable.cpp
)
add_test(
    NAME "Heif images are viewable and their metadata is read-only"
    COMMAND thumbgrid_heif_images_test
)

thumbgrid_add_behavior_test(thumbgrid_file_info_heif_exif_test
    behavior/test_file_info_lists_heif_exif.cpp
)
add_test(
    NAME "File info lists a heif's Exif read-only"
    COMMAND thumbgrid_file_info_heif_exif_test
)

thumbgrid_add_behavior_test(thumbgrid_save_off_gui_thread_test
    behavior/test_saving_an_edit_writes_off_the_gui_thread.cpp
)
add_test(
    NAME "Saving an edit writes off the GUI thread and replaces the file atomically"
    COMMAND thumbgrid_save_off_gui_thread_test
)

thumbgrid_add_behavior_test(thumbgrid_video_clip_range_editor_test
    behavior/test_video_clip_range_editor.cpp
)
add_test(
    NAME "A video clip is set with two pentagon handles that never cross, then plays and loops inside its range"
    COMMAND thumbgrid_video_clip_range_editor_test
)

thumbgrid_add_behavior_test(thumbgrid_video_clip_playback_test
    behavior/test_video_clip_plays_inside_its_range.cpp
)
add_test(
    NAME "A video clip plays from its start, stops at its end and loops, and a video stops on its last frame"
    COMMAND thumbgrid_video_clip_playback_test
)

thumbgrid_add_behavior_test(thumbgrid_video_loop_default_test
    behavior/test_video_loop_default_and_remembered_choice.cpp
)
add_test(
    NAME "A new video loops as configured, or as the user last chose, and never during a slideshow"
    COMMAND thumbgrid_video_loop_default_test
)

thumbgrid_add_behavior_test(thumbgrid_scaling_quality_test
    behavior/test_scaling_quality.cpp
)
add_test(
    NAME "High quality scaling is bicubic, sharpened below half size, without OpenCV"
    COMMAND thumbgrid_scaling_quality_test
)

# Scroll-cost driver for scripts/perf-baseline.sh. Not a ctest test and not part
# of "all": build it explicitly with --target thumbgrid_perf_scroll_driver.
add_executable(thumbgrid_perf_scroll_driver EXCLUDE_FROM_ALL perf/scroll_pass_driver.cpp)
target_include_directories(thumbgrid_perf_scroll_driver PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(thumbgrid_perf_scroll_driver PRIVATE thumbgrid_app_objects Qt6::Test)

thumbgrid_add_behavior_test(thumbgrid_wheel_scroll_setting_change_test
    behavior/test_wheel_scroll_setting_change_applies_without_restart.cpp
)
add_test(
    NAME "A wheel scroll setting changed at runtime applies without a restart"
    COMMAND thumbgrid_wheel_scroll_setting_change_test
)

thumbgrid_add_behavior_test(thumbgrid_setting_bounds_test
    behavior/test_setting_bounds_are_shared.cpp
)
add_test(
    NAME "Setting sliders and stored values share one set of bounds"
    COMMAND thumbgrid_setting_bounds_test
)

thumbgrid_add_behavior_test(thumbgrid_esc_closes_every_popup_test
    behavior/test_esc_closes_every_popup.cpp
)
add_test(
    NAME "Esc closes every popup menu and overlay"
    COMMAND thumbgrid_esc_closes_every_popup_test
)

thumbgrid_add_behavior_test(thumbgrid_grid_context_menu_keyboard_test
    behavior/test_grid_context_menu_keyboard_navigation.cpp
)
add_test(
    NAME "The grid context menu can be used with the keyboard"
    COMMAND thumbgrid_grid_context_menu_keyboard_test
)

thumbgrid_add_behavior_test(thumbgrid_toolbar_tooltips_test
    behavior/test_toolbar_tooltips_show_shortcuts.cpp
)
add_test(
    NAME "Toolbar tooltips show the shortcut and follow a rebind"
    COMMAND thumbgrid_toolbar_tooltips_test
)

thumbgrid_add_behavior_test(thumbgrid_folder_tree_navigation_test
    behavior/test_folder_tree_follows_navigation.cpp
)
add_test(
    NAME "The folder tree and the app follow each other's current folder"
    COMMAND thumbgrid_folder_tree_navigation_test
)

thumbgrid_add_behavior_test(thumbgrid_folder_tree_expansions_test
    behavior/test_folder_tree_keeps_expansions_and_shows_current.cpp
)
add_test(
    NAME "The folder tree keeps expanded folders and shows the current folder once it is listed"
    COMMAND thumbgrid_folder_tree_expansions_test
)

thumbgrid_add_behavior_test(thumbgrid_folder_tree_panel_settings_test
    behavior/test_folder_tree_panel_follows_settings_and_disk.cpp
)
add_test(
    NAME "The places panel ignores unrelated settings and the tree shows folders created on disk"
    COMMAND thumbgrid_folder_tree_panel_settings_test
)

thumbgrid_add_behavior_test(thumbgrid_folder_tree_hidden_tooltips_test
    behavior/test_folder_tree_hidden_folders_and_path_tooltips.cpp
)
add_test(
    NAME "The folder tree lists hidden folders only when the setting is on and tooltips show the full path"
    COMMAND thumbgrid_folder_tree_hidden_tooltips_test
)

thumbgrid_add_behavior_test(thumbgrid_folder_tree_context_menu_test
    behavior/test_folder_tree_context_menu.cpp
)
add_test(
    NAME "The folder tree context menu opens for the row under the pointer and acts on that folder"
    COMMAND thumbgrid_folder_tree_context_menu_test
)

thumbgrid_add_behavior_test(thumbgrid_bookmarks_panel_test
    behavior/test_bookmarks_panel.cpp
)
add_test(
    NAME "The bookmarks panel follows the stored list, bookmarks the current folder, shows paths and reorders by drag"
    COMMAND thumbgrid_bookmarks_panel_test
)

thumbgrid_add_behavior_test(thumbgrid_bookmarks_menu_and_labels_test
    behavior/test_bookmarks_menu_and_labels.cpp
)
add_test(
    NAME "The bookmarks context menu acts on the bookmark under the pointer and labels can be renamed"
    COMMAND thumbgrid_bookmarks_menu_and_labels_test
)

thumbgrid_add_behavior_test(thumbgrid_folder_tree_folder_operations_test
    behavior/test_folder_tree_creates_renames_and_removes_folders.cpp
)
add_test(
    NAME "The folder tree creates, renames and removes folders through the shared file operations"
    COMMAND thumbgrid_folder_tree_folder_operations_test
)

thumbgrid_add_behavior_test(thumbgrid_folder_tree_remembers_expanded_test
    behavior/test_folder_tree_remembers_expanded_folders.cpp
)
add_test(
    NAME "The folder tree remembers expanded folders and restores them as they are listed"
    COMMAND thumbgrid_folder_tree_remembers_expanded_test
)

thumbgrid_add_behavior_test(thumbgrid_folder_tree_drops_test
    behavior/test_folder_tree_drops_move_or_copy_with_ctrl.cpp
)
add_test(
    NAME "Files dropped on a tree folder or bookmark are moved, or copied with Ctrl held"
    COMMAND thumbgrid_folder_tree_drops_test
)

thumbgrid_add_behavior_test(thumbgrid_folder_tree_focus_test
    behavior/test_folder_tree_focus_action_and_keys.cpp
)
add_test(
    NAME "A shortcut moves the keyboard to the folder tree and back, and F2, Delete and Esc act on its row"
    COMMAND thumbgrid_folder_tree_focus_test
)

thumbgrid_add_behavior_test(thumbgrid_keyboard_focus_test
    behavior/test_keyboard_focus_is_visible_and_tab_order_follows_layout.cpp
)
add_test(
    NAME "Keyboard focus is visible and dialogs tab in reading order"
    COMMAND thumbgrid_keyboard_focus_test
)

thumbgrid_add_behavior_test(thumbgrid_video_cover_test
    behavior/test_video_cover.cpp
)
add_test(
    NAME "Video thumbnails prefer cached images then embedded covers then frames"
    COMMAND thumbgrid_video_cover_test
)
