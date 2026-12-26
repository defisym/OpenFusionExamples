function(ofe_mixer_bridge target)
    set(bridge "${CMAKE_CURRENT_FUNCTION_LIST_DIR}")
    set(ext "${bridge}/../..")
    # BinaryData's quoted Encryption.h must resolve to the mobile file adapter.
    configure_file("${ext}/_DeLib/BinaryData.h" "${CMAKE_CURRENT_BINARY_DIR}/bridge/BinaryData.h" COPYONLY)
    set(dll "${OFE_SOUNDTOUCH_SOURCE}/source/SoundTouchDLL")
    target_sources(${target} PRIVATE "${bridge}/Mixer.cpp" "${dll}/SoundTouchDLL.cpp")
    target_compile_features(${target} PRIVATE cxx_std_20)
    target_include_directories(${target} BEFORE PRIVATE "${bridge}" "${CMAKE_CURRENT_BINARY_DIR}/bridge"
        "${bridge}/.." "${ext}/_3rdLib" "${ext}/_DeLib" "${dll}")
    target_link_libraries(${target} PRIVATE SoundTouch)
endfunction()
