idf_component_register(
    SRCS "main.c"
         "en_stream.c"
         "en_ble.c"
         "en_ui.c"
    INCLUDE_DIRS "."
    REQUIRES bsp bt audio recorder storage protocol
             esp_hw_support esp_timer nvs_flash
)

# GB2312 全字符霞鹜文楷字体(lv_font_conv 生成,见 assets/fonts/gen_cjk.sh)。
# 按 docs/development/engineering/lvgl-chinese-fonts.md 的方法追加到 main 组件。
target_sources(${COMPONENT_LIB} PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../assets/fonts/echonote_cjk_20.c"
)
