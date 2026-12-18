# Built-in High DPI plugin

This plugin is bundled with the engine. It provides double resolution (`@2x`)
graphics and is always loaded, unless it is turned off in the Preferences
screen's Plugins page (like any other plugin). It cannot be deleted, because it
is part of the engine.

To fill it with art, place the official endless-sky-high-dpi release's `images`
contents into the `images` folder here (e.g. `images/ship/kestrel@2x.png`), for
each platform that ships the engine:

- Desktop builds: this folder (`plugins/high dpi/images`).
- Android builds: `android/app/src/main/assets/endless-sky-data/plugins/high dpi/images`.

The plugin stays active (but empty) until art is added; an empty plugin has no
effect on the game.
