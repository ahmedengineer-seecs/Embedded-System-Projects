idf_component_register(SRCS "main.cpp"
                            "quantum_engine.cpp"
                            "display_gc9a01.cpp"
                            "input_manager.cpp"
                       INCLUDE_DIRS "."
                       REQUIRES esp_driver_gpio esp_driver_spi esp_timer)