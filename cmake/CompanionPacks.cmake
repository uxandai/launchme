# The assistant's downloads (included after CompanionManifest.cmake; tools/companion-assets.ps1 publishes them on the `companion-assets` release):
# companion-memory-win-x64.zip (ONNX Runtime, the model, its tokenizer and their notices) and
# companion-characters.zip (res/companion/<key>/<costume>/*.webp). The ZIP's own bytes may differ between
# builds; the publishing script compares what is inside (names and CRCs) before uploading a new one.
if(WIN32)
    set(COMPANION_PACKS_DIR "${CMAKE_BINARY_DIR}/companion-packs")
    set(memory_stage "${COMPANION_PACKS_DIR}/memory")
    set(memory_files onnxruntime.dll model.onnx sentencepiece.bpe.model onnxruntime-license.txt onnxruntime-third-party-notices.txt)
    add_custom_command(OUTPUT "${COMPANION_PACKS_DIR}/companion-memory-win-x64.zip"
        COMMAND ${CMAKE_COMMAND} -E rm -rf "${memory_stage}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${memory_stage}"
        COMMAND ${CMAKE_COMMAND} -E copy "${companion_ort_SOURCE_DIR}/runtimes/win-x64/native/onnxruntime.dll" "${COMPANION_MODEL_DIR}/model.onnx"
            "${COMPANION_MODEL_DIR}/sentencepiece.bpe.model" "${memory_stage}/"
        COMMAND ${CMAKE_COMMAND} -E copy "${companion_ort_SOURCE_DIR}/LICENSE" "${memory_stage}/onnxruntime-license.txt"
        COMMAND ${CMAKE_COMMAND} -E copy "${companion_ort_SOURCE_DIR}/ThirdPartyNotices.txt" "${memory_stage}/onnxruntime-third-party-notices.txt"
        COMMAND ${CMAKE_COMMAND} -E chdir "${memory_stage}" ${CMAKE_COMMAND} -E tar cf "${COMPANION_PACKS_DIR}/companion-memory-win-x64.zip"
            --format=zip "--mtime=2026-01-01 00:00:00 UTC" -- ${memory_files}
        DEPENDS "${companion_ort_SOURCE_DIR}/runtimes/win-x64/native/onnxruntime.dll" "${COMPANION_MODEL_DIR}/model.onnx" "${COMPANION_MODEL_DIR}/sentencepiece.bpe.model"
        VERBATIM)
    set(character_files "")
    foreach(sprite IN LISTS LAUNCHME_COMPANION_SPRITES)
        file(RELATIVE_PATH relative "${LAUNCHME_RES_DIR}/companion" "${sprite}")
        list(APPEND character_files "${relative}")
    endforeach()
    list(SORT character_files)
    list(JOIN character_files "\n" character_list)
    file(CONFIGURE OUTPUT "${COMPANION_PACKS_DIR}/characters.txt" CONTENT "${character_list}\n")
    add_custom_command(OUTPUT "${COMPANION_PACKS_DIR}/companion-characters.zip"
        COMMAND ${CMAKE_COMMAND} -E chdir "${LAUNCHME_RES_DIR}/companion" ${CMAKE_COMMAND} -E tar cf "${COMPANION_PACKS_DIR}/companion-characters.zip"
            --format=zip "--mtime=2026-01-01 00:00:00 UTC" "--files-from=${COMPANION_PACKS_DIR}/characters.txt"
        DEPENDS ${LAUNCHME_COMPANION_SPRITES} "${COMPANION_PACKS_DIR}/characters.txt"
        VERBATIM)
    add_custom_target(companion_packs DEPENDS "${COMPANION_PACKS_DIR}/companion-memory-win-x64.zip" "${COMPANION_PACKS_DIR}/companion-characters.zip")
endif()
