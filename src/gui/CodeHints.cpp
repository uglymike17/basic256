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

#include <QCoreApplication>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>

#include "CodeHints.h"
#include "CodeTokenizer.h"
#include "LanguageMetadata.h"

namespace {

inline QString tr(const char *s) {
	return QCoreApplication::translate("CodeHints", s);
}

inline bool isWordChar(QChar c) {
	return c.isLetterOrNumber() || c == QLatin1Char('_') || c == QLatin1Char('$');
}

// The line with string contents blanked and any comment cut off, so brackets
// and commas in there are never counted. A string still open at the end
// blanks everything after its quote.
QString maskLine(const QString &line) {
	const QVector<CodeToken> tokens = CodeTokenizer::tokenize(line);
	QString m = line;
	int done = 0;
	for (const CodeToken &t : tokens) {
		for (int k = done; k < t.start; k++) {
			const QChar c = m.at(k);
			if (c == QLatin1Char('"') || c == QLatin1Char('\'')) {
				for (int j = k + 1; j < m.size(); j++) m[j] = QLatin1Char('_');
				return m;
			}
		}
		if (t.type == CodeToken::String) {
			for (int k = t.start + 1; k < t.start + t.length - 1; k++) m[k] = QLatin1Char('_');
		} else if (t.type == CodeToken::Comment) {
			m.truncate(t.start);
			return m;
		}
		done = t.start + t.length;
	}
	for (int k = done; k < m.size(); k++) {
		const QChar c = m.at(k);
		if (c == QLatin1Char('"') || c == QLatin1Char('\'')) {
			for (int j = k + 1; j < m.size(); j++) m[j] = QLatin1Char('_');
			break;
		}
	}
	return m;
}

bool takesBrackets(const LanguageEntry &e) {
	for (const QJsonValue &v : e.raw.value(QStringLiteral("forms")).toArray()) {
		if (v.toObject().value(QStringLiteral("parens")).toString() != QLatin1String("none")) return true;
	}
	return false;
}

bool hasParams(const LanguageEntry &e) {
	for (const QJsonValue &v : e.raw.value(QStringLiteral("forms")).toArray()) {
		if (!v.toObject().value(QStringLiteral("params")).toArray().isEmpty()) return true;
	}
	return false;
}

struct Form {
	QString syntax;
	QStringList params;
	QString parens;		// none optional required
	bool generic = false;	// "arg1, arg2" - the generator found no names
};

QVector<Form> formsOf(const LanguageEntry &e) {
	QVector<Form> out;
	QStringList seen;
	for (const QJsonValue &v : e.raw.value(QStringLiteral("forms")).toArray()) {
		const QJsonObject o = v.toObject();
		Form f;
		f.syntax = o.value(QStringLiteral("syntax")).toString();
		f.syntax.remove(QLatin1Char('\\'));
		if (f.syntax.isEmpty() || seen.contains(f.syntax)) continue;
		seen << f.syntax;
		f.parens = o.value(QStringLiteral("parens")).toString();
		for (const QJsonValue &p : o.value(QStringLiteral("params")).toArray()) {
			const QString n = p.toObject().value(QStringLiteral("name")).toString();
			f.params << n;
			if (QRegularExpression(QStringLiteral("^arg\\d+$")).match(n).hasMatch()) f.generic = true;
		}
		out.append(f);
	}
	return out;
}

const ProgramSymbol *findSymbol(const QVector<ProgramSymbol> &visible, const QString &name, bool callable) {
	const ProgramSymbol *found = nullptr;
	for (const ProgramSymbol &s : visible) {
		if (s.name.compare(name, Qt::CaseInsensitive) != 0) continue;
		const bool c = s.kind == ProgramSymbol::Function || s.kind == ProgramSymbol::Subroutine;
		if (callable && !c) continue;
		// a function or subroutine before a label before a variable
		if (!found || (c && found->kind != ProgramSymbol::Function && found->kind != ProgramSymbol::Subroutine)
				|| (s.kind == ProgramSymbol::Label && found->kind == ProgramSymbol::Variable)) {
			found = &s;
		}
	}
	return found;
}

Form formOf(const ProgramSymbol &s) {
	Form f;
	f.syntax = (s.kind == ProgramSymbol::Subroutine ? QStringLiteral("call ") : QString())
		+ s.name + QLatin1Char('(') + s.params.join(QStringLiteral(", ")) + QLatin1Char(')');
	for (const QString &p : s.params) {
		// "ref(a)" names a, passed by reference
		QString n = p;
		QRegularExpressionMatch m = QRegularExpression(QStringLiteral("^\\s*ref\\s*\\(\\s*(\\w+)"),
			QRegularExpression::CaseInsensitiveOption).match(p);
		if (m.hasMatch()) n = m.captured(1);
		f.params << n.trimmed();
	}
	f.parens = QStringLiteral("required");
	return f;
}

// the syntax as rich text, with parameter number bold (-1 = none)
QString syntaxHtml(const Form &f, int bold, int skip) {
	if (bold < 0 || bold >= f.params.size()) return f.syntax.toHtmlEscaped();
	int from = skip;
	for (int k = 0; k <= bold; k++) {
		const QRegularExpression re(QStringLiteral("\\b") + QRegularExpression::escape(f.params.at(k)) + QStringLiteral("\\b"));
		QRegularExpressionMatch m = re.match(f.syntax, from);
		if (!m.hasMatch()) return f.syntax.toHtmlEscaped();
		if (k == bold) {
			return f.syntax.left(m.capturedStart()).toHtmlEscaped() + QStringLiteral("<b><u>")
				+ m.captured().toHtmlEscaped() + QStringLiteral("</u></b>") + f.syntax.mid(m.capturedEnd()).toHtmlEscaped();
		}
		from = m.capturedEnd();
	}
	return f.syntax.toHtmlEscaped();
}

QString para(const QString &html, const QString &style = QString()) {
	return QStringLiteral("<p style='margin:0;") + style + QStringLiteral("'>") + html + QStringLiteral("</p>");
}

QString code(const QString &html) {
	return QStringLiteral("<code style='white-space:pre'>") + html + QStringLiteral("</code>");
}

QString whereDefined(const ProgramSymbol &s) {
	if (s.file.isEmpty()) return tr("line %1").arg(s.line);
	return tr("%1, line %2").arg(QFileInfo(s.file).fileName()).arg(s.line);
}

QString entryKind(const LanguageEntry &e) {
	if (e.isModule()) return e.module;
	if (e.kind == QLatin1String("statement")) return tr("statement");
	if (e.kind == QLatin1String("function")) return tr("function");
	if (e.kind == QLatin1String("constant")) return tr("constant");
	if (e.kind == QLatin1String("operator")) return tr("operator");
	return tr("keyword");
}

}

CallSite CodeHints::callAt(const QString &line, int column) {
	CallSite call;
	column = qBound(0, column, line.size());
	const QString full = maskLine(line);
	if (column > full.size()) return call;		// in a comment
	const QString m = full.left(column);

	struct Frame { int pos; QChar open; int commas; };
	QVector<Frame> stack;
	int stmtStart = 0;
	QVector<int> depthAt(m.size() + 1, 0);
	for (int i = 0; i < m.size(); i++) {
		depthAt[i] = stack.size();
		const QChar c = m.at(i);
		if (c == QLatin1Char('(') || c == QLatin1Char('[') || c == QLatin1Char('{')) {
			stack.append({i, c, 0});
		} else if (c == QLatin1Char(')') || c == QLatin1Char(']') || c == QLatin1Char('}')) {
			if (!stack.isEmpty()) stack.removeLast();
		} else if (c == QLatin1Char(',')) {
			if (!stack.isEmpty()) stack.last().commas++;
		} else if (c == QLatin1Char(':') && stack.isEmpty()) {
			stmtStart = i + 1;
		}
	}
	depthAt[m.size()] = stack.size();

	// innermost "name(" around the cursor
	for (int f = stack.size() - 1; f >= 0; f--) {
		const Frame &fr = stack.at(f);
		if (fr.open != QLatin1Char('(')) continue;
		int end = fr.pos;
		while (end > 0 && (m.at(end - 1) == QLatin1Char(' ') || m.at(end - 1) == QLatin1Char('\t'))) end--;
		if (end == 0 || !isWordChar(m.at(end - 1))) continue;		// just brackets: (a + b)
		const CodeToken t = CodeTokenizer::tokenAt(line, end);
		if (t.length == 0 || t.start + t.length != end) continue;
		if (t.type == CodeToken::Identifier) {
			call.entry = nullptr;
		} else if ((t.type == CodeToken::Keyword || t.type == CodeToken::Module) && t.entry && !t.entry->hidden
				&& (t.entry->kind == QLatin1String("function") || t.entry->kind == QLatin1String("subroutine")
					|| (t.entry->kind == QLatin1String("statement") && takesBrackets(*t.entry)))) {
			call.entry = t.entry;
		} else {
			continue;	// IF (a, NOT (b
		}
		call.valid = true;
		call.name = line.mid(t.start, t.length);
		call.nameStart = t.start;
		call.argIndex = fr.commas;
		call.brackets = true;
		return call;
	}

	// "rect 1, 2|": the last statement keyword of the statement, outside brackets
	const QVector<CodeToken> tokens = CodeTokenizer::tokenize(line.left(column));
	for (int k = tokens.size() - 1; k >= 0; k--) {
		const CodeToken &t = tokens.at(k);
		if (t.start < stmtStart) break;
		if (t.type != CodeToken::Keyword || !t.entry || t.entry->kind != QLatin1String("statement")) continue;
		if (depthAt.value(t.start) != 0) continue;
		if (t.start + t.length >= column) return call;		// still typing the keyword
		// IF, FOR, WHILE, DIM, GLOBAL...: a hint at every space there says nothing new
		if (t.entry->hidden || !hasParams(*t.entry) || t.entry->category == QLatin1String("control")
				|| t.entry->category == QLatin1String("variables")) return call;
		int commas = 0;
		for (int i = t.start + t.length; i < m.size(); i++) {
			if (m.at(i) == QLatin1Char(',') && depthAt.at(i) == 0) commas++;
		}
		call.valid = true;
		call.entry = t.entry;
		call.name = line.mid(t.start, t.length);
		call.nameStart = t.start;
		call.argIndex = commas;
		call.brackets = false;
		return call;
	}
	return call;
}

QString CodeHints::signatureHtml(const CallSite &call, const QVector<ProgramSymbol> &visible) {
	if (!call.valid) return QString();
	QVector<Form> forms;
	QString summary;
	int skip = 0;
	if (call.entry) {
		forms = formsOf(*call.entry);
		summary = call.entry->summary;
		skip = call.entry->name.size();
	}
	if (forms.isEmpty()) {
		const ProgramSymbol *s = findSymbol(visible, call.name, true);
		if (!s) return QString();
		forms << formOf(*s);
		if (summary.isEmpty()) summary = s->summary;
		skip = forms.first().syntax.indexOf(QLatin1Char('('));
	}

	// the ways of writing it that fit: with or without brackets as typed
	QVector<Form> fit;
	for (const Form &f : forms) {
		if (call.brackets ? f.parens != QLatin1String("none") : f.parens != QLatin1String("required")) fit << f;
	}
	if (fit.isEmpty()) fit = forms;

	// best: one that has the current argument, named rather than arg1 arg2,
	// with as few parameters as will do
	int best = -1;
	for (int i = 0; i < fit.size(); i++) {
		const Form &f = fit.at(i);
		if (f.params.size() <= call.argIndex) continue;
		if (best < 0) { best = i; continue; }
		const Form &b = fit.at(best);
		if (b.generic != f.generic ? b.generic : f.params.size() < b.params.size()) best = i;
	}
	int bold = call.argIndex;
	if (best < 0) {		// more arguments than any form takes: show the longest
		bold = -1;
		best = 0;
		for (int i = 1; i < fit.size(); i++) {
			if (fit.at(i).params.size() > fit.at(best).params.size()) best = i;
		}
	}

	QString html = para(code(syntaxHtml(fit.at(best), bold, skip)));
	if (!summary.isEmpty()) html += para(summary.toHtmlEscaped(), QStringLiteral("margin-top:3px"));
	int others = 0;
	for (int i = 0; i < fit.size(); i++) {
		if (i == best || fit.at(i).generic) continue;
		if (others == 3) {
			html += para(QStringLiteral("…"), QStringLiteral("color:gray"));
			break;
		}
		html += para(code(fit.at(i).syntax.toHtmlEscaped()), QStringLiteral("color:gray;") + (others ? QString() : QStringLiteral("margin-top:3px")));
		others++;
	}
	return html;
}

QString CodeHints::hoverHtml(const QString &line, int column, int lineNo,
		const QVector<ProgramSymbol> &visible, int *start, int *length) {
	const CodeToken t = CodeTokenizer::tokenAt(line, column);
	if (t.length == 0 || column < t.start || column >= t.start + t.length) return QString();
	if (start) *start = t.start;
	if (length) *length = t.length;

	if (t.entry && (t.type == CodeToken::Keyword || t.type == CodeToken::Constant
			|| t.type == CodeToken::Module || t.type == CodeToken::Operator)) {
		const LanguageEntry &e = *t.entry;
		if (e.hidden) return QString();
		QString html = para(QStringLiteral("<b>") + e.name.toHtmlEscaped() + QStringLiteral("</b> — ")
			+ entryKind(e).toHtmlEscaped());
		int n = 0;
		for (const Form &f : formsOf(e)) {
			if (f.generic && n) continue;
			if (n == 4) {
				html += para(QStringLiteral("…"));
				break;
			}
			html += para(code(f.syntax.toHtmlEscaped()), n ? QString() : QStringLiteral("margin-top:3px"));
			n++;
		}
		if (!e.summary.isEmpty()) html += para(e.summary.toHtmlEscaped(), QStringLiteral("margin-top:3px"));
		return html;
	}
	if (t.type != CodeToken::Identifier && t.type != CodeToken::Label) return QString();

	QString name = line.mid(t.start, t.length);
	if (t.type == CodeToken::Label) name.chop(1);		// "start:"

	// a field: "p.x" - which record types have it
	if (t.start > 0 && line.at(t.start - 1) == QLatin1Char('.')) {
		QStringList types;
		for (const ProgramSymbol &r : visible) {
			if (r.kind != ProgramSymbol::RecordType) continue;
			for (const QString &f : r.fields) {
				if (f.compare(name, Qt::CaseInsensitive) == 0) types << r.name;
			}
		}
		if (types.isEmpty()) return QString();
		return para(QStringLiteral("<b>") + name.toHtmlEscaped() + QStringLiteral("</b> — ")
			+ tr("field of %1").arg(types.join(QStringLiteral(", "))).toHtmlEscaped());
	}

	const ProgramSymbol *s = findSymbol(visible, name, false);
	if (!s) return QString();
	QString html;
	switch (s->kind) {
	case ProgramSymbol::Function:
	case ProgramSymbol::Subroutine: {
		const LanguageEntry *e = LanguageMetadata::instance().lookupWord(s->name.toLower());
		const QString summary = e && e->isModule() && !e->summary.isEmpty() ? e->summary : s->summary;
		html = para(code(formOf(*s).syntax.toHtmlEscaped()));
		html += para((s->kind == ProgramSymbol::Function ? tr("function, %1") : tr("subroutine, %1"))
			.arg(whereDefined(*s)).toHtmlEscaped(), QStringLiteral("color:gray"));
		if (!summary.isEmpty()) html += para(summary.toHtmlEscaped(), QStringLiteral("margin-top:3px"));
		break;
	}
	case ProgramSymbol::Label:
		html = para(QStringLiteral("<b>") + s->name.toHtmlEscaped() + QStringLiteral("</b> — ")
			+ tr("label, %1").arg(whereDefined(*s)).toHtmlEscaped());
		break;
	case ProgramSymbol::RecordType:
		html = para(QStringLiteral("<b>") + s->name.toHtmlEscaped() + QStringLiteral("</b> — ")
			+ tr("record type, %1").arg(whereDefined(*s)).toHtmlEscaped());
		html += para(code(s->fields.join(QStringLiteral(", ")).toHtmlEscaped()), QStringLiteral("margin-top:3px"));
		if (!s->summary.isEmpty()) html += para(s->summary.toHtmlEscaped(), QStringLiteral("margin-top:3px"));
		break;
	case ProgramSymbol::Variable: {
		QString what = s->array ? tr("array") : tr("variable");
		if (!s->recordType.isEmpty()) what = s->array ? tr("array of %1").arg(s->recordType) : tr("record of type %1").arg(s->recordType);
		if (s->global) what = tr("global %1").arg(what);
		else if (!s->scope.isEmpty()) what = tr("%1 of %2").arg(what, s->scope);
		html = para(QStringLiteral("<b>") + s->name.toHtmlEscaped() + QStringLiteral("</b> — ") + what.toHtmlEscaped());
		// (whether it is ever given a value is for the diagnostics to say)
		if (s->line != lineNo || !s->file.isEmpty()) {
			html += para(tr("first used on %1").arg(whereDefined(*s)).toHtmlEscaped(), QStringLiteral("color:gray"));
		}
		break;
	}
	}
	return html;
}
