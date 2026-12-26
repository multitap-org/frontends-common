#pragma once

// Windows: the frontends are GUI programs (WIN32_EXECUTABLE), so a double
// click opens no black console window (Andrés, 2026-12-17). Started from a
// terminal, their text (--help, --version, errors, the log) still has to show
// there: call this first thing in main.
//
//   stdout / stderr redirected (a pipe or a file: `piccolo --help | more`,
//   `> out.txt`, and MSYS2's mintty, whose terminal is a pipe): kept as they are.
//   Otherwise, a console that started us (cmd, PowerShell, Windows Terminal):
//   attached, and stdout / stderr reopened onto it.
//   Neither (a double click): nothing, no console.
//   A debug build is a console program instead: its console is the log window
//   (Andrés, 2026-12-25). Opened with a double click it is the program's own:
//   UTF-8, and selecting text in it with the mouse is off, since Windows stops
//   a program that writes while something is selected (the game would freeze).
//
// cmd and PowerShell don't wait for a GUI program: the prompt comes back
// before the text, and the exit code isn't kept (`start /wait piccolo
// --version` or a pipe waits). MSYS2's bash waits, exit code and all.
//
// Elsewhere it does nothing.
void app_console_attach();
