# Header-only plugin SDK. Plugins link this target (and Qt/KF6) only; they
# never link pineapple-notepad-lib, so a plugin holds no copy of app state.
add_library(pineapple-notepad-plugin-sdk INTERFACE)
add_library(PineappleNotepad::PluginSdk ALIAS pineapple-notepad-plugin-sdk)

target_include_directories(pineapple-notepad-plugin-sdk
INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}
    # ILexer.h, Scintilla.h, Sci_Position.h: interfaces and constants only.
    "${scintilla_SOURCE_DIR}/include"
)

target_link_libraries(pineapple-notepad-plugin-sdk
INTERFACE
    Qt6::Widgets
    KF6::XmlGui
)

# Where plugins are installed, and the same location relative to the
# executable (the app searches there at runtime).
if(WIN32 OR APPLE)
    set(PN_PLUGIN_INSTALL_DIR "${KDE_INSTALL_BINDIR}/pnplugins" CACHE INTERNAL "")
else()
    set(PN_PLUGIN_INSTALL_DIR "${KDE_INSTALL_LIBDIR}/pineapple-notepad/plugins" CACHE INTERNAL "")
endif()
file(RELATIVE_PATH _pn_plugin_rel
    "${CMAKE_INSTALL_PREFIX}/${KDE_INSTALL_BINDIR}"
    "${CMAKE_INSTALL_PREFIX}/${PN_PLUGIN_INSTALL_DIR}")
set(PN_PLUGIN_RELATIVE_DIR "${_pn_plugin_rel}" CACHE INTERNAL "")
# Build tree: plugins land next to the executable.
set(PN_PLUGIN_BUILD_DIR "${CMAKE_BINARY_DIR}/pnplugins" CACHE INTERNAL "")

# pn_add_plugin(<target> SOURCES ... [LINK ...])
# Builds a plugin module into the build tree's plugin folder and installs it.
function(pn_add_plugin target)
    cmake_parse_arguments(ARG "" "" "SOURCES;LINK" ${ARGN})
    add_library(${target} MODULE ${ARG_SOURCES})
    target_link_libraries(${target} PRIVATE PineappleNotepad::PluginSdk ${ARG_LINK})
    set_target_properties(${target} PROPERTIES
        PREFIX ""
        LIBRARY_OUTPUT_DIRECTORY "${PN_PLUGIN_BUILD_DIR}"
        RUNTIME_OUTPUT_DIRECTORY "${PN_PLUGIN_BUILD_DIR}"
        # Plugins ship their own translations: keep their texts out of the
        # application's .ts files (which collect every target by default).
        QT_EXCLUDE_FROM_TRANSLATION ON
    )
    install(TARGETS ${target}
        LIBRARY DESTINATION "${PN_PLUGIN_INSTALL_DIR}"
        RUNTIME DESTINATION "${PN_PLUGIN_INSTALL_DIR}"
    )
endfunction()
