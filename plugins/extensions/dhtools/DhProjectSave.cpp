/*
 *  SPDX-FileCopyrightText: 2026 Darren Hing
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "DhProjectSave.h"

#include <QComboBox>
#include <QDate>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSet>
#include <QUrl>
#include <QVBoxLayout>

#include <klocalizedstring.h>
#include <kis_config.h>

#ifdef Q_OS_ANDROID
#include <QtAndroid>
#include <QAndroidJniObject>
#include <QAndroidJniEnvironment>
#endif

namespace DhProjectSave {

static const char *ROOT_KEY = "dh_projects_root";
static const char *PERSONAL = "Personal Projects";

/** Desktop PM's normalize_folder_name(): drop "NN_", lowercase, alphanumerics only. */
static QString normalize(const QString &name)
{
    QString s = name;
    s.remove(QRegularExpression("^\\d+[_\\-\\s]+"));
    s = s.toLower();
    s.remove(QRegularExpression("[^a-z0-9]"));
    return s;
}

/** Child folder of [parent] matching [name] ignoring case and stray spaces. */
static QString childDir(const QString &parent, const QString &name)
{
    const QString want = name.simplified().toLower();
    const QStringList kids = QDir(parent).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &k : kids) {
        if (k.simplified().toLower() == want) return QDir(parent).filePath(k);
    }
    return QString();
}

/** Top-level folder of a project whose name normalizes to [module] ("krita"). */
static QString moduleDir(const QString &projectDir, const QString &module)
{
    const QStringList kids = QDir(projectDir).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QString &k : kids) {
        if (normalize(k) == module) return QDir(projectDir).filePath(k);
    }
    return QString();
}

static QStringList storageVolumes()
{
    QStringList out;
#ifdef Q_OS_ANDROID
    // SD cards first (/storage/XXXX-XXXX), then internal storage.
    const QStringList kids = QDir("/storage").entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &k : kids) {
        if (k == "self" || k == "emulated") continue;
        out << QDir("/storage").filePath(k);
    }
    out << "/storage/emulated/0";
#else
    out << QDir::homePath();
    for (const QFileInfo &d : QDir::drives()) out << d.absolutePath();
#endif
    return out;
}

QString projectsRoot()
{
    KisConfig cfg(true);
    const QString saved = cfg.readEntry<QString>(ROOT_KEY, QString());
    if (!saved.isEmpty() && QFileInfo(saved).isDir()) return saved;
    for (const QString &vol : storageVolumes()) {
        const QString found = childDir(vol, PERSONAL);
        if (!found.isEmpty()) return found;
    }
    return QString();
}

void setProjectsRoot(const QString &root)
{
    KisConfig cfg(false);
    cfg.writeEntry<QString>(ROOT_KEY, root);
}

static bool isProjectDir(const QString &name)
{
    return !name.startsWith('.') && !name.startsWith('_');
}

QList<Project> listProjects(const QString &root)
{
    QList<Project> out;
    QDir r(root);
    const QFileInfoList kids = r.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time);
    for (const QFileInfo &fi : kids) {
        if (!isProjectDir(fi.fileName())) continue;
        if (normalize(fi.fileName()).startsWith("illustration")) {
            // Illustrations is a folder of projects of its own.
            const QFileInfoList subs = QDir(fi.absoluteFilePath()).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time);
            for (const QFileInfo &s : subs) {
                if (!isProjectDir(s.fileName())) continue;
                out << Project{fi.fileName() + " / " + s.fileName(), s.absoluteFilePath()};
            }
            continue;
        }
        out << Project{fi.fileName(), fi.absoluteFilePath()};
    }
    return out;
}

/** Name for a new Krita module folder: 02_Krita unless 02_ is taken, then next free number. */
static QString newModuleName(const QString &projectDir)
{
    QSet<int> used;
    const QStringList kids = QDir(projectDir).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    QRegularExpression num("^(\\d+)[_\\-\\s]");
    for (const QString &k : kids) {
        QRegularExpressionMatch m = num.match(k);
        if (m.hasMatch()) used.insert(m.captured(1).toInt());
    }
    int n = 2;
    while (used.contains(n)) ++n;
    return QString("%1_Krita").arg(n, 2, 10, QChar('0'));
}

QString kritaFolder(const QString &projectDir, bool create)
{
    QString module = moduleDir(projectDir, "krita");
    if (module.isEmpty()) {
        if (!create) return QDir(projectDir).filePath(newModuleName(projectDir) + "/Scenes");
        module = QDir(projectDir).filePath(newModuleName(projectDir));
        QDir().mkpath(module + "/Scenes");
        return module + "/Scenes";
    }
    const QString scenes = childDir(module, "Scenes");
    if (!scenes.isEmpty()) return scenes;
    // An existing Krita folder without Scenes: files live directly in it, keep that.
    const QStringList kras = QDir(module).entryList(QStringList() << "*.kra" << "*.krz", QDir::Files);
    if (!kras.isEmpty()) return module;
    if (create) QDir().mkpath(module + "/Scenes");
    return module + "/Scenes";
}

void splitVersion(const QString &stem, QString *base, int *version, int *width)
{
    static const QRegularExpression re("^(.*?)_v(\\d+)$", QRegularExpression::CaseInsensitiveOption);
    QRegularExpressionMatch m = re.match(stem);
    if (m.hasMatch()) {
        *base = m.captured(1);
        *version = m.captured(2).toInt();
        *width = m.captured(2).length();
    } else {
        *base = stem;
        *version = -1;
        *width = 0;
    }
}

QStringList existingBases(const QString &folder)
{
    QStringList bases;
    QSet<QString> seen;
    const QFileInfoList files = QDir(folder).entryInfoList(QStringList() << "*.kra" << "*.krz", QDir::Files, QDir::Time);
    for (const QFileInfo &f : files) {
        QString base; int v, w;
        splitVersion(f.completeBaseName(), &base, &v, &w);
        if (base.isEmpty() || seen.contains(base.toLower())) continue;
        seen.insert(base.toLower());
        bases << base;
    }
    return bases;
}

QString nextVersionPath(const QString &folder, const QString &base)
{
    int highest = 0, width = 2;
    const QFileInfoList files = QDir(folder).entryInfoList(QStringList() << "*.kra" << "*.krz", QDir::Files);
    for (const QFileInfo &f : files) {
        QString b; int v, w;
        splitVersion(f.completeBaseName(), &b, &v, &w);
        if (v < 0 || b.compare(base, Qt::CaseInsensitive) != 0) continue;
        if (v > highest) highest = v;
        if (w > width) width = w;
    }
    int next = highest + 1;
    QString path;
    do {
        path = QDir(folder).filePath(QString("%1_v%2.kra").arg(base).arg(next, width, 10, QChar('0')));
        ++next;
    } while (QFileInfo::exists(path));
    return path;
}

QString studyPath(const QString &root, const QString &currentPath)
{
    QString illus;
    const QStringList kids = QDir(root).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &k : kids) {
        if (normalize(k).startsWith("illustration")) { illus = QDir(root).filePath(k); break; }
    }
    if (illus.isEmpty()) illus = QDir(root).filePath("Illustrations");
    QString studies = childDir(illus, "Studies");
    if (studies.isEmpty()) studies = QDir(illus).filePath("Studies");
    const QString folder = kritaFolder(studies, true);

    const QString today = QDate::currentDate().toString("yyyyMMdd");
    // Already working on one of today's studies: keep saving that one.
    const QFileInfo cur(currentPath);
    if (!currentPath.isEmpty() && cur.absolutePath() == QFileInfo(folder).absoluteFilePath()
        && QRegularExpression("^" + today + "(_\\d+)?$").match(cur.completeBaseName()).hasMatch()) {
        return cur.absoluteFilePath();
    }
    QString path = QDir(folder).filePath(today + ".kra");
    for (int n = 2; QFileInfo::exists(path); ++n) {
        path = QDir(folder).filePath(QString("%1_%2.kra").arg(today).arg(n, 2, 10, QChar('0')));
    }
    return path;
}

QString incrementPath(const QString &path)
{
    const QFileInfo fi(path);
    QString base; int v, w;
    splitVersion(fi.completeBaseName(), &base, &v, &w);
    const QString ext = fi.suffix().isEmpty() ? QString("kra") : fi.suffix();
    if (v < 0) { v = 1; w = 2; }  // the unversioned file counts as v01
    QString out;
    do {
        ++v;
        out = fi.absoluteDir().filePath(QString("%1_v%2.%3").arg(base).arg(v, w, 10, QChar('0')).arg(ext));
    } while (QFileInfo::exists(out));
    return out;
}

QString localPath(const QString &docPath)
{
    if (!docPath.startsWith("content://")) return docPath;
    // content://com.android.externalstorage.documents/[tree/...]/document/<volume>:<relative path>
    const int at = docPath.lastIndexOf("/document/");
    if (at < 0 || !docPath.contains("com.android.externalstorage.documents")) return QString();
    const QString id = QUrl::fromPercentEncoding(docPath.mid(at + 10).toUtf8());
    const int colon = id.indexOf(':');
    if (colon < 0) return QString();
    const QString volume = id.left(colon);
    const QString rel = id.mid(colon + 1);
    const QString mount = volume == "primary" ? QString("/storage/emulated/0") : QString("/storage/") + volume;
    const QString path = mount + "/" + rel;
    return QFileInfo::exists(path) ? path : QString();
}

bool hasFileAccess()
{
#ifdef Q_OS_ANDROID
    if (QtAndroid::androidSdkVersion() < 30) return true;
    const bool ok = QAndroidJniObject::callStaticMethod<jboolean>(
        "android/os/Environment", "isExternalStorageManager", "()Z");
    QAndroidJniEnvironment env;
    if (env->ExceptionCheck()) { env->ExceptionClear(); return false; }
    return ok;
#else
    return true;
#endif
}

void requestFileAccess()
{
#ifdef Q_OS_ANDROID
    QAndroidJniObject activity = QtAndroid::androidActivity();
    if (!activity.isValid()) return;
    const QString pkg = activity.callObjectMethod("getPackageName", "()Ljava/lang/String;").toString();
    QAndroidJniObject uriStr = QAndroidJniObject::fromString("package:" + pkg);
    QAndroidJniObject uri = QAndroidJniObject::callStaticObjectMethod(
        "android/net/Uri", "parse", "(Ljava/lang/String;)Landroid/net/Uri;", uriStr.object<jstring>());
    QAndroidJniObject action = QAndroidJniObject::fromString("android.settings.MANAGE_APP_ALL_FILES_ACCESS_PERMISSION");
    QAndroidJniObject intent("android/content/Intent", "(Ljava/lang/String;Landroid/net/Uri;)V",
                             action.object<jstring>(), uri.object());
    QtAndroid::startActivity(intent, 0);
    QAndroidJniEnvironment env;
    if (env->ExceptionCheck()) env->ExceptionClear();
#endif
}

} // namespace DhProjectSave

// ---------------------------------------------------------------- dialog

using namespace DhProjectSave;

DhSaveToProjectDialog::DhSaveToProjectDialog(const QString &root, const QString &currentPath, QWidget *parent)
    : QDialog(parent)
    , m_projects(listProjects(root))
    , m_currentPath(currentPath)
{
    setWindowTitle(i18n("Save to Project"));
    setMinimumWidth(560);

    auto *layout = new QVBoxLayout(this);
    auto *form = new QFormLayout();

    m_filter = new QLineEdit(this);
    m_filter->setPlaceholderText(i18n("Filter projects"));
    m_filter->setClearButtonEnabled(true);
    m_filter->setMinimumHeight(44);
    form->addRow(i18n("Find"), m_filter);

    m_project = new QComboBox(this);
    m_project->setMinimumHeight(44);
    form->addRow(i18n("Project"), m_project);

    m_name = new QComboBox(this);
    m_name->setEditable(true);
    m_name->setInsertPolicy(QComboBox::NoInsert);
    m_name->setMinimumHeight(44);
    form->addRow(i18n("Name"), m_name);
    layout->addLayout(form);

    m_preview = new QLabel(this);
    m_preview->setWordWrap(true);
    m_preview->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(m_preview);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    for (QAbstractButton *b : buttons->buttons()) b->setMinimumHeight(44);
    connect(buttons, SIGNAL(accepted()), this, SLOT(accept()));
    connect(buttons, SIGNAL(rejected()), this, SLOT(reject()));
    layout->addWidget(buttons);

    connect(m_filter, SIGNAL(textChanged(QString)), this, SLOT(slotFilter(QString)));
    connect(m_project, SIGNAL(currentIndexChanged(int)), this, SLOT(slotProjectChanged()));
    connect(m_name, SIGNAL(editTextChanged(QString)), this, SLOT(slotUpdatePreview()));

    slotFilter(QString());

    // Preselect the project the document already lives in, else the last one used.
    QString want;
    for (const Project &p : m_projects) {
        if (!currentPath.isEmpty() && QFileInfo(currentPath).absoluteFilePath().startsWith(p.dir + "/")) {
            want = p.dir;
            break;
        }
    }
    if (want.isEmpty()) want = KisConfig(true).readEntry<QString>("dh_last_project", QString());
    const int idx = m_project->findData(want);
    if (idx >= 0) m_project->setCurrentIndex(idx);
    slotProjectChanged();
}

QString DhSaveToProjectDialog::projectDir() const
{
    return m_project->currentData().toString();
}

void DhSaveToProjectDialog::slotFilter(const QString &text)
{
    const QString keep = m_project->currentData().toString();
    m_project->blockSignals(true);
    m_project->clear();
    const QString q = text.trimmed().toLower();
    for (const Project &p : m_projects) {
        // Same spirit as the PM's fuzzy search: query letters appear in order.
        const QString label = p.label.toLower();
        int pos = 0;
        bool ok = true;
        for (const QChar &c : q) {
            if (c.isSpace()) continue;
            pos = label.indexOf(c, pos);
            if (pos < 0) { ok = false; break; }
            ++pos;
        }
        if (ok) m_project->addItem(p.label, p.dir);
    }
    const int idx = m_project->findData(keep);
    m_project->setCurrentIndex(idx >= 0 ? idx : 0);
    m_project->blockSignals(false);
    slotProjectChanged();
}

void DhSaveToProjectDialog::slotProjectChanged()
{
    const QString dir = projectDir();
    const QString typed = m_name->currentText();
    m_name->blockSignals(true);
    m_name->clear();
    if (!dir.isEmpty()) {
        const QString folder = kritaFolder(dir, false);
        const QStringList bases = existingBases(folder);
        m_name->addItems(bases);
        // Default name: the document's own base if it already lives here, else the newest series,
        // else the project name.
        QString base; int v, w;
        splitVersion(QFileInfo(m_currentPath).completeBaseName(), &base, &v, &w);
        QString pick;
        if (!m_currentPath.isEmpty() && QFileInfo(m_currentPath).absolutePath() == QFileInfo(folder).absoluteFilePath()) pick = base;
        else if (!typed.isEmpty() && !bases.contains(typed)) pick = typed;
        else if (!bases.isEmpty()) pick = bases.first();
        else pick = QFileInfo(dir).fileName().toLower().replace(QRegularExpression("\\s+"), "_");
        m_name->setEditText(pick);
    }
    m_name->blockSignals(false);
    slotUpdatePreview();
}

void DhSaveToProjectDialog::slotUpdatePreview()
{
    const QString dir = projectDir();
    QString name = m_name->currentText().trimmed();
    name.replace(QRegularExpression("\\.kr[az]$", QRegularExpression::CaseInsensitiveOption), "");
    QString b; int v, w;
    splitVersion(name, &b, &v, &w);  // typing "foo_v03" means the "foo" series
    name = b;
    name.replace(QRegularExpression("[\\\\/:*?\"<>|]"), "_");
    if (dir.isEmpty() || name.isEmpty()) {
        m_target.clear();
        m_preview->setText(i18n("Pick a project and a name."));
        return;
    }
    const QString folder = kritaFolder(dir, false);
    m_target = nextVersionPath(folder, name);
    const QString rel = QDir(QFileInfo(dir).absolutePath()).relativeFilePath(m_target);
    m_preview->setText(i18n("Saves as:\n%1", rel));
}
