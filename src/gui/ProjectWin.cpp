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

#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QShortcut>
#include <QStackedWidget>
#include <QTreeView>
#include <QVBoxLayout>

#include "BasicProject.h"
#include "Constants.h"
#include "EditorTheme.h"
#include "ProjectFileOps.h"
#include "ProjectTreeModel.h"
#include "ProjectWin.h"

ProjectWin::ProjectWin(ProjectHost *host, QWidget *parent)
	: QWidget(parent), m_host(host) {
	m_stack = new QStackedWidget(this);
	QVBoxLayout *layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(m_stack);

	// No project open. Only seen by someone who turns the window on through
	// the View menu: opening a project shows the tree instead, and closing it
	// hides the window again.
	m_emptyPage = new QWidget();
	// named, and told to paint its style sheet background, so applyTheme()
	// can colour the page itself and not every widget on it
	m_emptyPage->setObjectName("projectEmptyPage");
	m_emptyPage->setAttribute(Qt::WA_StyledBackground);
	QVBoxLayout *emptyLayout = new QVBoxLayout(m_emptyPage);
	emptyLayout->addStretch(1);
	m_emptyLabel = new QLabel(tr("No project is open. A project keeps a program's files, modules, pictures and sounds together in one folder."));
	m_emptyLabel->setWordWrap(true);
	m_emptyLabel->setAlignment(Qt::AlignCenter);
	emptyLayout->addWidget(m_emptyLabel);
	m_newButton = new QPushButton(tr("New Project..."));
	m_openButton = new QPushButton(tr("Open Project..."));
	emptyLayout->addWidget(m_newButton, 0, Qt::AlignHCenter);
	emptyLayout->addWidget(m_openButton, 0, Qt::AlignHCenter);
	emptyLayout->addStretch(1);
	m_stack->addWidget(m_emptyPage);
	connect(m_newButton, &QPushButton::clicked, this, [this]() { m_host->requestNewProject(); });
	connect(m_openButton, &QPushButton::clicked, this, [this]() { m_host->requestOpenProject(); });

	m_tree = new QTreeView();
	m_tree->setHeaderHidden(true);
	m_tree->setUniformRowHeights(true);
	m_tree->setEditTriggers(QAbstractItemView::NoEditTriggers);
	m_stack->addWidget(m_tree);
	// doubleClicked rather than activated: activated also fires on a single
	// click where the desktop is set to open things that way, and a student
	// browsing the tree should not get a tab for every file they click.
	connect(m_tree, &QTreeView::doubleClicked, this, [this](const QModelIndex &index) { activate(index, false); });
	for (const int key : { Qt::Key_Return, Qt::Key_Enter }) {
		QShortcut *s = new QShortcut(QKeySequence(key), m_tree);
		s->setContext(Qt::WidgetWithChildrenShortcut);
		connect(s, &QShortcut::activated, this, [this]() { activate(m_tree->currentIndex(), true); });
	}

	setProject(nullptr);
	applyTheme();
}

ProjectWin::~ProjectWin() {
}

QString ProjectWin::titleText() const {
	if (!m_project) return tr("Project");
	return tr("Project") + QStringLiteral(" ") + QChar(0x2014) + QStringLiteral(" ") + m_project->name();
}

void ProjectWin::setProject(const BasicProject *p) {
	m_project = p;
	// a new model for each project: nothing of the last folder stays cached
	m_tree->setModel(nullptr);
	delete m_model;
	m_model = nullptr;
	if (!m_project) {
		m_stack->setCurrentWidget(m_emptyPage);
		emit titleChanged(titleText());
		return;
	}
	m_model = new ProjectTreeModel(m_project->root(), this);
	m_tree->setModel(m_model);
	// the name column only; QFileSystemModel's size, type and date are noise here
	for (int c = 1; c < m_model->columnCount(m_model->rootIndex()); c++) m_tree->hideColumn(c);
	m_tree->setRootIndex(m_model->rootIndex());
	m_stack->setCurrentWidget(m_tree);
	updateEnabled();
	emit titleChanged(titleText());
}

QString ProjectWin::pathAt(const QModelIndex &index) const {
	if (!m_model || !index.isValid()) return QString();
	return m_model->filePath(index);
}

void ProjectWin::activate(const QModelIndex &index, bool fromKeyboard) {
	const QString path = pathAt(index);
	if (path.isEmpty()) return;
	switch (ProjectFileOps::kindOf(path)) {
		case ProjectFileOps::Kind::Folder:
			// a double-click opens and closes a folder by itself
			if (fromKeyboard) m_tree->setExpanded(index, !m_tree->isExpanded(index));
			break;
		case ProjectFileOps::Kind::Program:
		case ProjectFileOps::Kind::Text:
			if (m_host->canModifyFiles()) m_host->openInEditor(path);
			break;
		default:
			break;
	}
}

void ProjectWin::setRunState(int state) {
	m_running = (state != RUNSTATESTOP);
	updateEnabled();
}

void ProjectWin::updateEnabled() {
	// While a program runs the tree can still be browsed; what would change
	// files or open tabs asks m_host->canModifyFiles() as it happens.
	m_newButton->setEnabled(!m_running);
	m_openButton->setEnabled(!m_running);
}

void ProjectWin::applyTheme() {
	// Painted from EditorTheme like Variable Watch, so View/Theme reaches the
	// tree and the empty state too.
	const EditorTheme &theme = EditorTheme::current();
	m_tree->setStyleSheet(theme.paneStyleSheet("QTreeView"));
	m_emptyPage->setStyleSheet(theme.paneStyleSheet("QWidget#projectEmptyPage") +
		"QLabel { color:" + theme.foreground.name() + "; }");
}
