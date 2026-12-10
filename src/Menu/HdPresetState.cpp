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
#include "HdPresetState.h"
#include "../Engine/Action.h"
#include "../Engine/Game.h"
#include "../Engine/HdPresets.h"
#include "../Engine/LocalizedText.h"
#include "../Engine/Options.h"
#include "../Interface/Text.h"
#include "../Interface/TextButton.h"
#include "../Interface/TextEdit.h"
#include "../Interface/TextList.h"
#include "../Interface/Window.h"
#include "../Savegame/SavedGame.h"

namespace OpenXcom
{

/**
 * Initializes all the elements in the Sets of the look window.
 * @param origin Game section that originated this state.
 */
HdPresetState::HdPresetState(OptionsOrigin origin) : _origin(origin)
{
	setHdScreen("optionsDialog");
	_screen = false;

	// Create objects
	_window = new Window(this, 288, 180, 16, 10, POPUP_BOTH);
	_txtTitle = new Text(264, 17, 28, 18);
	_lstPresets = new TextList(250, 72, 28, 38);
	_txtLabel = new Text(60, 10, 28, 116);
	_edtName = new TextEdit(this, 196, 10, 92, 116);
	_txtStatus = new Text(264, 24, 28, 130);
	_btnSave = new TextButton(63, 16, 28, 163);
	_btnLoad = new TextButton(63, 16, 95, 163);
	_btnDelete = new TextButton(63, 16, 162, 163);
	_btnCancel = new TextButton(63, 16, 229, 163);

	// Set palette
	setInterface("optionsMenu", false, _game->getSavedGame() ? _game->getSavedGame()->getSavedBattle() : 0);

	add(_window, "confirmVideo", "optionsMenu");
	add(_txtTitle, "confirmVideo", "optionsMenu");
	add(_lstPresets, "optionLists", "advancedMenu");
	add(_txtLabel, "confirmVideo", "optionsMenu");
	add(_edtName, "confirmVideo", "optionsMenu");
	add(_txtStatus, "confirmVideo", "optionsMenu");
	add(_btnSave, "button", "optionsMenu");
	add(_btnLoad, "button", "optionsMenu");
	add(_btnDelete, "button", "optionsMenu");
	add(_btnCancel, "button", "optionsMenu");

	centerAllSurfaces();

	// Set up objects
	setWindowBackground(_window, "optionsMenu");

	_txtTitle->setAlign(ALIGN_CENTER);
	_txtTitle->setBig();
	_txtTitle->setText(tr("STR_HD_PRESET_TITLE"));

	_lstPresets->setColumns(1, 250);
	_lstPresets->setSelectable(true);
	_lstPresets->setBackground(_window);
	_lstPresets->onMouseClick((ActionHandler)&HdPresetState::lstPresetsClick, 0);

	_txtLabel->setText(tr("STR_HD_PRESET_NAME"));

	// Enter saves; Escape empties the field and closes the window (TextEdit runs the enter handler then)
	_edtName->onEnter((ActionHandler)&HdPresetState::edtNameEnter);

	_txtStatus->setWordWrap(true);
	_txtStatus->setText(tr("STR_HD_PRESET_HINT"));

	_btnSave->setText(tr("STR_HD_PRESET_SAVE"));
	_btnSave->onMouseClick((ActionHandler)&HdPresetState::btnSaveClick);

	_btnLoad->setText(tr("STR_HD_PRESET_LOAD"));
	_btnLoad->onMouseClick((ActionHandler)&HdPresetState::btnLoadClick);

	_btnDelete->setText(tr("STR_HD_PRESET_DELETE"));
	_btnDelete->onMouseClick((ActionHandler)&HdPresetState::btnDeleteClick);

	_btnCancel->setText(tr("STR_CANCEL"));
	_btnCancel->onMouseClick((ActionHandler)&HdPresetState::btnCancelClick);

	if (origin == OPT_BATTLESCAPE)
	{
		applyBattlescapeTheme("optionsMenu");
	}
	fillList();
	// the field takes the keys at once, and keeps them: a click on a button still reaches the button
	_edtName->setFocus(true, false);
}

/**
 *
 */
HdPresetState::~HdPresetState()
{

}

/**
 * Fills the list with the sets that lie in the folder.
 */
void HdPresetState::fillList()
{
	_lstPresets->clearList();
	_names = HdPresets::list();
	for (const std::string &name : _names)
	{
		_lstPresets->addRow(1, name.c_str());
	}
}

/**
 * The name in the field, as a file's name; empty (and said in the status) when there is none.
 */
std::string HdPresetState::typedName()
{
	const std::string name = HdPresets::cleanName(_edtName->getText());
	if (name.empty())
	{
		_txtStatus->setText(tr("STR_HD_PRESET_NO_NAME"));
		_edtName->setFocus(true, false);
	}
	return name;
}

/**
 * Puts the name of the clicked row in the field.
 * @param action Pointer to an action.
 */
void HdPresetState::lstPresetsClick(Action *)
{
	const int row = _lstPresets->getSelectedRow();
	if (row >= 0 && (size_t)row < _names.size())
	{
		_edtName->setText(_names[row]);
	}
	_edtName->setFocus(true, false);
}

/**
 * Writes the set under the name (the question about a name taken was answered).
 */
void HdPresetState::doSave(const std::string &name)
{
	if (HdPresets::save(name) == HdPresets::OK)
	{
		_edtName->setText(name);
		_txtStatus->setText(tr("STR_HD_PRESET_SAVED").arg(name));
		fillList();
	}
	else
	{
		_txtStatus->setText(tr("STR_HD_PRESET_WRITE_FAILED"));
	}
}

/**
 * Enter in the field saves the set; an empty field (Escape empties it) closes the window.
 * @param action Pointer to an action.
 */
void HdPresetState::edtNameEnter(Action *action)
{
	if (_edtName->getText().empty())
	{
		_game->popState();
		return;
	}
	btnSaveClick(action);
	// TextEdit drops its focus on Enter; keep the field typable (non-modal), else the next click on it turns it modal and eats a button click
	_edtName->setFocus(true, false);
}

/**
 * Saves the set; a name that is taken is asked about first.
 * @param action Pointer to an action.
 */
void HdPresetState::btnSaveClick(Action *)
{
	const std::string name = typedName();
	if (name.empty())
	{
		return;
	}
	if (HdPresets::exists(name))
	{
		_game->pushState(new HdPresetConfirmState(_origin, tr("STR_HD_PRESET_OVERWRITE").arg(name), [this, name]() { doSave(name); }));
		return;
	}
	doSave(name);
}

/**
 * Puts the set in.
 * @param action Pointer to an action.
 */
void HdPresetState::btnLoadClick(Action *)
{
	const std::string name = typedName();
	if (name.empty())
	{
		return;
	}
	switch (HdPresets::load(name))
	{
	case HdPresets::OK:
		_txtStatus->setText(tr("STR_HD_PRESET_LOADED").arg(name));
		break;
	case HdPresets::NOT_FOUND:
		_txtStatus->setText(tr("STR_HD_PRESET_NOT_FOUND").arg(name));
		break;
	case HdPresets::OUT_OF_RANGE:
		_txtStatus->setText(tr("STR_HD_PRESET_OUT_OF_RANGE").arg(name));
		break;
	case HdPresets::WRITE_FAILED:
		_txtStatus->setText(tr("STR_HD_PRESET_WRITE_FAILED"));
		break;
	default:
		_txtStatus->setText(tr("STR_HD_PRESET_BAD_FILE").arg(name));
		break;
	}
}

/**
 * Deletes the set, after a question.
 * @param action Pointer to an action.
 */
void HdPresetState::btnDeleteClick(Action *)
{
	const std::string name = typedName();
	if (name.empty())
	{
		return;
	}
	if (!HdPresets::exists(name))
	{
		_txtStatus->setText(tr("STR_HD_PRESET_NOT_FOUND").arg(name));
		return;
	}
	_game->pushState(new HdPresetConfirmState(_origin, tr("STR_HD_PRESET_DELETE_ASK").arg(name), [this, name]()
	{
		if (HdPresets::remove(name))
		{
			_edtName->setText("");
			_txtStatus->setText(tr("STR_HD_PRESET_DELETED").arg(name));
			fillList();
		}
		else
		{
			_txtStatus->setText(tr("STR_HD_PRESET_WRITE_FAILED"));
		}
	}));
}

/**
 * Returns to the HD options.
 * @param action Pointer to an action.
 */
void HdPresetState::btnCancelClick(Action *)
{
	_game->popState();
}

/**
 * Initializes all the elements in the question window.
 * @param origin Game section that originated this state.
 * @param text The question.
 * @param yes Runs when Yes was clicked.
 */
HdPresetConfirmState::HdPresetConfirmState(OptionsOrigin origin, const std::string &text, std::function<void()> yes) : _yes(yes)
{
	setHdScreen("optionsDialog");
	_screen = false;

	// Create objects
	_window = new Window(this, 256, 100, 32, 50, POPUP_BOTH);
	_txtText = new Text(232, 44, 44, 62);
	_btnYes = new TextButton(100, 16, 48, 124);
	_btnNo = new TextButton(100, 16, 172, 124);

	// Set palette
	setInterface("optionsMenu", false, _game->getSavedGame() ? _game->getSavedGame()->getSavedBattle() : 0);

	add(_window, "confirmVideo", "optionsMenu");
	add(_txtText, "confirmVideo", "optionsMenu");
	add(_btnYes, "button", "optionsMenu");
	add(_btnNo, "button", "optionsMenu");

	centerAllSurfaces();

	// Set up objects
	setWindowBackground(_window, "optionsMenu");

	_txtText->setAlign(ALIGN_CENTER);
	_txtText->setVerticalAlign(ALIGN_MIDDLE);
	_txtText->setWordWrap(true);
	_txtText->setText(text);

	_btnYes->setText(tr("STR_YES"));
	_btnYes->onMouseClick((ActionHandler)&HdPresetConfirmState::btnYesClick);
	_btnYes->onKeyboardPress((ActionHandler)&HdPresetConfirmState::btnYesClick, Options::keyOk);

	_btnNo->setText(tr("STR_NO"));
	_btnNo->onMouseClick((ActionHandler)&HdPresetConfirmState::btnNoClick);
	_btnNo->onKeyboardPress((ActionHandler)&HdPresetConfirmState::btnNoClick, Options::keyCancel);

	if (origin == OPT_BATTLESCAPE)
	{
		applyBattlescapeTheme("optionsMenu");
	}
}

/**
 *
 */
HdPresetConfirmState::~HdPresetConfirmState()
{

}

/**
 * Closes the question and runs what it was asked for.
 * @param action Pointer to an action.
 */
void HdPresetConfirmState::btnYesClick(Action *)
{
	std::function<void()> yes = _yes;
	_game->popState();
	if (yes)
	{
		yes();
	}
}

/**
 * Closes the question.
 * @param action Pointer to an action.
 */
void HdPresetConfirmState::btnNoClick(Action *)
{
	_game->popState();
}

}
