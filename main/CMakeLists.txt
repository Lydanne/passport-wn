idf_component_register(
    SRCS "feeding_app.c" "feeding_backup.c" "feeding_model.c" "feeding_sound.c" "feeding_store.c" "feeding_ui.c"
         "feeding_transfer.c"
         "movement_backup.c" "movement_clock.c" "movement_dns.c" "movement_idle.c" "movement_log.c"
         "movement_transfer.c" "../assets/images/feeding_plum.c"
         "../assets/fonts/feeding_font_16.c" "../assets/fonts/feeding_font_24.c"
    INCLUDE_DIRS "."
    EMBED_TXTFILES "feeding_transfer.html" "movement_transfer.html"
    PRIV_REQUIRES bsp esp_event esp_http_server esp_hw_support esp_netif esp_timer esp_wifi json lwip nvs_flash
)
string(TIMESTAMP feeding_build_date "%Y-%m-%d")
target_compile_definitions(${COMPONENT_LIB} PRIVATE FEEDING_BUILD_DATE="${feeding_build_date}")
