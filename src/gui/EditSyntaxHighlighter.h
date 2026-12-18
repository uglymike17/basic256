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

#ifndef __EDITSYNTAXHIGHLIGHTER_H
#define __EDITSYNTAXHIGHLIGHTER_H

#include <QSyntaxHighlighter>
#include <QTextCharFormat>

class QTextDocument;

// Colours a program line by line. What counts as a keyword, a constant or a
// module function comes from the language metadata (LanguageMetadata) and
// the splitting of the line from CodeTokenizer, which F1 help uses too.
class EditSyntaxHighlighter : public QSyntaxHighlighter
{
    Q_OBJECT

public:
    EditSyntaxHighlighter(QTextDocument *parent = 0);

    // A block's user state is shared: BasicEdit keeps a breakpoint in one bit,
    // the highlighter whether the line ends inside TYPE ... END TYPE in
    // another (-1, Qt's "never set", means neither).
    enum BlockState { StateBreakpoint = 1, StateTypeBody = 2 };

    // Take the colours from the current EditorTheme and repaint.
    void applyTheme();

protected:
    virtual void highlightBlock(const QString &text);

private:
    void initFormats();

    QTextCharFormat m_keywordFmt;
    QTextCharFormat m_constantFmt;
    QTextCharFormat m_moduleFmt;
    QTextCharFormat m_quoteFmt;
    QTextCharFormat m_labelFmt;
    QTextCharFormat m_numberFmt;
    QTextCharFormat m_commentFmt;
};

#endif	// __EDITSYNTAXHIGHLIGHTER_H
