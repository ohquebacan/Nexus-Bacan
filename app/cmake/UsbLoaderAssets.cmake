# Only app resources, no upstream update/feed definitions or unused themes.
if(NOT DEFINED SOURCE_DIR OR NOT DEFINED DEST OR NOT DEST MATCHES "/usbloader-romfs$")
    message(FATAL_ERROR "Expected an explicit generated usbloader-romfs directory")
endif()
file(MAKE_DIRECTORY "${DEST}/themes")
file(COPY "${SOURCE_DIR}/assets/usb-loader-icon.jpg" "${SOURCE_DIR}/assets/romfs/logo-nexus.png" "${SOURCE_DIR}/assets/romfs/logo-oqb.png" "${SOURCE_DIR}/assets/romfs/insignia-usb.png" "${SOURCE_DIR}/assets/romfs/cartucho.png" DESTINATION "${DEST}")
file(COPY "${SOURCE_DIR}/assets/usb-loader-icon.jpg" DESTINATION "${DEST}")
# Nexus Bacán: las fotos y piezas de los ambientes realistas del Estante.
file(COPY "${SOURCE_DIR}/assets/romfs/estante" DESTINATION "${DEST}")
# Clean the retired integrated installer from incremental Manager builds.
file(REMOVE "${DEST}/nexus-hats/hats-installer.bin" "${DEST}/nexus-hats/hekate_ipl_mod.ini" "${DEST}/nexus-hats/nexus-exclusions.json")
foreach(folder certs theme i18n fonts)
    file(COPY "${SOURCE_DIR}/assets/romfs/${folder}" DESTINATION "${DEST}")
endforeach()
file(MAKE_DIRECTORY "${DEST}/nexus")
file(COPY "${SOURCE_DIR}/assets/romfs/nexus/repair-catalog.nxrc"
          "${SOURCE_DIR}/assets/romfs/nexus/title-catalogue.json"
     DESTINATION "${DEST}/nexus")
file(COPY "${SOURCE_DIR}/assets/romfs/themes/base_black_theme.ini"
          "${SOURCE_DIR}/assets/romfs/themes/usb_loader_theme.ini"
     DESTINATION "${DEST}/themes")
# Nexus Bacán: los temas de OQB.
file(GLOB bacan_themes "${SOURCE_DIR}/assets/romfs/themes/bacan_*.ini")
file(COPY ${bacan_themes} DESTINATION "${DEST}/themes")
# Preserve upstream translation sources and attribution. Rebrand the generated
# runtime copies, including keys matching rebranded generic dialog messages.
file(GLOB translations "${DEST}/i18n/*.json")
foreach(path IN LISTS translations)
    file(READ "${path}" text)
    string(REPLACE "Sphaira" "Nexus Bacán" text "${text}")
    string(REPLACE "sphaira" "Nexus Bacán" text "${text}")
    file(WRITE "${path}" "${text}")
endforeach()
