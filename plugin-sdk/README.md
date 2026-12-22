# Pineapple Notepad plugin SDK

Plugins are Qt plugins (shared libraries loaded with `QPluginLoader`) that
implement `Pn::Plugin` from `pineapple-notepad/plugin.h`. The SDK is
header-only and consists of interfaces only, so a plugin links Qt and KF6 but
never the application's own code.

A plugin can:

- register Scintilla lexers (`Host::registerLexer`), optionally with
  per-style background colours derived from the theme;
- register languages (`Host::registerLanguages`), in the same JSON schema as
  `language-config.json`. They are added to the default Language menu;
- add actions and menus with a `KXMLGUIClient` (`Host::addGuiClient`), merged
  into the main window like any KXMLGUI client;
- work on the current editor through Scintilla messages (`Editor::send`).

`plugins/csv` is a complete example.

## Building

In-tree plugins go under `plugins/` and use `pn_add_plugin()`:

```cmake
pn_add_plugin(pn-myplugin SOURCES myplugin.cpp myplugin.h myplugin.json)
```

Build plugins with the same Qt, KF6 and compiler as the application, and set
`"ApiVersion"` in the metadata to `Pn::kPluginApiVersion`. Plugins built for a
different API version are not loaded.

## Where plugins are loaded from

Highest priority first. A plugin id found in several folders is loaded from
the first one:

1. folders in `$PINEAPPLE_NOTEPAD_PLUGIN_PATH` (separated like `PATH`);
2. the per-user folder, `<AppDataLocation>/plugins`
   (on Linux `~/.local/share/pineapple-notepad/plugins`);
3. `pnplugins/` next to the executable (the build tree, Windows, macOS);
4. the install location, `<libdir>/pineapple-notepad/plugins` on Linux.

Use **Settings → Plugins** to turn plugins on or off. Changes take effect
after a restart.
