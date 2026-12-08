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

#include <algorithm>

#include <QCoreApplication>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>

#include "CodeCompletion.h"
#include "CodeTokenizer.h"
#include "LanguageMetadata.h"

namespace {

inline QString tr(const char *s) {
	return QCoreApplication::translate("CodeCompletion", s);
}

inline bool isWordStart(QChar c) {
	return (c >= QLatin1Char('a') && c <= QLatin1Char('z')) || (c >= QLatin1Char('A') && c <= QLatin1Char('Z'));
}
inline bool isWordChar(QChar c) {
	return isWordStart(c) || c.isDigit() || c == QLatin1Char('_') || c == QLatin1Char('$');
}

inline bool isToken(const CodeToken &t, const char *token) {
	return t.entry && t.entry->token == QLatin1String(token);
}

// true when a quote before column opens a string that is not closed yet
bool inOpenString(const QString &left, const QVector<CodeToken> &tokens) {
	int ti = 0;
	for (int i = 0; i < left.size(); i++) {
		while (ti < tokens.size() && tokens.at(ti).start + tokens.at(ti).length <= i) ti++;
		const bool inToken = ti < tokens.size() && tokens.at(ti).start <= i;
		if (inToken && tokens.at(ti).type == CodeToken::String) continue;
		const QChar c = left.at(i);
		if (c == QLatin1Char('"') || c == QLatin1Char('\'')) return true;
	}
	return false;
}

// the syntax lines of an entry's forms, without the doubles the grammar
// produces for optional brackets
QStringList syntaxLines(const LanguageEntry &e) {
	QStringList out;
	for (const QJsonValue &v : e.raw.value(QStringLiteral("forms")).toArray()) {
		QString s = v.toObject().value(QStringLiteral("syntax")).toString();
		s.remove(QLatin1Char('\\'));	// "variable\[" in the generated forms
		if (!s.isEmpty() && !out.contains(s)) out << s;
	}
	return out;
}

QString tooltipFor(const QStringList &syntax, const QString &summary) {
	QStringList lines = syntax.mid(0, 4);
	if (syntax.size() > 4) lines << QStringLiteral("…");
	QString t = lines.join(QLatin1Char('\n'));
	if (!summary.isEmpty()) t += (t.isEmpty() ? QString() : QStringLiteral("\n\n")) + summary;
	return t;
}

// a language function's call: "abs()" with the cursor between the brackets
// when every way of writing it has them and some form takes arguments
void setCallInsert(CompletionItem &item, const LanguageEntry &e) {
	bool required = false, args = false, bare = false;
	for (const QJsonValue &v : e.raw.value(QStringLiteral("forms")).toArray()) {
		const QJsonObject f = v.toObject();
		const QString parens = f.value(QStringLiteral("parens")).toString();
		if (parens == QLatin1String("required")) {
			required = true;
			if (!f.value(QStringLiteral("params")).toArray().isEmpty()) args = true;
		} else {
			bare = true;
		}
	}
	item.insert = e.name;
	if (required && !bare) {
		item.insert += QStringLiteral("()");
		if (args) item.caret = e.name.size() + 1;
	}
}

QString kindLabel(const LanguageEntry &e) {
	if (e.kind == QLatin1String("statement")) return tr("statement");
	if (e.kind == QLatin1String("function")) return tr("function");
	if (e.kind == QLatin1String("constant")) return tr("constant");
	if (e.kind == QLatin1String("operator")) return tr("operator");
	return tr("keyword");
}

void addLanguage(QVector<CompletionItem> &out, CompletionContext::Where where) {
	const bool statement = where == CompletionContext::Statement;
	for (const LanguageEntry &e : LanguageMetadata::instance().entries()) {
		if (e.hidden || e.isModule() || e.name.isEmpty() || !isWordStart(e.name.at(0))) continue;
		CompletionItem item;
		if (e.kind == QLatin1String("statement")) {
			// statements start a statement; "print" inside an expression is a mistake
			if (!statement) continue;
			item.kind = CompletionItem::Statement;
			item.insert = e.name;
		} else if (e.kind == QLatin1String("function")) {
			item.kind = CompletionItem::Function;
			setCallInsert(item, e);
		} else if (e.kind == QLatin1String("constant")) {
			item.kind = CompletionItem::Constant;
			item.insert = e.name;
		} else {
			// operators and keywords (AND, MOD, THEN, TO, STEP...) belong inside
			// a statement, never at its start
			if (statement) continue;
			item.kind = e.kind == QLatin1String("operator") ? CompletionItem::Operator : CompletionItem::Keyword;
			item.insert = e.name;
		}
		item.key = e.name;
		item.text = e.name;
		item.detail = kindLabel(e);
		item.summary = e.summary;
		item.tooltip = tooltipFor(syntaxLines(e), e.summary);
		out.append(item);
	}
}

void addSnippets(QVector<CompletionItem> &out) {
	for (const LanguageMetadata::Snippet &s : LanguageMetadata::instance().snippets()) {
		CompletionItem item;
		item.kind = CompletionItem::Snippet;
		item.key = s.trigger;
		item.text = s.label;
		item.detail = tr("template");
		QString body = s.body;
		body.replace(QRegularExpression(QStringLiteral("\\$\\{\\d+:([^}]*)\\}")), QStringLiteral("\\1"));
		body.remove(QRegularExpression(QStringLiteral("\\$\\{?\\d+\\}?")));
		item.tooltip = body;
		item.summary = s.label;
		item.insert = s.body;
		out.append(item);
	}
}

QString signature(const ProgramSymbol &s) {
	return s.name + QLatin1Char('(') + s.params.join(QStringLiteral(", ")) + QLatin1Char(')');
}

// where a symbol comes from, for the list: "" for the program itself, else
// the included file's name
QString fromFile(const ProgramSymbol &s) {
	return s.file.isEmpty() ? QString() : QFileInfo(s.file).fileName();
}

void addSymbols(QVector<CompletionItem> &out, const QVector<ProgramSymbol> &visible,
		const CompletionContext &ctx, int line) {
	const LanguageMetadata &meta = LanguageMetadata::instance();
	const CompletionContext::Where w = ctx.where;
	const bool labels = w == CompletionContext::Label || w == CompletionContext::LabelOrSubroutine;
	const bool subs = w == CompletionContext::Subroutine || w == CompletionContext::LabelOrSubroutine
		|| w == CompletionContext::Statement;
	const bool funcs = w == CompletionContext::Statement || w == CompletionContext::Expression;
	const bool vars = funcs || w == CompletionContext::Variable;
	// a record type: its name after AS, its constructor Type() in an expression
	const bool types = w == CompletionContext::TypeName || w == CompletionContext::Expression;

	QSet<QString> seen;		// a variable is listed once, whatever its scopes
	for (const ProgramSymbol &s : visible) {
		CompletionItem item;
		item.key = s.name;
		item.text = s.name;
		const QString file = fromFile(s);
		// a module function described in the language metadata: its own summary and syntax
		const LanguageEntry *e = s.kind == ProgramSymbol::Function || s.kind == ProgramSymbol::Subroutine
			? meta.lookupWord(s.name.toLower()) : nullptr;
		if (e && !e->isModule()) e = nullptr;
		if (e && e->hidden) continue;

		switch (s.kind) {
		case ProgramSymbol::Label:
			if (!labels) continue;
			item.kind = CompletionItem::Label;
			item.insert = s.name;
			item.detail = file.isEmpty() ? tr("label") : file;
			item.tooltip = s.name + QLatin1Char(':');
			break;
		case ProgramSymbol::Function:
			if (!funcs) continue;
			item.kind = CompletionItem::UserFunction;
			item.insert = s.name + QStringLiteral("()");
			if (!s.params.isEmpty()) item.caret = s.name.size() + 1;
			item.detail = file.isEmpty() ? tr("function") : file;
			break;
		case ProgramSymbol::Subroutine:
			if (!subs) continue;
			item.kind = CompletionItem::UserSubroutine;
			// a subroutine is only ever run with CALL
			item.insert = (w == CompletionContext::Statement ? QStringLiteral("call ") : QString())
				+ s.name + QStringLiteral("()");
			if (!s.params.isEmpty()) item.caret = item.insert.size() - 1;
			item.detail = file.isEmpty() ? tr("subroutine") : file;
			break;
		case ProgramSymbol::Variable:
			if (!vars) continue;
			// the word being typed is itself scanned as a variable: leave out
			// anything first met on this line under exactly that name
			if (s.file.isEmpty() && s.line == line && s.name.compare(ctx.prefix, Qt::CaseInsensitive) == 0) continue;
			if (seen.contains(s.name.toLower())) continue;
			seen.insert(s.name.toLower());
			item.kind = CompletionItem::Variable;
			item.insert = s.name;
			item.detail = s.array ? tr("array") : tr("variable");
			if (s.global) item.detail = tr("global %1").arg(item.detail);
			if (!s.recordType.isEmpty()) item.detail = s.array ? tr("array of %1").arg(s.recordType) : s.recordType;
			item.tooltip = s.name + (s.array ? QStringLiteral("[]") : QString());
			break;
		case ProgramSymbol::RecordType:
			if (!types) continue;
			item.kind = CompletionItem::RecordType;
			item.insert = w == CompletionContext::TypeName ? s.name : s.name + QStringLiteral("()");
			item.detail = file.isEmpty() ? tr("record type") : file;
			item.tooltip = QStringLiteral("type ") + s.name + QLatin1Char('\n')
				+ QLatin1Char('\t') + s.fields.join(QStringLiteral(", ")) + QStringLiteral("\nend type");
			item.summary = s.summary;
			break;
		}
		if (s.kind == ProgramSymbol::Function || s.kind == ProgramSymbol::Subroutine) {
			item.summary = e && !e->summary.isEmpty() ? e->summary : s.summary;
			QStringList syntax = e ? syntaxLines(*e) : QStringList();
			if (syntax.isEmpty()) syntax << (s.kind == ProgramSymbol::Subroutine ? QStringLiteral("call ") : QString()) + signature(s);
			item.tooltip = tooltipFor(syntax, item.summary);
		}
		out.append(item);
	}
}

// the fields that fit after "owner.": those of the owner's record type when
// the program says what it is, else those of every record type
void addFields(QVector<CompletionItem> &out, const QVector<ProgramSymbol> &visible, const CompletionContext &ctx) {
	QString type;
	if (!ctx.owner.isEmpty()) {
		for (const ProgramSymbol &s : visible) {
			if (s.kind == ProgramSymbol::Variable && !s.recordType.isEmpty()
					&& s.name.compare(ctx.owner, Qt::CaseInsensitive) == 0) {
				type = s.recordType;
				break;
			}
		}
	}
	QSet<QString> seen;
	for (const ProgramSymbol &s : visible) {
		if (s.kind != ProgramSymbol::RecordType) continue;
		if (!type.isEmpty() && s.name.compare(type, Qt::CaseInsensitive) != 0) continue;
		for (const QString &f : s.fields) {
			if (seen.contains(f.toLower())) continue;
			seen.insert(f.toLower());
			CompletionItem item;
			item.kind = CompletionItem::Field;
			item.key = f;
			item.text = f;
			item.insert = f;
			item.detail = tr("field of %1").arg(s.name);
			item.tooltip = s.name + QLatin1Char('.') + f;
			out.append(item);
		}
	}
}

}

CompletionContext CodeCompletion::contextAt(const QString &line, int column) {
	CompletionContext ctx;
	column = qBound(0, column, line.size());
	const QString left = line.left(column);
	const QVector<CodeToken> tokens = CodeTokenizer::tokenize(left);
	for (const CodeToken &t : tokens) {
		if (t.type == CodeToken::Comment) return ctx;
	}
	if (inOpenString(left, tokens)) return ctx;

	int start = column;
	while (start > 0 && isWordChar(left.at(start - 1))) start--;
	ctx.prefixStart = start;
	ctx.prefix = left.mid(start);
	if (!ctx.prefix.isEmpty() && !isWordStart(ctx.prefix.at(0))) return ctx;		// 12, 1e5, 0x1f

	// a field: "p.", "swarm[i].", "w.player." - but not the dot of "1.5"
	if (start > 0 && left.at(start - 1) == QLatin1Char('.')) {
		int o = start - 1;
		int depth = 0;
		while (o > 0 && (depth > 0 || left.at(o - 1) == QLatin1Char(']'))) {
			const QChar c = left.at(o - 1);
			if (c == QLatin1Char(']')) depth++;
			else if (c == QLatin1Char('[')) depth--;
			o--;
		}
		int w = o;
		while (w > 0 && isWordChar(left.at(w - 1))) w--;
		if (w < o && isWordStart(left.at(w))) {
			ctx.where = CompletionContext::Field;
			// "w.player." - the owner is itself a field, whose type is not known
			ctx.owner = (w > 0 && left.at(w - 1) == QLatin1Char('.')) ? QString() : left.mid(w, o - w);
		}
		return ctx;
	}

	int ind = 0;
	while (ind < line.size() && (line.at(ind) == QLatin1Char(' ') || line.at(ind) == QLatin1Char('\t'))) ind++;
	ctx.indent = line.left(ind);

	const QString before = left.left(start);
	const QVector<CodeToken> bt = CodeTokenizer::tokenize(before);
	const QString trimmed = before.trimmed();

	// naming a new function or subroutine, or its parameters
	if (!bt.isEmpty() && (isToken(bt.first(), "B256FUNCTION") || isToken(bt.first(), "B256SUBROUTINE"))
			&& !trimmed.contains(QLatin1Char(')'))) {
		return ctx;
	}

	if (trimmed.isEmpty() || trimmed.endsWith(QLatin1Char(':'))) {
		ctx.where = CompletionContext::Statement;
		return ctx;
	}
	if (bt.isEmpty()) {		// only punctuation before: "(ab"
		ctx.where = CompletionContext::Expression;
		return ctx;
	}
	const CodeToken &last = bt.last();

	// the second word of a two-word keyword: "end i" -> "end if", "input s" -> "input string"
	if (last.start + last.length + 1 == before.size() && before.endsWith(QLatin1Char(' '))) {
		const QString word = before.mid(last.start, last.length).toLower();
		// only when the word typed can still become one ("input na" is a variable)
		bool fits = false;
		const QString lead = word + QLatin1Char(' ') + ctx.prefix.toLower();
		for (const LanguageMetadata::MultiWord &m : LanguageMetadata::instance().multiWords(word)) {
			if (m.entry->hidden) continue;
			for (const QString &sp : m.entry->spellings) {
				if (sp.startsWith(lead)) fits = true;
			}
		}
		if (fits) {
			CompletionContext outer = contextAt(line, last.start);
			if (outer.where == CompletionContext::Statement || outer.where == CompletionContext::Expression) {
				outer.prefix = left.mid(last.start);
				return outer;
			}
		}
	}

	if (last.type == CodeToken::Label || isToken(last, "B256THEN") || isToken(last, "B256ELSE")
			|| isToken(last, "B256DO")) {
		ctx.where = CompletionContext::Statement;
	} else if (isToken(last, "B256GOTO") || isToken(last, "B256GOSUB")) {
		ctx.where = CompletionContext::Label;
	} else if (isToken(last, "B256CALL")) {
		ctx.where = CompletionContext::Subroutine;
	} else if (isToken(last, "B256ONERROR")) {
		ctx.where = CompletionContext::LabelOrSubroutine;
	} else if (isToken(last, "B256NEXT") || isToken(last, "B256GLOBAL") || isToken(last, "B256REDIM")) {
		ctx.where = CompletionContext::Variable;
	} else if (isToken(last, "B256AS")) {
		ctx.where = CompletionContext::TypeName;
	} else {
		ctx.where = CompletionContext::Expression;
	}
	return ctx;
}

QVector<CompletionItem> CodeCompletion::candidates(const CompletionContext &ctx,
		const QVector<ProgramSymbol> &visible, int line) {
	QVector<CompletionItem> out;
	switch (ctx.where) {
	case CompletionContext::None:
		return out;
	case CompletionContext::Statement:
		addLanguage(out, ctx.where);
		addSnippets(out);		// after the keyword of the same name: "for", then "for ... next"
		break;
	case CompletionContext::Expression:
		addLanguage(out, ctx.where);
		break;
	case CompletionContext::Field:
		addFields(out, visible, ctx);
		break;
	default:
		break;
	}
	if (ctx.where != CompletionContext::Field) addSymbols(out, visible, ctx, line);
	std::stable_sort(out.begin(), out.end(), [](const CompletionItem &a, const CompletionItem &b) {
		return a.key.compare(b.key, Qt::CaseInsensitive) < 0;
	});
	return out;
}

CodeCompletion::Expansion CodeCompletion::expand(const CompletionItem &item, const CompletionContext &ctx) {
	Expansion x;
	// keywords typed in capitals stay in capitals: PRI -> PRINT
	const bool upper = item.kind != CompletionItem::Snippet && item.kind != CompletionItem::UserFunction
		&& item.kind != CompletionItem::UserSubroutine && item.kind != CompletionItem::Label
		&& item.kind != CompletionItem::Variable && item.kind != CompletionItem::RecordType
		&& item.kind != CompletionItem::Field
		&& ctx.prefix.contains(QRegularExpression(QStringLiteral("[A-Z]")))
		&& ctx.prefix == ctx.prefix.toUpper();

	if (item.kind != CompletionItem::Snippet) {
		x.text = upper ? item.insert.toUpper() : item.insert;
		x.selStart = item.caret < 0 ? x.text.size() : item.caret;
		return x;
	}

	// snippet: ${n:default} -> default, $n -> nothing; select the first place
	// to fill in, or put the cursor at $0
	const QString body = QString(item.insert).replace(QLatin1Char('\n'), QLatin1Char('\n') + ctx.indent);
	static const QRegularExpression mark(QStringLiteral("\\$\\{(\\d+):([^}]*)\\}|\\$\\{(\\d+)\\}|\\$(\\d+)"));
	int pos = 0, best = -1, zero = -1;
	QRegularExpressionMatchIterator it = mark.globalMatch(body);
	while (it.hasNext()) {
		QRegularExpressionMatch m = it.next();
		x.text += body.mid(pos, m.capturedStart() - pos);
		pos = m.capturedEnd();
		const QString num = !m.captured(1).isEmpty() ? m.captured(1) : !m.captured(3).isEmpty() ? m.captured(3) : m.captured(4);
		const QString def = m.captured(2);
		const int n = num.toInt();
		if (n == 0) {
			if (zero < 0) zero = x.text.size();
		} else if (best < 0 || n < best) {
			best = n;
			x.selStart = x.text.size();
			x.selLength = def.size();
		}
		x.text += def;
	}
	x.text += body.mid(pos);
	if (best < 0) {
		x.selStart = zero < 0 ? x.text.size() : zero;
		x.selLength = 0;
	}
	return x;
}
