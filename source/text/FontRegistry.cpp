/* FontRegistry.cpp
Copyright (c) 2026 by the ES-Rework contributors

Endless Sky is free software: you can redistribute it and/or modify it under the
terms of the GNU General Public License as published by the Free Software
Foundation, either version 3 of the License, or (at your option) any later version.

Endless Sky is distributed in the hope that it will be useful, but WITHOUT ANY
WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
PARTICULAR PURPOSE. See the GNU General Public License for more details.

You should have received a copy of the GNU General Public License along with
this program. if not, see <https://www.gnu.org/licenses/>.
*/

#include "FontRegistry.h"

#include "../DataFile.h"
#include "../DataNode.h"
#include "../DataWriter.h"
#include "../Files.h"
#include "../Logger.h"

#include <algorithm>

using namespace std;

namespace {
	// A font entry: a built-in font from the manifest, or the player's font.
	struct FontEntry {
		std::string name; // File name with extension, e.g. "Ubuntu-Regular.ttf".
		std::string stem; // File name without extension, e.g. "Ubuntu-Regular".
		std::filesystem::path path;
		std::string category; // "base", "priority", or "user".
		bool isUser = false;
	};

	const filesystem::path &FontsDirectory()
	{
		static const filesystem::path fontsDirectory = Files::Resources() / "fonts";
		return fontsDirectory;
	}

	// Whether the font registry and its states have been built already.
	bool &EntriesBuilt()
	{
		static bool built = false;
		return built;
	}

	bool &StatesBuilt()
	{
		static bool built = false;
		return built;
	}

	// Whether the player switched a font's role or imported a font since the
	// game launched. Roles have no session-start snapshot to compare against
	// (the loaded role is the persisted one), and an import invalidates the
	// state cache, so neither is visible to the enabled-state comparison in
	// HasChanged(); remember them here instead.
	bool &RolesChanged()
	{
		static bool changed = false;
		return changed;
	}

	bool &Imported()
	{
		static bool imported = false;
		return imported;
	}

	// The (mutable) storage of the font entries.
	vector<FontEntry> &EntriesStorage()
	{
		static vector<FontEntry> entries;
		return entries;
	}

	// All font entries: built-in fonts (in the order the manifest lists them),
	// then the player's fonts (sorted by name).
	const vector<FontEntry> &Entries()
	{
		if(!EntriesBuilt())
		{
			EntriesBuilt() = true;
			auto &entries = EntriesStorage();

			DataFile manifest(FontsDirectory() / "manifest.txt");
			for(const DataNode &node : manifest)
			{
				if(node.Token(0) != "font" || node.Size() < 2)
					continue;
				FontEntry entry;
				entry.name = node.Token(1);
				entry.stem = entry.name.substr(0, entry.name.find('.'));
				entry.path = FontsDirectory() / entry.name;
				for(const DataNode &child : node)
					if(child.Token(0) == "category" && child.Size() >= 2)
						entry.category = child.Token(1);
				entries.push_back(std::move(entry));
			}

			// The player's fonts are copied into their own folder, so they are
			// always available even if the original file is removed.
			vector<filesystem::path> userFonts = Files::List(Files::UserFonts());
			sort(userFonts.begin(), userFonts.end());
			for(const auto &path : userFonts)
			{
				const string extension = path.extension().string();
				if(extension != ".ttf" && extension != ".otf" && extension != ".ttc")
					continue;
				FontEntry entry;
				entry.name = path.filename().string();
				entry.stem = path.stem().string();
				entry.path = path;
				entry.isUser = true;
				entries.push_back(std::move(entry));
			}
		}
		return EntriesStorage();
	}

	// The fonts enabled by default: the base and priority fonts that preserve
	// the game's original look.
	bool IsEnabledByDefault(const string &stem)
	{
		return stem == "DroidSansFallback" || stem == "Ubuntu-Regular";
	}

	// The enabled state and role of each font, loaded from fonts.txt. Fonts not
	// listed there default to IsEnabledByDefault and the "base" role.
	struct FontState {
		bool enabled = false; // The state after the next restart.
		bool current = false; // The state this session started with.
		bool loaded = false; // Whether the state was read from fonts.txt.
		string role; // "priority" or "base", for the player's fonts.
	};

	map<string, FontState> &States()
	{
		static map<string, FontState> states;
		if(!StatesBuilt())
		{
			StatesBuilt() = true;

			// Read the persisted state.
			DataFile fonts(Files::Config() / "fonts.txt");
			for(const DataNode &node : fonts)
			{
				if(node.Token(0) == "state")
					for(const DataNode &child : node)
						if(child.Size() == 2)
						{
							FontState &state = states[child.Token(0)];
							state.enabled = child.Value(1);
							state.current = child.Value(1);
							state.loaded = true;
						}
				else if(node.Token(0) == "role")
					for(const DataNode &child : node)
						if(child.Size() == 2 && (child.Token(1) == "priority" || child.Token(1) == "base"))
							states[child.Token(0)].role = child.Token(1);
			}

			// Fill in the defaults for the fonts not listed.
			for(const auto &entry : Entries())
				if(!states[entry.stem].loaded)
				{
					states[entry.stem].enabled = IsEnabledByDefault(entry.stem);
					states[entry.stem].current = states[entry.stem].enabled;
				}
		}
		return states;
	}

	// The role of a font: built-in fonts keep the role from the manifest, while
	// the player's fonts have a role chosen in the fonts manager ("priority" or
	// "base", defaulting to "base").
	const string &RoleOf(const FontEntry &entry)
	{
		if(!entry.isUser)
			return entry.category;
		if(States()[entry.stem].role.empty())
			States()[entry.stem].role = "base";
		return States()[entry.stem].role;
	}

	void SaveStates()
	{
		DataWriter out(Files::Config() / "fonts.txt");

		out.Write("state");
		out.BeginChild();
		{
			for(const auto &entry : Entries())
				out.Write(entry.stem, States()[entry.stem].enabled);
		}
		out.EndChild();

		out.Write("role");
		out.BeginChild();
		{
			for(const auto &entry : Entries())
				if(entry.isUser)
					out.Write(entry.stem, RoleOf(entry));
		}
		out.EndChild();
	}

	// Parses an XML attribute value out of a tag, e.g. the "3" of index="3".
	string XmlAttribute(const string &tag, const string &name)
	{
		const string key = name + "=\"";
		size_t pos = tag.find(key);
		if(pos == string::npos)
			return string();
		pos += key.size();
		size_t end = tag.find('"', pos);
		if(end == string::npos)
			return string();
		return tag.substr(pos, end - pos);
	}

	// Parses the Android system font configuration: the font families that the
	// platform's font fallback chain is built from, e.g. the fonts inside a
	// Noto collection. Returns the fonts relative to /system/fonts, with the
	// face index inside each font collection.
	vector<FontSource> ParseSystemFontsXml(const string &xml)
	{
		// The platform font chain can list hundreds of fonts, most of them for
		// scripts the game never shows. Cap the chain, keeping the order the
		// platform prefers.
		constexpr size_t MAX_SYSTEM_FONTS = 64;

		vector<FontSource> sources;
		const string prefix = "/system/fonts/";

		size_t pos = 0;
		while(pos < xml.size())
		{
			const size_t start = xml.find("<font", pos);
			if(start == string::npos)
				break;
			size_t end = xml.find("</font>", start);
			if(end == string::npos)
				break;

			const string tag = xml.substr(start, end - start);
			// The file name is the first line after the <font ...> tag. Some
			// entries (variable fonts) have child elements, e.g. <axis>, after
			// the file name, which are not part of it.
			size_t nameBegin = tag.find('>');
			if(nameBegin == string::npos)
			{
				pos = end;
				continue;
			}
			++nameBegin;
			size_t nameEnd = tag.find('<', nameBegin);
			if(nameEnd == string::npos)
				nameEnd = tag.size();
			string file = tag.substr(nameBegin, nameEnd - nameBegin);
			// Trim the whitespace around the file name.
			const size_t first = file.find_first_not_of(" \t\r\n");
			if(first == string::npos)
			{
				pos = end;
				continue;
			}
			file = file.substr(first, file.find_last_not_of(" \t\r\n") - first + 1);

			if(!file.empty() && file.find('/') == string::npos)
			{
				const string index = XmlAttribute(tag, "index");
				FontSource source;
				source.path = prefix + file;
				source.faceIndex = index.empty() ? 0 : atoi(index.c_str());
				if(std::find_if(sources.begin(), sources.end(), [&source](const FontSource &other)
				{
					return other.path == source.path && other.faceIndex == source.faceIndex;
				}) == sources.end())
					sources.push_back(std::move(source));
				if(sources.size() >= MAX_SYSTEM_FONTS)
					break;
			}
			pos = end;
		}

		return sources;
	}

	// The system fonts to fall back to. On Android the real font chain is
	// parsed from the platform's font configuration, which knows the correct
	// face inside each font collection; if it cannot be read (the platform may
	// restrict access to it), a small hardcoded list is used instead.
	vector<FontSource> SystemFonts()
	{
#if defined(__ANDROID__) || defined(__linux__)
		const string xml = Files::Read("/system/etc/fonts.xml");
		if(!xml.empty())
		{
			vector<FontSource> sources = ParseSystemFontsXml(xml);
			if(!sources.empty())
				return sources;
		}
#endif

		static const vector<FontSource> candidates = {
#ifdef __ANDROID__
			{"/system/fonts/DroidSansFallbackFull.ttf", 0},
			{"/system/fonts/NotoSansCJK-Regular.ttc", 0},
			{"/system/fonts/NotoSansThai-Regular.ttf", 0},
			{"/system/fonts/NotoSansArabic-Regular.ttf", 0},
			{"/system/fonts/NotoSansDevanagari-Regular.ttf", 0},
			{"/system/fonts/NotoSansHebrew-Regular.ttf", 0}
#endif
		};
		return candidates;
	}

	// The registered font with the given name (without extension), or an
	// empty path.
	filesystem::path FindRegisteredFont(const string &name)
	{
		for(const auto &entry : Entries())
			if(entry.stem == name)
				return entry.path;
		return filesystem::path();
	}
}



vector<FontRegistry::Font> FontRegistry::FontList()
{
	vector<Font> fonts;
	for(const auto &entry : Entries())
	{
		Font font;
		font.name = entry.stem;
		font.category = RoleOf(entry);
		font.isUser = entry.isUser;
		fonts.push_back(std::move(font));
	}
	return fonts;
}



vector<FontSource> FontRegistry::BuildFontChain()
{
	vector<FontSource> chain;

	// Only fonts that actually exist and are enabled are added, so the chain
	// degrades gracefully.
	const auto appendIfExists = [](vector<FontSource> &chain, const FontSource &source)
	{
		if(!source.path.empty() && Files::Exists(source.path)
			&& std::find(chain.begin(), chain.end(), source) == chain.end())
			chain.push_back(source);
	};

	// Glyphs are rendered by the first font in the chain that provides them.
	// The player's fonts are appended before the engine's built-in ones of the
	// same role, so an imported font can take precedence; the system fonts are
	// the last resort.
	for(const string &category : {"priority", "base"})
	{
		for(const auto &entry : Entries())
			if(entry.isUser && States()[entry.stem].enabled && RoleOf(entry) == category)
				appendIfExists(chain, FontSource(entry.path, 0));
		for(const auto &entry : Entries())
			if(!entry.isUser && entry.category == category && States()[entry.stem].enabled)
				appendIfExists(chain, FontSource(entry.path, 0));
	}

	// The system fonts are the last resort, so text remains readable even when
	// every other font is disabled.
	for(const FontSource &source : SystemFonts())
		appendIfExists(chain, source);

	return chain;
}



bool FontRegistry::SwitchRole(const string &name)
{
	for(const auto &entry : Entries())
		if(entry.stem == name)
		{
			// Built-in fonts keep the role from the manifest.
			if(!entry.isUser)
				return false;
			States()[entry.stem].role = RoleOf(entry) == "priority" ? "base" : "priority";
			SaveStates();
			RolesChanged() = true;
			return true;
		}

	return false;
}



bool FontRegistry::ImportFont(const filesystem::path &file)
{
	if(!Files::Exists(file))
		return false;

	const filesystem::path destination = Files::UserFonts() / file.filename();
	string data = Files::Read(file);
	if(data.empty())
	{
		Logger::Log("Unable to import the font \"" + file.string() + "\".", Logger::Level::WARNING);
		return false;
	}
	return ImportFontData(file.filename().string(), data);
}



bool FontRegistry::ImportFontData(const string &fileName, const string &data)
{
	const filesystem::path destination = Files::UserFonts() / fileName;
	const string extension = destination.extension().string();
	if(extension != ".ttf" && extension != ".otf" && extension != ".ttc")
	{
		Logger::Log("The file \"" + fileName + "\" is not a font file (.ttf, .otf, .ttc).",
			Logger::Level::WARNING);
		return false;
	}

	Files::Write(destination, data);
	if(!Files::Exists(destination))
	{
		Logger::Log("Unable to import the font \"" + fileName + "\".", Logger::Level::WARNING);
		return false;
	}

	// A newly imported font is enabled by default, unless it was disabled
	// before (a re-import of a font the player turned off).
	const string stem = destination.stem().string();
	if(!States()[stem].loaded)
		States()[stem].enabled = true;
	SaveStates();
	Invalidate();
	Imported() = true;
	return true;
}



void FontRegistry::Invalidate()
{
	EntriesStorage().clear();
	States().clear();
	EntriesBuilt() = false;
	StatesBuilt() = false;
}



bool FontRegistry::DeleteFont(const string &name)
{
	for(const auto &entry : Entries())
		if(entry.stem == name && entry.isUser)
		{
			Files::Delete(entry.path);
			SaveStates();
			return true;
		}

	// Built-in fonts cannot be deleted, only turned off.
	return false;
}



bool FontRegistry::IsEnabled(const string &name)
{
	return States()[name].enabled;
}



void FontRegistry::SetEnabled(const string &name, bool enabled)
{
	States()[name].enabled = enabled;
	SaveStates();
}



bool FontRegistry::HasChanged()
{
	for(const auto &it : States())
		if(it.second.enabled != it.second.current)
			return true;
	return RolesChanged() || Imported();
}