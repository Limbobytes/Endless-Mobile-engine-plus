/* LanguagePacks.cpp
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

#include "LanguagePacks.h"

#include "DataFile.h"
#include "DataNode.h"
#include "DataPackages.h"
#include "Files.h"
#include "GameVersion.h"
#include "Logger.h"
#include "Preferences.h"
#include "text/Alignment.h"
#include "text/Utf8.h"

#include <algorithm>
#include <unordered_map>



using namespace std;

namespace {
	// The manifest file stored at the root of a language pack.
	const char *const MANIFEST_NAME = "language pack.txt";

	// A language pack's commodity-name dictionary. Commodity names are
	// identifiers, so this file is loaded into a dictionary of its own (see
	// CommodityTranslate) and deliberately kept out of the general display
	// dictionary BuildDictionary builds, where a common-word name like "Food"
	// would be hit by word-level matching and corrupt prose.
	const char *const COMMODITY_FILE = "commodities.txt";

	// The general companion file: translations for other injected substitution
	// values that are fixed English strings (e.g. the mission "passenger" /
	// "passengers" / "a passenger" words). Same isolation rules apply.
	const char *const SUBSTITUTION_FILE = "substitutions.txt";

	// Category names (ship / outfit / bay types). Like commodity names they are
	// data identifiers - ships, outfits, and collapse/filter state all reference
	// them by name - so they are translated through the same isolated
	// dictionary at display points, never renamed in the data.
	const char *const CATEGORY_FILE = "categories.txt";

	// The display-time dictionary of the active pack's engine/ overrides, built
	// lazily on the first lookup and kept for the session (a pack change takes
	// effect on restart).
	unordered_map<string, string> &Dictionary()
	{
		static unordered_map<string, string> dictionary;
		return dictionary;
	}

	bool &DictionaryBuilt()
	{
		static bool built = false;
		return built;
	}

	// The engine's built-in English strings, keyed by stable identifier (see
	// GetString). Loaded lazily from the built-in language pack's engine/
	// files (<Resources>/languages, like the built-in plugins), independent of
	// whether a language pack is active: a pack overrides these entries by
	// using the same identifier as its dictionary key, and a pure English
	// session still gets the engine's own wording from this table.
	unordered_map<string, string> &BuiltinStrings()
	{
		static unordered_map<string, string> builtin;
		return builtin;
	}

	bool &BuiltinBuilt()
	{
		static bool built = false;
		return built;
	}

	// Identifiers for which the "missing string" warning was already logged,
	// so the fallback never spams the log (drawing paths may query the same
	// identifier every frame).
	set<string> &WarnedMissing()
	{
		static set<string> warned;
		return warned;
	}

	// Load the built-in English table from every built-in language pack's
	// engine/ files. A missing built-in pack leaves the table empty: every
	// lookup then falls back to the identifier, and the per-identifier warning
	// points at the packaging problem. One warning notes the missing pack
	// itself, once.
	vector<filesystem::path> EngineFiles(const filesystem::path &packPath)
	{
		vector<filesystem::path> files = Files::RecursiveList(packPath / "engine");
		files.erase(std::remove_if(files.begin(), files.end(),
			[](const filesystem::path &file)
			{
				return file.extension() != ".txt";
			}), files.end());
		sort(files.begin(), files.end());
		return files;
	}

	void LoadBuiltin()
	{
		BuiltinBuilt() = true;

		bool found = false;
		for(const auto &directory : Files::ListDirectories(Files::GlobalLanguages()))
		{
			found = true;
			for(const auto &file : EngineFiles(directory))
			{
				DataFile strings(file);
				for(const DataNode &node : strings)
					if(node.Size() >= 2)
						BuiltinStrings()[node.Token(0)] = node.Token(1);
			}
		}
		if(!found)
			Logger::Log("No built-in language pack in \"" + Files::GlobalLanguages().string() + "\".",
				Logger::Level::WARNING);
	}

	// The pack's engine-text override files: every *.txt under its engine/
	// directory (recursively), sorted for a deterministic merge order. The
	// pack's data/ directory is not read here: it is an official-format
	// overlay loaded as a data source at game load (GameData::LoadSources).
	// Build the dictionary from the active pack's engine/ files. Each line is
	// in the engine's simple format: "English source" "translation". A missing
	// or unreadable engine/ directory simply leaves the dictionary empty, so
	// the game falls back to the engine's own text.
	void BuildDictionary()
	{
		DictionaryBuilt() = true;
		auto &dictionary = Dictionary();

		const LanguagePacks::Pack *pack = LanguagePacks::Active();
		if(!pack)
			return;

		for(const auto &file : EngineFiles(pack->path))
		{
			// engine/commodities.txt, engine/substitutions.txt and
			// engine/categories.txt hold the isolated injected-value
			// dictionary, loaded separately by LoadCommodities; keep them out
			// of the general display dictionary so these values never take
			// part in word-level matching.
			if(file.filename() == COMMODITY_FILE || file.filename() == SUBSTITUTION_FILE
				|| file.filename() == CATEGORY_FILE)
				continue;
			DataFile translations(file);
			for(const DataNode &node : translations)
				if(node.Size() >= 2)
					dictionary[node.Token(0)] = node.Token(1);
		}
	}

	// The commodity-name dictionary of the active pack, built lazily from
	// engine/commodities.txt and kept separate from the general display
	// dictionary (BuildDictionary skips that file). Commodity names are
	// identifiers, so they must never take part in word-level matching; this
	// dictionary is consulted only where a commodity name is injected into
	// composed text (LanguagePacks::CommodityTranslate).
	unordered_map<string, string> &CommodityDictionary()
	{
		static unordered_map<string, string> dictionary;
		return dictionary;
	}

	bool &CommodityDictionaryBuilt()
	{
		static bool built = false;
		return built;
	}

	void LoadCommodities()
	{
		CommodityDictionaryBuilt() = true;

		const LanguagePacks::Pack *pack = LanguagePacks::Active();
		if(!pack)
			return;

		for(const auto &file : EngineFiles(pack->path))
		{
			if(file.filename() != COMMODITY_FILE && file.filename() != SUBSTITUTION_FILE
				&& file.filename() != CATEGORY_FILE)
				continue;
			DataFile translations(file);
			for(const DataNode &node : translations)
				if(node.Size() >= 2)
					CommodityDictionary()[node.Token(0)] = node.Token(1);
		}
	}

	// The fallback pack: the engine's own built-in one, shipped in the
	// resources' "languages" directory (like the built-in plugins). The game
	// always loads at least one language pack: this English pack is active
	// whenever no other pack is, and it is turned off automatically when
	// another pack is activated. If a player imports a pack with the same
	// name, their pack shadows the built-in one.
	string BuiltinFallbackName()
	{
		for(const auto &directory : Files::ListDirectories(Files::GlobalLanguages()))
			return directory.filename().string();
		return string();
	}

	// Parse a "min - max" range from a manifest node's tokens after its key,
	// e.g. `engine 0.11.0 - 0.11.4`. An omitted or "-" bound is open.
	void ParseRange(const DataNode &node, string &minVersion, string &maxVersion)
	{
		minVersion.clear();
		maxVersion.clear();
		const int size = node.Size();
		if(size < 2)
			return;

		if(node.Token(1) == "-")
		{
			if(size >= 3)
				maxVersion = node.Token(2);
			return;
		}
		minVersion = node.Token(1);
		if(size >= 3)
		{
			if(node.Token(2) == "-")
			{
				if(size >= 4)
					maxVersion = node.Token(3);
			}
			else
				maxVersion = node.Token(2);
		}
	}

	// Whether a version lies within [min, max], treating empty bounds as open.
	// An empty version (unknown) is considered to match, so it never warns.
	bool VersionInRange(const string &version, const string &minVersion, const string &maxVersion)
	{
		if(version.empty())
			return true;
		if(!minVersion.empty() && DataPackages::CompareVersions(version, minVersion) < 0)
			return false;
		if(!maxVersion.empty() && DataPackages::CompareVersions(version, maxVersion) > 0)
			return false;
		return true;
	}
}



const filesystem::path &LanguagePacks::Directory()
{
	static filesystem::path directory = Files::UserLanguages();
	return directory;
}



const vector<LanguagePacks::Pack> &LanguagePacks::List()
{
	static vector<Pack> packs;

	packs.clear();

	// A language pack is either a folder in the language directory, or a zip
	// archive there, read directly like the data package archives. Only the
	// manifest is read here, so listing stays cheap. The lambda needs no
	// capture: `packs` has static storage duration.
	auto addPack = [](const filesystem::path &path, bool isArchive, bool isBuiltin)
	{
		Pack pack;
		pack.name = isArchive ? path.stem().string() : path.filename().string();
		pack.path = path;
		pack.isArchive = isArchive;
		pack.isBuiltin = isBuiltin;

		DataFile manifest(path / MANIFEST_NAME);
		for(const DataNode &node : manifest)
		{
			if(node.Size() < 2)
				continue;
			const string &key = node.Token(0);
			if(key == "name")
				pack.displayName = node.Token(1);
			else if(key == "language")
				pack.language = node.Token(1);
			else if(key == "about")
				pack.about = node.Token(1);
			else if(key == "pkg_version")
				pack.pkgVersion = node.Token(1);
			else if(key == "engine")
				ParseRange(node, pack.engineMin, pack.engineMax);
			else if(key == "data")
				ParseRange(node, pack.dataMin, pack.dataMax);
			else if(key == "justify")
				pack.justifyText = !(node.Token(1) == "false" || node.Token(1) == "no");
			else if(key == "alt player name")
				pack.altPlayerName = !(node.Token(1) == "false" || node.Token(1) == "no");
		}

		if(pack.displayName.empty())
			pack.displayName = pack.name;
		packs.push_back(std::move(pack));
	};

	for(const auto &path : Files::ListDirectories(Directory()))
		addPack(path, false, false);
	for(const auto &path : Files::List(Directory()))
		if(path.extension() == ".zip" && filesystem::is_regular_file(path))
			addPack(path, true, false);

	// The engine's own built-in packs. A player-imported pack with the same
	// name shadows the built-in one.
	for(const auto &path : Files::ListDirectories(Files::GlobalLanguages()))
	{
		const string name = path.filename().string();
		bool shadowed = false;
		for(const auto &pack : packs)
			if(pack.name == name)
			{
				shadowed = true;
				break;
			}
		if(!shadowed)
			addPack(path, false, true);
	}

	// If a pack exists both as a folder and as an archive, keep the folder, so
	// the list has no duplicates.
	vector<string> folderNames;
	for(const auto &pack : packs)
		if(!pack.isArchive)
			folderNames.push_back(pack.name);
	packs.erase(std::remove_if(packs.begin(), packs.end(), [&folderNames](const Pack &pack)
	{
		return pack.isArchive && std::find(folderNames.begin(), folderNames.end(), pack.name) != folderNames.end();
	}), packs.end());

	sort(packs.begin(), packs.end(), [](const Pack &a, const Pack &b)
	{
		return a.name < b.name;
	});

	// Mark the effectively active pack: the player's choice if that pack still
	// exists, otherwise the built-in fallback pack. The game always loads at
	// least one language pack, so a stale or empty choice means the built-in
	// English pack is active.
	const string &choice = Preferences::LanguagePack();
	string activeName = BuiltinFallbackName();
	if(!choice.empty())
		for(const auto &pack : packs)
			if(pack.name == choice)
			{
				activeName = choice;
				break;
			}
	for(auto &pack : packs)
		pack.isActive = (pack.name == activeName);

	return packs;
}



bool LanguagePacks::ImportArchive(const string &fileName, const string &data)
{
	const filesystem::path destination = Directory() / fileName;
	if(destination.extension() != ".zip")
	{
		Logger::Log("The file \"" + fileName + "\" is not a language pack (.zip).",
			Logger::Level::WARNING);
		return false;
	}

	Files::Write(destination, data);
	if(!Files::Exists(destination))
	{
		Logger::Log("Unable to import the language pack \"" + fileName + "\".",
			Logger::Level::WARNING);
		return false;
	}
	return true;
}



void LanguagePacks::Delete(const string &name)
{
	const Pack *pack = Find(name);
	if(!pack)
		return;

	// Built-in packs ship with the engine and cannot be removed (the manager
	// explains this before reaching this point).
	if(pack->isBuiltin)
		return;

	if(pack->isActive)
		Preferences::SetLanguagePack(string());

	// RmDir is a recursive remove: it deletes the folder, or the archive file.
	Files::RmDir(pack->path);
}



const LanguagePacks::Pack *LanguagePacks::Find(const string &name)
{
	for(const auto &pack : List())
		if(pack.name == name)
			return &pack;

	return nullptr;
}



const LanguagePacks::Pack *LanguagePacks::Active()
{
	// The effectively active pack: the player's choice, or the built-in
	// fallback when the choice is empty or stale (the game always loads at
	// least one language pack).
	for(const auto &pack : List())
		if(pack.isActive)
			return &pack;

	return nullptr;
}



const filesystem::path &LanguagePacks::ActivePath()
{
	static filesystem::path activePath;
	const Pack *pack = Active();
	activePath = pack ? pack->path : filesystem::path();
	return activePath;
}



void LanguagePacks::Activate(const string &name)
{
	Preferences::SetLanguagePack(name);

	// A pack for a script that must not be stretched (CJK and other block
	// scripts) declares `justify false`: activating it switches the text
	// alignment preference to left. This happens here and only here, at the
	// moment of activation: no load re-applies it, deactivating the pack does
	// not touch the setting, and the player can change the alignment freely
	// afterwards.
	const Pack *pack = Find(name);
	if(pack && !pack->justifyText)
		Preferences::SetTextAlignment(Alignment::LEFT);
}



string LanguagePacks::EngineVersionString()
{
	return GameVersion::Running().ToString();
}



bool LanguagePacks::EngineVersionMatches(const Pack &pack)
{
	static const string engineVersion = GameVersion::Running().ToString();
	return VersionInRange(engineVersion, pack.engineMin, pack.engineMax);
}



bool LanguagePacks::DataVersionMatches(const Pack &pack, const string &dataVersion)
{
	return VersionInRange(dataVersion, pack.dataMin, pack.dataMax);
}



int LanguagePacks::CountEntries(const Pack &pack)
{
	int count = 0;
	for(const auto &file : EngineFiles(pack.path))
	{
		DataFile translations(file);
		for(const DataNode &node : translations)
			if(node.Size() >= 2)
				++count;
	}
	return count;
}



void LanguagePacks::CollectCodepoints(std::set<std::uint32_t> &codepoints)
{
	const Pack *pack = Active();
	if(!pack)
		return;

	// Every text file of the pack may be displayed: the manifest can name the
	// pack in the target language, data/ holds the translated content files,
	// and engine/ holds the dictionary values. A missing directory simply
	// yields no files.
	auto Scan = [&codepoints](const filesystem::path &file)
	{
		const string data = Files::Read(file);
		for(size_t pos = 0; pos < data.size(); )
		{
			const char32_t c = Utf8::DecodeCodePoint(data, pos);
			if(pos == string::npos)
				break;
			// Skip ASCII (already cached at startup) and invalid or non-BMP
			// code points (which the font backend cannot render anyway).
			if(c > 0x7F && c <= 0xFFFF)
				codepoints.insert(c);
		}
	};

	Scan(pack->path / MANIFEST_NAME);
	for(const auto &root : {pack->path / "data", pack->path / "engine"})
		for(const auto &file : Files::RecursiveList(root))
			if(file.extension() == ".txt")
				Scan(file);
}



string LanguagePacks::GetString(const char *id)
{
	if(!BuiltinBuilt())
		LoadBuiltin();
	if(!DictionaryBuilt())
		BuildDictionary();

	const string key = id;

	// A translation of the active pack wins: it may reword even the built-in
	// English, or translate it.
	auto &dictionary = Dictionary();
	auto it = dictionary.find(key);
	if(it != dictionary.end())
		return it->second;

	// Then the engine's built-in English wording.
	auto builtin = BuiltinStrings().find(key);
	if(builtin != BuiltinStrings().end())
		return builtin->second;

	// Neither has it: show the identifier itself rather than nothing, and log
	// once so a packaging mistake is visible but does not spam the log.
	if(WarnedMissing().insert(key).second)
		Logger::Log("No translation or built-in string for \"" + key + "\".",
			Logger::Level::WARNING);
	return key;
}



string LanguagePacks::GetStringFormat(const char *id, const string &arg)
{
	string result = GetString(id);
	const size_t pos = result.find("%s");
	if(pos != string::npos)
		result.replace(pos, 2, arg);
	return result;
}



bool LanguagePacks::AltPlayerName()
{
	// Cached like the dictionary: the active pack cannot change mid-session
	// (a pack change takes effect on restart), and display paths query this
	// every frame.
	static int mode = -1;
	if(mode < 0)
	{
		const Pack *pack = Active();
		mode = (pack && pack->altPlayerName) ? 1 : 0;
	}
	return mode;
}



string LanguagePacks::CommodityTranslate(const string &name)
{
	if(!CommodityDictionaryBuilt())
		LoadCommodities();

	auto it = CommodityDictionary().find(name);
	if(it != CommodityDictionary().end())
		return it->second;

	// No translation: the identifier itself is the English name. The stored
	// commodity name is never modified - only this display copy is returned.
	return name;
}



const string &LanguagePacks::Translate(const string &text)
{
	if(!DictionaryBuilt())
		BuildDictionary();

	auto it = Dictionary().find(text);
	if(it != Dictionary().end())
		return it->second;

	// Built-in fallback: identifier-keyed strings drawn by the engine (for
	// example interfaces.txt values migrated to stable identifiers) resolve to
	// the built-in English when the active pack has no entry for them, instead
	// of showing the raw identifier. English-original keys are unaffected: the
	// built-in table holds identifiers, which never collide with drawn prose.
	if(!BuiltinBuilt())
		LoadBuiltin();
	auto builtin = BuiltinStrings().find(text);
	if(builtin != BuiltinStrings().end())
		return builtin->second;

	return text;
}



string LanguagePacks::LocalizeFormat(const string &format, const string &arg)
{
	string result = Translate(format);
	const size_t pos = result.find("%s");
	if(pos != string::npos)
		result.replace(pos, 2, arg);
	return result;
}
