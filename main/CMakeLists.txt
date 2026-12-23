idf_component_register(
    SRCS "main.c"
         "pomo_model.c"
         "pomo_quotes.c"
         "pomo_export.c"
         "pomo_power.c"
         "pomo_motion.c"
         "pomo_layout.c"
         "pomo_fonts.c"
         "pomo_store.c"
         "pomo_audio.c"
         "pomo_motion_task.c"
         "pomo_ui.c"
    INCLUDE_DIRS "."
    REQUIRES bsp esp_driver_usb_serial_jtag esp_event esp_hw_support esp_timer nvs_flash
)

target_sources(${COMPONENT_LIB} PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../assets/fonts/pomo_font_cjk_14.c"
    "${CMAKE_CURRENT_LIST_DIR}/../assets/fonts/pomo_font_cjk_18.c"
    "${CMAKE_CURRENT_LIST_DIR}/../assets/fonts/pomo_font_digits_48.c"
)
