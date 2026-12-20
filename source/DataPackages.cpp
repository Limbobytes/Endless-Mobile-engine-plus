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


}



const filesystem::path &DataPackages::Directory()
{
	static filesystem::path directory = Files::Config() / "game data";
	return directory;
}



const vector<DataPackages::Package> &DataPackages::List()
{
	static vector<Package> packages;
	auto &packagesRef = packages;

	packages.clear();

	// A data package is either a folder in the game data directory, or a zip
	// archive there. Zip archives stay compressed and are read directly, like
	// the zipped plugins are: their content does not need to be extracted
	// first. (The archives must be standard deflate zips, which is what the
	// engine's zip reader supports.) Note that Files::List only returns files,
	// while the folders are listed separately.
	auto addPackage = [&packagesRef](const filesystem::path &path, bool isArchive)
	{
		Package package;
		package.name = isArchive ? path.stem().string() : path.filename().string();
		package.path = path;
		package.isArchive = isArchive;

		// The manifest is read from the package's root, through the zip when
		// the package is an archive.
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
	};

	// The folder packages, then the compressed (zip) ones.
	for(const auto &path : Files::ListDirectories(Directory()))
		addPackage(path, false);
	for(const auto &path : Files::List(Directory()))
		if(path.extension() == ".zip" && filesystem::is_regular_file(path))
			addPackage(path, true);

	// If a package exists both as a folder and as an archive, keep the folder
	// (it may have been extracted earlier), so the list has no duplicates.
	vector<string> folderNames;
	for(const auto &package : packages)
		if(!package.isArchive)
			folderNames.push_back(package.name);
	packages.erase(std::remove_if(packages.begin(), packages.end(), [&folderNames](const Package &package)
	{
		return package.isArchive && std::find(folderNames.begin(), folderNames.end(), package.name) != folderNames.end();
	}), packages.end());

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

	// Replace symbolic links with real copies: a package must keep working even
	// if the player moves or deletes the original folder it was linked from.
	for(const auto &path : Files::ListDirectories(Directory()))
	{
		error_code ec;
		if(!filesystem::is_symlink(path, ec))
			continue;

		const filesystem::path temporary = Directory() / (path.filename().string() + ".import");
		filesystem::remove_all(temporary, ec);
		filesystem::copy(path, temporary, filesystem::copy_options::recursive, ec);
		if(ec)
		{
			Logger::Log("Failed to copy the linked data package \"" + path.string() + "\" into the game data folder.",
				Logger::Level::WARNING);
			continue;
		}
		filesystem::remove(path, ec);
		filesystem::rename(temporary, path, ec);
		Logger::Log("Copied the data package \"" + path.filename().string() + "\" into the game data folder.",
			Logger::Level::INFO);
	}

	// Zip archives stay compressed and are read directly, like the zipped
	// plugins: there is nothing to extract.
}



bool DataPackages::ImportArchive(const string &fileName, const string &data)
{
	const filesystem::path destination = Directory() / fileName;
	if(destination.extension() != ".zip")
	{
		Logger::Log("The file \"" + fileName + "\" is not a data package (.zip).",
			Logger::Level::WARNING);
		return false;
	}

	Files::Write(destination, data);
	if(!Files::Exists(destination))
	{
		Logger::Log("Unable to import the data package \"" + fileName + "\".", Logger::Level::WARNING);
		return false;
	}
	return true;
}