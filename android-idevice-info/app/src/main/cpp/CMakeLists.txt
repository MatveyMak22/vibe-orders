cmake_minimum_required(VERSION 3.22.1)
project("idevice-bridge" C)

# --------------------------------------------------------------------------
# Build mode:
#   - Default: direct lockdown protocol (no external dependencies)
#   - With DEPS_DIR pointing to cross-compiled libs: uses libimobiledevice
# --------------------------------------------------------------------------

set(BRIDGE_SOURCES
    native_bridge.c
    usb_transport.c
    android_usbmuxd.c
)

add_library(idevice-bridge SHARED ${BRIDGE_SOURCES})

target_link_libraries(idevice-bridge
    android
    log
)

# Check if cross-compiled dependencies are available
if(DEFINED DEPS_DIR AND EXISTS "${DEPS_DIR}/lib/${ANDROID_ABI}")
    message(STATUS "Using libimobiledevice from ${DEPS_DIR}")

    target_compile_definitions(idevice-bridge PRIVATE USE_LIBIMOBILEDEVICE)

    target_include_directories(idevice-bridge PRIVATE
        ${DEPS_DIR}/include
    )

    # Import pre-built shared libraries
    # libplist
    add_library(plist SHARED IMPORTED)
    set_target_properties(plist PROPERTIES
        IMPORTED_LOCATION ${DEPS_DIR}/lib/${ANDROID_ABI}/libplist-2.0.so
    )

    # libusbmuxd
    add_library(usbmuxd SHARED IMPORTED)
    set_target_properties(usbmuxd PROPERTIES
        IMPORTED_LOCATION ${DEPS_DIR}/lib/${ANDROID_ABI}/libusbmuxd-2.0.so
    )

    # libimobiledevice-glue
    add_library(imobiledevice-glue SHARED IMPORTED)
    set_target_properties(imobiledevice-glue PROPERTIES
        IMPORTED_LOCATION ${DEPS_DIR}/lib/${ANDROID_ABI}/libimobiledevice-glue-1.0.so
    )

    # libimobiledevice
    add_library(imobiledevice SHARED IMPORTED)
    set_target_properties(imobiledevice PROPERTIES
        IMPORTED_LOCATION ${DEPS_DIR}/lib/${ANDROID_ABI}/libimobiledevice-1.0.so
    )

    # OpenSSL (if used)
    if(EXISTS "${DEPS_DIR}/lib/${ANDROID_ABI}/libssl.so")
        add_library(ssl SHARED IMPORTED)
        set_target_properties(ssl PROPERTIES
            IMPORTED_LOCATION ${DEPS_DIR}/lib/${ANDROID_ABI}/libssl.so
        )
        add_library(crypto SHARED IMPORTED)
        set_target_properties(crypto PROPERTIES
            IMPORTED_LOCATION ${DEPS_DIR}/lib/${ANDROID_ABI}/libcrypto.so
        )
        target_link_libraries(idevice-bridge ssl crypto)
    endif()

    target_link_libraries(idevice-bridge
        imobiledevice
        usbmuxd
        imobiledevice-glue
        plist
    )

    # Copy .so files to jniLibs for APK packaging
    file(GLOB DEP_LIBS "${DEPS_DIR}/lib/${ANDROID_ABI}/*.so")
    foreach(lib ${DEP_LIBS})
        get_filename_component(lib_name ${lib} NAME)
        configure_file(${lib}
            ${CMAKE_SOURCE_DIR}/../jniLibs/${ANDROID_ABI}/${lib_name}
            COPYONLY
        )
    endforeach()

else()
    message(STATUS "Building without libimobiledevice (direct lockdown mode)")
    message(STATUS "To use libimobiledevice, run scripts/build-deps-android.sh first")
    message(STATUS "Then set -DDEPS_DIR=<path> in cmake arguments")
endif()
