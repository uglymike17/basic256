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

#include <QAbstractItemView>
#include <QCompleter>
#include <QKeyEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QScrollBar>
#include <QStandardItemModel>
#include <QStyledItemDelegate>
#include <QTextBlock>

#include "CodeCompleter.h"
#include "EditorAssist.h"
#include "ProgramSymbols.h"

namespace {

const int KeyRole = Qt::UserRole + 1;		// what the prefix is matched against
const int DetailRole = Qt::UserRole + 2;	// "statement", "variable", "math.kbs"...
const int ItemRole = Qt::UserRole + 3;		// index into m_items

// words this long open the list without Ctrl+Space
const int AUTO_PREFIX = 2;

// the entry, then what it is in a dimmer colour at the right
class CompletionDelegate : public QStyledItemDelegate {
public:
	using QStyledItemDelegate::QStyledItemDelegate;

	void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override {
		QStyledItemDelegate::paint(p, option, index);
		const QString detail = index.data(DetailRole).toString();
		if (detail.isEmpty()) return;
		// a mid grey: some styles mark the current row with a light band and
		// dark text, others with a dark band and light text
		QColor c = option.palette.color(QPalette::PlaceholderText);
		p->save();
		p->setPen(c);
		p->setFont(option.font);
		p->drawText(option.rect.adjusted(0, 0, -6, 0), Qt::AlignRight | Qt::AlignVCenter, detail);
		p->restore();
	}

	QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override {
		QSize s = QStyledItemDelegate::sizeHint(option, index);
		const QString detail = index.data(DetailRole).toString();
		if (!detail.isEmpty()) s.rwidth() += option.fontMetrics.horizontalAdvance(detail) + 30;
		return s;
	}
};

bool isWordChar(QChar c) {
	return c.isLetterOrNumber() || c == QLatin1Char('_') || c == QLatin1Char('$');
}

}

CodeCompleter::CodeCompleter(QPlainTextEdit *editor, ProgramSymbols *symbols)
	: QObject(editor), m_editor(editor), m_symbols(symbols) {
	m_model = new QStandardItemModel(this);
	m_completer = new QCompleter(m_model, this);
	m_completer->setWidget(editor);
	m_completer->setCompletionMode(QCompleter::PopupCompletion);
	m_completer->setCaseSensitivity(Qt::CaseInsensitive);
	m_completer->setCompletionRole(KeyRole);
	m_completer->setModelSorting(QCompleter::UnsortedModel);	// already in order; ~800 rows
	m_completer->setMaxVisibleItems(10);
	m_completer->setWrapAround(false);
	m_completer->popup()->setItemDelegate(new CompletionDelegate(m_completer->popup()));
	connect(m_completer, QOverload<const QModelIndex &>::of(&QCompleter::activated),
		this, &CodeCompleter::insert);
	connect(m_completer, QOverload<const QModelIndex &>::of(&QCompleter::highlighted),
		this, &CodeCompleter::highlighted);
}

bool CodeCompleter::isOpen() const {
	return m_completer->popup()->isVisible();
}

void CodeCompleter::close() {
	m_completer->popup()->hide();
}

bool CodeCompleter::keyPressBefore(QKeyEvent *e) {
	const bool ctrl = e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier);
	if (e->key() == Qt::Key_Space && ctrl) {
		open(true);
		return true;
	}
	if (isOpen()) {
		switch (e->key()) {
		case Qt::Key_Enter:
		case Qt::Key_Return:
		case Qt::Key_Tab:
		case Qt::Key_Backtab:
		case Qt::Key_Escape:
			// left to QCompleter, which takes the entry or closes the list
			// when the editor does not accept the key
			e->ignore();
			return true;
		default:
			break;
		}
	}
	return false;
}

void CodeCompleter::keyPressAfter(QKeyEvent *e) {
	if (isOpen()) {
		narrow();
		return;
	}
	if (!EditorAssist::instance().autoComplete()) return;		// Ctrl+Space only
	if (e->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) return;
	const QString t = e->text();
	if (t.size() == 1 && (isWordChar(t.at(0)) || t.at(0) == QLatin1Char(' ') || t.at(0) == QLatin1Char('.'))) open(false);
}

void CodeCompleter::open(bool manual) {
	if (m_editor->isReadOnly()) return;
	const QTextCursor cur = m_editor->textCursor();
	if (cur.hasSelection()) return;
	const QTextBlock block = cur.block();
	CompletionContext ctx = CodeCompletion::contextAt(block.text(), cur.positionInBlock());
	if (ctx.where == CompletionContext::None) return;
	if (!manual) {
		// a short word does not open the list, except where only names of the
		// program fit: GOTO |, CALL |
		const bool names = ctx.where == CompletionContext::Label || ctx.where == CompletionContext::Subroutine
			|| ctx.where == CompletionContext::LabelOrSubroutine || ctx.where == CompletionContext::Field
			|| ctx.where == CompletionContext::TypeName;
		if (ctx.prefix.size() < AUTO_PREFIX && !(names && ctx.prefix.isEmpty())) return;
	}

	const int line = block.blockNumber() + 1;
	m_symbols->refresh();
	m_items = CodeCompletion::candidates(ctx, m_symbols->visibleAt(line), line);
	m_ctx = ctx;
	m_block = block.blockNumber();

	m_model->clear();
	for (int i = 0; i < m_items.size(); i++) {
		const CompletionItem &it = m_items.at(i);
		QStandardItem *row = new QStandardItem(it.text);
		row->setData(it.key, KeyRole);
		row->setData(it.detail, DetailRole);
		row->setData(i, ItemRole);
		if (!it.tooltip.isEmpty()) row->setData(it.tooltip, Qt::ToolTipRole);
		row->setEditable(false);
		m_model->appendRow(row);
	}

	m_completer->setCompletionPrefix(ctx.prefix);
	const int count = m_completer->completionCount();
	if (count == 0) return;
	if (count == 1) {
		m_completer->setCurrentRow(0);
		const QModelIndex only = m_completer->currentIndex();
		if (manual) {				// Ctrl+Space with one possibility: just write it
			insert(only);
			return;
		}
		if (only.data(KeyRole).toString().compare(ctx.prefix, Qt::CaseInsensitive) == 0) return;
	}

	QAbstractItemView *popup = m_completer->popup();
	popup->setFont(m_editor->font());
	popup->setCurrentIndex(m_completer->completionModel()->index(0, 0));

	QTextCursor at(block);
	at.setPosition(block.position() + ctx.prefixStart);
	QRect r = m_editor->cursorRect(at);
	r.translate(m_editor->viewport()->pos());
	r.setWidth(qMin(popup->sizeHintForColumn(0) + popup->verticalScrollBar()->sizeHint().width() + 4,
		m_editor->width()));
	m_completer->complete(r);
	highlighted(popup->currentIndex());
}

void CodeCompleter::narrow() {
	const QTextCursor cur = m_editor->textCursor();
	if (cur.blockNumber() != m_block || cur.hasSelection()) {
		close();
		return;
	}
	CompletionContext ctx = CodeCompletion::contextAt(cur.block().text(), cur.positionInBlock());
	if (ctx.where == CompletionContext::None || ctx.prefixStart != m_ctx.prefixStart) {
		close();
		return;
	}
	m_ctx.prefix = ctx.prefix;
	m_completer->setCompletionPrefix(ctx.prefix);
	const int count = m_completer->completionCount();
	if (count == 0) {
		close();
		return;
	}
	const QModelIndex first = m_completer->completionModel()->index(0, 0);
	if (count == 1 && first.data(KeyRole).toString().compare(ctx.prefix, Qt::CaseInsensitive) == 0) {
		close();
		return;
	}
	m_completer->popup()->setCurrentIndex(first);
	highlighted(first);
}

void CodeCompleter::insert(const QModelIndex &index) {
	const int i = index.data(ItemRole).toInt();
	if (!index.isValid() || i < 0 || i >= m_items.size()) return;
	close();
	const QTextBlock block = m_editor->document()->findBlockByNumber(m_block);
	if (!block.isValid()) return;
	const CodeCompletion::Expansion expansion = CodeCompletion::expand(m_items.at(i), m_ctx);

	QTextCursor c = m_editor->textCursor();
	const int start = block.position() + m_ctx.prefixStart;
	const int end = qMax(start, qMin(c.position(), block.position() + block.length() - 1));
	// "abs|(x)": the brackets are there already
	CodeCompletion::Expansion x = expansion;
	if (x.text.endsWith(QStringLiteral("()")) && m_editor->document()->characterAt(end) == QLatin1Char('(')) {
		x.text.chop(2);
		x.selStart = x.text.size();
		x.selLength = 0;
	}
	c.setPosition(start);
	c.setPosition(end, QTextCursor::KeepAnchor);
	c.beginEditBlock();
	c.insertText(x.text);
	c.endEditBlock();
	c.setPosition(start + x.selStart);
	if (x.selLength) c.setPosition(start + x.selStart + x.selLength, QTextCursor::KeepAnchor);
	m_editor->setTextCursor(c);
	emit inserted();
}

void CodeCompleter::highlighted(const QModelIndex &index) {
	const int i = index.data(ItemRole).toInt();
	if (!index.isValid() || i < 0 || i >= m_items.size()) return;
	const CompletionItem &it = m_items.at(i);
	emit hint(it.summary.isEmpty() ? it.tooltip.section(QLatin1Char('\n'), 0, 0) : it.summary);
}
