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

#include <QAction>
#include <QApplication>
#include <QAudioOutput>
#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QKeyEvent>
#include <QLabel>
#include <QMediaPlayer>
#include <QMenu>
#include <QPushButton>
#include <QStackedWidget>
#include <QTimer>
#include <QTreeView>
#include <QUrl>
#include <QVBoxLayout>
#if QT_CONFIG(process)
#include <QProcess>
#endif

#include "AssetPreview.h"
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
	m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
	connect(m_tree, &QTreeView::customContextMenuRequested, this, &ProjectWin::showContextMenu);
	// The tree's keys are handled in eventFilter(), not as shortcuts: Ctrl+C
	// is also the Edit menu's Copy, and two shortcuts on one key fire neither
	// (Qt calls it ambiguous). Taking the ShortcutOverride for them while the
	// tree has the focus keeps them the tree's, and the editor's elsewhere.
	m_tree->installEventFilter(this);

	// the keys are only shown in the menu (after the tab), not registered
	auto withKey = [](const QString &text, const QKeySequence &key) {
		return text + QLatin1Char('\t') + key.toString(QKeySequence::NativeText);
	};
	m_actOpen = new QAction(withKey(tr("Open"), QKeySequence(Qt::Key_Return)), this);
	m_actOpenSystem = new QAction(tr("Open with System Application"), this);
#if defined(Q_OS_WIN)
	m_actShowIn = new QAction(tr("Show in Explorer"), this);
#elif defined(Q_OS_MACOS)
	m_actShowIn = new QAction(tr("Show in Finder"), this);
#else
	m_actShowIn = new QAction(tr("Show in File Manager"), this);
#endif
	m_actInsertPath = new QAction(tr("Insert Path at Cursor"), this);
	m_actCopyPath = new QAction(withKey(tr("Copy Relative Path"), QKeySequence(QKeySequence::Copy)), this);
	m_actSetMain = new QAction(tr("Set as Main File"), this);
	connect(m_actOpen, &QAction::triggered, this, [this]() {
		const QStringList sel = selectedPaths();
		if (sel.size() == 1) openPath(sel.first());
	});
	connect(m_actOpenSystem, &QAction::triggered, this, [this]() {
		const QStringList sel = selectedPaths();
		if (sel.size() == 1) openWithSystem(sel.first());
	});
	connect(m_actShowIn, &QAction::triggered, this, [this]() {
		const QStringList sel = selectedPaths();
		showInFileManager(sel.isEmpty() ? (m_project ? m_project->root() : QString()) : sel.first());
	});
	connect(m_actInsertPath, &QAction::triggered, this, &ProjectWin::insertPaths);
	connect(m_actCopyPath, &QAction::triggered, this, &ProjectWin::copyRelativePaths);
	connect(m_actSetMain, &QAction::triggered, this, [this]() {
		const QStringList sel = selectedPaths();
		if (sel.size() == 1 && m_host->canModifyFiles()) m_host->setMainFile(sel.first());
	});

	setProject(nullptr);
	applyTheme();
}

ProjectWin::~ProjectWin() {
	stopSound();
}

QString ProjectWin::titleText() const {
	if (!m_project) return tr("Project");
	return tr("Project") + QStringLiteral(" ") + QChar(0x2014) + QStringLiteral(" ") + m_project->name();
}

void ProjectWin::setProject(const BasicProject *p) {
	stopSound();
	if (m_preview) m_preview->close();
	m_project = p;
	m_pendingExpand.clear();
	m_pendingTopLevel = false;
	m_pendingCurrent.clear();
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
	m_model->setMainFile(m_project->mainFile());
	m_model->setModifiedFiles(m_modified);
	connect(m_model->fileModel(), &QFileSystemModel::directoryLoaded, this, [this](const QString &) { applyPending(); });
	// a new selection model comes with each model
	connect(m_tree->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this]() { updateEnabled(); });
	m_stack->setCurrentWidget(m_tree);
	updateEnabled();
	emit titleChanged(titleText());
}

void ProjectWin::setModifiedFiles(const QSet<QString> &absPaths) {
	m_modified = absPaths;
	if (m_model) m_model->setModifiedFiles(absPaths);
}

void ProjectWin::refreshMainFile() {
	if (!m_model || !m_project) return;
	m_model->setMainFile(m_project->mainFile());
	// the name may have changed with it (project.json edited in a tab)
	emit titleChanged(titleText());
}

void ProjectWin::setCurrentFile(const QString &absPath) {
	if (!m_model) return;
	const QModelIndex idx = m_model->indexForPath(absPath);
	if (!idx.isValid()) {
		m_pendingCurrent = absPath;
		return;
	}
	m_pendingCurrent.clear();
	const QModelIndex root = m_tree->rootIndex();
	for (QModelIndex p = idx.parent(); p.isValid() && p != root; p = p.parent()) m_tree->expand(p);
	// through the selection model: QTreeView::setCurrentIndex() is the same,
	// but this says plainly that the focus is not touched
	m_tree->selectionModel()->setCurrentIndex(idx, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
	m_tree->scrollTo(idx);
}

QStringList ProjectWin::expandedFolders() const {
	QStringList out;
	if (m_model) collectExpanded(m_tree->rootIndex(), &out);
	return out;
}

void ProjectWin::collectExpanded(const QModelIndex &parent, QStringList *out) const {
	// a folder is only loaded once it has been opened, so walking the loaded
	// rows finds every open folder
	const int rows = m_model->rowCount(parent);
	for (int r = 0; r < rows; r++) {
		const QModelIndex idx = m_model->index(r, 0, parent);
		if (!m_model->isDir(idx) || !m_tree->isExpanded(idx)) continue;
		out->append(m_project->relative(m_model->filePath(idx)));
		collectExpanded(idx, out);
	}
}

void ProjectWin::setExpandedFolders(const QStringList &rel) {
	m_pendingExpand = QSet<QString>(rel.cbegin(), rel.cend());
	QTimer::singleShot(0, this, [this]() { applyPending(); });
}

void ProjectWin::expandTopLevelFolders() {
	m_pendingTopLevel = true;
	QTimer::singleShot(0, this, [this]() { applyPending(); });
}

void ProjectWin::applyPending() {
	if (!m_model || !m_project) return;
	// each folder is opened once, then forgotten, so one the user closes
	// again is not reopened when another folder finishes loading
	for (auto it = m_pendingExpand.begin(); it != m_pendingExpand.end(); ) {
		const QModelIndex idx = BasicProject::isValidRelativePath(*it)
			? m_model->indexForPath(m_project->root() + QLatin1Char('/') + *it) : QModelIndex();
		if (idx.isValid()) {
			m_tree->expand(idx);
			it = m_pendingExpand.erase(it);
		} else {
			++it;
		}
	}
	if (m_pendingTopLevel) {
		const QModelIndex root = m_tree->rootIndex();
		const int rows = m_model->rowCount(root);
		// nothing yet: the root itself has not been read
		if (rows > 0) {
			for (int r = 0; r < rows; r++) {
				const QModelIndex idx = m_model->index(r, 0, root);
				if (m_model->isDir(idx)) m_tree->expand(idx);
			}
			m_pendingTopLevel = false;
		}
	}
	if (!m_pendingCurrent.isEmpty()) setCurrentFile(m_pendingCurrent);
}

QString ProjectWin::pathAt(const QModelIndex &index) const {
	if (!m_model || !index.isValid()) return QString();
	return m_model->filePath(index);
}

void ProjectWin::activate(const QModelIndex &index, bool fromKeyboard) {
	const QString path = pathAt(index);
	if (path.isEmpty()) return;
	if (m_model->isDir(index)) {
		// a double-click opens and closes a folder by itself
		if (fromKeyboard) m_tree->setExpanded(index, !m_tree->isExpanded(index));
		return;
	}
	openPath(path);
}

void ProjectWin::openPath(const QString &path) {
	// While a program runs only a picture can be looked at: a tab, a sound
	// or another program would get in the way of the run.
	const bool can = m_host->canModifyFiles();
	switch (ProjectFileOps::kindOf(path)) {
		case ProjectFileOps::Kind::Folder:
			break;
		case ProjectFileOps::Kind::Program:
		case ProjectFileOps::Kind::Text:
			if (can) m_host->openInEditor(path);
			break;
		case ProjectFileOps::Kind::Image:
			previewImage(path);
			break;
		case ProjectFileOps::Kind::Sound:
			if (can) toggleSound(path);
			break;
		case ProjectFileOps::Kind::Other:
			if (can) openWithSystem(path);
			break;
	}
}

void ProjectWin::openWithSystem(const QString &path) {
	QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

void ProjectWin::showInFileManager(const QString &path) {
	if (path.isEmpty()) return;
#if defined(Q_OS_WIN) && QT_CONFIG(process)
	// /select opens the folder with the item selected. The argument is
	// written out by hand: explorer wants /select,"path", and QProcess would
	// quote the whole of it instead.
	QProcess p;
	p.setProgram(QStringLiteral("explorer.exe"));
	p.setNativeArguments(QStringLiteral("/select,\"%1\"").arg(QDir::toNativeSeparators(path)));
	p.startDetached();
#elif defined(Q_OS_MACOS) && QT_CONFIG(process)
	QProcess::startDetached(QStringLiteral("open"), { QStringLiteral("-R"), path });
#else
	// there is no portable way to select an item in a Linux file manager:
	// open the folder it is in (or the project folder itself)
	const bool isRoot = m_project && BasicProject::samePath(path, m_project->root());
	QDesktopServices::openUrl(QUrl::fromLocalFile(isRoot ? path : QFileInfo(path).absolutePath()));
#endif
}

void ProjectWin::previewImage(const QString &path) {
	if (!m_preview) {
		m_preview = new AssetPreview(this);
		connect(m_preview, &AssetPreview::insertPathRequested, this, [this](const QString &rel) {
			if (m_host->canModifyFiles()) m_host->insertAtCursor(QLatin1Char('"') + rel + QLatin1Char('"'));
		});
	}
	m_preview->setInsertEnabled(m_host->canModifyFiles());
	m_preview->showImage(path, relativePath(path));
}

void ProjectWin::toggleSound(const QString &path) {
	// a second double-click stops it; another sound stops the first
	const bool same = BasicProject::samePath(m_playing, path);
	stopSound();
	if (same) return;
	if (!m_player) {
		// Qt Multimedia straight, not the interpreter's sound system: this is
		// the IDE listening to a file, not a program making a noise
		m_player = new QMediaPlayer(this);
		m_audio = new QAudioOutput(this);
		m_player->setAudioOutput(m_audio);
		connect(m_player, &QMediaPlayer::mediaStatusChanged, this, [this](QMediaPlayer::MediaStatus status) {
			if (status == QMediaPlayer::EndOfMedia) stopSound();
		});
		// in the status bar, not a dialog: a sound that will not play is not
		// worth stopping the student for
		connect(m_player, &QMediaPlayer::errorOccurred, this, [this](QMediaPlayer::Error, const QString &message) {
			if (m_playing.isEmpty()) return;
			emit statusMessage(tr("%1 could not be played: %2").arg(relativePath(m_playing), message));
			stopSound();
		});
	}
	m_playing = path;
	if (m_model) m_model->setPlayingFile(path);
	m_player->setSource(QUrl::fromLocalFile(path));
	m_player->play();
	emit statusMessage(tr("Playing %1. Double-click it again to stop.").arg(relativePath(path)));
}

void ProjectWin::stopSound() {
	if (m_playing.isEmpty()) return;
	m_playing.clear();
	if (m_model) m_model->setPlayingFile(QString());
	if (m_player) {
		m_player->stop();
		m_player->setSource(QUrl());
	}
}

QStringList ProjectWin::selectedPaths() const {
	QStringList paths;
	if (!m_model || !m_tree->selectionModel()) return paths;
	const QModelIndexList rows = m_tree->selectionModel()->selectedRows(0);
	for (const QModelIndex &idx : rows) paths << m_model->filePath(idx);
	return paths;
}

QString ProjectWin::relativePath(const QString &absPath) const {
	// as a program writes it: '/'-separated, from the project folder
	return m_project ? m_project->relative(absPath) : absPath;
}

void ProjectWin::copyRelativePaths() {
	QStringList rel;
	for (const QString &p : selectedPaths()) rel << relativePath(p);
	if (!rel.isEmpty()) QApplication::clipboard()->setText(rel.join(QLatin1Char('\n')));
}

void ProjectWin::insertPaths() {
	if (!m_host->canModifyFiles()) return;
	QStringList quoted;
	for (const QString &p : selectedPaths()) quoted << QLatin1Char('"') + relativePath(p) + QLatin1Char('"');
	if (!quoted.isEmpty()) m_host->insertAtCursor(quoted.join(QLatin1Char('\n')));
}

void ProjectWin::showContextMenu(const QPoint &pos) {
	if (!m_model || !m_project) return;
	// A right click acts on what it is on, as in a file manager: an item
	// that is not selected becomes the selection; empty space clears it,
	// and the menu is then the project folder's.
	const QModelIndex idx = m_tree->indexAt(pos);
	if (idx.isValid()) {
		if (!m_tree->selectionModel()->isSelected(idx))
			m_tree->selectionModel()->setCurrentIndex(idx, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
	} else {
		m_tree->clearSelection();
	}
	updateEnabled();
	const bool onFile = idx.isValid() && !m_model->isDir(idx);
	const bool onFolder = idx.isValid() && !onFile;

	QMenu menu(this);
	if (onFile) {
		menu.addAction(m_actOpen);
		menu.addAction(m_actOpenSystem);
		menu.addAction(m_actShowIn);
		menu.addSeparator();
		menu.addAction(m_actInsertPath);
		menu.addAction(m_actCopyPath);
		if (ProjectFileOps::kindOf(m_model->filePath(idx)) == ProjectFileOps::Kind::Program) {
			menu.addSeparator();
			menu.addAction(m_actSetMain);
		}
	} else {
		menu.addAction(m_actShowIn);
		// the project folder has no path of its own to copy
		if (onFolder) menu.addAction(m_actCopyPath);
	}
	menu.exec(m_tree->viewport()->mapToGlobal(pos));
}

bool ProjectWin::eventFilter(QObject *watched, QEvent *event) {
	if (watched == m_tree && (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress)) {
		QKeyEvent *ke = static_cast<QKeyEvent *>(event);
		const bool enter = (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) && ke->modifiers() == Qt::NoModifier;
		const bool copy = ke->matches(QKeySequence::Copy);
		if (enter || copy) {
			if (event->type() == QEvent::ShortcutOverride) {
				// ours, not the window's: deliver it to the tree as a key press
				event->accept();
				return true;
			}
			if (enter) activate(m_tree->currentIndex(), true);
			else copyRelativePaths();
			return true;
		}
	}
	return QWidget::eventFilter(watched, event);
}

void ProjectWin::setRunState(int state) {
	m_running = (state != RUNSTATESTOP);
	// the program may make its own sounds
	if (m_running) stopSound();
	updateEnabled();
}

void ProjectWin::updateEnabled() {
	// While a program runs the tree can still be browsed and pictures looked
	// at; anything that changes files, opens tabs or writes into the program
	// is off (and asks m_host->canModifyFiles() again as it happens).
	m_newButton->setEnabled(!m_running);
	m_openButton->setEnabled(!m_running);
	const bool can = !m_running && m_host->canModifyFiles() && m_model;
	const QStringList sel = selectedPaths();
	const QString one = sel.size() == 1 ? sel.first() : QString();
	const ProjectFileOps::Kind kind = one.isEmpty() ? ProjectFileOps::Kind::Folder : ProjectFileOps::kindOf(one);
	const bool isFile = !one.isEmpty() && kind != ProjectFileOps::Kind::Folder;
	m_actOpen->setEnabled(isFile && (can || kind == ProjectFileOps::Kind::Image));
	m_actOpenSystem->setEnabled(isFile);
	m_actShowIn->setEnabled(m_model != nullptr);
	m_actInsertPath->setEnabled(can && !sel.isEmpty());
	m_actCopyPath->setEnabled(!sel.isEmpty());
	m_actSetMain->setEnabled(can && kind == ProjectFileOps::Kind::Program && m_project
		&& !BasicProject::samePath(one, m_project->mainFile()));
	if (m_preview) m_preview->setInsertEnabled(can);
}

void ProjectWin::applyTheme() {
	// Painted from EditorTheme like Variable Watch, so View/Theme reaches the
	// tree and the empty state too.
	const EditorTheme &theme = EditorTheme::current();
	m_tree->setStyleSheet(theme.paneStyleSheet("QTreeView"));
	m_emptyPage->setStyleSheet(theme.paneStyleSheet("QWidget#projectEmptyPage") +
		"QLabel { color:" + theme.foreground.name() + "; }");
}
