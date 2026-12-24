/* ExtensionPanel.cpp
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

#include "ExtensionPanel.h"

#include "Color.h"
#include "Command.h"
#include "DataPackages.h"
#include "DialogPanel.h"
#ifdef __ANDROID__
#include "AndroidFile.h"
#endif
#include "LanguagePacks.h"
#include "text/Font.h"
#include "text/FontRegistry.h"
#include "text/FontSet.h"
#include "Files.h"
#include "GameData.h"
#include "Information.h"
#include "Interface.h"
#include "Preferences.h"
#include "RenderBuffer.h"
#include "Screen.h"
#include "image/Sprite.h"
#include "image/SpriteSet.h"
#include "shader/PointerShader.h"
#include "shader/SpriteShader.h"
#include "shader/StarField.h"
#include "text/Table.h"
#include "text/Truncate.h"
#include "text/WrappedText.h"
#include "UI.h"

using namespace std;

namespace {
	// The row height of the list, in pixels.
	constexpr int ROW_HEIGHT = 20;

	// The layout box names of each tab's list and description.
	const char *ListBoxName(char page)
	{
		return page == 'd' ? "package list" : (page == 'l' ? "language list" : "font list");
	}

	const char *DescriptionBoxName(char page)
	{
		return page == 'd' ? "package description" : (page == 'l' ? "language description" : "font description");
	}

	// Format a version range "min - max" for display; an empty bound is open.
	string FormatRange(const string &minVersion, const string &maxVersion)
	{
		if(minVersion.empty())
			return "... - " + maxVersion;
		if(maxVersion.empty())
			return minVersion + " - ...";
		return minVersion + " - " + maxVersion;
	}
}



ExtensionPanel::ExtensionPanel()
{
	ui = GameData::Interfaces().Get("extensions");
	listBox = ui->GetBox(ListBoxName(page));
	descriptionBox = ui->GetBox(DescriptionBoxName(page));

	listScroll.SetDisplaySize(listBox.Height());
	descriptionScroll.SetDisplaySize(descriptionBox.Height());
	listClip = make_unique<RenderBuffer>(listBox.Dimensions());

	activePackage = Preferences::GameDataPackage();
	// The package the game loaded at startup: the configured one, if it still
	// exists. A stale configuration counts as no active package; clear it in
	// the saved preferences too, so it does not come back.
	if(!activePackage.empty() && !DataPackages::Find(activePackage))
	{
		activePackage.clear();
		Preferences::SetGameDataPackage(activePackage);
	}
	startupActivePackage = activePackage;
	selectedPackage = activePackage;

	activeLanguage = Preferences::LanguagePack();
	// The same stale-configuration cleanup for the language pack.
	if(!activeLanguage.empty() && !LanguagePacks::Find(activeLanguage))
	{
		activeLanguage.clear();
		Preferences::SetLanguagePack(activeLanguage);
	}
	startupActiveLanguage = activeLanguage;
	selectedLanguage = activeLanguage;

	Refresh();
}



void ExtensionPanel::Step()
{
	listScroll.Step();
	descriptionScroll.Step();
}



void ExtensionPanel::Draw()
{
	glClear(GL_COLOR_BUFFER_BIT);
	GameData::Background().Draw(Point());

	Information info;
	if(needsRestart)
		info.SetCondition("restart required");
	else if(page == 'd')
		info.SetCondition("show data title");
	else if(page == 'l')
		info.SetCondition("show language title");
	else
		info.SetCondition("show fonts title");
	if(page == 'd')
		info.SetCondition("show data");
	else if(page == 'l')
		info.SetCondition("show language");
	else
		info.SetCondition("show fonts");
	GameData::Interfaces().Get("menu background")->Draw(info, this);
	ui->Draw(info, this);

	// The layout boxes follow the active tab.
	listBox = ui->GetBox(ListBoxName(page));
	descriptionBox = ui->GetBox(DescriptionBoxName(page));
	if(listClip->Dimensions() != listBox.Dimensions())
		listClip = make_unique<RenderBuffer>(listBox.Dimensions());

	packageZones.clear();
	fontZones.clear();
	languageZones.clear();
	DrawTab();
}



void ExtensionPanel::DrawTab()
{
	if(page == 'd')
		DrawPackages();
	else if(page == 'l')
		DrawLanguages();
	else
		DrawFonts();
}



void ExtensionPanel::DrawPackages()
{
	const Color &back = *GameData::Colors().Get("faint");
	const Color &bright = *GameData::Colors().Get("bright");
	const Color &medium = *GameData::Colors().Get("medium");

	const Sprite *box[2] = {SpriteSet::Get("ui/unchecked"), SpriteSet::Get("ui/checked")};

	// Redirect drawing to the clipped list buffer.
	auto target = listClip->SetTarget();

	Table table;
	table.AddColumn(
		listClip->Left() + box[0]->Width(),
		Layout(listBox.Width() - box[0]->Width(), Truncate::MIDDLE)
	);
	table.SetUnderline(listClip->Left() + box[0]->Width(), listClip->Right());

	int firstY = listClip->Top();
	table.DrawAt(Point(0, firstY - static_cast<int>(listScroll.AnimatedValue())));

	const auto &packages = DataPackages::List();

	for(const auto &package : packages)
	{
		const string &name = package.name;
		packageZones.emplace_back(listBox.Center() + table.GetCenterPoint(), table.GetRowSize(), name);

		const bool isSelected = (name == selectedPackage);
		if(isSelected || name == hoverItem)
			table.DrawHighlight(back);

		const Sprite *sprite = box[package.isActive];
		const Point topLeft = table.GetRowBounds().TopLeft() - Point(sprite->Width(), 0.);
		Rectangle spriteBounds = Rectangle::FromCorner(topLeft, Point(sprite->Width(), sprite->Height()));
		SpriteShader::Draw(sprite, spriteBounds.Center());

		Rectangle zoneBounds = spriteBounds + listBox.Center();
		const bool displayed = table.GetPoint().Y() > listClip->Top() - 20
			&& table.GetPoint().Y() < listClip->Bottom() - table.GetRowBounds().Height() + 20;
		if(displayed)
			AddZone(zoneBounds, [this, name, isActive = package.isActive, version = package.version]()
			{
				// Clicking a package's checkbox turns it on or off, like the
				// fonts' enabled-state checkboxes: turning one on replaces the
				// previously active package (only one can be active at a time).
				// The change takes effect after a restart.
				selectedPackage = name;
				activePackage = isActive ? string() : name;
				Preferences::SetGameDataPackage(activePackage);
				// Warn (but do not block) if the active language pack was not
				// written for this package's data version.
				if(!isActive)
					WarnIfLanguageDataRangeMismatch(version);
				Refresh();
			});

		string text = package.displayName;
		if(package.isArchive)
			text += GetString("extensions.package.suffix-archive");
		if(!package.version.empty())
			text += package.needsNewerEngine
				? GetStringFormat("extensions.package.suffix-version-newer", package.version)
				: GetStringFormat("extensions.package.suffix-version", package.version);

		if(isSelected)
			table.Draw(text, bright);
		else
			table.Draw(text, medium);
	}

	if(packages.empty())
		table.Draw(GetString("extensions.data.empty-list"), medium);

	// Return to drawing on the screen.
	target.Deactivate();

	listClip->SetFadePadding(
		listScroll.IsScrollAtMin() ? 0 : 20,
		listScroll.IsScrollAtMax() ? 0 : 20
	);
	listClip->Draw(listBox.Center());

	// Draw the scroll pointers of the list.
	const Point UP{0, -1};
	const Point DOWN{0, 1};
	const Point POINTER_OFFSET{0, 5};
	if(listScroll.Scrollable())
	{
		Rectangle topRight({listBox.Right(), listBox.Top() + POINTER_OFFSET.Y()}, {20.0, 20.0});
		PointerShader::Draw(topRight.Center(), UP, 10.f, 10.f, 5.f,
			Color(listScroll.IsScrollAtMin() ? .2f : .8f, 0.f));
		AddZone(topRight, [this]() { listScroll.Scroll(-Preferences::ScrollSpeed()); });

		Rectangle bottomRight(listBox.BottomRight() - POINTER_OFFSET, {20.0, 20.0});
		PointerShader::Draw(bottomRight.Center(), DOWN, 10.f, 10.f, 5.f,
			Color(listScroll.IsScrollAtMax() ? .2f : .8f, 0.f));
		AddZone(bottomRight, [this]() { listScroll.Scroll(Preferences::ScrollSpeed()); });
	}

	// Draw the description of the selected package.
	if(descriptionBuffer)
	{
		descriptionBuffer->SetFadePadding(
			descriptionScroll.IsScrollAtMin() ? 0 : 20,
			descriptionScroll.IsScrollAtMax() ? 0 : 20
		);
		descriptionBuffer->Draw(descriptionBox.Center(), descriptionBox.Dimensions(),
			Point(0, static_cast<int>(descriptionScroll.AnimatedValue())));
	}
}



void ExtensionPanel::DrawLanguages()
{
	const Color &back = *GameData::Colors().Get("faint");
	const Color &bright = *GameData::Colors().Get("bright");
	const Color &medium = *GameData::Colors().Get("medium");

	const Sprite *box[2] = {SpriteSet::Get("ui/unchecked"), SpriteSet::Get("ui/checked")};

	// Redirect drawing to the clipped list buffer.
	auto target = listClip->SetTarget();

	Table table;
	table.AddColumn(
		listClip->Left() + box[0]->Width(),
		Layout(listBox.Width() - box[0]->Width(), Truncate::MIDDLE)
	);
	table.SetUnderline(listClip->Left() + box[0]->Width(), listClip->Right());

	int firstY = listClip->Top();
	table.DrawAt(Point(0, firstY - static_cast<int>(listScroll.AnimatedValue())));

	const auto &packs = LanguagePacks::List();

	for(const auto &pack : packs)
	{
		const string &name = pack.name;
		languageZones.emplace_back(listBox.Center() + table.GetCenterPoint(), table.GetRowSize(), name);

		const bool isSelected = (name == selectedLanguage);
		if(isSelected || name == hoverItem)
			table.DrawHighlight(back);

		const Sprite *sprite = box[pack.isActive];
		const Point topLeft = table.GetRowBounds().TopLeft() - Point(sprite->Width(), 0.);
		Rectangle spriteBounds = Rectangle::FromCorner(topLeft, Point(sprite->Width(), sprite->Height()));
		SpriteShader::Draw(sprite, spriteBounds.Center());

		Rectangle zoneBounds = spriteBounds + listBox.Center();
		const bool displayed = table.GetPoint().Y() > listClip->Top() - 20
			&& table.GetPoint().Y() < listClip->Bottom() - table.GetRowBounds().Height() + 20;
		if(displayed)
			AddZone(zoneBounds, [this, name, isActive = pack.isActive, isBuiltin = pack.isBuiltin]()
			{
				// The built-in fallback pack cannot be deactivated: the game
				// always loads at least one language pack. It is turned off
				// automatically when another pack is activated.
				if(isActive && isBuiltin)
				{
					GetUI().Push(DialogPanel::Info(GetString("extensions.language.builtin-disable")));
					return;
				}
				// Clicking a language pack's checkbox turns it on or off: turning
				// one on replaces the previously active pack (only one can be
				// active at a time). The change takes effect after a restart;
				// activating a pack that declares `justify false` also switches
				// the text alignment to left, at this moment only.
				selectedLanguage = name;
				activeLanguage = isActive ? string() : name;
				LanguagePacks::Activate(activeLanguage);
				// Warn (but do not block) if the pack does not match the current
				// engine or data package versions.
				if(!isActive)
					WarnIfLanguageVersionMismatch(name);
				Refresh();
			});

		// The list shows the display name and the language code.
		string text = pack.displayName;
		if(!pack.language.empty())
			text += " [" + pack.language + "]";

		if(isSelected)
			table.Draw(text, bright);
		else
			table.Draw(text, medium);
	}

	if(packs.empty())
		table.Draw(GetString("extensions.language.empty-list"), medium);

	// Return to drawing on the screen.
	target.Deactivate();

	listClip->SetFadePadding(
		listScroll.IsScrollAtMin() ? 0 : 20,
		listScroll.IsScrollAtMax() ? 0 : 20
	);
	listClip->Draw(listBox.Center());

	// Draw the scroll pointers of the list.
	const Point UP{0, -1};
	const Point DOWN{0, 1};
	const Point POINTER_OFFSET{0, 5};
	if(listScroll.Scrollable())
	{
		Rectangle topRight({listBox.Right(), listBox.Top() + POINTER_OFFSET.Y()}, {20.0, 20.0});
		PointerShader::Draw(topRight.Center(), UP, 10.f, 10.f, 5.f,
			Color(listScroll.IsScrollAtMin() ? .2f : .8f, 0.f));
		AddZone(topRight, [this]() { listScroll.Scroll(-Preferences::ScrollSpeed()); });

		Rectangle bottomRight(listBox.BottomRight() - POINTER_OFFSET, {20.0, 20.0});
		PointerShader::Draw(bottomRight.Center(), DOWN, 10.f, 10.f, 5.f,
			Color(listScroll.IsScrollAtMax() ? .2f : .8f, 0.f));
		AddZone(bottomRight, [this]() { listScroll.Scroll(Preferences::ScrollSpeed()); });
	}

	// Draw the description of the selected language pack.
	if(descriptionBuffer)
	{
		descriptionBuffer->SetFadePadding(
			descriptionScroll.IsScrollAtMin() ? 0 : 20,
			descriptionScroll.IsScrollAtMax() ? 0 : 20
		);
		descriptionBuffer->Draw(descriptionBox.Center(), descriptionBox.Dimensions(),
			Point(0, static_cast<int>(descriptionScroll.AnimatedValue())));
	}
}



void ExtensionPanel::DrawFonts()
{
	const Color &back = *GameData::Colors().Get("faint");
	const Color &bright = *GameData::Colors().Get("bright");
	const Color &medium = *GameData::Colors().Get("medium");

	const Sprite *box[2] = {SpriteSet::Get("ui/unchecked"), SpriteSet::Get("ui/checked")};

	// Redirect drawing to the clipped list buffer.
	auto target = listClip->SetTarget();

	Table table;
	table.AddColumn(
		listClip->Left() + box[0]->Width(),
		Layout(listBox.Width() - box[0]->Width(), Truncate::MIDDLE)
	);
	table.SetUnderline(listClip->Left() + box[0]->Width(), listClip->Right());

	int firstY = listClip->Top();
	table.DrawAt(Point(0, firstY - static_cast<int>(listScroll.AnimatedValue())));

	for(const auto &font : FontRegistry::FontList())
	{
		const string &name = font.name;
		fontZones.emplace_back(listBox.Center() + table.GetCenterPoint(), table.GetRowSize(), name);

		const bool isSelected = (name == selectedFont);
		if(isSelected || name == hoverItem)
			table.DrawHighlight(back);

		const Sprite *sprite = box[FontRegistry::IsEnabled(name)];
		const Point topLeft = table.GetRowBounds().TopLeft() - Point(sprite->Width(), 0.);
		Rectangle spriteBounds = Rectangle::FromCorner(topLeft, Point(sprite->Width(), sprite->Height()));
		SpriteShader::Draw(sprite, spriteBounds.Center());

		Rectangle zoneBounds = spriteBounds + listBox.Center();
		const bool displayed = table.GetPoint().Y() > listClip->Top() - 20
			&& table.GetPoint().Y() < listClip->Bottom() - table.GetRowBounds().Height() + 20;
		if(displayed)
			AddZone(zoneBounds, [this, name]()
			{
				// Clicking the font's checkbox turns it on or off.
				FontRegistry::SetEnabled(name, !FontRegistry::IsEnabled(name));
				needsRestart = FontRegistry::HasChanged();
				selectedFont = name;
				Refresh();
			});

		// The list shows the font names only; the details and the controls of the
		// selected font are on the right.
		if(isSelected)
			table.Draw(name, bright);
		else
			table.Draw(name, FontRegistry::IsEnabled(name) ? medium : *GameData::Colors().Get("dim"));
	}

	if(FontRegistry::FontList().empty())
		table.Draw("(No fonts.)", medium);

	// Return to drawing on the screen.
	target.Deactivate();

	listClip->SetFadePadding(
		listScroll.IsScrollAtMin() ? 0 : 20,
		listScroll.IsScrollAtMax() ? 0 : 20
	);
	listClip->Draw(listBox.Center());

	// Draw the scroll pointers of the list.
	const Point UP{0, -1};
	const Point DOWN{0, 1};
	const Point POINTER_OFFSET{0, 5};
	if(listScroll.Scrollable())
	{
		Rectangle topRight({listBox.Right(), listBox.Top() + POINTER_OFFSET.Y()}, {20.0, 20.0});
		PointerShader::Draw(topRight.Center(), UP, 10.f, 10.f, 5.f,
			Color(listScroll.IsScrollAtMin() ? .2f : .8f, 0.f));
		AddZone(topRight, [this]() { listScroll.Scroll(-Preferences::ScrollSpeed()); });

		Rectangle bottomRight(listBox.BottomRight() - POINTER_OFFSET, {20.0, 20.0});
		PointerShader::Draw(bottomRight.Center(), DOWN, 10.f, 10.f, 5.f,
			Color(listScroll.IsScrollAtMax() ? .2f : .8f, 0.f));
		AddZone(bottomRight, [this]() { listScroll.Scroll(Preferences::ScrollSpeed()); });
	}

	// Draw the description of the selected font.
	if(descriptionBuffer)
	{
		descriptionBuffer->SetFadePadding(
			descriptionScroll.IsScrollAtMin() ? 0 : 20,
			descriptionScroll.IsScrollAtMax() ? 0 : 20
		);
		descriptionBuffer->Draw(descriptionBox.Center(), descriptionBox.Dimensions(),
			Point(0, static_cast<int>(descriptionScroll.AnimatedValue())));
	}

	// Draw the role selector of a user-imported font, in the same checkbox
	// style as the enabled-state checkboxes of the list: touch devices have no
	// keyboard for the 'r' key. Built-in fonts keep the role from the manifest,
	// so they get no selector.
	// Bind the list to a named reference so it outlives `selected`: FontList()
	// returns by value, and a pointer into the temporary would dangle the moment
	// the loop ends - the role read below for the checkbox state, and the name and
	// category captured by the click handlers, would then read freed memory.
	// (RenderFontDescription already binds it this way; the selector did not.)
	const auto &fonts = FontRegistry::FontList();
	const FontRegistry::Font *selected = nullptr;
	for(const auto &font : fonts)
		if(font.name == selectedFont)
		{
			selected = &font;
			break;
		}
	if(selected && selected->isUser)
	{
		const Font &font = FontSet::Get(14);
		const Color &medium = *GameData::Colors().Get("medium");
		const Color &bright = *GameData::Colors().Get("bright");

		const bool isPriority = (selected->category == "priority");
		// The picker labels are identifier-based UI strings (see
		// RenderFontDescription); the roles compared in the zones below stay
		// engine-internal values.
		const string roleLabel = GetString("extensions.fonts.picker-role");
		const string priorityLabel = GetString("extensions.fonts.picker-priority");
		const string baseLabel = GetString("extensions.fonts.picker-base");
		const int labelW = font.Width(roleLabel);
		const int priorityW = font.Width(priorityLabel);
		const int baseW = font.Width(baseLabel);
		const int boxW = box[0]->Width();

		// Lay the row out horizontally, centered in the description box.
		const int rowWidth = labelW + 8 + boxW + 4 + priorityW + 16 + boxW + 4 + baseW;
		const int x = static_cast<int>(descriptionBox.Center().X()) - rowWidth / 2;
		const int y = static_cast<int>(descriptionBox.Bottom()) - 30;

		font.Draw(roleLabel, Point(x, y - font.Height() / 2), medium);

		// The priority option.
		const Point priorityBoxCenter(x + labelW + 8 + boxW / 2., y);
		SpriteShader::Draw(box[isPriority], priorityBoxCenter);
		font.Draw(priorityLabel, Point(priorityBoxCenter.X() + boxW / 2. + 4, y - font.Height() / 2),
			isPriority ? bright : medium);

		// The base option.
		const int baseX = x + labelW + 8 + boxW + 4 + priorityW + 16;
		const Point baseBoxCenter(baseX + boxW / 2., y);
		SpriteShader::Draw(box[!isPriority], baseBoxCenter);
		font.Draw(baseLabel, Point(baseBoxCenter.X() + boxW / 2. + 4, y - font.Height() / 2),
			!isPriority ? bright : medium);

		// Clicking an option switches the role to it; clicking the already
		// active option does nothing.
		AddZone(Rectangle::FromCorner(Point(x + labelW + 4, y - 15),
			Point(4 + boxW + 4 + priorityW + 4, 30)),
			[this, name = selected->name, current = selected->category]()
			{
				if(current != "priority")
				{
					FontRegistry::SwitchRole(name);
					needsRestart = FontRegistry::HasChanged();
					Refresh();
				}
			});
		AddZone(Rectangle::FromCorner(Point(baseX - 4, y - 15),
			Point(4 + boxW + 4 + baseW, 30)),
			[this, name = selected->name, current = selected->category]()
			{
				if(current != "base")
				{
					FontRegistry::SwitchRole(name);
					needsRestart = FontRegistry::HasChanged();
					Refresh();
				}
			});
	}
}



bool ExtensionPanel::KeyDown(SDL_Keycode key, Uint16 mod, const Command &command, bool isNewPress)
{
	if(key == SDLK_DOWN)
		MoveSelection(1);
	else if(key == SDLK_UP)
		MoveSelection(-1);
	else if(key == 'd' || key == 'f' || key == 'l')
	{
		page = key;
		Refresh();
	}
	else if(key == SDLK_RETURN)
	{
		if(page == 'd')
			ActivatePackage();
		else if(page == 'l')
			ActivateLanguage();
		else
			ToggleFont();
	}
	else if(key == 'a' && page == 'd')
		ActivatePackage();
	else if(key == 'x')
	{
		if(page == 'd')
			DeletePackage();
		else if(page == 'l')
			DeleteLanguage();
		else
			DeleteFont();
	}
	else if(key == 'r' && page == 'f')
	{
		// Switch the selected font between the priority and base roles.
		if(!selectedFont.empty() && !FontRegistry::SwitchRole(selectedFont))
			GetUI().Push(DialogPanel::Info(GetString("extensions.fonts.builtin-locked")));
		needsRestart = FontRegistry::HasChanged();
		Refresh();
	}
#ifdef __ANDROID__
	else if(key == 'i' && page == 'd')
	{
		// Import a data package archive, picked with the Android file chooser.
		// It is copied into the game data folder, so it keeps working even if
		// the original file is moved or deleted. The archive stays compressed
		// and is read directly; the file chooser shows all files, and the .zip
		// extension is validated when importing.
		AndroidFile file;
		string name;
		const string data = file.GetFile(GetString("extensions.data.import-title"), "*/*", name);
		if(data.empty() || !DataPackages::ImportArchive(name, data))
		{
			if(!data.empty())
				GetUI().Push(DialogPanel::Info(GetStringFormat("extensions.data.import-failed", name)));
			return true;
		}
		Refresh();
		GetUI().Push(DialogPanel::Info(GetStringFormat("extensions.data.imported", name)));
	}
	else if(key == 'i' && page == 'f')
	{
		// Import a font file, picked with the Android file chooser. It is copied
		// into the player's fonts folder, so it keeps working even if the
		// original file is moved or deleted.
		AndroidFile file;
		string name;
		const string data = file.GetFile(GetString("extensions.fonts.import-title"), "font/*", name);
		if(data.empty() || !FontRegistry::ImportFontData(name, data))
		{
			if(!data.empty())
				GetUI().Push(DialogPanel::Info(GetStringFormat("extensions.fonts.import-failed", name)));
			return true;
		}
		needsRestart = true;
		Refresh();
		GetUI().Push(DialogPanel::Info(GetStringFormat("extensions.fonts.imported", name)));
	}
	else if(key == 'i' && page == 'l')
	{
		// Import a language pack archive, picked with the Android file chooser.
		// It is copied into the language folder, so it keeps working even if the
		// original file is moved or deleted. The archive stays compressed and is
		// read directly.
		AndroidFile file;
		string name;
		const string data = file.GetFile(GetString("extensions.language.import-title"), "*/*", name);
		if(data.empty() || !LanguagePacks::ImportArchive(name, data))
		{
			if(!data.empty())
				GetUI().Push(DialogPanel::Info(GetStringFormat("extensions.language.import-failed", name)));
			return true;
		}
		Refresh();
		GetUI().Push(DialogPanel::Info(GetStringFormat("extensions.language.imported", name)));
	}
#endif
	else if(key == 'b' || key == SDLK_ESCAPE || key == SDLK_AC_BACK || command.Has(Command::MENU))
		GetUI().Pop(this);
	else
		return false;

	return true;
}



bool ExtensionPanel::Click(int x, int y, MouseButton button, int clicks)
{
	if(button != MouseButton::LEFT)
		return false;

	// Don't handle clicks outside of the clipped area.
	const Point point(x, y);
	if(!listBox.Contains(point))
		return true;

	int index = 0;
	for(const auto &zone : packageZones)
	{
		if(zone.Contains(point))
		{
			packageIndex = index;
			selectedPackage = zone.Value();
			page = 'd';
			Refresh();
			break;
		}
		++index;
	}

	index = 0;
	for(const auto &zone : fontZones)
	{
		if(zone.Contains(point))
		{
			fontIndex = index;
			selectedFont = zone.Value();
			page = 'f';
			Refresh();
			break;
		}
		++index;
	}

	index = 0;
	for(const auto &zone : languageZones)
	{
		if(zone.Contains(point))
		{
			languageIndex = index;
			selectedLanguage = zone.Value();
			page = 'l';
			Refresh();
			break;
		}
		++index;
	}

	return true;
}



bool ExtensionPanel::Hover(int x, int y)
{
	hoverItem.clear();
	for(const auto &zone : packageZones)
		if(zone.Contains(Point(x, y)))
		{
			hoverItem = zone.Value();
			break;
		}
	if(hoverItem.empty())
		for(const auto &zone : fontZones)
			if(zone.Contains(Point(x, y)))
			{
				hoverItem = zone.Value();
				break;
			}
	if(hoverItem.empty())
		for(const auto &zone : languageZones)
			if(zone.Contains(Point(x, y)))
			{
				hoverItem = zone.Value();
				break;
			}

	return true;
}



bool ExtensionPanel::Scroll(double dx, double dy)
{
	if(!dy)
		return false;

	listScroll.Scroll(-dy * Preferences::ScrollSpeed());
	return true;
}



void ExtensionPanel::Refresh()
{
	// A configured package that no longer exists is not active; clear the
	// stale entry so it does not come back or look like a pending change.
	if(!activePackage.empty() && !DataPackages::Find(activePackage))
	{
		activePackage.clear();
		Preferences::SetGameDataPackage(activePackage);
	}
	// The same stale-configuration cleanup for the language pack.
	if(!activeLanguage.empty() && !LanguagePacks::Find(activeLanguage))
	{
		activeLanguage.clear();
		Preferences::SetLanguagePack(activeLanguage);
	}

	// The restart indicator covers every pending change in the panel: the data
	// package activation, the language pack activation, and the font states.
	// Mere selection of an item is not a change.
	needsRestart = (activePackage != startupActivePackage)
		|| (activeLanguage != startupActiveLanguage)
		|| FontRegistry::HasChanged();

	if(page == 'd')
	{
		int count = static_cast<int>(DataPackages::List().size());

		// Re-clamp the selection after the package list changed.
		if(!selectedPackage.empty() && !DataPackages::Find(selectedPackage))
			selectedPackage.clear();

		packageIndex = 0;
		bool found = selectedPackage.empty();
		if(!found)
			for(int i = 0; i < count; ++i)
				if(DataPackages::List()[i].name == selectedPackage)
				{
					packageIndex = i;
					found = true;
					break;
				}
		if(!found)
			selectedPackage.clear();

		listScroll.SetMaxValue(max(0, count * ROW_HEIGHT - static_cast<int>(listBox.Height())));
		RenderPackageDescription();
	}
	else if(page == 'l')
	{
		int count = static_cast<int>(LanguagePacks::List().size());

		// Re-clamp the selection after the language pack list changed.
		if(!selectedLanguage.empty() && !LanguagePacks::Find(selectedLanguage))
			selectedLanguage.clear();

		languageIndex = 0;
		bool found = selectedLanguage.empty();
		if(!found)
			for(int i = 0; i < count; ++i)
				if(LanguagePacks::List()[i].name == selectedLanguage)
				{
					languageIndex = i;
					found = true;
					break;
				}
		if(!found)
			selectedLanguage.clear();

		listScroll.SetMaxValue(max(0, count * ROW_HEIGHT - static_cast<int>(listBox.Height())));
		RenderLanguageDescription();
	}
	else
	{
		int count = static_cast<int>(FontRegistry::FontList().size());

		// Re-clamp the selection after the font list changed.
		bool found = false;
		fontIndex = 0;
		for(int i = 0; i < count; ++i)
			if(FontRegistry::FontList()[i].name == selectedFont)
			{
				fontIndex = i;
				found = true;
				break;
			}
		if(!found)
		{
			if(count > 0)
				selectedFont = FontRegistry::FontList().front().name;
			else
				selectedFont.clear();
		}

		listScroll.SetMaxValue(max(0, count * ROW_HEIGHT - static_cast<int>(listBox.Height())));
		RenderFontDescription();
	}
}



void ExtensionPanel::RenderPackageDescription()
{
	const Color &medium = *GameData::Colors().Get("medium");

	const Font &font = FontSet::Get(14);

	// Compose the description text.
	const auto &packages = DataPackages::List();
	const DataPackages::Package *package = nullptr;
	if(!selectedPackage.empty())
		for(const auto &candidate : packages)
			if(candidate.name == selectedPackage)
			{
				package = &candidate;
				break;
			}

	string text;
	if(package)
	{
		text = package->displayName + "\n";
		// Identifier-based UI strings: the lookup key is an engine-only
		// identifier, so it can never collide with game content or word
		// fragments of untranslated wrapped text.
		if(package->version.empty())
			text += GetString("extensions.data.version-unknown") + "\n";
		else
			text += GetStringFormat("extensions.data.version-label", package->version) + "\n";
		if(package->needsNewerEngine)
			text += GetStringFormat("extensions.data.newer-warning",
				DataPackages::SupportedDataVersion()) + "\n";
		text += GetStringFormat("extensions.data.path-label", package->path.string()) + "\n";
		text += GetStringFormat("extensions.data.status-label", GetString(package->isActive
			? "extensions.data.status-active" : "extensions.data.status-not-active")) + "\n";
		if(!package->about.empty())
			text += "\n" + package->about + "\n";
	}
	else
		text = GetString("extensions.data.none-selected") + "\n";

	// The import instructions are always shown at the end.
	text += "\n" + GetString("extensions.data.help");

	// Wrap the text and compute its height, so that we know the scroll bounds.
	WrappedText wrap(font);
	wrap.SetWrapWidth(descriptionBox.Width());
	wrap.Wrap(text);

	int descriptionHeight = 10 + wrap.Height();
	descriptionScroll.SetMaxValue(descriptionHeight);
	if(descriptionHeight < descriptionBox.Height())
		descriptionHeight = descriptionBox.Height();

	// Render the text into an offscreen buffer.
	descriptionScroll.Set(0, 0);
	descriptionBuffer = make_unique<RenderBuffer>(Point(descriptionBox.Width(), descriptionHeight));
	auto target = descriptionBuffer->SetTarget();

	Point top(descriptionBuffer->Left(), descriptionBuffer->Top() + 10);
	wrap.Draw(top, medium);
	target.Deactivate();
}



void ExtensionPanel::RenderLanguageDescription()
{
	const Color &medium = *GameData::Colors().Get("medium");

	const Font &font = FontSet::Get(14);

	// Compose the description text.
	const auto &packs = LanguagePacks::List();
	const LanguagePacks::Pack *pack = nullptr;
	if(!selectedLanguage.empty())
		for(const auto &candidate : packs)
			if(candidate.name == selectedLanguage)
			{
				pack = &candidate;
				break;
			}

	string text;
	if(pack)
	{
		text = pack->displayName + "\n";
		if(!pack->language.empty())
			text += GetStringFormat("extensions.language.language-label", pack->language) + "\n";
		if(pack->engineMin.empty() && pack->engineMax.empty())
			text += GetString("extensions.language.engine-any") + "\n";
		else
			text += GetStringFormat("extensions.language.engine-label",
				FormatRange(pack->engineMin, pack->engineMax)) + "\n";
		if(pack->dataMin.empty() && pack->dataMax.empty())
			text += GetString("extensions.language.data-any") + "\n";
		else
			text += GetStringFormat("extensions.language.data-label",
				FormatRange(pack->dataMin, pack->dataMax)) + "\n";
		text += GetStringFormat("extensions.language.entries-label",
			to_string(LanguagePacks::CountEntries(*pack))) + "\n";
		// The path and status fields share the Data page's identifiers: the
		// wording is identical across the panel's pages.
		text += GetStringFormat("extensions.data.path-label", pack->path.string()) + "\n";
		text += GetStringFormat("extensions.data.status-label", GetString(pack->isActive
			? "extensions.data.status-active" : "extensions.data.status-not-active")) + "\n";
		if(!pack->about.empty())
			text += "\n" + pack->about + "\n";
	}
	else
		text = GetString("extensions.language.none-selected") + "\n";

	// The import instructions are always shown at the end.
	text += "\n" + GetString("extensions.language.help");

	// Wrap the text and compute its height, so that we know the scroll bounds.
	WrappedText wrap(font);
	wrap.SetWrapWidth(descriptionBox.Width());
	wrap.Wrap(text);

	int descriptionHeight = 10 + wrap.Height();
	descriptionScroll.SetMaxValue(descriptionHeight);
	if(descriptionHeight < descriptionBox.Height())
		descriptionHeight = descriptionBox.Height();

	// Render the text into an offscreen buffer.
	descriptionScroll.Set(0, 0);
	descriptionBuffer = make_unique<RenderBuffer>(Point(descriptionBox.Width(), descriptionHeight));
	auto target = descriptionBuffer->SetTarget();

	Point top(descriptionBuffer->Left(), descriptionBuffer->Top() + 10);
	wrap.Draw(top, medium);
	target.Deactivate();
}



void ExtensionPanel::RenderFontDescription()
{
	const Color &medium = *GameData::Colors().Get("medium");

	const Font &font = FontSet::Get(14);

	// Compose the description text.
	const auto &fonts = FontRegistry::FontList();
	const FontRegistry::Font *selected = nullptr;
	for(const auto &candidate : fonts)
		if(candidate.name == selectedFont)
		{
			selected = &candidate;
			break;
		}

	string text;
	if(selected)
	{
		text = selected->name + "\n";
		// User fonts pick their role with the selector below the description;
		// built-in fonts keep the role from the manifest.
		// Identifier-based UI strings, so the lookup key can never collide with
		// game content or word fragments of untranslated wrapped text.
		if(!selected->isUser)
		{
			const string role = GetString(selected->category == "priority"
					? "extensions.fonts.role-priority" : "extensions.fonts.role-base")
				+ GetString("extensions.fonts.role-fixed");
			text += GetStringFormat("extensions.fonts.role-label", role) + "\n";
		}
		text += GetStringFormat("extensions.fonts.origin-label", GetString(selected->isUser
			? "extensions.fonts.origin-imported" : "extensions.fonts.origin-builtin")) + "\n";
		text += GetStringFormat("extensions.fonts.status-label", GetString(
			FontRegistry::IsEnabled(selected->name)
				? "extensions.fonts.status-enabled" : "extensions.fonts.status-disabled")) + "\n";
	}
	else
		text = GetString("extensions.fonts.none-selected") + "\n";

	text += "\n" + GetString("extensions.fonts.help");

	// Wrap the text and compute its height, so that we know the scroll bounds.
	WrappedText wrap(font);
	wrap.SetWrapWidth(descriptionBox.Width());
	wrap.Wrap(text);

	int descriptionHeight = 10 + wrap.Height();
	descriptionScroll.SetMaxValue(descriptionHeight);
	if(descriptionHeight < descriptionBox.Height())
		descriptionHeight = descriptionBox.Height();

	// Render the text into an offscreen buffer.
	descriptionScroll.Set(0, 0);
	descriptionBuffer = make_unique<RenderBuffer>(Point(descriptionBox.Width(), descriptionHeight));
	auto target = descriptionBuffer->SetTarget();

	Point top(descriptionBuffer->Left(), descriptionBuffer->Top() + 10);
	wrap.Draw(top, medium);
	target.Deactivate();
}



void ExtensionPanel::ActivatePackage()
{
	if(page != 'd' || selectedPackage.empty())
		return;
	if(selectedPackage == activePackage)
		return;

	activePackage = selectedPackage;
	Preferences::SetGameDataPackage(activePackage);

	// Warn (but do not block) if the active language pack was not written for
	// this package's data version.
	if(const DataPackages::Package *package = DataPackages::Find(activePackage))
		WarnIfLanguageDataRangeMismatch(package->version);

	Refresh();
}



void ExtensionPanel::DeletePackage()
{
	if(page != 'd' || selectedPackage.empty())
		return;

	const string name = selectedPackage;
	const DataPackages::Package *package = DataPackages::Find(name);
	if(!package)
		return;

	const string displayName = package->displayName;
	if(package->isActive)
		activePackage.clear();

	DataPackages::Delete(name);
	selectedPackage.clear();
	Refresh();

	GetUI().Push(DialogPanel::Info(GetStringFormat("extensions.data.deleted", displayName)));
}



void ExtensionPanel::ActivateLanguage()
{
	if(page != 'l' || selectedLanguage.empty())
		return;
	if(selectedLanguage == activeLanguage)
		return;

	activeLanguage = selectedLanguage;
	LanguagePacks::Activate(activeLanguage);
	WarnIfLanguageVersionMismatch(activeLanguage);
	Refresh();
}



void ExtensionPanel::DeleteLanguage()
{
	if(page != 'l' || selectedLanguage.empty())
		return;

	const string name = selectedLanguage;
	const LanguagePacks::Pack *pack = LanguagePacks::Find(name);
	if(!pack)
		return;

	// Built-in packs ship with the engine and cannot be removed.
	if(pack->isBuiltin)
	{
		GetUI().Push(DialogPanel::Info(GetStringFormat(
			"extensions.language.builtin-undeletable", pack->displayName)));
		return;
	}

	const string displayName = pack->displayName;
	if(pack->isActive)
		activeLanguage.clear();

	LanguagePacks::Delete(name);
	selectedLanguage.clear();
	Refresh();

	GetUI().Push(DialogPanel::Info(GetStringFormat("extensions.language.deleted", displayName)));
}



void ExtensionPanel::WarnIfLanguageDataRangeMismatch(const string &dataVersion)
{
	// Shown when a data package is activated while a language pack is active:
	// warn, but do not block, if the pack was not written for this version.
	const LanguagePacks::Pack *pack = LanguagePacks::Active();
	if(!pack)
		return;
	if(LanguagePacks::DataVersionMatches(*pack, dataVersion))
		return;

	GetUI().Push(DialogPanel::Info(GetStringFormat(
		"extensions.language.data-unsupported", dataVersion)));
}



void ExtensionPanel::WarnIfLanguageVersionMismatch(const string &name)
{
	// Shown when a language pack is activated: warn, but do not block, if it
	// does not match the current engine or data package versions. Composed as
	// a single popup.
	const LanguagePacks::Pack *pack = LanguagePacks::Find(name);
	if(!pack)
		return;

	string reasons;
	if(!LanguagePacks::EngineVersionMatches(*pack))
		reasons += GetStringFormat("extensions.language.reason-engine",
			LanguagePacks::EngineVersionString());

	const DataPackages::Package *dataPackage = DataPackages::Active();
	if(dataPackage && !dataPackage->version.empty()
		&& !LanguagePacks::DataVersionMatches(*pack, dataPackage->version))
	{
		if(!reasons.empty())
			reasons += GetString("extensions.language.reason-conjunction");
		reasons += GetStringFormat("extensions.language.reason-data", dataPackage->version);
	}
	if(reasons.empty())
		return;

	GetUI().Push(DialogPanel::Info(GetStringFormat(
		"extensions.language.mismatch-title", reasons)));
}



void ExtensionPanel::ToggleFont()
{
	if(page != 'f' || selectedFont.empty())
		return;

	FontRegistry::SetEnabled(selectedFont, !FontRegistry::IsEnabled(selectedFont));
	needsRestart = FontRegistry::HasChanged();
	Refresh();
}



void ExtensionPanel::DeleteFont()
{
	if(page != 'f' || selectedFont.empty())
		return;

	const string name = selectedFont;
	if(!FontRegistry::DeleteFont(name))
	{
		GetUI().Push(DialogPanel::Info(GetStringFormat("extensions.fonts.delete-builtin", name)));
		return;
	}

	selectedFont.clear();
	Refresh();
	GetUI().Push(DialogPanel::Info(GetStringFormat("extensions.fonts.deleted", name)));
}



void ExtensionPanel::MoveSelection(int offset)
{
	if(page == 'd')
	{
		int count = static_cast<int>(DataPackages::List().size());
		if(count == 0)
		{
			selectedPackage.clear();
			Refresh();
			return;
		}

		int index = packageIndex + offset;
		if(index < 0)
			index = count - 1;
		else if(index >= count)
			index = 0;

		selectedPackage = DataPackages::List()[index].name;
		Refresh();
	}
	else if(page == 'l')
	{
		int count = static_cast<int>(LanguagePacks::List().size());
		if(count == 0)
		{
			selectedLanguage.clear();
			Refresh();
			return;
		}

		int index = languageIndex + offset;
		if(index < 0)
			index = count - 1;
		else if(index >= count)
			index = 0;

		selectedLanguage = LanguagePacks::List()[index].name;
		Refresh();
	}
	else
	{
		int count = static_cast<int>(FontRegistry::FontList().size());
		if(count == 0)
		{
			selectedFont.clear();
			Refresh();
			return;
		}

		int index = fontIndex + offset;
		if(index < 0)
			index = count - 1;
		else if(index >= count)
			index = 0;

		selectedFont = FontRegistry::FontList()[index].name;
		Refresh();
	}
}