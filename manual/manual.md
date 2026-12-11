# gates Manual (v0.17.0)

The manual of `gates`, a small retained GUI library in C23 for tool-style Windows programs:
settings panels, inspectors, log viewers, build tools. Every chapter is one file under
`manual/`; the Korean edition mirrors it under [`manual-ko/`](../manual-ko/manual-ko.md).

## Contents

- [Chapter 1 - Start here](manual-01-start-here.md): what gates is, the package, the first program
- [Chapter 2 - Concepts](manual-02-concepts.md): the node tree, handles, ownership, errors, events
- [Chapter 3 - Controls and layout](manual-03-controls-layout.md): the control matrix, layouts
- [Chapter 4 - Forms](manual-04-forms.md): labelled fields, the draft, validation
- [Chapter 5 - Commands, focus, dialogs and menus](manual-05-commands-focus.md): also undo and redo for the program's data
- [Chapter 6 - Views over your data](manual-06-views.md): lists, tables, trees, logs; cells people edit; the property grid
- [Chapter 7 - Text entry](manual-07-text.md): the text box, the installed IME, limits, Unicode; the multi-line editor and large texts
- [Chapter 8 - Workers and timers](manual-08-workers-timers.md): also background tasks with progress and Cancel
- [Chapter 9 - Themes, units and scaling](manual-09-themes-units.md)
- [Chapter 10 - Accessibility](manual-10-accessibility.md): the model, the rules, UI Automation
- [Chapter 11 - Deployment and troubleshooting](manual-11-deployment.md)
- [Chapter 12 - The application frame](manual-12-application-frame.md): mnemonics, the menu bar, the keymap, toolbar, status bar, tooltips, tabs, saved state
- [Chapter 13 - Numbers, groups and layouts](manual-13-numbers-layouts.md): bubbling, deferred calls, spin box, slider, group box, grid and wrap layouts
- [Chapter 14 - Images and native dialogs](manual-14-images-dialogs.md): images, icons, file/folder/colour/message dialogs
- [Chapter 15 - API reference](manual-15-api-reference.md): every public function with its header's comment, header by header (made from the headers)

## How to read it

Chapters 1 and 2 first; after that, read the chapter of the control or task in front of you.
Every program printed here is a file under `manual/examples/`, and the build compiles it
against the package - the programs marked "host" also run and must print what the text says
they print (`make manual-check`). When the text and a program disagree, the program is right
and the text is a bug.

## Edition

- Library and manual version: 0.17.0. Chapters note the headers they need; everything here is
  in the 0.17.0 profile ("Windows Tool UI 1": Win32, one window per top-level surface, software
  rendering).
- Editions: these Markdown files; a PDF and a web edition of the whole manual, per language,
  attached to every release and on the project's Pages site.
- Author: rubidus. License: MIT - Copyright (c) 2026 rubidus-api; the library and this manual
  are under the same license (`LICENSE` in the package).
