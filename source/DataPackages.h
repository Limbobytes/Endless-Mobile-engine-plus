/* DataPackages.h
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

#include <filesystem>
#include <string>
#include <vector>



// Game data packages separate the game's story content from the engine: the
// engine carries only the UI data it needs to boot, and the player imports one
// or more data packages (folders or zip archives), of which exactly one can be
// active at a time.
//
// A data package is a folder inside the game data directory (Files::GameDataPackages)
// containing the game content: data/ (except UI data), images/, sounds/, and a
// "data package.txt" manifest declaring its name, version, and about text.
class DataPackages {
public:
	// Metadata about a single data package.
	struct Package {
		// The name of the package: its folder name, or the archive's name
		// without the extension.
		std::string name;
		// The manifest fields, with the folder name as the default display name.
		std::string displayName;
		// The game data version the package was written for, e.g. "0.11.2".
		std::string version;
		// A description of the package, from its manifest.
		std::string about;

		// Whether the package is a compressed zip archive, read directly,
		// instead of a folder.
		bool isArchive = false;

		std::filesystem::path path;

		// Whether the package's version is newer than the engine supports.
		bool needsNewerEngine = false;

		// Whether this package is the active one.
		bool isActive = false;
	};

public:
	// The directory where data packages are imported, created on demand.
	static const std::filesystem::path &Directory();

	// All data packages available for import, sorted by name. The returned
	// reference stays valid until the next call.
	static const std::vector<Package> &List();

	// Unzip any data package archives placed in the game data directory.
	static void ImportArchives();

	// Import a data package archive picked with the Android file chooser: it
	// is written into the game data folder under the given file name, so it
	// keeps working even if the original file is moved or deleted. Returns
	// false if the name is not a .zip or the data could not be written.
	static bool ImportArchive(const std::string &fileName, const std::string &data);

	// Delete the data package with the given name, and deselect it if active.
	static void Delete(const std::string &name);

	// The package with the given name, or nullptr.
	static const Package *Find(const std::string &name);

	// The active package, or nullptr if the engine-only content is used.
	static const Package *Active();

	// The path a package's content should be loaded from: the active package's
	// path, or an empty path if the engine-only content is used.
	static const std::filesystem::path &ActivePath();

	// The last game data version this engine supports, from its credits.txt.
	static const std::string &SupportedDataVersion();

	// Whether the given version is newer than the engine supports.
	static bool IsNewerThanSupported(const std::string &version);

	// Compare two "X.Y.Z" version strings. Returns a negative, zero, or
	// positive value. Unparseable versions compare as equal.
	static int CompareVersions(const std::string &a, const std::string &b);
};