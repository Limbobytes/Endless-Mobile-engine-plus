/* FontRegistry.cpp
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

#include "FontRegistry.h"

#include "../DataFile.h"
#include "../DataNode.h"
#include "../Files.h"
#include "../Preferences.h"

#include <algorithm>

using namespace std;

namespace {
	// An entry of the engine's built-in font registry.
	struct FontEntry {
		std::string name; // File name with extension, e.g. "Ubuntu-Regular.ttf".
		std::string stem; // File name without extension, e.g. "Ubuntu-Regular".
		std::filesystem::path path;
		std::string category; // "base" or "priority".
	};

	const filesystem::path &FontsDirectory()
	{
		static const filesystem::path fontsDirectory = Files::Resources() / "fonts";
		return fontsDirectory;
	}

	// The fonts registered in the engine's built-in font manifest.
	const vector<FontEntry> &Entries()
	{
		static const vector<FontEntry> entries = [] {
			vector<FontEntry> entries;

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

			return entries;
		}();
		return entries;
	}

	// Fonts installed on the system, used as a last resort. Android ships a
	// complete set of fonts covering most scripts.
	const vector<string> &SystemFontCandidates()
	{
		static const vector<string> candidates = {
#ifdef __ANDROID__
			"/system/fonts/DroidSansFallbackFull.ttf",
			"/system/fonts/NotoSansCJK-Regular.ttc",
			"/system/fonts/NotoSansThai-Regular.ttf",
			"/system/fonts/NotoSansArabic-Regular.ttf",
			"/system/fonts/NotoSansDevanagari-Regular.ttf",
			"/system/fonts/NotoSansHebrew-Regular.ttf"
#endif
		};
		return candidates;
	}

	// The registered font file with the given name (without extension), or an
	// empty path.
	filesystem::path FindRegisteredFont(const string &name)
	{
		for(const auto &entry : Entries())
			if(entry.stem == name)
				return entry.path;
		return filesystem::path();
	}
}



vector<string> FontRegistry::FontNames(const string &category)
{
	vector<string> names;
	for(const auto &entry : Entries())
		if(entry.category == category)
			names.push_back(entry.stem);

	sort(names.begin(), names.end());
	return names;
}



vector<filesystem::path> FontRegistry::BuildFontChain()
{
	vector<filesystem::path> chain;

	auto addRegistered = [&chain](const string &name)
	{
		filesystem::path path = FindRegisteredFont(name);
		if(!path.empty() && std::find(chain.begin(), chain.end(), path) == chain.end())
			chain.push_back(std::move(path));
	};

	addRegistered(Preferences::PriorityFont());
	addRegistered(Preferences::BaseFont());
	if(chain.empty())
	{
		// The configured fonts are unavailable: fall back to the defaults.
		addRegistered("Ubuntu-Regular");
		addRegistered("DroidSansFallback");
	}

	for(const string &candidate : SystemFontCandidates())
	{
		filesystem::path path(candidate);
		if(Files::Exists(path))
			chain.push_back(std::move(path));
	}

	return chain;
}