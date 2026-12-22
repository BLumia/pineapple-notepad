# Parsing, sorting, lexer and editor operations; shared by the plugin module
# and the tests.
add_library(pn-csv-core STATIC
    csvutil.cpp csvutil.h
    csvlexer.cpp csvlexer.h
    csveditor.cpp csveditor.h
    csvcolumnoutline.cpp csvcolumnoutline.h
    csvcolumnaligner.cpp csvcolumnaligner.h
    csvdelimiterdialog.cpp csvdelimiterdialog.h
)
set_target_properties(pn-csv-core PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    QT_EXCLUDE_FROM_TRANSLATION ON # translated in pn-csv_sv.ts, not the app's files
)
target_include_directories(pn-csv-core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(pn-csv-core PUBLIC PineappleNotepad::PluginSdk)

pn_add_plugin(pn-csv
SOURCES
    csvplugin.cpp csvplugin.h csvplugin.json
    csvsortdialog.cpp csvsortdialog.h
    csvcolumnsdialog.cpp csvcolumnsdialog.h
LINK
    pn-csv-core
)
# Qt Linguist translations, embedded under :/pn-csv/i18n. Update the .ts
# files with: cmake --build <builddir> --target pn-csv_lupdate
qt_add_translations(pn-csv
    SOURCE_TARGETS pn-csv pn-csv-core
    TS_FILES translations/pn-csv_sv.ts
    RESOURCE_PREFIX "/pn-csv/i18n"
    LUPDATE_TARGET pn-csv_lupdate
    LRELEASE_TARGET pn-csv_lrelease
    LUPDATE_OPTIONS -no-ui-lines -locations none
)

qt_add_resources(pn-csv csvplugin_ui
    PREFIX "/pineapple-notepad-csv"
    FILES csvpluginui.rc
)
