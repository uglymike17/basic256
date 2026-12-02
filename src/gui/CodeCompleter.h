/**
 **  This program is free software: you can redistribute it and/or modify
 **  it under the terms of the GNU General Public License as published by
 **  the Free Software Foundation, either version 3 of the License, or
 **  (at your option) any later version.
 **
 **  This program is distributed in the hope that it will be useful,
 **  but WITHOUT ANY WARRANTY; without even the implied warranty of
 **  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 **  GNU General Public License for more details.
 **
 **  You should have received a copy of the GNU General Public License
 **  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 **/

#ifndef __CODECOMPLETER_H
#define __CODECOMPLETER_H

#include <QObject>
#include <QVector>

#include "CodeCompletion.h"

class QCompleter;
class QKeyEvent;
class QModelIndex;
class QPlainTextEdit;
class QStandardItemModel;
class ProgramSymbols;

// The completion list under the cursor of a program editor: keywords,
// constants and functions from the language metadata, templates, and the
// program's own labels, functions, subroutines and variables.
//
// It opens by itself once a word is two letters long (or after GOTO, GOSUB,
// CALL and ONERROR) and on Ctrl+Space; Enter or Tab takes the highlighted
// entry, Esc closes it. The editor passes its key presses through
// keyPressBefore() and keyPressAfter().
class CodeCompleter : public QObject {
	Q_OBJECT

public:
	CodeCompleter(QPlainTextEdit *editor, ProgramSymbols *symbols);

	// true when the key is the completer's: the editor must not handle it
	// (and leaves it accepted or ignored as it is)
	bool keyPressBefore(QKeyEvent *e);
	// after the editor has handled the key: open, narrow or close the list
	void keyPressAfter(QKeyEvent *e);

	bool isOpen() const;
	void close();

signals:
	// one line about the highlighted entry, for the status bar
	void hint(const QString &text);
	// an entry has just been written into the editor
	void inserted();

private slots:
	void insert(const QModelIndex &index);
	void highlighted(const QModelIndex &index);

private:
	void open(bool manual);
	void narrow();

	QPlainTextEdit *m_editor;
	ProgramSymbols *m_symbols;
	QCompleter *m_completer;
	QStandardItemModel *m_model;
	QVector<CompletionItem> m_items;
	CompletionContext m_ctx;
	int m_block = -1;		// block the list was opened in
};

#endif	// __CODECOMPLETER_H
