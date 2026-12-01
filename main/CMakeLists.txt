idf_component_register(SRCS "main.c" "wy.c" "ui.c" "art.c" "synth.c" "sound.c" "bed.c" "oggmem.c" "rec.c"
    "store.c" "voice_clips.c"
    INCLUDE_DIRS "."
    REQUIRES yaykit_board lvgl__lvgl yaykit_app yaykit_key yaykit_link yaykit_ui yaykit_voicecode yaykit_motion
             yaykit_haptic yaykit_speak yaykit_audio yaykit_tf
    PRIV_REQUIRES nvs_flash console esp_timer json espressif__esp_audio_codec
    # The beds (Tikpal's ambient library, Ogg Opus mono 16 kHz): water, rain, wind, birds.
    EMBED_FILES "../assets/sounds/water-stream.opus" "../assets/sounds/calming-rain.opus"
                "../assets/sounds/wind-blowing.opus" "../assets/sounds/birds-in-forest.opus")
# The shared font partition; the app's own full install writes it too. Found through yaykit_board, wherever the
# shared components are (this repository or the development kit).
idf_component_get_property(board_dir yaykit_board COMPONENT_DIR)
esptool_py_flash_to_partition(flash "fonts" "${board_dir}/fonts/cjk/yaykit_fonts.bin")
target_compile_definitions(${COMPONENT_LIB} PRIVATE APP_VERSION="${PROJECT_VER}")
