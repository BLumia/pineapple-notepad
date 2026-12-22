# Parsing, sorting, lexer and editor operations; shared by the plugin module
# and the tests.
add_library(pn-csv-core STATIC
    csvutil.cpp csvutil.h
    csvlexer.cpp csvlexer.h
    csveditor.cpp csveditor.h
)
set_target_properties(pn-csv-core PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(pn-csv-core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(pn-csv-core PUBLIC PineappleNotepad::PluginSdk)

pn_add_plugin(pn-csv
SOURCES
    csvplugin.cpp csvplugin.h csvplugin.json
    csvsortdialog.cpp csvsortdialog.h
LINK
    pn-csv-core
)
qt_add_resources(pn-csv csvplugin_ui
    PREFIX "/pineapple-notepad-csv"
    FILES csvpluginui.rc
)
