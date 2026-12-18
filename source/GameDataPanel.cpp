/* GameDataPanel.cpp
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

#include "GameDataPanel.h"

#include "Color.h"
#include "Command.h"
#include "DataPackages.h"
#include "DialogPanel.h"
#include "text/Font.h"
#include "text/FontSet.h"
#include "Files.h"
#include "text/Format.h"
#include "GameData.h"
#include "Information.h"
#include "Interface.h"
#include "Preferences.h"
#include "RenderBuffer.h"
#include "Screen.h"
#include "ScrollVar.h"
#include "image/Sprite.h"
#include "image/SpriteSet.h"
#include "shader/PointerShader.h"
#include "shader/SpriteShader.h"
#include "shader/StarField.h"
#include "text/Table.h"
#include "text/Truncate.h"
#include "UI.h"

using namespace std;

namespace {
	// The row height of the package list, in pixels.
	constexpr int ROW_HEIGHT = 20;
	// The pseudo-package representing the engine-only content.
	const string ENGINE_CONTENT = "";
}



GameDataPanel::GameDataPanel()
{
	ui = GameData::Interfaces().Get("game data");
	listBox = ui->GetBox("package list");
	descriptionBox = ui->GetBox("package description");

	listScroll.SetDisplaySize(listBox.Height());
	descriptionScroll.SetDisplaySize(descriptionBox.Height());
	listClip = make_unique<RenderBuffer>(listBox.Dimensions());

	activePackage = Preferences::GameDataPackage();
	selectedPackage = activePackage;
	Refresh();
}



void GameDataPanel::Step()
{
	listScroll.Step();
	descriptionScroll.Step();
}



void GameDataPanel::Draw()
{
	glClear(GL_COLOR_BUFFER_BIT);
	GameData::Background().Draw(Point());

	Information info;
	if(needsRestart)
		info.SetCondition("restart required");
	GameData::Interfaces().Get("menu background")->Draw(info, this);
	ui->Draw(info, this);

	packageZones.clear();
	DrawPackages();
}



void GameDataPanel::DrawPackages()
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

	// The first row is always the engine-only content.
	{
		const bool isSelected = selectedPackage == ENGINE_CONTENT;
		packageZones.emplace_back(listBox.Center() + table.GetCenterPoint(), table.GetRowSize(), ENGINE_CONTENT);
		if(isSelected || ENGINE_CONTENT == hoverItem)
			table.DrawHighlight(back);

		const Sprite *sprite = box[activePackage.empty()];
		const Point topLeft = table.GetRowBounds().TopLeft() - Point(sprite->Width(), 0.);
		Rectangle spriteBounds = Rectangle::FromCorner(topLeft, Point(sprite->Width(), sprite->Height()));
		SpriteShader::Draw(sprite, spriteBounds.Center());

		Rectangle zoneBounds = spriteBounds + listBox.Center();
		const bool displayed = table.GetPoint().Y() > listClip->Top() - 20
			&& table.GetPoint().Y() < listClip->Bottom() - table.GetRowBounds().Height() + 20;
		if(displayed)
			AddZone(zoneBounds, [this]()
			{
				selectedPackage = ENGINE_CONTENT;
				Refresh();
			});
		if(isSelected)
			table.Draw("Engine-only content", bright);
		else
			table.Draw("Engine-only content", medium);
	}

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
			AddZone(zoneBounds, [this, name]()
			{
				selectedPackage = name;
				Refresh();
			});

		string text = package.displayName;
		if(!package.version.empty())
			text += " (" + package.version + (package.needsNewerEngine ? ", newer)" : ")");

		if(isSelected)
			table.Draw(text, bright);
		else
			table.Draw(text, medium);
	}

	// Return to drawing on the screen.
	target.Deactivate();

	listClip->SetFadePadding(
		listScroll.IsScrollAtMin() ? 0 : 20,
		listScroll.IsScrollAtMax() ? 0 : 20
	);
	listClip->Draw(listBox.Center());

	// Draw the scroll pointers of the package list.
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



bool GameDataPanel::KeyDown(SDL_Keycode key, Uint16 mod, const Command &command, bool isNewPress)
{
	if(key == SDLK_DOWN)
		MoveSelection(1);
	else if(key == SDLK_UP)
		MoveSelection(-1);
	else if(key == SDLK_RETURN || key == 'a')
		ActivateSelection();
	else if(key == 'x')
		DeleteSelection();
	else if(key == 'o')
		OpenFolder();
	else if(key == 'b' || key == SDLK_ESCAPE || key == SDLK_AC_BACK || command.Has(Command::MENU))
		GetUI().Pop(this);
	else
		return false;

	return true;
}



bool GameDataPanel::Click(int x, int y, MouseButton button, int clicks)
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
			selectedIndex = index;
			selectedPackage = zone.Value();
			Refresh();
			break;
		}
		++index;
	}

	return true;
}



bool GameDataPanel::Hover(int x, int y)
{
	hoverItem.clear();
	for(const auto &zone : packageZones)
		if(zone.Contains(Point(x, y)))
		{
			hoverItem = zone.Value();
			break;
		}

	return true;
}



bool GameDataPanel::Scroll(double dx, double dy)
{
	if(!dy)
		return false;

	listScroll.Scroll(-dy * Preferences::ScrollSpeed());
	return true;
}



void GameDataPanel::RenderDescription()
{
	const Color &medium = *GameData::Colors().Get("medium");

	const Font &font = FontSet::Get(14);

	// Compose the description text.
	const auto &packages = DataPackages::List();
	const DataPackages::Package *package = nullptr;
	if(selectedPackage != ENGINE_CONTENT)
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
		text += "Version: " + (package->version.empty() ? "unknown" : package->version) + "\n";
		if(package->needsNewerEngine)
			text += "This data package is newer than the last data version this engine supports ("
				+ DataPackages::SupportedDataVersion() + "). Content may behave unexpectedly.\n";
		text += "Path: " + package->path.string() + "\n";
		text += "Status: " + string(package->isActive ? "active" : "not active") + "\n";
		if(!package->about.empty())
			text += "\n" + package->about + "\n";
	}
	else
	{
		text = "Engine-only content\n";
		text += "Version: " + DataPackages::SupportedDataVersion() + " (engine)\n";
		text += "Path: " + Files::Resources().string() + "\n";
		text += "Status: " + string(activePackage.empty() ? "active" : "not active") + "\n";
	}

	// The import instructions are always shown at the end.
	text += "\nImport: place data package folders or .zip archives in the game data folder, "
		"then restart the game. Only one data package can be active at a time; plugins still "
		"apply on top of it.\n";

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



void GameDataPanel::ActivateSelection()
{
	if(selectedPackage == activePackage)
	{
		needsRestart = false;
		return;
	}

	activePackage = selectedPackage;
	Preferences::SetGameDataPackage(activePackage);
	needsRestart = true;
	Refresh();
}



void GameDataPanel::DeleteSelection()
{
	if(selectedPackage == ENGINE_CONTENT)
		return;

	const string name = selectedPackage;
	const DataPackages::Package *package = DataPackages::Find(name);
	if(!package)
		return;

	DataPackages::Delete(name);
	if(activePackage == name)
		activePackage.clear();

	selectedPackage = ENGINE_CONTENT;
	Refresh();

	GetUI().Push(DialogPanel::Info("Deleted the game data package \"" + package->displayName + "\"."));
}



void GameDataPanel::OpenFolder() const
{
	Files::OpenGameDataFolder();
}



void GameDataPanel::MoveSelection(int offset)
{
	int count = static_cast<int>(DataPackages::List().size());
	int index = selectedIndex + offset;
	if(index < 0)
		index = count;
	else if(index > count)
		index = 0;

	if(index == 0)
		selectedPackage = ENGINE_CONTENT;
	else
		selectedPackage = DataPackages::List()[index - 1].name;

	Refresh();
}



void GameDataPanel::Refresh()
{
	int count = static_cast<int>(DataPackages::List().size());

	// Re-clamp the selection after the package list changed.
	if(selectedPackage != ENGINE_CONTENT && !DataPackages::Find(selectedPackage))
		selectedPackage = ENGINE_CONTENT;

	selectedIndex = 0;
	bool found = selectedPackage == ENGINE_CONTENT;
	if(!found)
		for(int i = 0; i < count; ++i)
			if(DataPackages::List()[i].name == selectedPackage)
			{
				selectedIndex = i + 1;
				found = true;
				break;
			}
	if(!found)
		selectedPackage = ENGINE_CONTENT;

	listScroll.SetMaxValue(max(0, (count + 1) * ROW_HEIGHT - static_cast<int>(listBox.Height())));
	RenderDescription();
}