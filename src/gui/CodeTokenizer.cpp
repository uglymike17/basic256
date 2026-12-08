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

#include <QRegularExpression>

#include "CodeTokenizer.h"
#include "LanguageMetadata.h"

namespace {

// {variable} in basicParse.l: a letter, then letters, digits, _ and $
inline bool isWordStart(QChar c) {
	return (c >= QLatin1Char('a') && c <= QLatin1Char('z')) || (c >= QLatin1Char('A') && c <= QLatin1Char('Z'));
}
inline bool isWordChar(QChar c) {
	return isWordStart(c) || c.isDigit() || c == QLatin1Char('_') || c == QLatin1Char('$');
}
inline bool isBlank(QChar c) {
	return c == QLatin1Char(' ') || c == QLatin1Char('\t');
}

// hex, binary and octal first, or "0x1f" would be read as the number 0
const QRegularExpression &numberPattern() {
	static const QRegularExpression re(
		QStringLiteral("0[xX][0-9a-fA-F]+|0[bB][01]+|0[oO][0-7]+|[0-9]*\\.?[0-9]+(?:[eE][-+]?[0-9]+)?"));
	return re;
}

}

QVector<CodeToken> CodeTokenizer::tokenize(const QString &line, bool *typeBody) {
	QVector<CodeToken> tokens;
	const LanguageMetadata &meta = LanguageMetadata::instance();
	const int n = line.size();
	bool onlyBlanksBefore = true;
	bool inBody = typeBody && *typeBody;
	int i = 0;
	while (i < n) {
		const QChar c = line.at(i);
		if (isBlank(c)) {
			i++;
			continue;
		}
		const bool lineStart = onlyBlanksBefore;
		onlyBlanksBefore = false;

		if (c == QLatin1Char('"') || c == QLatin1Char('\'')) {
			int close = line.indexOf(c, i + 1);
			if (close < 0) {		// unterminated: not a string to the lexer either
				i++;
				continue;
			}
			tokens.append({CodeToken::String, i, close - i + 1, nullptr});
			i = close + 1;
			continue;
		}

		if (c == QLatin1Char('#')) {
			tokens.append({CodeToken::Comment, i, n - i, nullptr});
			break;
		}

		if (c.isDigit() || (c == QLatin1Char('.') && i + 1 < n && line.at(i + 1).isDigit())) {
			QRegularExpressionMatch m = numberPattern().match(line, i, QRegularExpression::NormalMatch,
				QRegularExpression::AnchorAtOffsetMatchOption);
			int len = m.hasMatch() ? m.capturedLength() : 1;
			tokens.append({CodeToken::Number, i, len, nullptr});
			i += len;
			continue;
		}

		if (!isWordStart(c)) {
			// operators the metadata knows ("+=", ">=", "<<"), longest first
			int len = 2;
			const LanguageEntry *op = (i + 1 < n) ? meta.lookupWord(line.mid(i, 2)) : nullptr;
			if (!op) {
				len = 1;
				op = meta.lookupWord(line.mid(i, 1));
			}
			if (op && op->kind == QLatin1String("operator")) {
				tokens.append({CodeToken::Operator, i, len, op});
				i += len;
			} else {
				i++;
			}
			continue;
		}

		int end = i + 1;
		while (end < n && isWordChar(line.at(end))) end++;
		const QString word = line.mid(i, end - i).toLower();

		// REM and the rest of the line, when followed by a blank, a colon or nothing
		if (word == QLatin1String("rem")
				&& (end == n || isBlank(line.at(end)) || line.at(end) == QLatin1Char(':'))) {
			tokens.append({CodeToken::Comment, i, n - i, nullptr});
			break;
		}

		const LanguageEntry *entry = meta.lookupWord(word);
		int len = end - i;

		// a word after a dot is a field of a record ("p.x", "b.color")
		if (i > 0 && line.at(i - 1) == QLatin1Char('.')) {
			tokens.append({CodeToken::Identifier, i, len, nullptr});
			i = end;
			continue;
		}

		// inside TYPE ... END TYPE every word is a field name but END TYPE
		if (inBody) {
			const LanguageEntry *endType = nullptr;
			int endLen = len;
			for (const LanguageMetadata::MultiWord &mw : meta.multiWords(word)) {
				if (mw.entry->token != QLatin1String("B256ENDTYPE")) continue;
				QRegularExpressionMatch m = mw.pattern.match(line, i, QRegularExpression::NormalMatch,
					QRegularExpression::AnchorAtOffsetMatchOption);
				int after = i + m.capturedLength();
				if (m.hasMatch() && !(after < n && isWordChar(line.at(after)))) {
					endType = mw.entry;
					endLen = m.capturedLength();
				}
			}
			if (!endType && entry && entry->token == QLatin1String("B256ENDTYPE")) endType = entry;	// "endtype"
			if (endType) {
				tokens.append({CodeToken::Keyword, i, endLen, endType});
				inBody = false;
				i += endLen;
			} else {
				tokens.append({CodeToken::Identifier, i, len, nullptr});
				i = end;
			}
			continue;
		}

		// TYPE declares a record type only as "type Name" opening a line;
		// anywhere else "type" is an ordinary variable name
		if (entry && entry->token == QLatin1String("B256TYPEDEF")) {
			int j = end;
			while (j < n && isBlank(line.at(j))) j++;
			if (lineStart && j > end && j < n && isWordStart(line.at(j))) {
				tokens.append({CodeToken::Keyword, i, len, entry});
				int k = j + 1;
				while (k < n && isWordChar(line.at(k))) k++;
				tokens.append({CodeToken::Identifier, j, k - j, nullptr});
				inBody = true;
				i = k;
				continue;
			}
			entry = nullptr;
		}

		// "name:" opening a line is a label - except for the statements that may
		// stand alone, whose {stmt}":" rule wins the tie in the lexer
		if (lineStart && end < n && line.at(end) == QLatin1Char(':') && !(entry && entry->noArgsColonRule)) {
			tokens.append({CodeToken::Label, i, len + 1, nullptr});
			i = end + 1;
			continue;
		}

		// two-word keywords: the longest match wins, as in flex
		for (const LanguageMetadata::MultiWord &mw : meta.multiWords(word)) {
			QRegularExpressionMatch m = mw.pattern.match(line, i, QRegularExpression::NormalMatch,
				QRegularExpression::AnchorAtOffsetMatchOption);
			if (!m.hasMatch() || m.capturedLength() <= len) continue;
			int after = i + m.capturedLength();
			if (after < n && isWordChar(line.at(after))) continue;
			len = m.capturedLength();
			entry = mw.entry;
		}

		CodeToken::Type type = CodeToken::Identifier;
		if (entry) {
			type = entry->isModule() ? CodeToken::Module
				: entry->isConstant() ? CodeToken::Constant : CodeToken::Keyword;
		}
		tokens.append({type, i, len, entry});
		i += len;
	}
	if (typeBody) *typeBody = inBody;
	return tokens;
}

CodeToken CodeTokenizer::tokenAt(const QString &line, int column) {
	const QVector<CodeToken> tokens = tokenize(line);
	for (const CodeToken &t : tokens) {
		if (column >= t.start && column < t.start + t.length) return t;
	}
	// the cursor just after a word (as after typing it) still means that word
	for (const CodeToken &t : tokens) {
		if (column == t.start + t.length) return t;
	}
	return {CodeToken::Identifier, column, 0, nullptr};
}
