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
#include "../Logger.h"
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
			const string file = tag.substr(tag.find('>') + 1);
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

	// The registered font file with the given name (without extension), or an
	// empty source.
	FontSource FindRegisteredFont(const string &name)
	{
		for(const auto &entry : Entries())
			if(entry.stem == name)
				return FontSource(entry.path, 0);
		return FontSource();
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



vector<FontSource> FontRegistry::BuildFontChain()
{
	vector<FontSource> chain;

	// Only fonts that actually exist are added, so the chain degrades
	// gracefully.
	const auto appendIfExists = [](vector<FontSource> &chain, const FontSource &source)
	{
		if(!source.path.empty() && Files::Exists(source.path)
			&& std::find(chain.begin(), chain.end(), source) == chain.end())
			chain.push_back(source);
	};

	appendIfExists(chain, FindRegisteredFont(Preferences::PriorityFont()));
	appendIfExists(chain, FindRegisteredFont(Preferences::BaseFont()));
	if(chain.empty())
	{
		// The configured fonts are unavailable: fall back to the defaults.
		appendIfExists(chain, FontSource(FontsDirectory() / "Ubuntu-Regular.ttf", 0));
		appendIfExists(chain, FontSource(FontsDirectory() / "DroidSansFallback.ttf", 0));
	}

	for(const FontSource &source : SystemFonts())
		appendIfExists(chain, source);

	return chain;
}