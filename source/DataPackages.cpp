/* DataPackages.cpp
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

#include "DataPackages.h"

#include "DataFile.h"
#include "DataNode.h"
#include "Files.h"
#include "Logger.h"
#include "Preferences.h"

#include <minizip/unzip.h>

#include <algorithm>
#include <cstdlib>
#include <sstream>

using namespace std;

namespace {
	// The manifest file stored at the root of a data package.
	const char *const MANIFEST_NAME = "data package.txt";

	// Parse the "last supported data version" annotation from the engine's
	// credits.txt: a comment line like "# last supported data version: 0.11.2".
	string ParseSupportedVersion()
	{
		const string credits = Files::Read(Files::Resources() / "credits.txt");
		if(credits.empty())
			return string();

		istringstream in(credits);
		string line;
		const string key = "last supported data version";
		while(getline(in, line))
		{
			string lowered = line;
			for(auto &c : lowered)
				c = tolower(c);

			// Strip comment markers and whitespace from the start of the line.
			size_t offset = 0;
			while(offset < lowered.size() && (lowered[offset] == '#' || isspace(lowered[offset])))
				++offset;
			lowered = lowered.substr(offset);
			if(lowered.rfind(key, 0) != 0)
				continue;

			// The version is the first X.Y.Z-like token after the key.
			istringstream values(line.substr(offset + key.size()));
			string token;
			while(values >> token)
			{
				bool numeric = !token.empty();
				int dots = 0;
				for(char c : token)
				{
					if(c == '.')
						++dots;
					else if(!isdigit(c))
						numeric = false;
				}
				if(numeric && dots >= 1)
					return token;
			}
		}
		return string();
	}

	// Extract a zip archive into the given target directory. Returns whether
	// all files were extracted successfully.
	bool Unzip(const filesystem::path &zipPath, const filesystem::path &target)
	{
		unzFile zip = unzOpen(zipPath.c_str());
		if(!zip)
		{
			Logger::Log("Failed to open data package archive \"" + zipPath.string() + "\".", Logger::Level::WARNING);
			return false;
		}

		bool ok = (unzGoToFirstFile(zip) == UNZ_OK);
		while(ok)
		{
			char filename[1024] = {'\0'};
			unz_file_info info;
			if(unzGetCurrentFileInfo(zip, &info, filename, sizeof(filename), nullptr, 0, nullptr, 0) != UNZ_OK)
			{
				ok = false;
				break;
			}

			filesystem::path entryPath = target / filename;
			if(info.uncompressed_size == 0)
				filesystem::create_directories(entryPath);
			else
			{
				if(unzOpenCurrentFile(zip) != UNZ_OK)
				{
					ok = false;
					break;
				}

				string data(info.uncompressed_size, '\0');
				const int read = unzReadCurrentFile(zip, data.data(), info.uncompressed_size);
				unzCloseCurrentFile(zip);
				if(read != static_cast<int>(info.uncompressed_size))
				{
					ok = false;
					break;
				}

				filesystem::create_directories(entryPath.parent_path());
				auto out = Files::Open(entryPath, true);
				if(!out)
				{
					ok = false;
					break;
				}
				Files::Write(out, data);
			}

			if(unzGoToNextFile(zip) != UNZ_OK)
				break;
		}

		unzClose(zip);
		return ok;
	}

	// Move the contents of a directory up one level, merging into its parent.
	void HoistContents(const filesystem::path &directory)
	{
		for(const auto &entry : filesystem::directory_iterator(directory))
		{
			filesystem::path destination = directory.parent_path() / entry.path().filename();
			filesystem::rename(entry.path(), destination);
		}
		filesystem::remove(directory);
	}
}



const filesystem::path &DataPackages::Directory()
{
	static filesystem::path directory = Files::Config() / "game data";
	return directory;
}



const vector<DataPackages::Package> &DataPackages::List()
{
	static vector<Package> packages;

	packages.clear();
	for(const auto &path : Files::ListDirectories(Directory()))
	{
		Package package;
		package.name = path.filename().string();
		package.path = path;

		DataFile manifest(path / MANIFEST_NAME);
		for(const DataNode &node : manifest)
		{
			if(node.Size() < 2)
				continue;
			if(node.Token(0) == "name")
				package.displayName = node.Token(1);
			else if(node.Token(0) == "version")
				package.version = node.Token(1);
			else if(node.Token(0) == "about")
				package.about = node.Token(1);
		}

		if(package.displayName.empty())
			package.displayName = package.name;
		package.needsNewerEngine = IsNewerThanSupported(package.version);
		package.isActive = (package.name == Preferences::GameDataPackage());

		packages.push_back(std::move(package));
	}

	sort(packages.begin(), packages.end(), [](const Package &a, const Package &b)
	{
		return a.name < b.name;
	});
	return packages;
}



void DataPackages::Delete(const string &name)
{
	const Package *package = Find(name);
	if(!package)
		return;

	if(package->isActive)
		Preferences::SetGameDataPackage(string());

	Files::RmDir(package->path);
}



const DataPackages::Package *DataPackages::Find(const string &name)
{
	for(const auto &package : List())
		if(package.name == name)
			return &package;

	return nullptr;
}



const DataPackages::Package *DataPackages::Active()
{
	return Find(Preferences::GameDataPackage());
}



const filesystem::path &DataPackages::ActivePath()
{
	static filesystem::path activePath;
	const Package *package = Active();
	activePath = package ? package->path : filesystem::path();
	return activePath;
}



const string &DataPackages::SupportedDataVersion()
{
	static const string supportedVersion = ParseSupportedVersion();
	return supportedVersion;
}



bool DataPackages::IsNewerThanSupported(const string &version)
{
	const string &supported = SupportedDataVersion();
	if(version.empty() || supported.empty())
		return false;
	return CompareVersions(version, supported) > 0;
}



int DataPackages::CompareVersions(const string &a, const string &b)
{
	vector<int> numbersA;
	vector<int> numbersB;
	istringstream streamA(a);
	istringstream streamB(b);
	string number;
	while(getline(streamA, number, '.'))
		numbersA.push_back(atoi(number.c_str()));
	while(getline(streamB, number, '.'))
		numbersB.push_back(atoi(number.c_str()));

	const size_t count = max(numbersA.size(), numbersB.size());
	for(size_t i = 0; i < count; ++i)
	{
		int valueA = i < numbersA.size() ? numbersA[i] : 0;
		int valueB = i < numbersB.size() ? numbersB[i] : 0;
		if(valueA < valueB)
			return -1;
		if(valueA > valueB)
			return 1;
	}
	return 0;
}



void DataPackages::ImportArchives()
{
	if(!Files::Exists(Directory()))
		Files::CreateFolder(Directory());

	for(const auto &path : Files::List(Directory()))
	{
		if(path.extension() != ".zip" || !filesystem::is_regular_file(path))
			continue;

		filesystem::path target = Directory() / path.stem();
		filesystem::path marker = target / ".imported";
		if(Files::Exists(marker))
		{
			// Skip already-extracted archives, unless the archive is newer.
			const string saved = Files::Read(marker);
			const string current = to_string(static_cast<long long>(
				filesystem::last_write_time(path).time_since_epoch().count()));
			if(saved == current)
				continue;
		}

		// Clear any previous, failed extraction attempt.
		if(Files::Exists(target))
			continue;

		if(filesystem::create_directory(target) && Unzip(path, target))
		{
			// If the archive contained a single top-level directory, move its
			// contents up, so the package root contains data/, images/, sounds/.
			vector<filesystem::path> entries = Files::ListDirectories(target);
			if(entries.size() == 1 && !Files::Exists(target / MANIFEST_NAME))
				HoistContents(entries.front());

			Files::Write(marker, to_string(static_cast<long long>(
				filesystem::last_write_time(path).time_since_epoch().count())));
			Logger::Log("Imported data package archive \"" + path.filename().string() + "\".", Logger::Level::INFO);
		}
		else
		{
			Logger::Log("Failed to extract data package archive \"" + path.string() + "\".", Logger::Level::WARNING);
			filesystem::remove_all(target);
		}
	}
}