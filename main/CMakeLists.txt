idf_component_register(
    SRCS "platform.c" "main_app.cpp" "audio.cpp" "imu.c" "bmi270_config.c"
    INCLUDE_DIRS "." "wf"
)
target_compile_options(${COMPONENT_LIB} PRIVATE -O3)
