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

#ifndef __NEWPROJECTDIALOG_H
#define __NEWPROJECTDIALOG_H

#include <QDialog>
#include <QString>

class QComboBox;
class QDialogButtonBox;
class QLabel;
class QLineEdit;
class QPushButton;

// File > New Project. Asks for a name, a location and a template, shows the
// folder that will be made, and makes it with BasicProject::create() when OK
// is pressed. The project is made by the dialog itself, not by its caller, so
// that a failure (no permission, disk full) is shown in the dialog with the
// input still there to change, instead of in a second message box after it
// has closed. projectCreated() then hands the new root to MainWindow, which
// opens it.
//
// Shown with open(), never exec() (WASM RULE 2, and the pattern every other
// dialog in the IDE follows); the folder chooser is non-modal for the same
// reason. Deletes itself when closed.
class NewProjectDialog : public QDialog {
	Q_OBJECT

public:
	explicit NewProjectDialog(QWidget *parent);

signals:
	void projectCreated(const QString &root);

public slots:
	void accept() override;

private slots:
	void validate();
	void chooseLocation();

private:
	QString targetPath() const;

	QLineEdit *nameEdit;
	QLabel *nameMessage;
	QLineEdit *locationEdit;
	QPushButton *locationButton;
	QComboBox *templateCombo;
	QLabel *templateDescription;
	QLineEdit *targetEdit;
	QLabel *errorMessage;
	QDialogButtonBox *buttons;
};

#endif // __NEWPROJECTDIALOG_H
