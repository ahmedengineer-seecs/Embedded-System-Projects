idf_component_register(SRCS "led.c" "main.c"
                            "app_config.c"
                            "sensor.c"
                            "temp.c"
                            "m95.c"
                            "telemetry.c"
                            "portal.c"
                            "util.c"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES esp_driver_gpio
                                     esp_driver_i2c
                                     esp_driver_uart
                                     esp_event
                                     esp_http_server
                                     esp_netif
                                     esp_timer
                                     esp_wifi
                                     lwip
                                     nvs_flash
                       EMBED_TXTFILES "web/index.html")
