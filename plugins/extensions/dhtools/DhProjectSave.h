/*
 *  SPDX-FileCopyrightText: 2026 Darren Hing
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef DHPROJECTSAVE_H
#define DHPROJECTSAVE_H

#include <QDialog>
#include <QList>
#include <QString>

class QComboBox;
class QLabel;
class QLineEdit;

/**
 * Saving into the DH Project Manager folder layout:
 *
 *   <Personal Projects>/<Project>/NN_Krita/Scenes/<name>_vNN.kra
 *   <Personal Projects>/Illustrations/<Project>/NN_Krita/Scenes/...
 *   <Personal Projects>/Illustrations/Studies/02_Krita/Scenes/20261205.kra
 *
 * Same rules as the desktop pykrita port (dh_krita_tools/project_save.py) and the
 * desktop PM: module folders match ignoring the "NN_" prefix and case, versions
 * are _vNN (padding kept from existing files, 2 digits by default).
 */
namespace DhProjectSave {

struct Project {
    QString label;  // "Fat Demon" or "Illustrations / Cipher Souls"
    QString dir;
};

/** Saved root, else a "Personal Projects" folder found on any storage volume. */
QString projectsRoot();
void setProjectsRoot(const QString &root);

QList<Project> listProjects(const QString &root);

/** <project>/NN_Krita/Scenes (or the Krita folder itself if it has no Scenes). Created if asked. */
QString kritaFolder(const QString &projectDir, bool create);

/** Base names (without _vNN and extension) of the .kra files in a folder. */
QStringList existingBases(const QString &folder);

/** <folder>/<base>_vNN.kra with NN one past the highest existing version. */
QString nextVersionPath(const QString &folder, const QString &base);

/** Today's study path; if [currentPath] already is one of today's studies, that path. */
QString studyPath(const QString &root, const QString &currentPath);

/** Next _vNN of a file (unversioned "x.kra" -> "x_v02.kra"). Skips existing names. */
QString incrementPath(const QString &path);

/** Document path as a real file path (Android SAF content:// URIs mapped back). */
QString localPath(const QString &docPath);

/** "name_v03" -> ("name", 3, 2 digits); no version -> (stem, -1, 0). */
void splitVersion(const QString &stem, QString *base, int *version, int *width);

/** Android: does Krita have "All files access"? Always true elsewhere. */
bool hasFileAccess();
void requestFileAccess();

}

/** Pick a project + name; shows the resulting file name before saving. */
class DhSaveToProjectDialog : public QDialog
{
    Q_OBJECT
public:
    DhSaveToProjectDialog(const QString &root, const QString &currentPath, QWidget *parent = nullptr);

    QString targetPath() const { return m_target; }
    QString projectDir() const;

private Q_SLOTS:
    void slotFilter(const QString &text);
    void slotProjectChanged();
    void slotUpdatePreview();

private:
    QList<DhProjectSave::Project> m_projects;
    QString m_currentPath;
    QString m_target;
    QLineEdit *m_filter{nullptr};
    QComboBox *m_project{nullptr};
    QComboBox *m_name{nullptr};
    QLabel *m_preview{nullptr};
};

#endif // DHPROJECTSAVE_H
