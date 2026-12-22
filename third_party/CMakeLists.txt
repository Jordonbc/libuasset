# Centralised third-party dependency integration.
#
# Production dependencies are always configured. Testing-only dependencies are
# configured only when BUILD_TESTING is enabled.

add_subdirectory(blake3)

if(BUILD_TESTING)
    add_subdirectory(rapidcheck)
endif()
