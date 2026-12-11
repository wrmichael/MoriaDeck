idf_component_register(SRCS "esp_lcd_ek79007.c" INCLUDE_DIRS "include" PRIV_REQUIRES "driver" REQUIRES "esp_lcd")

# Version from idf_component.yml (2.0.2~1); the component manager's cmake_utilities is not used here.
target_compile_definitions(${COMPONENT_LIB} PRIVATE ESP_LCD_EK79007_VER_MAJOR=2 ESP_LCD_EK79007_VER_MINOR=0 ESP_LCD_EK79007_VER_PATCH=2)
