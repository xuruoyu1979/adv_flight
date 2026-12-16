idf_component_register(
    SRCS "main.c" "game.c" "fb.c" "world.c" "model.c" "stack.c" "terrain.c" "cockpit.c" "imu.c" "bmi270_config.c"
    INCLUDE_DIRS "."
    EMBED_FILES "world.bin"
)
target_compile_options(${COMPONENT_LIB} PRIVATE -O3)
