/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

#pragma once

struct MainWindow;

// Hard cap of the buttons on the selection toolbar; the configured button
// list is truncated to this many entries.
constexpr int kSelectionToolbarMaxButtons = 12;

#include "SvgIcons.h"

// One configurable action of the floating selection toolbar. The factory
// order of this table is also the default value of
// Annotations [ SelectionToolbarButtons ].
struct SelectionToolbarButtonDef {
    int cmdId;
    const char* cmdName; // "CmdCopySelection", used in the saved settings
    const char* label;   // English literal, translated for display
    TbIcon icon;
    int group; // 0 copy, 1 reading aids, 2 annotations; a separator is drawn
               // wherever the group changes
};

// All selectable buttons in factory order. Shared by the toolbar and the
// settings dialog so both agree on the canonical list.
const SelectionToolbarButtonDef* GetSelectionToolbarButtonDefs(int& countOut);

// Look up a single button definition by command id; nullptr when unknown.
const SelectionToolbarButtonDef* FindSelectionToolbarDef(int cmdId);

// The factory order as a "|"-separated command-name list.
const char* GetSelectionToolbarDefaultOrder();

// Split a "|"-separated command-name list into command ids in order.
// Names that are not selection-toolbar commands, and duplicates, are dropped.
// The result is capped at kSelectionToolbarMaxButtons. Returns the number of
// ids written to idsOut (a newly allocated array; caller frees with free).
int ParseSelectionToolbarOrder(const char* list, int** idsOut);

// Join command ids back into a "|"-separated canonical command-name list.
// Unknown ids are skipped. Returns a newly allocated string.
char* SerializeSelectionToolbarOrder(const int* ids, int nIds);

// Normalize a saved "|"-separated list with the ParseSelectionToolbarOrder
// rules, writing the canonical command names. Returns a newly allocated
// string ("" when nothing survives).
char* SanitizeSelectionToolbarButtons(const char* list);

// Show the floating selection toolbar for the current text selection.
// Does nothing if the feature is disabled, the engine doesn't support
// annotations, or there is no real text selection.
void ShowSelectionToolbar(MainWindow* win);

// Reposition the toolbar so it keeps following the selection (called from
// the canvas paint routine). Hides it if the selection scrolled out of view
// or the current tab changed.
void UpdateSelectionToolbarPosition(MainWindow* win);

// Hide the toolbar but keep it around for reuse.
void HideSelectionToolbar(MainWindow* win);

// Repaint a visible toolbar after the application theme changes. The popup is
// not a child of the frame, so the frame redraw does not reach it.
void RefreshSelectionToolbarTheme();

// Destroy the toolbar window and free its state.
void DeleteSelectionToolbar(MainWindow* win);

// The color the user just picked on the selection toolbar, once.
// A plain shortcut keeps each markup type's own last color.
bool SelectionToolbarConsumeMarkupColor(COLORREF* out);
