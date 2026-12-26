/* LanguagePacks.h
Copyright (c) 2026 by the ES-Rework contributors

Endless Sky is free software: you can redistribute it and/or modify it under the
terms of the GNU General Public License as published by the Free Software
Foundation, either version 3 of the License, or (at your option) any later version.

Endless Sky is distributed in the hope that it will be useful, but WITHOUT ANY
WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
PARTICULAR PURPOSE. See the GNU General Public License for more details.

You should have received a copy of the GNU General Public License along with
this program. If not, see <https://www.gnu.org/licenses/>.
*/

#pragma once

#include <cstdint>
#include <filesystem>
#include <set>
#include <string>
#include <vector>



// Language packs translate the game's user-visible text, so that adapting the
// game to another language does not require recompiling or repackaging the
// engine or the data packages.
//
// A language pack is a folder or zip archive inside the language directory
// (Files::UserLanguages), declared by a "language pack.txt" manifest with its
// name, language code, the engine and data version ranges it was written for,
// an about text, and optionally a `justify false` flag for scripts that must
// not be justified. It translates the game in two parts:
//
// - data/: translated copies of the data package's content files, in the
//   official data format. The pack's root is loaded as an extra data source
//   (after the active package, before the plugins), so its nodes replace the
//   package's definitions at load time: the game world is built from the
//   translated text directly.
// - engine/: overrides for the engine's own non-data text (UI labels, dialogs,
//   help), in the engine's simple line format "English source" "translation",
//   files may be organized in subdirectories. These are applied at display
//   time (see text/Font.cpp and text/WrappedText.cpp): the strings stored in
//   game objects, saved games, and data references keep their original wording,
//   and game logic is never affected.
//
// At most one language pack is active at a time; a change takes effect after a
// restart, like data packages and fonts. A pack declares which engine and data
// package versions it was written for; activating a pack, or a data package,
// outside those ranges warns the player but does not refuse the change.
class LanguagePacks {
public:
	// Metadata about a single language pack.
	struct Pack {
		// The name of the pack: its folder name, or the archive's name without
		// the extension.
		std::string name;
		// The manifest fields; the folder name is the default display name.
		std::string displayName;
		// The language code the pack translates into, e.g. "zh".
		std::string language;
		// A description of the pack, from its manifest.
		std::string about;

		// The pack's content version, from its manifest (`pkg_version`). It is
		// an opaque string that the pack author bumps when the pack's content
		// changes in a way the pack itself wants to key on; the engine uses it
		// only to decide whether a saved glyph cache (see text/
		// GlyphCacheArchive) still matches this pack. A pack without this
		// field never uses the glyph cache, in either direction.
		std::string pkgVersion;

		// The engine and data version ranges the pack was written for. Each
		// bound is empty when open (no limit); both empty means unrestricted.
		std::string engineMin;
		std::string engineMax;
		std::string dataMin;
		std::string dataMax;

		// Whether justified paragraphs are acceptable for this language. Packs
		// for CJK and other block scripts declare `justify false` in their
		// manifest: justified text spreads the leftover width of every line
		// into the gaps between words, and CJK text wraps word by character,
		// so the stretching lands between characters and breaks those
		// scripts. Activating such a pack switches the "Text alignment"
		// preference to left, once, at activation (see Activate).
		bool justifyText = true;

		// Whether this pack wants the player's name displayed with the last
		// name before the first name (`alt player name true` in the manifest).
		// Scripts like Chinese write the family name first; without this flag
		// the engine composes "first last", which reads as given-name-first
		// ("华强刘") in those locales. The display order affects composed
		// names only; <first>/<last> substitutions in data text are ordered by
		// the data itself.
		bool altPlayerName = false;

		// Whether the pack is a compressed zip archive, read directly, instead
		// of a folder.
		bool isArchive = false;

		// Whether this pack ships with the engine (in the resources'
		// "languages" directory, like the built-in plugins) rather than being
		// imported by the player. Built-in packs cannot be deleted, and the
		// English one - the engine's fallback language - cannot be deactivated
		// either: the game always loads at least one language pack, and it is
		// turned off automatically when another pack is activated.
		bool isBuiltin = false;

		std::filesystem::path path;

		// Whether this pack is the active one.
		bool isActive = false;
	};

public:
	// The directory where language packs are imported, created on demand.
	static const std::filesystem::path &Directory();

	// All language packs available, sorted by name. Only the manifests are read
	// here, so this stays cheap; the returned reference is valid until the next
	// call.
	static const std::vector<Pack> &List();

	// Import a language pack archive picked with the Android file chooser: it is
	// written into the language folder under the given file name, so it keeps
	// working even if the original file is moved or deleted. Returns false if
	// the name is not a .zip or the data could not be written.
	static bool ImportArchive(const std::string &fileName, const std::string &data);

	// Delete the language pack with the given name, and deselect it if active.
	static void Delete(const std::string &name);

	// The pack with the given name, or nullptr.
	static const Pack *Find(const std::string &name);

	// The active pack, or nullptr if the engine's own text (English) is used.
	static const Pack *Active();

	// The active pack's root path: its data/ subdirectory is loaded as an
	// extra data source and its engine/ subdirectory feeds the display-time
	// dictionary. Empty if no pack is active.
	static const std::filesystem::path &ActivePath();

	// Activate the pack with the given name; an empty name deactivates it.
	// Persists the change, which takes effect after a restart. A pack
	// declaring `justify false` additionally switches the text alignment
	// preference to left; this happens here and only here, at the moment of
	// activation, so no load re-applies it and the player can change the
	// alignment freely afterwards.
	static void Activate(const std::string &name);

	// The running engine's version, e.g. "0.11.2.0".
	static std::string EngineVersionString();

	// Whether the running engine version is within the pack's engine range.
	static bool EngineVersionMatches(const Pack &pack);
	// Whether the given data package version is within the pack's data range.
	static bool DataVersionMatches(const Pack &pack, const std::string &dataVersion);

	// The number of translation entries the pack provides, read from its
	// translations file. Used by the manager's description; not cached.
	static int CountEntries(const Pack &pack);

	// Collect every code point used by the active pack's translated content:
	// the manifest plus all bytes of its data/ and engine/ text files, decoded
	// as UTF-8. The engine uses this to warm its glyph cache during the loading
	// screen, so in-game text never pays the cost of rasterizing a new glyph
	// mid-frame. Non-BMP code points are skipped, as the font backend does not
	// support them; code points already cached are simply not re-rasterized.
	static void CollectCodepoints(std::set<std::uint32_t> &codepoints);

	// Translate a UI string identified by a stable identifier, e.g.
	// "extensions.data.help". The identifier is looked up first in the active
	// pack's dictionary (so a translation overrides the built-in wording),
	// then in the engine's built-in English table
	// (<Files::Resources()>/strings/builtin-en.txt), and if neither has it,
	// the identifier itself is returned and a warning is logged once per
	// identifier. Unlike Localize, the lookup key never collides with game
	// content, because only the engine uses these identifiers.
	static std::string GetString(const char *id);

	// GetString for composed strings: translate the identifier, then
	// substitute its first "%s" placeholder with the given argument. The
	// translation must keep the "%s" placeholder.
	static std::string GetStringFormat(const char *id, const std::string &arg);

	// Translate a display string: the active pack's translation if it has one,
	// otherwise the string itself. This is the display-only hook used by the
	// text renderer; it never modifies stored strings or game logic. Returns a
	// reference that stays valid (the dictionary outlives the session, and a
	// miss returns the given string).
	// Whether the active pack wants the player's name displayed with the last
	// name before the first name (see Pack::altPlayerName). Fixed for the
	// session, like the dictionary: a pack change takes effect on restart.
	static bool AltPlayerName();

	static const std::string &Translate(const std::string &text);

	// Translate an identifier-valued display name through the isolated
	// dictionary: commodity names and mission substitution words
	// (engine/commodities.txt, engine/substitutions.txt) and category names
	// (engine/categories.txt) in the active pack. These are identifiers (trade
	// prices, cargo holds, missions, save files, ship/outfit definitions, and
	// collapse/filter state all match them by name), so they live in a
	// dictionary of their own instead of the general display dictionary, where
	// a common-word name like "Food" would be hit by word-level matching and
	// corrupt untranslated prose. Consult this only at display points (composed
	// text injection, drawn headers/labels). Returns the name itself (English)
	// when the active pack has no translation. The stored name is never
	// modified.
	static std::string CommodityTranslate(const std::string &name);

	// Format a translated string: translate the format, then substitute its
	// first "%s" placeholder with the given argument. Use this for composed
	// strings (e.g. dialogs naming a file) that the renderer cannot translate as
	// a whole; the translation must keep the "%s" placeholder.
	static std::string LocalizeFormat(const std::string &format, const std::string &arg);
};


// Convenience wrappers for call sites that build composed UI text.
inline std::string Localize(const std::string &text)
{
	return LanguagePacks::Translate(text);
}

inline std::string LocalizeFormat(const std::string &format, const std::string &arg)
{
	return LanguagePacks::LocalizeFormat(format, arg);
}

// Compose a person's name in the active pack's display order: last name
// first when the pack declares `alt player name` (scripts that write the
// family name first), first name otherwise. Either name may be empty; then
// the other is returned alone, without a stray space.
inline std::string OrderedName(const std::string &first, const std::string &last)
{
	if(LanguagePacks::AltPlayerName())
		return last.empty() ? first : (first.empty() ? last : last + " " + first);
	return first.empty() ? last : (last.empty() ? first : first + " " + last);
}

// Convenience wrappers for the identifier-based UI strings (see GetString).
inline std::string GetString(const char *id)
{
	return LanguagePacks::GetString(id);
}

inline std::string GetStringFormat(const char *id, const std::string &arg)
{
	return LanguagePacks::GetStringFormat(id, arg);
}
