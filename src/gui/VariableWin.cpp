/** Copyright (C) 2006, Ian Paul Larsen.
 **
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

#include "VariableWin.h"
#include "DataElement.h"
#include "MainWindow.h"
#include "EditorTheme.h"
#include "RecordTypes.h"

extern MainWindow * mainwin;

extern "C" {
extern char **symtable;
extern int numsyms;
}

VariableWin::VariableWin () {
    setColumnCount(3);
    setHeaderLabels(QStringList() << tr("Level - Name") << tr("Ty") << tr("Value"));
    resizeColumnToContents(COLUMNTYPE);
    sortByColumn(COLUMNNAME, Qt::AscendingOrder);
    setSortingEnabled(true);
    convert = new Convert(mainwin->locale);
    //hold translations to speed up things
    tr_stringType = tr("Type: String");
    tr_integerType = tr("Type: Integer");
    tr_floatType = tr("Type: Float");
    tr_arrayType = tr("Type: Array");
    tr_referenceType = tr("Type: Reference");
    tr_mapType = tr("Type: Map");
    tr_recordType = tr("Type: Record");
    tr_unknownType = tr("?");
    applyTheme();
}

VariableWin::~VariableWin() {
    delete(convert);
}

void VariableWin::applyTheme() {
    // Painted from EditorTheme like the Edit and Text Output panes, so that
    // View/Theme reaches this window too. The header is styled as well: left
    // to the OS it stays light under Dark (or dark under Light) and clashes.
    const EditorTheme &theme = EditorTheme::current();
    setStyleSheet(theme.paneStyleSheet("QTreeWidget") +
        "QHeaderView::section {"
        "  background-color:" + theme.headerBackground.name() + ";"
        "  color:" + theme.headerText.name() + ";"
        "  border: none;"
        "  border-right: 1px solid " + theme.headerBorder.name() + ";"
        "  border-bottom: 1px solid " + theme.headerBorder.name() + ";"
        "  padding: 2px 4px;"
        "}");
}

void VariableWin::setTypeAndValue(QTreeWidgetItem *r, DataElement *d) {
	// set thr type and value columns (2 and 3)
	QString var;
	if (r) {
		// a new value replaces the old elements (they are sent again below)
		forgetChildren(r);
		qDeleteAll(r->takeChildren());
		switch(DataElement::getType(d)) {
			case T_STRING:{
				r->setText(COLUMNTYPE, QStringLiteral("S"));
				r->setData(COLUMNTYPE, Qt::ToolTipRole, tr_stringType);
				// a cell cannot usefully show megabytes, and laying them out
				// on every repaint makes the IDE crawl
				var = d->stringval.length() > MAXSHOWNSTRING
					? d->stringval.left(MAXSHOWNSTRING) + QStringLiteral("…")
					: d->stringval;
				r->setData(COLUMNVALUE, Qt::UserRole + 1, var);
				r->setText(COLUMNVALUE, var);
				break;
			}
			case T_INT:{
				r->setText(COLUMNTYPE, QStringLiteral("I"));
				r->setData(COLUMNTYPE, Qt::ToolTipRole, tr_integerType);
				r->setData(COLUMNVALUE, Qt::UserRole + 1, (long long)d->intval);
				r->setText(COLUMNVALUE, convert->getString(d)); //to keep user choice about printing numbers
				break;
			}
			case T_FLOAT:{
				r->setText(COLUMNTYPE, QStringLiteral("F"));
				r->setData(COLUMNTYPE, Qt::ToolTipRole, tr_floatType);
				r->setData(COLUMNVALUE, Qt::UserRole + 1, d->floatval);
				r->setText(COLUMNVALUE, convert->getString(d)); //using user locale format
				break;
			}
			case T_REF:{
				r->setText(COLUMNTYPE, QStringLiteral("REF"));
				r->setData(COLUMNTYPE, Qt::ToolTipRole, tr_referenceType);
				var = QString::number(d->level) + QStringLiteral(" - ") + symtable[d->intval];
				r->setText(COLUMNVALUE, var);
				r->setData(COLUMNVALUE, Qt::UserRole + 1, var); //to do:00level+var
				break;
			}
			case T_ARRAY:{
				r->setText(COLUMNTYPE, QStringLiteral("A"));
				r->setData(COLUMNTYPE, Qt::ToolTipRole, tr_arrayType);
				if (d->arrayRows()==1) {
					// 1d array
					var = QStringLiteral("[") + QString::number(d->arrayCols()) + QStringLiteral("]");
				} else {
					// 2d array
					var = QStringLiteral("[") + QString::number(d->arrayRows()) + QStringLiteral(",") + QString::number(d->arrayCols()) + QStringLiteral("]");
				}
				r->setText(COLUMNVALUE, var);
				r->setData(COLUMNVALUE, Qt::UserRole + 1, var); //to do:00level+var
				break;
			}
			case T_MAP:{
				r->setText(COLUMNTYPE, QStringLiteral("M"));
				r->setData(COLUMNTYPE, Qt::ToolTipRole, tr_mapType);
				var = QStringLiteral("[") + QString::number(d->mapLength()) + QStringLiteral("]");
				r->setText(COLUMNVALUE, var);
				r->setData(COLUMNVALUE, Qt::UserRole + 1, var); //to do:00level+var
				break;
			}
			case T_RECORD:{
				// the type's name, and a row for each field, in the order the
				// TYPE lists them. The field rows are rebuilt with the record
				// and never kept in rows, so nothing can point at them later.
				const RecordTypeInfo *info = RecordRegistry::type(d->rec->typeIndex);
				r->setText(COLUMNTYPE, QStringLiteral("R"));
				r->setData(COLUMNTYPE, Qt::ToolTipRole, tr_recordType);
				var = info ? info->name : tr_unknownType;
				r->setText(COLUMNVALUE, var);
				r->setData(COLUMNVALUE, Qt::UserRole + 1, var);
				const QString base = r->text(COLUMNNAME);
				for (int f = 0; f < (int) d->rec->fields.size(); f++) {
					QTreeWidgetItem *c = new TreeWidgetItem();
					const QString field = (info && f < (int) info->fieldNames.size()) ? info->fieldNames[f] : QStringLiteral("?");
					c->setText(COLUMNNAME, base + QLatin1Char('.') + field);
					c->setData(COLUMNNAME, Qt::UserRole + 1, f);
					r->addChild(c);
					setTypeAndValue(c, &d->rec->fields[f]);
				}
				break;
			}
		   default:{
				r->setText(COLUMNTYPE, tr_unknownType);
				r->setData(COLUMNTYPE, Qt::ToolTipRole, QStringLiteral(""));
				r->setText(COLUMNVALUE, QStringLiteral(""));
				r->setData(COLUMNVALUE, Qt::UserRole + 1, QVariant());
			}
		}

	}
}

void VariableWin::forgetChildren(QTreeWidgetItem *r) {
	for (int n = 0; n < r->childCount(); n++) {
		rows.remove(r->child(n)->text(COLUMNNAME));
	}
}

bool VariableWin::roomForElement(QTreeWidgetItem *parent, qint64 total) {
	// An array or map shows its first MAXSHOWNELEMENTS elements and then one
	// "more" row. GETSLICE alone returns hundreds of thousands of elements, and
	// a row for each froze the IDE (and the program, which waits for it).
	if (parent->childCount() < MAXSHOWNELEMENTS) return true;
	QTreeWidgetItem *last = parent->child(parent->childCount() - 1);
	if (!last->data(COLUMNNAME, Qt::UserRole + 2).toBool()) {
		last = new TreeWidgetItem();
		last->setData(COLUMNNAME, Qt::UserRole + 2, true);
		last->setData(COLUMNNAME, Qt::UserRole + 1, QStringLiteral("￿"));	// sorts last
		parent->addChild(last);
	}
	last->setText(COLUMNNAME, tr("... %1 more not shown").arg(qMax<qint64>(1, total - MAXSHOWNELEMENTS)));
	return false;
}

void VariableWin::varWinAssign(Variables **variables, int varnum, int level, int x, int y) {
	// refresh an array's element
	QTreeWidgetItem *parentItem = NULL;
	QTreeWidgetItem *childItem = NULL;
	QString parentname, childname;

	if(*variables){
		// look, never create: this runs on the GUI thread
		Variable *v = (*variables)->peekAt(varnum, level);
		if (!v) return;
		parentname = QString::number(level) + QStringLiteral(" - ") + symtable[varnum];
		// see if v is on the list and change value or add
		parentItem = rows.value(parentname);

		if (parentItem) {
			// now find child or add
			if (v->data->arrayRows()==1) {
				childname = parentname + QStringLiteral("[") + QString::number(y) + QStringLiteral("]");
			} else {
				childname = parentname + QStringLiteral("[") + QString::number(x) + QStringLiteral(",") + QString::number(y) + QStringLiteral("]");
			}
			childItem = rows.value(childname);
			if (!childItem) {
				if (!roomForElement(parentItem, (qint64)v->data->arrayRows() * v->data->arrayCols())) return;
				// create a new one
				childItem = new TreeWidgetItem();
				childItem->setText(COLUMNNAME, childname);
				childItem->setData(COLUMNNAME, Qt::UserRole + 1, childname);
				parentItem->addChild(childItem);
				rows.insert(childname, childItem);
			}
			setTypeAndValue(childItem, v->data->arrayGetData(x,y));
		}
	}
}

void VariableWin::varWinAssign(Variables **variables, int varnum, int level, QString key) {
	// refresh a map's elements
	QTreeWidgetItem *parentItem = NULL;
	QTreeWidgetItem *childItem = NULL;
	QString parentname, childname;

	if(*variables){
		// look, never create: this runs on the GUI thread
		Variable *v = (*variables)->peekAt(varnum, level);
		if (!v) return;
		parentname = QString::number(level) + QStringLiteral(" - ") + symtable[varnum];
		// see if v is on the list and change value or add
		parentItem = rows.value(parentname);

		if (parentItem) {
			// now find child or add
			childname = parentname + QStringLiteral("[") + key + QStringLiteral("]");
			childItem = rows.value(childname);
			if (!childItem) {
				// a new key changes the map's size shown on the parent row
				QString size = QStringLiteral("[") + QString::number(v->data->mapLength()) + QStringLiteral("]");
				parentItem->setText(COLUMNVALUE, size);
				parentItem->setData(COLUMNVALUE, Qt::UserRole + 1, size);
				if (!roomForElement(parentItem, v->data->mapLength())) return;
				// create a new one
				childItem = new TreeWidgetItem();
				childItem->setText(COLUMNNAME, childname);
				childItem->setData(COLUMNNAME, Qt::UserRole + 1, childname);
				parentItem->addChild(childItem);
				rows.insert(childname, childItem);
			}
			setTypeAndValue(childItem, v->data->mapGetData(key));
		}
	}
}

void VariableWin::varWinAssign(Variables **variables, int varnum, int level) {
	// refresh variable/array content
	TreeWidgetItem *rowItem = NULL;
	QString name;

	if(*variables){
		// look, never create: this runs on the GUI thread, and only the
		// interpreter thread may make Variables.  A variable with nothing in
		// it yet (a never-assigned variable passed by reference) is shown as
		// unassigned, as it was when this used to make an empty one.
		Variable *v = (*variables)->peekAt(varnum, level);
		DataElement unassigned;
		unassigned.level = level;
		DataElement *d = v ? v->data : &unassigned;
		name = QString::number(level) + QStringLiteral(" - ") + symtable[varnum];

		// see if v is on the list and change value or add
		rowItem = (TreeWidgetItem *)rows.value(name);

		if (!rowItem) {
			// create a new one
			rowItem = new TreeWidgetItem();
			rowItem->setText(COLUMNNAME, name);
			QString id = QString("%1").arg(d->level, 7, 10, QChar('0')) + symtable[varnum];
			rowItem->setData(COLUMNNAME, Qt::UserRole + 1, id);
			addTopLevelItem(rowItem);
			rows.insert(name, rowItem);
		}
		setTypeAndValue(rowItem, d);
		if (!v) return;
		//
		// if an array set initial values if any
		if (v->data->type==T_ARRAY) {
			for(int x = 0; x<v->data->arr->xdim && rowItem->childCount() < MAXSHOWNELEMENTS;x++) {
				for(int y = 0; y<v->data->arr->ydim && rowItem->childCount() < MAXSHOWNELEMENTS;y++) {
					DataElement *q = v->data->arrayGetData(x,y);
					DataElement::getError(true);
					if (q && q->type!=T_UNASSIGNED) {
						varWinAssign(variables, varnum, level, x, y);
					}
				}
			}
			const qint64 total = (qint64)v->data->arrayRows() * v->data->arrayCols();
			if (rowItem->childCount() >= MAXSHOWNELEMENTS && total > MAXSHOWNELEMENTS) {
				roomForElement(rowItem, total);
			}
		}
		//
		// if a map set initial values if any
		if (v->data->type==T_MAP) {
			for (std::map<std::string, DataElement*>::iterator it = v->data->map->data.begin(); it != v->data->map->data.end(); it++ ) {
				varWinAssign(variables, varnum, level, QString::fromStdString(it->first));
				if (rowItem->childCount() > MAXSHOWNELEMENTS) break;	// the "more" row is in
			}
		}
	}
}

void VariableWin::varWinDropLevel(int level) {
    // when we return from a subroutine or function delete its variables
    QString name = QString::number(level) + QStringLiteral(" ");
    QList<QTreeWidgetItem *> items = findItems(name, Qt::MatchStartsWith, COLUMNNAME);
    for (int n=items.size()-1; n>=0; n--) {
        forgetChildren(items[n]);
        rows.remove(items[n]->text(COLUMNNAME));
        delete items[n];
    }
}

void VariableWin::varWinRebuildBegin() {
    // A Debug run going to a breakpoint at full speed does not report each
    // assignment; at the stop the window is emptied and every variable is
    // sent again. Remember which rows were open so the user's view survives.
    expandedBeforeRebuild.clear();
    for (auto it = rows.constBegin(); it != rows.constEnd(); ++it) {
        if (it.value()->isExpanded()) expandedBeforeRebuild.insert(it.key());
    }
    rows.clear();
    QTreeWidget::clear();
}

void VariableWin::varWinRebuildEnd() {
    for (const QString &name : std::as_const(expandedBeforeRebuild)) {
        QTreeWidgetItem *item = rows.value(name);
        if (item) item->setExpanded(true);
    }
    expandedBeforeRebuild.clear();
}

void VariableWin::clear() {
    // when window is cleared (Interpreter restarts) we reload convert settings
    // to make sure that convert will reflect the current settings (user may change those any time)
    delete (convert);
    convert = new Convert(mainwin->locale);
    rows.clear();
    QTreeWidget::clear();
}
