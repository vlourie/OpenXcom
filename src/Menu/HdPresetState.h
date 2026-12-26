#pragma once
/*
 * Copyright 2010-2026 OpenXcom Developers.
 *
 * This file is part of OpenXcom.
 *
 * OpenXcom is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * OpenXcom is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with OpenXcom.  If not, see <http://www.gnu.org/licenses/>.
 */
#include <functional>
#include <string>
#include <vector>
#include "../Engine/State.h"
#include "OptionsBaseState.h"

namespace OpenXcom
{

class Window;
class Text;
class TextButton;
class TextEdit;
class TextList;

/**
 * The window "Sets of the look" (XP-000585; the engine is Engine/HdPresets): the player's saved sets of the HD interface's look as a
 * list, a field for a name, and Save / Load / Delete / Cancel. A click on a row puts its name in the field. Save under a name that
 * is taken, and Delete, ask first (HdPresetConfirmState). Load puts the set in the options in memory (the HD menu's OK keeps them,
 * its Cancel gives them back) and the themes by screen into their file; the menu draws its rows again when this window closes.
 */
class HdPresetState : public State
{
private:
	OptionsOrigin _origin;
	Window *_window;
	Text *_txtTitle, *_txtLabel, *_txtStatus;
	TextList *_lstPresets;
	TextEdit *_edtName;
	TextButton *_btnSave, *_btnLoad, *_btnDelete, *_btnCancel;
	std::vector<std::string> _names;
	/// The list as the folder stands now.
	void fillList();
	/// The name in the field, as a file's name (empty: none, said in the status).
	std::string typedName();
	void doSave(const std::string &name);
public:
	HdPresetState(OptionsOrigin origin);
	~HdPresetState();
	/// A row was clicked: its name goes to the field.
	void lstPresetsClick(Action *action);
	/// Enter in the field saves; an empty field (Escape empties it) closes the window.
	void edtNameEnter(Action *action);
	void btnSaveClick(Action *action);
	void btnLoadClick(Action *action);
	void btnDeleteClick(Action *action);
	void btnCancelClick(Action *action);
};

/**
 * A question with Yes and No over another window: Yes closes it and runs the callback.
 */
class HdPresetConfirmState : public State
{
private:
	Window *_window;
	Text *_txtText;
	TextButton *_btnYes, *_btnNo;
	std::function<void()> _yes;
public:
	HdPresetConfirmState(OptionsOrigin origin, const std::string &text, std::function<void()> yes);
	~HdPresetConfirmState();
	void btnYesClick(Action *action);
	void btnNoClick(Action *action);
};

}
